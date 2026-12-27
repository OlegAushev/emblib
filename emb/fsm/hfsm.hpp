#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/contextual/machine.hpp>
#include <emb/fsm/detail/contextual/tree_layout.hpp>

namespace emb::fsm {

// start(ctx) follows the initial children. start(ctx, leaf) selects an
// explicit leaf. By default, each node requires an entry action enter(node, ctx)
// and an exit action leave(node, ctx). Setting its static constexpr bool
// has_entry_action or has_exit_action to false requires the corresponding
// overload to be absent.
// process(ctx, input) looks for react(node, input, ctx) from leaf to root.
// A missing handler or propagate() passes the input to the parent, then to
// react(input, ctx) after the root. process applies the transition and
// returns void.
// A transition keeps the common ancestors alive. All exit actions see the old
// path, all entry actions see the new one.
template<typename Tree>
using hierarchical_state_machine =
    detail::contextual::machine<detail::contextual::tree_layout<Tree>>;

} // namespace emb::fsm

#endif
