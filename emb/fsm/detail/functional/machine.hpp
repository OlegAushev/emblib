#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional/storage.hpp>
#include <emb/fsm/transition.hpp>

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
  using next_state_type = std::variant<no_transition_t, States...>;
  using state_type = storage<machine, States...>;

  template<listed_in<state_list> State, typename... Args>
    requires std::constructible_from<State, Args...>
  [[nodiscard]] static constexpr next_state_type transition_to(Args&&... args)
  {
    return next_state_type(std::in_place_type<State>,
                           std::forward<Args>(args)...);
  }

  [[nodiscard]] static constexpr next_state_type no_transition()
  {
    return no_transition_t{};
  }

private:
  template<typename Output>
  struct output_reaction {
    next_state_type transition;
    Output output;
  };

  template<typename Output>
  struct output_evaluation {
    state_type state;
    Output output;
  };

public:
  template<valid_output Output>
  using reaction = std::conditional_t<std::same_as<Output, void>,
                                      next_state_type,
                                      output_reaction<Output>>;

  template<valid_output Output>
  using evaluation = std::conditional_t<std::same_as<Output, void>,
                                        state_type,
                                        output_evaluation<Output>>;

  template<listed_in<state_list> State, typename... Args>
    requires std::constructible_from<State, Args...>
  [[nodiscard]] static constexpr state_type initial(Args&&... args)
  {
    return state_type(std::in_place_type<State>, std::forward<Args>(args)...);
  }

private:
  // A state or no_transition_t may stand in for reaction<void>.
  template<typename R>
  struct handler_traits {
    using output_type = void;
    static constexpr bool valid = std::convertible_to<R, next_state_type>;
  };

  template<typename Output>
  struct handler_traits<output_reaction<Output>> {
    using output_type = Output;
    static constexpr bool valid = true;
  };

  template<typename Input>
  struct handlers {
    // With no matching handler, invoke returns void and accepts() rejects it.
    template<typename State>
    static constexpr decltype(auto) invoke(State const& state,
                                           Input const& input)
    {
      if constexpr (requires { react(state, input); })
        return react(state, input);
      else if constexpr (requires { react(input); })
        return react(input);
    }

    template<typename State>
    using result_t = decltype(invoke(std::declval<State const&>(),
                                     std::declval<Input const&>()));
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

  // Construct the result directly, even if the state cannot be assigned.
  static constexpr state_type apply(state_type&& state, next_state_type&& next)
  {
    return std::visit(
        [&]<typename Target>(Target&& target) -> state_type {
          if constexpr (std::same_as<Target, no_transition_t>)
            return std::move(state);
          else
            return initial<Target>(std::move(target));
        },
        std::move(next));
  }

public:
  template<typename Input>
    requires(handlers<Input>::accepts())
  [[nodiscard]] static constexpr auto evaluate(state_type state,
                                               Input const& input)
  {
    using Output = typename handlers<Input>::output_type;
    auto r = state.visit([&](auto const& s) -> reaction<Output> {
      return handlers<Input>::invoke(s, input);
    });
    if constexpr (std::is_void_v<Output>)
      return apply(std::move(state), std::move(r));
    else
      return evaluation<Output>{
          apply(std::move(state), std::move(r.transition)),
          Output(std::move(r.output))};
  }
};

} // namespace emb::fsm::detail::functional

#endif
