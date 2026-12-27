#include <emb/fsm/functional_fsm.hpp>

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
using states = emb::typelist<idle, running>;
using flat = functional_state_machine<states>;

static_assert(std::same_as<flat::state_list, states>);
static_assert(std::same_as<flat::next_state_type,
                           std::variant<no_transition_t, idle, running>>);
static_assert(std::same_as<flat::reaction<void>, flat::next_state_type>);
static_assert(std::same_as<flat::evaluation<void>, flat::state_type>);
static_assert(std::copyable<flat::state_type>);
static_assert(!std::default_initializable<flat::state_type>);
static_assert(sizeof(flat::state_type) == sizeof(std::variant<idle, running>));

template<typename... S>
concept query = requires(flat::state_type const& s) { s.is_any_of<S...>(); };

static_assert(query<idle, running>);
static_assert(!query<> && !query<idle> && !query<idle, idle>);
static_assert(!query<idle, int>);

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

// Prefer the state-specific handler. Both handlers return a move-only output.
struct receipt {
  int const value;
  constexpr explicit receipt(int n) : value(n) {}
  constexpr explicit receipt(receipt&&) = default;
};
using reply = flat::reaction<receipt>;
struct request {
  int ticks;
};

constexpr reply react(request const& in)
{
  return {flat::transition_to<running>(in.ticks), receipt{0}};
}
constexpr reply react(running const& s, request const&)
{
  return {flat::no_transition(), receipt{s.remaining}};
}

static_assert([] {
  auto [s, started] = flat::evaluate(flat::initial<idle>(), request{7});
  if (started.value != 0 || !s.is_any_of<idle, running>()) return false;
  auto [next, existing] = flat::evaluate(s, request{9});
  return existing.value == 7 && next.get<running>().remaining == 7;
}());

struct mixed {};
struct mismatch {};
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

template<typename M>
concept has_hierarchy =
    requires { M::propagate(); } || requires(typename M::state_type& s) {
      s.for_each_active([](auto&) {});
    } || requires(typename M::state_type& s) {
      s.fold_active(0, [](int n, auto&) { return n + 1; });
    };

static_assert(!has_lifecycle<flat>);
static_assert(!has_hierarchy<flat>);

// Evaluation needs neither copying nor assignment, even on a self-transition.
struct token {
  int const value;
  constexpr explicit token(int n) : value(n) {}
  constexpr explicit token(token&&) = default;
};
using movable = functional_state_machine<emb::typelist<token, idle>>;
struct change {
  int amount;
};
constexpr movable::next_state_type react(token const& s, change const& in)
{
  if (!in.amount) return {};
  return movable::transition_to<token>(s.value + in.amount);
}
constexpr no_transition_t react(idle const&, change const&)
{
  return {};
}

template<typename M>
concept starts_by_default = requires { M::initial(); };

static_assert(!starts_by_default<flat>);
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
  return c.get<token>().value == 8 && d.is<idle>();
}());

} // namespace
