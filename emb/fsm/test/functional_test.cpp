#include <emb/fsm/functional_fsm.hpp>

#include <concepts>
#include <type_traits>
#include <utility>
#include <variant>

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
static_assert(std::same_as<flat::result<void>, flat::state_type>);
static_assert(std::is_aggregate_v<flat::result<int>>);
static_assert(std::convertible_to<idle, flat::state_type>);
static_assert(std::convertible_to<running const&, flat::state_type>);
static_assert(!std::convertible_to<int, flat::state_type>);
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

constexpr flat::result<void> react(auto const&, run const& input)
{
  return running{input.ticks};
}

// Neither state selects this template, so its result may differ.
constexpr idle react(auto const&, sample const&)
{
  return {};
}
constexpr flat::result<int> react(idle s, sample const&)
{
  return {s, 0};
}
constexpr flat::result<int> react(running s, sample const& input)
{
  if (input.reset || input.elapsed >= s.remaining) return {idle{}, 0};
  s.remaining -= input.elapsed;
  return {s, s.remaining};
}
void react(running&, sample const&) = delete;
void react(running const&, sample&) = delete;

constexpr bool countdown()
{
  flat::state_type s = idle{};
  static_assert(
      std::same_as<decltype(flat::step(s, run{2})), flat::state_type>);
  static_assert(
      std::same_as<decltype(flat::step(s, sample{})), flat::result<int>>);
  static_assert(std::same_as<decltype(s.get<running>()), running const&>);
  static_assert(std::same_as<decltype(s.get_if<idle>()), idle const*>);
  auto const idle_result = flat::step(s, sample{});
  if (idle_result.output != 0 || !idle_result.state.is<idle>()) return false;
  s = flat::step(std::move(s), run{2});
  auto const snapshot = s;
  sample input;
  auto [next, remaining] = flat::step(s, input);
  if (remaining != 1 || next.get<running>().remaining != 1) return false;
  if (s.get<running>().remaining != 2) return false;
  auto last = flat::step(std::move(next), sample{});
  if (last.output != 0 || !last.state.is<idle>()) return false;
  input.reset = true;
  auto reset = flat::step(snapshot, input);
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

constexpr idle react(idle s)
{
  return s;
}
constexpr flat::result<void> react(running s)
{
  return react(std::move(s), sample{}).state;
}

constexpr flat::result<bool> react(auto s, sample const& input, int threshold)
{
  auto [next, remaining] = react(std::move(s), input);
  return {std::move(next), remaining > threshold};
}
void react(auto, sample&, int) = delete;
void react(auto, sample const&, int&) = delete;

static_assert([] {
  auto s = flat::step(running{4});
  if (s.get<running>().remaining != 3) return false;
  sample input;
  int threshold = 1;
  auto [next, above] = flat::step(s, input, threshold);
  if (!above || next.get<running>().remaining != 2) return false;
  auto last = flat::step(next, input, 1);
  return !last.output
      && flat::step(last.state).is<idle>()
      && flat::step(idle{}).is<idle>();
}());

// The non-template overload wins for running. Both return a move-only output.
struct receipt {
  int const value;
  constexpr explicit receipt(int n) : value(n) {}
  constexpr explicit receipt(receipt&&) = default;
};
using reply = flat::result<receipt>;
struct request {
  int ticks;
};

constexpr reply react(emb::listed_in<states> auto const&, request const& in)
{
  return {running{in.ticks}, receipt{0}};
}
constexpr reply react(running const& s, request const&)
{
  return {s, receipt{s.remaining}};
}

static_assert([] {
  auto [s, started] = flat::step(flat::initial<idle>(), request{7});
  if (started.value != 0 || !s.is_any_of<idle, running>()) return false;
  auto [next, existing] = flat::step(s, request{9});
  return existing.value == 7 && next.get<running>().remaining == 7;
}());

struct mixed {};
struct mismatch {};
struct unary_only {};
struct partial {};
struct mutable_state {};
struct mutable_input {};

constexpr flat::result<int> react(auto s, mixed const&)
{
  return {s, 0};
}
constexpr idle react(running const&, mixed const&)
{
  return {};
}
constexpr flat::result<int> react(idle s, mismatch const&, auto const&...)
{
  return {s, 0};
}
constexpr flat::result<long> react(running s, mismatch const&, auto const&...)
{
  return {s, 0};
}
constexpr idle react(unary_only const&)
{
  return {};
}
constexpr idle react(emb::listed_in<emb::typelist<idle>> auto const&,
                     partial const&)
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
constexpr idle react(auto const&, mutable_input&)
{
  return {};
}

template<typename M, typename State, typename... Inputs>
concept can_step_from = requires(State&& s, Inputs const&... inputs) {
  M::step(std::forward<State>(s), inputs...);
};

template<typename M, typename... Inputs>
concept can_step = can_step_from<M, typename M::state_type, Inputs...>;

static_assert(!can_step<flat, mixed>);
static_assert(!can_step<flat, mismatch>);
static_assert(!can_step<flat, mismatch, sample>);
static_assert(!can_step<flat, run, sample>);
static_assert(!can_step<flat, int, sample>);
static_assert(!can_step<flat, unary_only>);
static_assert(!can_step<flat, partial>);
static_assert(!can_step<flat, mutable_state>);
static_assert(!can_step<flat, mutable_input>);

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

template<typename M>
concept has_transition_requests =
    requires { typename M::next_state_type; } || requires {
      M::no_transition();
    } || requires { M::template transition_to<idle>(); };

static_assert(!has_lifecycle<flat>);
static_assert(!has_hierarchy<flat>);
static_assert(!has_transition_requests<flat>);

// Moving into a by-value handler needs neither copying nor assignment.
struct token {
  int const value;
  constexpr explicit token(int n) : value(n) {}
  constexpr token(token&&) = default;
};
using movable = functional_state_machine<emb::typelist<token, idle>>;
struct change {
  int amount;
};
constexpr movable::result<void> react(token s, change const& in)
{
  if (!in.amount) return s;
  return token{s.value + in.amount};
}
constexpr idle react(idle s, change const&)
{
  return s;
}

struct inspect {};
constexpr movable::result<receipt> react(token s, inspect const&)
{
  auto const value = s.value;
  return {std::move(s), receipt{value}};
}
constexpr movable::result<receipt> react(idle s, inspect const&)
{
  return {s, receipt{0}};
}

template<typename M>
concept starts_by_default = requires { M::initial(); };

static_assert(!starts_by_default<flat>);
static_assert(!starts_by_default<movable>);
static_assert(!std::is_copy_constructible_v<movable::state_type>);
static_assert(!std::is_move_assignable_v<movable::state_type>);
static_assert(!std::convertible_to<token&, movable::state_type>);
static_assert(!can_step<movable>); // Only idle has a unary reaction.
static_assert(!can_step_from<movable, movable::state_type&, change>);
static_assert(can_step<movable, change>);
static_assert([] {
  auto a = movable::initial<token>(5);
  auto b = movable::step(std::move(a), change{0});
  if (b.get<token>().value != 5) return false;
  auto c = movable::step(std::move(b), change{3});
  auto [next, output] = movable::step(std::move(c), inspect{});
  if (next.get<token>().value != 8 || output.value != 8) return false;
  return movable::step(idle{}, change{1}).is<idle>();
}());

// Both machines handle the same event. Its unary overload is unrelated.
namespace events {
struct stop {};
constexpr int react(stop const&) { return 0; }
} // namespace events

constexpr auto react(auto s, events::stop const&)
{
  return s;
}
constexpr idle react(running const&, events::stop const&)
{
  return {};
}

static_assert(flat::step(running{3}, events::stop{}).is<idle>());
static_assert([] {
  auto kept = movable::step(token{5}, events::stop{});
  return kept.get<token>().value == 5;
}());

} // namespace
