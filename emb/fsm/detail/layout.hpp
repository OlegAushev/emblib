#pragma once

#if __cplusplus >= 202300

#include <emb/meta/typelist.hpp>

#include <tuple>
#include <utility>
#include <variant>

namespace emb::fsm {

struct no_transition_t {};
struct propagate_t {};

namespace detail {

template<typename StateList>
struct flat_layout;

template<typename... States>
struct flat_layout<typelist<States...>> {
  static_assert(sizeof...(States) > 0, "at least one state is required");
  static constexpr bool hierarchical = false;
  using states = typelist<States...>;
  using leaves = states;
  using levels = std::tuple<>;
  using result = std::variant<no_transition_t, States...>;
  template<typename S>
  using target = S;
  template<typename>
  using parent = void;
};

// Transition requests depend only on the layout. Both machines resolve a
// composite target to its initial leaf before constructing the request.
template<typename Layout>
struct transitions {
  using next_state_type = typename Layout::result;

  template<listed_in<typename Layout::states> State, typename... Args>
    requires std::constructible_from<typename Layout::template target<State>,
                                     Args...>
  [[nodiscard]] static constexpr next_state_type transition_to(Args&&... args)
  {
    using leaf = typename Layout::template target<State>;
    return next_state_type(std::in_place_type<leaf>,
                           std::forward<Args>(args)...);
  }

  [[nodiscard]] static constexpr next_state_type no_transition()
  {
    return no_transition_t{};
  }

  [[nodiscard]] static constexpr next_state_type propagate()
    requires Layout::hierarchical
  {
    return propagate_t{};
  }
};

} // namespace detail
} // namespace emb::fsm

#endif
