#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional_machine.hpp>
#include <emb/fsm/hierarchy.hpp>

namespace emb::fsm {

// initial() follows the initial children. Only the leaf is stored; composite
// states are empty markers. evaluate(state, input) searches for react from
// leaf to root, then tries react(input). The last handler supplies the output.
template<typename Tree>
using functional_hierarchical_state_machine =
    detail::functional_machine<detail::tree_layout<Tree>>;

} // namespace emb::fsm

#endif
