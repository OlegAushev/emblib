#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional/machine.hpp>
#include <emb/meta/typelist.hpp>

namespace emb::fsm {

// initial<State>(args...) constructs a state value. step(state, input) takes
// it by value and calls react(std::move(s), input) for the active state s.
// The call must be valid for every state with the same output type.
// result<void> is the next state. For non-void T, result<T> contains the
// next state and the output in its state and output members.
template<typelist_specialization StateList>
using functional_state_machine = detail::functional::machine<StateList>;

} // namespace emb::fsm

#endif
