#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/layout.hpp>

#include <algorithm>
#include <variant>

namespace emb::fsm {

// A child is a leaf state or another composite. Mark exactly one child of
// each composite with initial<...>, including when that child is composite:
// composite<root, off, initial<composite<running, initial<slow>, fast>>>.
template<typename State, typename... Children>
struct composite {};

template<typename Child>
struct initial {};

namespace detail {

template<typename... Lists>
struct join;

template<>
struct join<> {
  using type = typelist<>;
};

template<typename First, typename... Rest>
struct join<First, Rest...> {
  using type = typelist_concat_t<First, typename join<Rest...>::type>;
};

template<typename... Lists>
using join_t = typename join<Lists...>::type;

// Preorder keeps the leaves of any subtree contiguous in the state variant.
// No node or parent pointer is stored in the machine.
template<typename State, typename Parent, std::size_t Depth = 0>
struct node {
  static constexpr auto depth = Depth;
  static constexpr bool branch = false;
  using state = State;
  using parent = Parent;
  using nodes = typelist<node>;
  using leaves = typelist<State>;
  using initial_leaf = State;
  using marked = typelist<>;
};

template<typename Child, typename Parent, std::size_t Depth>
struct node<initial<Child>, Parent, Depth> : node<Child, Parent, Depth> {
  static_assert(node<Child, Parent, Depth>::marked::size == 0,
                "initial cannot be nested directly in initial");
  using marked = typelist<typename node<Child, Parent, Depth>::initial_leaf>;
};

template<typename State,
         typename... Children,
         typename Parent,
         std::size_t Depth>
struct node<composite<State, Children...>, Parent, Depth> {
  static constexpr auto depth = Depth;
  static constexpr bool branch = true;
  static_assert(!std::same_as<State, void>, "void denotes the root's parent");
  using state = State;
  using parent = Parent;
  using nodes = join_t<typelist<node>,
                       typename node<Children, State, Depth + 1>::nodes...>;
  using leaves = join_t<typename node<Children, State, Depth + 1>::leaves...>;
  using marked = typelist<>;
  using targets = join_t<typename node<Children, State, Depth + 1>::marked...>;
  static_assert(targets::size == 1,
                "a composite must have exactly one initial child");
  using initial_leaf = typelist_element_t<0, targets>;
};

template<typename Nodes>
struct node_index;

template<typename... States>
auto level_slot(typelist<States...>) -> std::variant<std::monostate, States...>;

template<typename... Nodes>
struct node_index<typelist<Nodes...>> {
  using states = typelist<typename Nodes::state...>;
  static_assert(duplicate_free_typelist<states>,
                "a state may occur only once in a hierarchy");

  template<listed_in<states> State>
  using lookup =
      typelist_element_t<typelist_index_v<State, states>, typelist<Nodes...>>;

  // Nodes of equal depth are mutually exclusive. All leaves share a
  // separate slot, even when the tree is unbalanced.
  template<std::size_t Depth>
  using level =
      join_t<std::conditional_t<Nodes::branch && Nodes::depth == Depth,
                                typelist<typename Nodes::state>,
                                typelist<>>...>;

  template<std::size_t... I>
  static auto slots(std::index_sequence<I...>)
      -> std::tuple<decltype(level_slot(level<I>{}))...>;

  using levels =
      decltype(slots(std::make_index_sequence<std::max({Nodes::depth...})>{}));
};

template<typename Tree>
struct hierarchy;

template<typename State, typename... Children>
struct hierarchy<composite<State, Children...>>
    : node_index<typename node<composite<State, Children...>, void>::nodes> {
  using root = State;
  using leaves = typename node<composite<State, Children...>, void>::leaves;
};

template<typename List>
struct next_state;

template<typename... Leaves>
struct next_state<typelist<Leaves...>> {
  using type = std::variant<no_transition_t, propagate_t, Leaves...>;
};

} // namespace detail

template<typename Tree>
using leaf_states_t = typename detail::hierarchy<Tree>::leaves;

template<typename Tree>
using all_states_t = typename detail::hierarchy<Tree>::states;

template<typename Tree, typename State>
using parent_t =
    typename detail::hierarchy<Tree>::template lookup<State>::parent;

template<typename Tree, typename State>
using initial_leaf_t =
    typename detail::hierarchy<Tree>::template lookup<State>::initial_leaf;

// The hierarchical machine's next_state_type. Handler declarations can name
// it before the states and context are complete. Default construction
// consumes the input without a transition.
template<typename Tree>
using next_state_t = typename detail::next_state<leaf_states_t<Tree>>::type;

namespace detail {

template<typename Tree>
struct tree_layout : hierarchy<Tree> {
  static constexpr bool hierarchical = true;
  using result = next_state_t<Tree>;
  using initial_state = initial_leaf_t<Tree, typename hierarchy<Tree>::root>;

  template<typename S>
  using target = initial_leaf_t<Tree, S>;
  template<typename S>
  using parent = parent_t<Tree, S>;
  template<typename S>
  static constexpr auto depth = hierarchy<Tree>::template lookup<S>::depth;

  // Indices refer to the leaf list, independent of the storage representation.
  template<typename S>
  static constexpr bool contains(std::size_t index)
  {
    using leaves = typename hierarchy<Tree>::template lookup<S>::leaves;
    constexpr auto first =
        typelist_index_v<typelist_element_t<0, leaves>, leaf_states_t<Tree>>;
    return index >= first && index < first + leaves::size;
  }

  static_assert(
      []<typename... S>(typelist<S...>) {
        return (
            (listed_in<S, leaf_states_t<Tree>> || std::default_initializable<S>)
            && ...);
      }(all_states_t<Tree>{}),
      "composite states must be default-initializable");
};

} // namespace detail

} // namespace emb::fsm

#endif
