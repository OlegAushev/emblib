#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

#include <concepts>
#include <type_traits>

namespace {
using namespace emb::fsm;

struct idle {
  static constexpr int id = 0;
};
struct running {
  static constexpr int id = 1;
  int remaining;
  constexpr explicit running(int n) : remaining(n) {}
  constexpr running(running&&) = default;
};
struct root {};
struct active {};
using states = emb::typelist<idle, running>;
using tree =
    composite<root, initial<idle>, composite<active, initial<running>>>;
using flat = functional_state_machine<states>;
using nested = functional_hierarchical_state_machine<tree>;
using contextual = finite_state_machine<states>;

static_assert(std::same_as<flat::reaction<void>, flat::next_state_type>);
static_assert(std::same_as<nested::reaction<void>, event_result_t<tree>>);
static_assert(
    std::same_as<contextual::reaction<void>, contextual::next_state_type>);
static_assert(!std::same_as<flat::state_type, contextual::state_type>);
static_assert(!std::same_as<nested::state_type,
                            hierarchical_state_machine<tree>::state_type>);

struct run {
  int ticks;
};
struct tick {
  constexpr tick() = default;
  tick(tick const&) = delete;
};

constexpr flat::reaction<void> update(run const& in)
{
  return running{in.ticks};
}
constexpr flat::reaction<int> update(idle const&, tick const&)
{
  return {{}, 0};
}
constexpr flat::reaction<int> update(running const& s, tick const&)
{
  if (s.remaining <= 1) return {idle{}, 0};
  return {running{s.remaining - 1}, s.remaining - 1};
}
void update(running&, tick const&) = delete;
void update(running const&, tick&) = delete;

constexpr bool countdown()
{
  flat::state_type s;
  static_assert(std::same_as<decltype(flat::update(s, run{2})), void>);
  static_assert(std::same_as<decltype(flat::update(s, tick{})), int>);
  static_assert(std::same_as<decltype(s.get<running>()), running const&>);
  static_assert(std::same_as<decltype(s.get_if<idle>()), idle const*>);
  flat::start<idle>(s);
  if (flat::update(s, tick{}) != 0 || !s.is<idle>()) return false;
  flat::update(s, run{2});
  tick in;
  if (flat::update(s, in) != 1 || s.get<running>().remaining != 1) return false;
  if (flat::update(s, tick{}) != 0 || !s.is<idle>()) return false;
  flat::stop(s);
  flat::start<running>(s, 3);
  auto const id = s.visit([]<typename S>(S& leaf) {
    static_assert(std::is_const_v<S>);
    return leaf.id;
  });
  if (id != running::id) return false;
  flat::stop(s);
  return !s.active();
}
static_assert(countdown());

// A move-only output can be replaced as the input travels up the path.
struct receipt {
  int const value;
  constexpr explicit receipt(int n) : value(n) {}
  constexpr explicit receipt(receipt&&) = default;
};
using reply = nested::reaction<receipt>;
enum class request {
  start,
  stay,
  stop
};
struct bubble {};

constexpr reply update(running const& s, request const& in)
{
  if (in == request::stay) return {{}, receipt{s.remaining}};
  return {nested::propagate(), receipt{1}};
}
constexpr reply update(root const&, request const& in)
{
  if (in == request::start)
    return {nested::transition_to<active>(7), receipt{2}};
  return {nested::propagate(), receipt{3}};
}
constexpr reply update(request const&)
{
  return {idle{}, receipt{4}};
}
constexpr reply update(root const&, bubble const&)
{
  return {nested::propagate(), receipt{5}};
}

constexpr bool propagation()
{
  nested::state_type s;
  nested::start(s);
  if (!s.is<idle>() || nested::update(s, request::start).value != 2)
    return false;
  if (!s.is<active>() || nested::update(s, request::stay).value != 7)
    return false;
  static_assert(std::same_as<decltype(s.get<active>()), active const&>);
  auto const depth = s.fold_active(0, []<typename S>(int n, S&) {
    static_assert(std::is_const_v<S>);
    return n + 1;
  });
  if (depth != 3) return false;
  if (nested::update(s, bubble{}).value != 5 || !s.is<running>()) return false;
  if (nested::update(s, request::stop).value != 4 || !s.is<idle>())
    return false;
  if (s.is<active>()) return false;
  nested::stop(s);
  return !s.active() && !s.is<root>();
}
static_assert(propagation());

struct mixed {};
struct mismatch {};
struct hidden_parent {};
struct hidden_common {};
struct partial {};
struct mutable_state {};
struct mutable_input {};

constexpr flat::reaction<int> update(idle const&, mixed const&)
{
  return {};
}
constexpr idle update(running const&, mixed const&)
{
  return {};
}
constexpr flat::reaction<int> update(idle const&, mismatch const&)
{
  return {};
}
constexpr flat::reaction<long> update(running const&, mismatch const&)
{
  return {};
}
constexpr nested::reaction<int> update(auto const&, hidden_parent const&)
{
  return {};
}
constexpr nested::reaction<bool> update(root const&, hidden_parent const&)
{
  return {};
}
constexpr idle update(auto const&, hidden_common const&)
{
  return {};
}
constexpr flat::reaction<int> update(hidden_common const&)
{
  return {};
}
constexpr idle update(idle const&, partial const&)
{
  return {};
}
constexpr idle update(running&, mutable_state const&)
{
  return {};
}
constexpr idle update(idle const&, mutable_state const&)
{
  return {};
}
constexpr idle update(mutable_input&)
{
  return {};
}

template<typename M, typename I, typename Owner = typename M::state_type>
concept updatable = requires(Owner& s, I& in) { M::update(s, in); };

static_assert(!updatable<flat, mixed>);
static_assert(!updatable<flat, mismatch>);
static_assert(!updatable<nested, hidden_parent>);
static_assert(!updatable<flat, hidden_common>);
static_assert(!updatable<flat, partial>);
static_assert(!updatable<flat, mutable_state>);
static_assert(!updatable<flat, mutable_input>);
static_assert(!updatable<flat, tick, contextual::state_type>);
static_assert(!updatable<contextual, tick>);

template<typename M>
struct context {
  typename M::state_type path;
  friend constexpr auto& state_of(context& c)
  {
    return c.path;
  }
  friend constexpr auto const& state_of(context const& c)
  {
    return c.path;
  }
  friend constexpr void on_entry(auto&, context&) {}
  friend constexpr void on_exit(auto&, context&) {}
  friend constexpr auto on_event(tick const&, context&) ->
      typename M::template reaction<void>
  {
    return idle{};
  }
};

template<typename M, typename Owner>
concept dispatchable = requires(Owner& owner) { M::dispatch(owner, tick{}); };
template<typename M, typename Owner>
concept startable = requires(Owner& owner) { M::start(owner, idle{}); };
template<typename M, typename Owner>
concept stoppable = requires(Owner& owner) { M::stop(owner); };

static_assert(dispatchable<contextual, context<contextual>>);
static_assert(!dispatchable<flat, context<flat>>);
static_assert(!dispatchable<contextual, context<flat>>);
static_assert(!startable<flat, context<flat>>
              && !stoppable<flat, context<flat>>);
static_assert(!startable<contextual, context<flat>>
              && !stoppable<contextual, context<flat>>);

// The guard covers the entire update, including callbacks and inspection.
struct relay {
  flat::state_type& target;
};
constexpr no_transition_t update(relay const& in)
{
  flat::update(in.target, run{2});
  return {};
}

template<bool Active, bool Same, bool Visit>
constexpr bool forward()
{
  flat::state_type a, b;
  if constexpr (Active) flat::start(a, idle{});
  flat::start(b, idle{});
  auto& target = Same ? a : b;
  if constexpr (Visit)
    a.visit([&](auto const&) { flat::update(target, run{2}); });
  else
    flat::update(a, relay{target});
  return a.is<idle>() && b.is<running>();
}

template<bool Active, bool Same, bool Visit>
concept allowed =
    requires { typename std::bool_constant<forward<Active, Same, Visit>()>; };

static_assert(!allowed<false, false, false>);
static_assert(!allowed<true, true, false>);
static_assert(!allowed<true, true, true>);
static_assert(forward<true, false, false>());
static_assert(forward<true, false, true>());

} // namespace
