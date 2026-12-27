#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/hierarchy.hpp>

namespace emb::fsm::detail::functional {

template<typename Tree>
struct tree_layout {
  static constexpr bool hierarchical = true;
  using states = all_states_t<Tree>;
  using leaves = leaf_states_t<Tree>;
  using result = next_state_t<Tree>;
  using initial_state = initial_leaf_t<Tree, typename hierarchy<Tree>::root>;

  template<typename S>
  using target = initial_leaf_t<Tree, S>;
  template<typename S>
  using parent = parent_t<Tree, S>;

  // The active leaf alone determines which composite markers are visible.
  template<typename S>
  static constexpr bool contains(std::size_t index)
  {
    using subtree = typename hierarchy<Tree>::template lookup<S>::leaves;
    constexpr auto first =
        typelist_index_v<typelist_element_t<0, subtree>, leaves>;
    return index >= first && index < first + subtree::size;
  }

  static_assert(
      []<typename... S>(typelist<S...>) {
        return ((listed_in<S, leaves> || std::default_initializable<S>) && ...);
      }(states{}),
      "composite states must be default-initializable");
  static_assert(
      []<typename... S>(typelist<S...>) {
        return ((listed_in<S, leaves> || std::is_empty_v<S>) && ...);
      }(states{}),
      "functional composite states must be empty markers");
};

} // namespace emb::fsm::detail::functional

#endif
