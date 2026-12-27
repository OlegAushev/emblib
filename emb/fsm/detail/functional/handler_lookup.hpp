#pragma once

#if __cplusplus >= 202300

#include <concepts>

namespace emb::fsm::detail::functional {

// Prefer react(state, input) to react(input). Select the nearest overload
// before checking the output types of all reactions for this input.
template<typename Layout, typename Overloads>
struct handler_lookup {
  template<typename... State>
  static constexpr bool has =
      requires { typename Overloads::template result_t<State...>; };

  // The empty argument pack denotes the common handler. A path with no
  // handler at all yields void.
  template<typename State>
  static consteval auto find()
  {
    if constexpr (std::same_as<State, void>) {
      if constexpr (has<>) return typename Overloads::template handler<>{};
    }
    else if constexpr (has<State>)
      return typename Overloads::template handler<State>{};
    else
      return find<typename Layout::template parent<State>>();
  }

  template<typename State>
  using nearest = decltype(find<State>());
};

} // namespace emb::fsm::detail::functional

#endif
