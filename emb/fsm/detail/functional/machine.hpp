#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional/storage.hpp>
#include <emb/meta/all_same.hpp>

#include <concepts>
#include <type_traits>
#include <utility>
#include <variant>

namespace emb::fsm::detail::functional {

template<typename T>
concept valid_output = std::same_as<T, void>
                    || (std::is_object_v<T> && std::is_move_constructible_v<T>);

template<typename StateList>
class machine;

template<typename... States>
class machine<typelist<States...>> {
  static_assert(sizeof...(States) > 0, "at least one state is required");
  static_assert(duplicate_free_typelist<typelist<States...>>,
                "state types must be unique");
public:
  machine() = delete;
  using state_list = typelist<States...>;
  using state_type = storage<machine, States...>;

private:
  template<typename Output>
  struct output_result {
    state_type state;
    Output output;
  };

public:
  template<valid_output Output>
  using result = std::conditional_t<std::same_as<Output, void>,
                                    state_type,
                                    output_result<Output>>;

  template<listed_in<state_list> State, typename... Args>
    requires std::constructible_from<State, Args...>
  [[nodiscard]] static constexpr state_type initial(Args&&... args)
  {
    return state_type(std::in_place_type<State>, std::forward<Args>(args)...);
  }

private:
  // A handler without output may return a concrete state directly.
  template<typename R>
  struct handler_traits {
    using output_type = void;
    static constexpr bool valid = std::convertible_to<R, state_type>;
  };

  template<typename Output>
  struct handler_traits<output_result<Output>> {
    using output_type = Output;
    static constexpr bool valid = true;
  };

  template<typename State, typename... Inputs>
  using handler =
      handler_traits<decltype(react(std::declval<State>(),
                                    std::declval<Inputs const&>()...))>;

public:
  template<typename... Inputs>
    requires(handler<States, Inputs...>::valid && ...)
         && all_same<typename handler<States, Inputs...>::output_type...>
  [[nodiscard]] static constexpr auto step(state_type state,
                                           Inputs const&... inputs)
  {
    using first = typelist_element_t<0, state_list>;
    using Output = typename handler<first, Inputs...>::output_type;
    return std::visit(
        [&](auto& s) -> result<Output> {
          return react(std::move(s), inputs...);
        },
        state.state_);
  }
};

} // namespace emb::fsm::detail::functional

#endif
