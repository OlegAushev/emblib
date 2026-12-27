#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/functional/handler_lookup.hpp>
#include <emb/fsm/detail/functional/storage.hpp>
#include <emb/fsm/transition.hpp>

namespace emb::fsm::detail::functional {

template<typename T>
concept valid_output = std::same_as<T, void>
                    || (std::is_object_v<T> && std::is_move_constructible_v<T>);

template<typename Layout, typename Leaves = typename Layout::leaves>
class machine;

template<typename Layout, typename... Leaves>
class machine<Layout, typelist<Leaves...>> {
  using nodes = typename Layout::states;
public:
  machine() = delete;
  using state_list = typelist<Leaves...>;
  using next_state_type = typename Layout::result;
  using state_type = storage<machine, Layout, state_list>;

  template<listed_in<nodes> State, typename... Args>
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

  template<listed_in<state_list> Leaf, typename... Args>
    requires std::constructible_from<Leaf, Args...>
  [[nodiscard]] static constexpr state_type initial(Args&&... args)
  {
    return state_type(std::in_place_type<Leaf>, std::forward<Args>(args)...);
  }

  [[nodiscard]] static constexpr state_type initial()
    requires Layout::hierarchical
          && std::default_initializable<typename Layout::initial_state>
  {
    return initial<typename Layout::initial_state>();
  }

private:
  // A leaf or a transition tag may stand in for reaction<void>.
  template<typename R>
  struct handler_traits {
    using output_type = void;
    static constexpr bool valid = std::convertible_to<R, next_state_type>;

    static constexpr auto const& transition(next_state_type const& r)
    {
      return r;
    }
  };

  template<typename Output>
  struct handler_traits<output_reaction<Output>> {
    using output_type = Output;
    static constexpr bool valid = true;

    static constexpr auto const& transition(output_reaction<Output> const& r)
    {
      return r.transition;
    }
  };

  template<typename Input>
  struct handlers {
    template<typename... State>
    using result_t = decltype(react(std::declval<State const&>()...,
                                    std::declval<Input const&>()));
    using lookup = handler_lookup<Layout, handlers>;

    template<typename... State>
    struct handler {
      using traits = handler_traits<result_t<State...>>;
      using output_type = typename traits::output_type;
      using R = reaction<output_type>;

      static constexpr R invoke(state_type const& state, Input const& input)
      {
        if constexpr (Layout::hierarchical && sizeof...(State) != 0) {
          using parent = typename Layout::template parent<State...>;
          using up = typename lookup::template nearest<parent>;
          if constexpr (!std::is_void_v<up>) {
            R r = react(state.template get<State>()..., input);
            if (std::holds_alternative<propagate_t>(traits::transition(r)))
              return up::invoke(state, input);
            return r;
          }
        }
        return react(state.template get<State>()..., input);
      }
    };

    template<typename Output, typename... State>
    static consteval bool valid()
    {
      if constexpr (!lookup::template has<State...>)
        return true;
      else {
        using traits = handler_traits<result_t<State...>>;
        return traits::valid
            && std::same_as<Output, typename traits::output_type>;
      }
    }

    // Check every overload, including shadowed parents and the common handler.
    template<typename... States>
    static consteval bool accepts(typelist<States...>)
    {
      if constexpr ((std::is_void_v<typename lookup::template nearest<Leaves>>
                     || ...))
        return false;
      else {
        using first = typelist_element_t<0, state_list>;
        using output = typename lookup::template nearest<first>::output_type;
        return valid<output>() && (valid<output, States>() && ...);
      }
    }

    static constexpr auto invoke(state_type const& state, Input const& input)
    {
      return state.visit([&]<typename Leaf>(Leaf const&) {
        return lookup::template nearest<Leaf>::invoke(state, input);
      });
    }
  };

  // Both no_transition and propagation past the last handler retain the leaf.
  // Construct the result directly, even if the leaf cannot be assigned.
  static constexpr state_type apply(state_type&& state, next_state_type&& next)
  {
    return std::visit(
        [&]<typename Target>(Target&& target) -> state_type {
          if constexpr (listed_in<Target, state_list>)
            return initial<Target>(std::move(target));
          else
            return std::move(state);
        },
        std::move(next));
  }

public:
  template<typename Input>
    requires(handlers<Input>::accepts(nodes{}))
  [[nodiscard]] static constexpr auto evaluate(state_type state,
                                               Input const& input)
  {
    auto r = handlers<Input>::invoke(state, input);
    using Output = typename handler_traits<decltype(r)>::output_type;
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
