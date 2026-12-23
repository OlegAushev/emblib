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

// Store one state_storage per context and return it by reference from
// state_of(ctx) for mutable and const contexts. Pair start(ctx, leaf) with
// stop(ctx). The free functions on_entry(leaf, ctx) and on_exit(leaf, ctx)
// are mandatory; dispatch(ctx, event) prefers on_event(leaf, event, ctx)
// to on_event(event, ctx). Returning {} consumes an event without a transition.
template<typename StateList>
using finite_state_machine = detail::machine<detail::flat_layout<StateList>>;

} // namespace emb::fsm

#endif
