#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional/storage.hpp>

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

  template<typename Input>
  struct handlers {
    // With no matching handler, invoke returns void and accepts() rejects it.
    template<typename State>
    static constexpr decltype(auto) invoke(State&& state, Input const& input)
    {
      if constexpr (requires { react(std::move(state), input); })
        return react(std::move(state), input);
      else if constexpr (requires { react(input); })
        return react(input);
    }

    template<typename State>
    using result_t =
        decltype(invoke(std::declval<State>(), std::declval<Input const&>()));
    using first = typelist_element_t<0, state_list>;
    using output_type = typename handler_traits<result_t<first>>::output_type;

    template<typename R>
    static constexpr bool valid =
        handler_traits<R>::valid
        && std::same_as<output_type, typename handler_traits<R>::output_type>;

    static consteval bool accepts()
    {
      // Check the common handler even if every state has its own overload.
      if constexpr (requires(Input const& input) { react(input); }) {
        using common = decltype(react(std::declval<Input const&>()));
        if constexpr (!valid<common>) return false;
      }
      return (valid<result_t<States>> && ...);
    }
  };

public:
  template<typename Input>
    requires(handlers<Input>::accepts())
  [[nodiscard]] static constexpr auto step(state_type state, Input const& input)
  {
    using Output = typename handlers<Input>::output_type;
    return std::visit(
        [&](auto& s) -> result<Output> {
          return handlers<Input>::invoke(std::move(s), input);
        },
        state.state_);
  }
};

} // namespace emb::fsm::detail::functional

#endif
