#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/machine.hpp>

namespace emb::fsm {

namespace detail {

template<typename StateList>
struct flat_layout;

template<typename... States>
struct flat_layout<typelist<States...>> {
  static_assert(sizeof...(States) > 0, "at least one state is required");
  static constexpr bool hierarchical = false;
  using states = typelist<States...>;
  using leaves = states;
  using levels = std::tuple<>;
  using result = std::variant<no_transition_t, States...>;
  template<typename S>
  using target = S;
  template<typename>
  using parent = void;
};

} // namespace detail

// Each context owns one machine::state_type object. Both overloads of
// state_of(ctx) return it by reference. Pair start(ctx, leaf) with
// stop(ctx). By default, each leaf requires an entry action enter(leaf, ctx)
// and an exit action leave(leaf, ctx). Setting its static constexpr bool
// has_entry_action or has_exit_action to false requires the corresponding
// overload to be absent.
// process(ctx, input) prefers react(leaf, input, ctx) to react(input, ctx).
// If all handlers for the input return reaction<Output>, process returns the
// output after the transition. For transition-only handlers it returns void.
template<typename StateList>
using finite_state_machine = detail::machine<detail::flat_layout<StateList>>;

// Pass state_type directly to start, process and stop. process(state, input)
// calls react(leaf, input) or react(input) with const references. There are
// no entry or exit actions.
template<typename StateList>
using functional_state_machine =
    detail::machine<detail::flat_layout<StateList>, detail::functional_policy>;

} // namespace emb::fsm

#endif
