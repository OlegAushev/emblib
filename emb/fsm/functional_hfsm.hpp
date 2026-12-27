#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional/machine.hpp>
#include <emb/fsm/detail/functional/tree_layout.hpp>

namespace emb::fsm {

// initial() follows the initial children. Only the leaf is stored; composite
// states are empty markers. evaluate(state, input) searches for react from
// leaf to root, then tries react(input). The last handler supplies the output.
template<typename Tree>
using functional_hierarchical_state_machine =
    detail::functional::machine<detail::functional::tree_layout<Tree>>;

} // namespace emb::fsm

#endif
