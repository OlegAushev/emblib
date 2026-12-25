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
// stop(ctx). Each leaf requires on_entry(leaf, ctx) and on_exit(leaf, ctx)
// by default. Setting its static constexpr bool has_entry_action or
// has_exit_action to false requires the corresponding overload to be absent.
// dispatch(ctx, event) prefers on_event(leaf, event, ctx) to on_event(event, ctx).
// If all handlers for the event return reaction<Output>, dispatch returns the
// output after the transition. For transition-only handlers it returns void.
template<typename StateList>
using finite_state_machine = detail::machine<detail::flat_layout<StateList>>;

// Pass state_type directly to start, update and stop. update(state, input)
// calls update(leaf, input) or update(input) with const references. There are
// no entry or exit actions.
template<typename StateList>
using functional_state_machine =
    detail::machine<detail::flat_layout<StateList>, detail::functional_policy>;

} // namespace emb::fsm

#endif
