#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/transition.hpp>
#include <emb/meta/typelist.hpp>

#include <tuple>
#include <variant>

namespace emb::fsm::detail::contextual {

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

} // namespace emb::fsm::detail::contextual

#endif
