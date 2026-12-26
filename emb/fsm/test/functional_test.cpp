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
static_assert(std::same_as<nested::reaction<void>, next_state_t<tree>>);
static_assert(
    std::same_as<contextual::reaction<void>, contextual::next_state_type>);
static_assert(!std::same_as<flat::state_type, contextual::state_type>);
static_assert(!std::same_as<nested::state_type,
                            hierarchical_state_machine<tree>::state_type>);

struct run {
  int ticks;
};
struct sample {
  int elapsed = 1;
  bool reset = false;
  constexpr sample() = default;
  sample(sample const&) = delete;
};

constexpr flat::reaction<void> react(run const& input)
{
  return running{input.ticks};
}
constexpr flat::reaction<int> react(idle const&, sample const&)
{
  return {{}, 0};
}
constexpr flat::reaction<int> react(running const& s, sample const& input)
{
  if (input.reset || input.elapsed >= s.remaining) return {idle{}, 0};
  auto const remaining = s.remaining - input.elapsed;
  return {running{remaining}, remaining};
}
void react(running&, sample const&) = delete;
void react(running const&, sample&) = delete;

constexpr bool countdown()
{
  flat::state_type s;
  static_assert(std::same_as<decltype(flat::process(s, run{2})), void>);
  static_assert(std::same_as<decltype(flat::process(s, sample{})), int>);
  static_assert(std::same_as<decltype(s.get<running>()), running const&>);
  static_assert(std::same_as<decltype(s.get_if<idle>()), idle const*>);
  flat::start<idle>(s);
  if (flat::process(s, sample{}) != 0 || !s.is<idle>()) return false;
  flat::process(s, run{2});
  sample input;
  if (flat::process(s, input) != 1 || s.get<running>().remaining != 1)
    return false;
  if (flat::process(s, sample{}) != 0 || !s.is<idle>()) return false;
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

constexpr reply react(running const& s, request const& in)
{
  if (in == request::stay) return {{}, receipt{s.remaining}};
  return {nested::propagate(), receipt{1}};
}
constexpr reply react(root const&, request const& in)
{
  if (in == request::start)
    return {nested::transition_to<active>(7), receipt{2}};
  return {nested::propagate(), receipt{3}};
}
constexpr reply react(request const&)
{
  return {idle{}, receipt{4}};
}
constexpr reply react(root const&, bubble const&)
{
  return {nested::propagate(), receipt{5}};
}

constexpr bool propagation()
{
  nested::state_type s;
  nested::start(s);
  if (!s.is<idle>() || nested::process(s, request::start).value != 2)
    return false;
  if (!s.is<active>() || nested::process(s, request::stay).value != 7)
    return false;
  static_assert(std::same_as<decltype(s.get<active>()), active const&>);
  auto const depth = s.fold_active(0, []<typename S>(int n, S&) {
    static_assert(std::is_const_v<S>);
    return n + 1;
  });
  if (depth != 3) return false;
  if (nested::process(s, bubble{}).value != 5 || !s.is<running>()) return false;
  if (nested::process(s, request::stop).value != 4 || !s.is<idle>())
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

constexpr flat::reaction<int> react(idle const&, mixed const&)
{
  return {};
}
constexpr idle react(running const&, mixed const&)
{
  return {};
}
constexpr flat::reaction<int> react(idle const&, mismatch const&)
{
  return {};
}
constexpr flat::reaction<long> react(running const&, mismatch const&)
{
  return {};
}
constexpr nested::reaction<int> react(auto const&, hidden_parent const&)
{
  return {};
}
constexpr nested::reaction<bool> react(root const&, hidden_parent const&)
{
  return {};
}
constexpr idle react(auto const&, hidden_common const&)
{
  return {};
}
constexpr flat::reaction<int> react(hidden_common const&)
{
  return {};
}
constexpr idle react(idle const&, partial const&)
{
  return {};
}
constexpr idle react(running&, mutable_state const&)
{
  return {};
}
constexpr idle react(idle const&, mutable_state const&)
{
  return {};
}
constexpr idle react(mutable_input&)
{
  return {};
}

template<typename M, typename Input, typename Owner = typename M::state_type>
concept processable =
    requires(Owner& owner, Input& input) { M::process(owner, input); };

static_assert(!processable<flat, mixed>);
static_assert(!processable<flat, mismatch>);
static_assert(!processable<nested, hidden_parent>);
static_assert(!processable<flat, hidden_common>);
static_assert(!processable<flat, partial>);
static_assert(!processable<flat, mutable_state>);
static_assert(!processable<flat, mutable_input>);
static_assert(!processable<flat, sample, contextual::state_type>);
static_assert(!processable<contextual, sample>);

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
  friend constexpr void enter(auto&, context&) {}
  friend constexpr void leave(auto&, context&) {}
  friend constexpr auto react(sample const&, context&) ->
      typename M::template reaction<void>
  {
    return idle{};
  }
};

template<typename M, typename Owner>
concept startable = requires(Owner& owner) { M::start(owner, idle{}); };
template<typename M, typename Owner>
concept stoppable = requires(Owner& owner) { M::stop(owner); };

static_assert(processable<contextual, sample, context<contextual>>);
static_assert(!processable<flat, sample, context<flat>>);
static_assert(!processable<contextual, sample, context<flat>>);
static_assert(!startable<flat, context<flat>>
              && !stoppable<flat, context<flat>>);
static_assert(!startable<contextual, context<flat>>
              && !stoppable<contextual, context<flat>>);

// Both models see the same states and input. The two-argument react is a
// leaf handler in the functional machine and a common handler in the other.
static_assert([] {
  flat::state_type state;
  context<contextual> ctx;
  flat::start<running>(state, 5);
  contextual::start<running>(ctx, 5);
  sample input;
  input.elapsed = 2;
  static_assert(std::same_as<decltype(contextual::process(ctx, input)), void>);
  contextual::process(ctx, input);
  if (!state_of(ctx).is<idle>() || flat::process(state, input) != 3)
    return false;
  input.reset = true;
  if (flat::process(state, input) != 0 || !state.is<idle>()) return false;
  contextual::stop(ctx);
  flat::stop(state);
  return true;
}());

// The guard covers the entire process call, including callbacks and inspection.
struct relay {
  flat::state_type& target;
};
constexpr no_transition_t react(relay const& in)
{
  flat::process(in.target, run{2});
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
    a.visit([&](auto const&) { flat::process(target, run{2}); });
  else
    flat::process(a, relay{target});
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
