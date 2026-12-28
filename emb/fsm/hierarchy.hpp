#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/transition.hpp>
#include <emb/meta/typelist.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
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

template<typename S>
concept branch = requires { typename S::child_states; };

template<typename S>
concept child = requires { typename S::parent_state; };

template<typename S>
struct root_of {
  using type = S;
};

template<child S>
struct root_of<S> : root_of<typename S::parent_state> {};

template<typename S>
using root_t = typename root_of<S>::type;

// Check each edge before expanding its children. A repeated type on the
// current path would otherwise instantiate an unbounded recursion.
template<typename S, typename Parent = void, typename Seen = typelist<>>
consteval bool valid_tree()
{
  static_assert(requires { sizeof(S); }, "fsm: incomplete state");
  if constexpr (!std::is_class_v<S> || std::is_final_v<S> || listed_in<S, Seen>)
    return false;
  else {
    if constexpr (std::same_as<Parent, void>) {
      if constexpr (child<S> || !branch<S>) return false;
    }
    else if constexpr (!requires {
                         requires std::same_as<typename S::parent_state,
                                               Parent>;
                       } || !std::default_initializable<S>)
      return false;

    if constexpr (!branch<S>)
      return !requires { typename S::initial_state; };
    else if constexpr (requires {
                         requires duplicate_free_typelist<
                             typename S::child_states>;
                         requires listed_in<typename S::initial_state,
                                            typename S::child_states>;
                       }) {
      return []<typename... C>(typelist<C...>) {
        return (valid_tree<C, S, typelist_append_t<Seen, S>>() && ...);
      }(typename S::child_states{});
    }
    else
      return false;
  }
}

template<typename S>
struct subtree {
  using states = typelist<S>;
  using leaves = states;
  using initial_leaf = S;
  static constexpr std::size_t depth = 0;
};

template<typename S, typename Children>
struct branches;

template<typename S, typename... C>
struct branches<S, typelist<C...>> {
  using states = join_t<typelist<S>, typename subtree<C>::states...>;
  using leaves = join_t<typename subtree<C>::leaves...>;
  using initial_leaf =
      typename subtree<typename S::initial_state>::initial_leaf;
  static constexpr std::size_t depth = 1 + std::max({subtree<C>::depth...});
};

template<branch S>
struct subtree<S> : branches<S, typename S::child_states> {};

template<typename T, typename S>
concept descendant =
    !std::same_as<S, T> && listed_in<T, typename subtree<S>::states>;

template<std::size_t Max>
using index_t = std::conditional_t<
    (Max <= std::numeric_limits<std::uint8_t>::max()),
    std::uint8_t,
    std::conditional_t<(Max <= std::numeric_limits<std::uint16_t>::max()),
                       std::uint16_t,
                       std::size_t>>;

// Preorder keeps the leaves of each subtree contiguous in leaf_states_t.
// Describing the tree requires no complete state types.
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

template<typename... Nodes>
struct node_index<typelist<Nodes...>> {
  using nodes = typelist<Nodes...>;
  using states = typelist<typename Nodes::state...>;
  static_assert(duplicate_free_typelist<states>,
                "a state may occur only once in a hierarchy");

  template<listed_in<states> State>
  using lookup = typelist_element_t<typelist_index_v<State, states>, nodes>;
};

template<typename Tree>
struct hierarchy : subtree<Tree> {
  static_assert(valid_tree<Tree>(),
                "fsm: invalid root, parent, children or initial state");
};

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

} // namespace emb::fsm

#endif
