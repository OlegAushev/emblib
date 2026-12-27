#pragma once

#if __cplusplus >= 202300

#include <concepts>

namespace emb::fsm::detail::contextual {

// Prefer react(state, input, ctx) to react(input, ctx). Only a missing
// overload permits fallback, never an invalid transition request.
template<typename Layout, typename Overloads>
struct handler_lookup {
  template<typename... State>
  static constexpr bool has =
      requires { typename Overloads::template result_t<State...>; };

  // The empty argument pack denotes the common handler. Deduce void for an
  // uncovered path so the check does not depend on function addresses.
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

} // namespace emb::fsm::detail::contextual

#endif
