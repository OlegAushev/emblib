#pragma once

#if __cplusplus >= 202300

#include <emb/meta/typelist.hpp>

#include <variant>

namespace emb::fsm {

// A child is a leaf state or another composite. Mark exactly one child of
// each composite with initial<...>, including when that child is composite:
// composite<root, off, initial<composite<running, initial<slow>, fast>>>.
template<typename State, typename... Children>
struct composite {};

template<typename Child>
struct initial {};

struct no_transition_t {};
struct propagate_t {};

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
template<typename State, typename Parent>
struct node {
  using state = State;
  using parent = Parent;
  using nodes = typelist<node>;
  using leaves = typelist<State>;
  using initial_leaf = State;
  using marked = typelist<>;
};

template<typename Child, typename Parent>
struct node<initial<Child>, Parent> : node<Child, Parent> {
  static_assert(node<Child, Parent>::marked::size == 0,
                "initial cannot be nested directly in initial");
  using marked = typelist<typename node<Child, Parent>::initial_leaf>;
};

template<typename State, typename... Children, typename Parent>
struct node<composite<State, Children...>, Parent> {
  static_assert(!std::same_as<State, void>, "void denotes the root's parent");
  using state = State;
  using parent = Parent;
  using nodes =
      join_t<typelist<node>, typename node<Children, State>::nodes...>;
  using leaves = join_t<typename node<Children, State>::leaves...>;
  using marked = typelist<>;
  using targets = join_t<typename node<Children, State>::marked...>;
  static_assert(targets::size == 1,
                "a composite must have exactly one initial child");
  using initial_leaf = typelist_element_t<0, targets>;
};

template<typename Nodes>
struct node_index;

template<typename... Nodes>
struct node_index<typelist<Nodes...>> {
  using states = typelist<typename Nodes::state...>;
  static_assert(duplicate_free_typelist<states>,
                "a state may occur only once in a hierarchy");

  template<listed_in<states> State>
  using lookup =
      typelist_element_t<typelist_index_v<State, states>, typelist<Nodes...>>;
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
struct event_result;

template<typename... Leaves>
struct event_result<typelist<Leaves...>> {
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

// Can be named in handler declarations before the states and context are
// complete. Default construction consumes the event without a transition.
template<typename Tree>
using event_result_t = typename detail::event_result<leaf_states_t<Tree>>::type;

} // namespace emb::fsm

#endif
