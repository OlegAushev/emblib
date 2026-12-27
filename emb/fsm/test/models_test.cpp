#include <emb/fsm/fsm.hpp>
#include <emb/fsm/functional_fsm.hpp>
#include <emb/fsm/functional_hfsm.hpp>
#include <emb/fsm/hfsm.hpp>

#include <concepts>
#include <utility>

namespace {
using namespace emb::fsm;

struct root {};
struct idle {};
struct running {
  int remaining;
};
struct sample {
  int elapsed;
};
using states = emb::typelist<idle, running>;
using tree = composite<root, initial<idle>, running>;
using contextual = finite_state_machine<states>;
using functional = functional_state_machine<states>;
using contextual_tree = hierarchical_state_machine<tree>;
using functional_tree = functional_hierarchical_state_machine<tree>;

static_assert(!std::same_as<contextual::state_type, functional::state_type>);
static_assert(
    !std::same_as<contextual_tree::state_type, functional_tree::state_type>);
static_assert(
    std::same_as<contextual::next_state_type, functional::next_state_type>);
static_assert(
    std::same_as<contextual_tree::next_state_type, next_state_t<tree>>);
static_assert(
    std::same_as<functional_tree::next_state_type, next_state_t<tree>>);

// For the same input, ADL must distinguish a contextual common handler
// from a functional leaf handler even though both take two arguments.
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
  friend constexpr idle react(sample const&, context&)
  {
    return {};
  }
};

constexpr functional::reaction<int> react(idle const&, sample const&)
{
  return {{}, 0};
}
constexpr functional::reaction<int> react(running const& s, sample const& input)
{
  auto const left = s.remaining - input.elapsed;
  return {running{left}, left};
}

template<typename M, typename State = typename M::state_type>
concept evaluable = requires(State&& s, sample const& input) {
  M::evaluate(std::forward<State>(s), input);
};
static_assert(!evaluable<contextual>);
static_assert(!evaluable<functional, contextual::state_type>);
static_assert(!evaluable<functional, context<functional>>);

static_assert([] {
  auto state = functional::initial<running>(5);
  context<contextual> ctx;
  contextual::start<running>(ctx, 5);
  sample input{2};
  static_assert(std::same_as<decltype(contextual::process(ctx, input)), void>);
  contextual::process(ctx, input);
  auto [next, remaining] = functional::evaluate(state, input);
  if (!state_of(ctx).is<idle>()) return false;
  contextual::stop(ctx);
  return remaining == 3
      && next.get<running>().remaining == 3
      && state.get<running>().remaining == 5;
}());

} // namespace
