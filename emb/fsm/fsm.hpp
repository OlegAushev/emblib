#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/contextual/flat_layout.hpp>
#include <emb/fsm/detail/contextual/machine.hpp>
#include <emb/fsm/state_machine.hpp>

namespace emb::fsm {

// Each context owns one machine::state_type object. Both overloads of
// state_of(ctx) return it by reference. Pair start(ctx, leaf) with
// stop(ctx). By default, each leaf requires an entry action enter(leaf, ctx)
// and an exit action leave(leaf, ctx). Setting its static constexpr bool
// has_entry_action or has_exit_action to false requires the corresponding
// overload to be absent.
// process(ctx, input) prefers react(leaf, input, ctx) to react(input, ctx).
// Each handler requests a transition. process applies it and returns void.
template<typename StateList>
using finite_state_machine =
    detail::contextual::machine<detail::contextual::flat_layout<StateList>>;

} // namespace emb::fsm

#endif
