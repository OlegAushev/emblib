#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional/flat_layout.hpp>
#include <emb/fsm/detail/functional/machine.hpp>

namespace emb::fsm {

// initial<Leaf>(args...) constructs a state value. evaluate(state, input)
// takes it by value and calls react(leaf, input) or react(input) with const
// references. It returns the next state, paired with the output if present.
template<typename StateList>
using functional_state_machine =
    detail::functional::machine<detail::functional::flat_layout<StateList>>;

} // namespace emb::fsm

#endif
