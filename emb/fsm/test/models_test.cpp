#include <emb/fsm/fsm.hpp>
#include <emb/fsm/functional_fsm.hpp>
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

struct controller {
  using child_states = emb::typelist<struct waiting>;
  using initial_state = waiting;
};
struct waiting {
  using parent_state = controller;
};
using unified = state_machine<controller>;
static_assert(unified::is_flat);
static_assert(std::same_as<unified::state_list, emb::typelist<waiting>>);
static_assert(
    std::same_as<all_states_t<controller>, emb::typelist<controller, waiting>>);

template<typename T>
concept functional_states = requires { typename functional_state_machine<T>; };

static_assert(functional_states<states> && !functional_states<tree>);
static_assert(!std::same_as<contextual::state_type, functional::state_type>);
static_assert(!std::convertible_to<no_transition_t, functional::state_type>);
static_assert(
    std::same_as<contextual_tree::next_state_type, next_state_t<tree>>);

template<typename M>
concept hierarchy_queries = requires(typename M::state_type& path, idle& s) {
  path.parent(s);
  path.template ancestor<root>(s);
};
static_assert(hierarchy_queries<contextual_tree>);
static_assert(!hierarchy_queries<contextual> && !hierarchy_queries<functional>);

// For the same input, ADL must distinguish a contextual common handler
// from a functional state handler even though both take two arguments.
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
static_assert(!can_step<contextual>);
static_assert(!can_step<functional, contextual::state_type>);
static_assert(!can_step<functional, context<functional>>);

static_assert([] {
  auto state = functional::initial<running>(5);
  context<contextual> ctx;
  contextual::start<running>(ctx, 5);
  sample input{2};
  static_assert(std::same_as<decltype(contextual::process(ctx, input)), void>);
  contextual::process(ctx, input);
  auto [next, remaining] = functional::step(state, input);
  if (!state_of(ctx).is<idle>()) return false;
  contextual::stop(ctx);
  return remaining == 3
      && next.get<running>().remaining == 3
      && state.get<running>().remaining == 5;
}());

} // namespace
