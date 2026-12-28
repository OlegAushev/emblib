#pragma once

#if __cplusplus >= 202300

#include <emb/meta/typelist.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>

namespace emb::fsm {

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

template<typename S, typename Seen = typelist<>>
consteval auto root_of()
{
  static_assert(requires { sizeof(S); }, "fsm: incomplete state");
  if constexpr (listed_in<S, Seen>)
    return std::type_identity<void>{};
  else if constexpr (child<S>)
    return root_of<typename S::parent_state, typelist_append_t<Seen, S>>();
  else
    return std::type_identity<S>{};
}

template<typename S>
using root_t = typename decltype(root_of<S>())::type;

// Check each edge before expanding its children. A repeated type on the
// current path would otherwise instantiate an unbounded recursion.
template<typename S, typename Parent = void, typename Seen = typelist<>>
consteval bool valid_tree()
{
  if constexpr (!std::is_class_v<S>
                || !std::same_as<S, std::remove_cv_t<S>>
                || listed_in<S, Seen>)
    return false;
  else if constexpr (!requires { sizeof(S); }) {
    static_assert(requires { sizeof(S); }, "fsm: incomplete state");
    return false;
  }
  else if constexpr (std::is_final_v<S> || std::is_abstract_v<S>)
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

// Instantiate the recursive type lists only after validating every edge.
template<typename Root, bool Valid = valid_tree<Root>()>
struct hierarchy {
  static_assert(Valid, "fsm: invalid root, parent, children or initial state");
};

template<typename Root>
struct hierarchy<Root, true> : subtree<Root> {};

} // namespace detail

// The leaves in depth-first order, following the order in child_states.
template<typename Root>
using leaf_states_t = typename detail::hierarchy<Root>::leaves;

// The user-defined states in preorder, starting with Root.
template<typename Root>
using all_states_t = typename detail::hierarchy<Root>::states;

} // namespace emb::fsm

#endif
