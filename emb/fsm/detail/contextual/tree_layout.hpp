#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/hierarchy.hpp>

#include <algorithm>
#include <tuple>
#include <utility>
#include <variant>

namespace emb::fsm::detail::contextual {

template<typename... States>
auto level_slot(typelist<States...>) -> std::variant<std::monostate, States...>;

// Composites at the same depth are mutually exclusive. Leaves share a
// separate slot, even when the tree is unbalanced.
template<typename Nodes>
struct level_slots;

template<typename... Nodes>
struct level_slots<typelist<Nodes...>> {
  template<std::size_t Depth>
  using level =
      join_t<std::conditional_t<Nodes::branch && Nodes::depth == Depth,
                                typelist<typename Nodes::state>,
                                typelist<>>...>;

  template<std::size_t... I>
  static auto slots(std::index_sequence<I...>)
      -> std::tuple<decltype(level_slot(level<I>{}))...>;

  using type =
      decltype(slots(std::make_index_sequence<std::max({Nodes::depth...})>{}));
};

template<typename Tree>
struct tree_layout {
  static constexpr bool hierarchical = true;
  using states = all_states_t<Tree>;
  using leaves = leaf_states_t<Tree>;
  using levels = typename level_slots<typename hierarchy<Tree>::nodes>::type;
  using result = next_state_t<Tree>;
  using initial_state = initial_leaf_t<Tree, typename hierarchy<Tree>::root>;

  template<typename S>
  using target = initial_leaf_t<Tree, S>;
  template<typename S>
  using parent = parent_t<Tree, S>;
  template<typename S>
  static constexpr auto depth = hierarchy<Tree>::template lookup<S>::depth;

  template<typename Ancestor, typename S>
  static constexpr bool is_ancestor =
      !std::same_as<Ancestor, S>
      && listed_in<typename hierarchy<Tree>::template lookup<S>,
                   typename hierarchy<Tree>::template lookup<Ancestor>::nodes>;

  // Path walks use zero-based leaf indices, excluding the inactive slot.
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
};

} // namespace emb::fsm::detail::contextual

#endif
