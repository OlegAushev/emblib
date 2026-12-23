#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/operation.hpp>
#include <emb/meta/typelist.hpp>

#include <utility>

namespace emb::fsm::detail {

template<typename Layout, typename Operation, typename Context, typename Input>
struct handler_set {
private:
  template<typename... State>
  using result = decltype(Operation::call(std::declval<State&>()...,
                                          std::declval<Input const&>(),
                                          std::declval<Context&>()));

  template<typename... State>
  static constexpr bool present = requires { typename result<State...>; };

  // One state names the owner, an empty pack selects the common handler,
  // and void means that the entire path is unhandled.
  template<typename State>
  static consteval auto resolve_handler()
  {
    if constexpr (std::same_as<State, void>) {
      if constexpr (present<>) return typelist<>{};
    }
    else if constexpr (present<State>)
      return typelist<State>{};
    else
      return resolve_handler<typename Layout::template parent<State>>();
  }

  // Only an absent overload permits fallback. Check the common handler and
  // all nodes, including ancestors reached by explicit propagation.
  template<typename First, typename... State>
  static consteval bool valid_handler()
  {
    if constexpr (!present<State...>)
      return true;
    else
      return Operation::template accepts<result<State...>, Layout, First>;
  }

  template<typename... States, typename... Owner>
  static consteval bool valid_results(typelist<States...>, typelist<Owner...>)
  {
    // The first leaf may itself inherit its query result type.
    using first = result<Owner...>;
    return valid_handler<first>() && (valid_handler<first, States>() && ...);
  }

  template<typename... Leaves>
  static consteval bool check(typelist<Leaves...>)
  {
    if constexpr ((std::is_void_v<owner<Leaves>> || ...))
      return false;
    else {
      using first = typelist_element_t<0, typelist<Leaves...>>;
      return valid_results(typename Layout::states{}, owner<first>{});
    }
  }
public:
  template<typename State>
  using owner = decltype(resolve_handler<State>());

  static constexpr bool valid = check(typename Layout::leaves{});
};

} // namespace emb::fsm::detail

#endif
