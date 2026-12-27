#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional/machine.hpp>
#include <emb/meta/typelist.hpp>

namespace emb::fsm {

// initial<State>(args...) constructs a state value. evaluate(state, input)
// takes it by value and calls react(state, input) or react(input) with const
// references. It returns the next state, paired with the output if present.
template<typelist_specialization StateList>
using functional_state_machine = detail::functional::machine<StateList>;

} // namespace emb::fsm

#endif
