#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/hierarchy.hpp>

namespace emb::fsm {

template<typename Root>
class state_machine;

// A transition can be named in a reaction declaration before the tree is
// complete. Store the explicit target, since two requests with the same
// initial leaf can have different effects on the lifetimes of its ancestors.
template<typename Root>
class [[nodiscard]] transition {
  friend class state_machine<Root>;
  using code = detail::index_t<all_states_t<Root>::size>;
  code target_;
  constexpr explicit transition(std::size_t target) noexcept
      : target_(static_cast<code>(target))
  {
  }
};

} // namespace emb::fsm

#endif
