#include <emb/fsm/fsm.hpp>
#include <emb/fsm/functional_fsm.hpp>

#include <concepts>
#include <utility>

namespace {
using namespace emb::fsm;

struct idle {};
struct running {
  int remaining;
};
struct sample {
  int elapsed;
};
using states = emb::typelist<idle, running>;
using functional = functional_state_machine<states>;

struct controller {
  using child_states = emb::typelist<struct waiting, struct busy>;
  using initial_state = busy;
  constexpr transition<controller> react(sample const&);
};
struct waiting {
  using parent_state = controller;
};
struct busy {
  using parent_state = controller;
};
using unified = state_machine<controller>;
constexpr transition<controller> controller::react(sample const&)
{
  return unified::transition_to<waiting>();
}

template<typename T>
concept functional_states = requires { typename functional_state_machine<T>; };

static_assert(functional_states<states> && !functional_states<controller>);
static_assert(!std::same_as<unified::state_type, functional::state_type>);
static_assert(
    !std::convertible_to<unified::next_state_type, functional::state_type>);

constexpr functional::result<int> react(idle s, sample const&)
{
  return {s, 0};
}
constexpr functional::result<int> react(running s, sample const& input)
{
  s.remaining -= input.elapsed;
  return {s, s.remaining};
}

template<typename M, typename State = typename M::state_type>
concept can_step = requires(State&& s, sample const& input) {
  M::step(std::forward<State>(s), input);
};
static_assert(!can_step<unified>);
static_assert(!can_step<functional, unified::state_type>);

static_assert([] {
  auto state = functional::initial<running>(5);
  unified::state_type path;
  unified::start(path);
  sample input{2};
  static_assert(std::same_as<decltype(unified::process(path, input)), void>);
  unified::process(path, input);
  auto [next, remaining] = functional::step(state, input);
  if (!path.is<waiting>()) return false;
  unified::stop(path);
  return remaining == 3
      && next.get<running>().remaining == 3
      && state.get<running>().remaining == 5;
}());

} // namespace
