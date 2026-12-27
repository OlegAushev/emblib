#include <emb/fsm/functional_fsm.hpp>
#include <emb/fsm/functional_hfsm.hpp>

#include <concepts>
#include <type_traits>
#include <utility>

namespace {
using namespace emb::fsm;

struct idle {};
struct running {
  int remaining;
  constexpr explicit running(int n) : remaining(n) {}
};
struct root {};
struct active {};
using states = emb::typelist<idle, running>;
using tree =
    composite<root, initial<idle>, composite<active, initial<running>>>;
using flat = functional_state_machine<states>;
using nested = functional_hierarchical_state_machine<tree>;

static_assert(std::same_as<flat::reaction<void>, flat::next_state_type>);
static_assert(std::same_as<nested::reaction<void>, next_state_t<tree>>);
static_assert(std::same_as<flat::evaluation<void>, flat::state_type>);
static_assert(std::same_as<nested::evaluation<void>, nested::state_type>);
static_assert(std::copyable<flat::state_type>);
static_assert(std::copyable<nested::state_type>);
static_assert(!std::default_initializable<flat::state_type>);
static_assert(!std::default_initializable<nested::state_type>);
static_assert(sizeof(flat::state_type) == sizeof(std::variant<idle, running>));
static_assert(sizeof(nested::state_type) == sizeof(flat::state_type));

template<typename... S>
concept query = requires(nested::state_type const& s) { s.is_any_of<S...>(); };

static_assert(query<idle, active>);
static_assert(!query<> && !query<idle> && !query<idle, idle>);
static_assert(!query<root, int>);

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
  return {flat::no_transition(), 0};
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
  auto s = flat::initial<idle>();
  static_assert(
      std::same_as<decltype(flat::evaluate(s, run{2})), flat::state_type>);
  static_assert(std::same_as<decltype(flat::evaluate(s, sample{})),
                             flat::evaluation<int>>);
  static_assert(std::same_as<decltype(s.get<running>()), running const&>);
  static_assert(std::same_as<decltype(s.get_if<idle>()), idle const*>);
  auto const idle_result = flat::evaluate(s, sample{});
  if (idle_result.output != 0 || !idle_result.state.is<idle>()) return false;
  s = flat::evaluate(std::move(s), run{2});
  auto const snapshot = s;
  sample input;
  auto [next, remaining] = flat::evaluate(s, input);
  if (remaining != 1 || next.get<running>().remaining != 1) return false;
  if (s.get<running>().remaining != 2) return false;
  auto last = flat::evaluate(std::move(next), sample{});
  if (last.output != 0 || !last.state.is<idle>()) return false;
  input.reset = true;
  auto reset = flat::evaluate(snapshot, input);
  if (reset.output != 0 || !reset.state.is<idle>()) return false;
  s = std::move(last.state);
  if (!s.is<idle>() || s.get_if<running>()) return false;
  s = snapshot;
  if (!s.is<running>() || s.get<running>().remaining != 2) return false;
  return s.visit([]<typename S>(S&) {
    static_assert(std::is_const_v<S>);
    return std::same_as<S, running const>;
  });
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
  auto initial = nested::initial();
  if (!initial.is<idle>() || initial.get_if<active>()) return false;
  auto [s, started] = nested::evaluate(initial, request::start);
  if (started.value != 2 || !s.is<active>() || !s.is<root>()) return false;
  if (!s.is_any_of<idle, running>() || !s.is<running>()) return false;
  static_assert(std::same_as<decltype(s.get<active>()), active const&>);
  auto const path = s.fold_active(0, []<typename S>(int n, S&) {
    static_assert(std::is_const_v<S>);
    if constexpr (std::same_as<S, root const>) return 10 * n + 1;
    if constexpr (std::same_as<S, active const>) return 10 * n + 2;
    if constexpr (std::same_as<S, running const>) return 10 * n + 3;
    return 0;
  });
  if (path != 123) return false;
  auto stay = nested::evaluate(s, request::stay);
  if (stay.output.value != 7 || stay.state.get<running>().remaining != 7)
    return false;
  auto past_root = nested::evaluate(s, bubble{});
  if (past_root.output.value != 5 || !past_root.state.is<running>())
    return false;
  auto stop = nested::evaluate(s, request::stop);
  return stop.output.value == 4
      && stop.state.is<idle>()
      && !stop.state.is<active>()
      && s.is<running>();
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

template<typename M, typename Input, typename State = typename M::state_type>
concept evaluable = requires(State&& s, Input const& input) {
  M::evaluate(std::forward<State>(s), input);
};

static_assert(!evaluable<flat, mixed>);
static_assert(!evaluable<flat, mismatch>);
static_assert(!evaluable<nested, hidden_parent>);
static_assert(!evaluable<flat, hidden_common>);
static_assert(!evaluable<flat, partial>);
static_assert(!evaluable<flat, mutable_state>);
static_assert(!evaluable<flat, mutable_input>);

template<typename M>
concept has_lifecycle =
    requires(typename M::state_type& s) { M::start(s, idle{}); }
    || requires(typename M::state_type& s) { M::stop(s); }
    || requires(typename M::state_type& s) { s.active(); }
    || requires(typename M::state_type& s) { M::process(s, sample{}); };

static_assert(!has_lifecycle<flat> && !has_lifecycle<nested>);

// Evaluation needs neither copying nor assignment, even on a self-transition.
struct token {
  int const value;
  constexpr explicit token(int n) : value(n) {}
  constexpr explicit token(token&&) = default;
};
using move_tree =
    composite<root, initial<composite<active, initial<token>>>, idle>;
using movable = functional_hierarchical_state_machine<move_tree>;
struct change {
  int amount;
};
constexpr movable::next_state_type react(token const& s, change const& in)
{
  if (!in.amount) return {};
  return movable::transition_to<active>(s.value + in.amount);
}
constexpr propagate_t react(root const&, change const&)
{
  return {};
}

template<typename M>
concept starts_by_default = requires { M::initial(); };

static_assert(!starts_by_default<flat> && starts_by_default<nested>);
static_assert(!starts_by_default<movable>);
static_assert(!std::is_copy_constructible_v<movable::state_type>);
static_assert(!std::is_move_assignable_v<movable::state_type>);
static_assert(!evaluable<movable, change, movable::state_type&>);
static_assert(evaluable<movable, change>);
static_assert([] {
  auto a = movable::initial<token>(5);
  auto b = movable::evaluate(std::move(a), change{0});
  if (b.get<token>().value != 5) return false;
  auto c = movable::evaluate(std::move(b), change{3});
  auto d = movable::evaluate(movable::initial<idle>(), change{1});
  return c.get<token>().value == 8 && d.is<idle>() && !d.is<active>();
}());

} // namespace
