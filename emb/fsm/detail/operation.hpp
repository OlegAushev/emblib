#pragma once

#if __cplusplus >= 202300

#include <concepts>
#include <type_traits>

namespace emb::fsm::detail {

// Keep ADL in the immediate context of substitution. The same call expression
// tests for a handler and invokes it, with or without a state argument.
struct event_operation {
  template<typename... Args>
  static constexpr auto call(Args&... args) -> decltype(on_event(args...))
  {
    return on_event(args...);
  }

  template<typename Result, typename Layout, typename>
  static constexpr bool accepts =
      std::convertible_to<Result, typename Layout::result>;
};

struct notification_operation {
  template<typename... Args>
  static constexpr auto call(Args&... args)
      -> decltype(on_notification(args...))
  {
    return on_notification(args...);
  }

  template<typename Result, typename, typename>
  static constexpr bool accepts = std::same_as<Result, void>;
};

struct query_operation {
  template<typename... Args>
  static constexpr auto call(Args const&... args) -> decltype(on_query(args...))
  {
    return on_query(args...);
  }

  template<typename Result, typename, typename First>
  static constexpr bool accepts =
      std::is_object_v<Result> && std::same_as<Result, First>;
};

} // namespace emb::fsm::detail

#endif
