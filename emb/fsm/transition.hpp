#pragma once

#if __cplusplus >= 202300

namespace emb::fsm {

template<typename Root>
class transition;

// Consume the input without changing the active leaf.
struct no_transition_t {};

// Continue the search above the current HFSM handler.
struct propagate_t {};

} // namespace emb::fsm

#endif
