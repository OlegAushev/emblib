#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/storage.hpp>

namespace emb::fsm {

struct no_transition_t {};
struct propagate_t {};

namespace detail {

template<typename Context, typename Storage>
concept context_for = requires(Context& ctx, Context const& c) {
  { state_of(ctx) } -> std::same_as<Storage&>;
  { state_of(c) } -> std::same_as<Storage const&>;
};

// Each flag defaults to true. An explicit flag must be a constant bool.
template<typename State, bool Enabled>
concept entry_action_is =
    (Enabled && !requires { State::has_entry_action; })
    || (std::same_as<decltype(State::has_entry_action), bool const>
        && std::bool_constant<State::has_entry_action>::value == Enabled);

template<typename State, bool Enabled>
concept exit_action_is =
    (Enabled && !requires { State::has_exit_action; })
    || (std::same_as<decltype(State::has_exit_action), bool const>
        && std::bool_constant<State::has_exit_action>::value == Enabled);

// Disabling an action must not silently discard a callable overload.
template<typename Context, typename State>
concept state_actions = requires(State& s, Context& ctx) {
  requires(entry_action_is<State, true>
           && std::same_as<decltype(on_entry(s, ctx)), void>)
              || (entry_action_is<State, false>
                  && !requires { on_entry(s, ctx); });
  requires(exit_action_is<State, true>
           && std::same_as<decltype(on_exit(s, ctx)), void>)
              || (exit_action_is<State, false>
                  && !requires { on_exit(s, ctx); });
};

template<typename Context, typename... States>
consteval bool check_actions(typelist<States...>)
{
  return (state_actions<Context, States> && ...);
}

template<typename Context, typename Event, typename... State>
using handler_return_t = decltype(on_event(std::declval<State&>()...,
                                           std::declval<Event const&>(),
                                           std::declval<Context&>()));

// Only an absent overload permits fallback.
template<typename Context, typename Event, typename... State>
concept has_handler =
    requires { typename handler_return_t<Context, Event, State...>; };

// One guard spans the handler, state replacement and all exit/entry actions.
class [[nodiscard]] execution_guard {
  bool& executing_;
public:
  constexpr explicit execution_guard(bool& executing) noexcept
      : executing_(executing)
  {
    if (executing_) EMB_PANIC("fsm: recursive execution of the same machine");
    executing_ = true;
  }
  execution_guard(execution_guard const&) = delete;
  execution_guard& operator=(execution_guard const&) = delete;
  constexpr ~execution_guard()
  {
    executing_ = false;
  }
};

// A flat layout has no parents, so each path walk reduces to one action.
template<typename Layout, typename Leaves = typename Layout::leaves>
class machine;

template<typename Layout, typename... Leaves>
class machine<Layout, typelist<Leaves...>> {
  using nodes = typename Layout::states;
  template<typename Context>
  static constexpr bool has_actions = check_actions<Context>(nodes{});
public:
  machine() = delete;
  using state_list = typelist<Leaves...>;
  using next_state_type = typename Layout::result;
  using state_type = storage<machine, Layout, state_list>;

  // All handlers for one event and context either return transitions alone
  // or return reaction<Output> with the same Output. dispatch applies the
  // transition and returns the output of the last handler invoked.
  template<typename Output>
    requires std::is_object_v<Output> && std::is_move_constructible_v<Output>
  struct reaction {
    next_state_type transition;
    Output output;
  };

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
  // Stop below the first ancestor containing the other leaf (the LCA).
  // Always visit the leaf itself, even on a self-transition. Zero denotes
  // the inactive slot at startup or shutdown.
  template<typename S, bool Entering, typename Action>
  static constexpr void walk(std::size_t other, Action const& action)
  {
    if constexpr (!Entering) action.template operator()<S>();
    using parent = typename Layout::template parent<S>;
    if constexpr (!std::same_as<parent, void>) {
      if (!Layout::template contains<parent>(other))
        walk<parent, Entering>(other, action);
    }
    if constexpr (Entering) action.template operator()<S>();
  }

  template<typename Leaf, typename Context>
  static constexpr void leave_path(Context& ctx,
                                   state_type& path,
                                   std::size_t to)
  {
    // Every exit action can still inspect the entire old path.
    walk<Leaf, false>(to, [&]<typename S> {
      if constexpr (exit_action_is<S, true>)
        on_exit(path.template get<S>(), ctx);
    });
    walk<Leaf, false>(to, [&]<typename S> {
      path.template slot<S>().template emplace<0>();
    });
  }

  template<typename Context>
  static constexpr void leave(Context& ctx, state_type& path, std::size_t to)
  {
    // Separate source and target dispatch avoids instantiating all pairs.
    static constexpr std::array exits{&leave_path<Leaves, Context>...};
    exits[path.leaf_.index() - 1](ctx, path, to);
  }

  template<typename Leaf, typename Context, typename... Args>
  static constexpr void
  enter(Context& ctx, state_type& path, std::size_t from, Args&&... args)
  {
    // Construct the entire new path before the first entry action.
    walk<Leaf, true>(from, [&]<typename S> {
      if constexpr (std::same_as<S, Leaf>)
        path.leaf_.template emplace<S>(std::forward<Args>(args)...);
      else
        path.template slot<S>().template emplace<S>();
    });
    walk<Leaf, true>(from, [&]<typename S> {
      if constexpr (entry_action_is<S, true>)
        on_entry(path.template get<S>(), ctx);
    });
  }

  // A leaf, a transition tag and next_state_type all use the same table
  // signature. Handlers with output return this machine's reaction<Output>.
  template<typename R>
  struct handler_traits {
    using type = next_state_type;
    using output_type = void;
    static constexpr bool valid = std::convertible_to<R, type>;

    static constexpr auto const& transition(type const& r)
    {
      return r;
    }
  };

  template<typename Output>
  struct handler_traits<reaction<Output>> {
    using type = reaction<Output>;
    using output_type = Output;
    static constexpr bool valid = true;

    static constexpr auto const& transition(type const& r)
    {
      return r.transition;
    }
  };

  // State is empty for the common handler. The table points directly to the
  // nearest handler, so leaves that inherit one share the same entry point.
  template<typename Context, typename Event, typename... State>
  struct handler {
    using traits = handler_traits<handler_return_t<Context, Event, State...>>;
    using R = typename traits::type;

    static constexpr R invoke(state_type& path, Event const& e, Context& ctx)
    {
      if constexpr (Layout::hierarchical && sizeof...(State) != 0) {
        using parent = typename Layout::template parent<State...>;
        using up = decltype(handler_for<parent, Context, Event>());
        if constexpr (!std::is_void_v<up>) {
          R r = on_event(path.template get<State>()..., e, ctx);
          if (std::holds_alternative<propagate_t>(traits::transition(r)))
            return up::invoke(path, e, ctx);
          return r;
        }
      }
      return on_event(path.template get<State>()..., e, ctx);
    }
  };

  // Deduce void for an unhandled path. This keeps coverage checks independent
  // of function addresses, including under sanitizer instrumentation.
  template<typename State, typename Context, typename Event>
  static consteval auto handler_for()
  {
    if constexpr (std::same_as<State, void>) {
      if constexpr (has_handler<Context, Event>)
        return handler<Context, Event>{};
    }
    else if constexpr (has_handler<Context, Event, State>)
      return handler<Context, Event, State>{};
    else
      return handler_for<typename Layout::template parent<State>,
                         Context,
                         Event>();
  }

  template<typename State, typename Context, typename Event>
  using handler_t = decltype(handler_for<State, Context, Event>());

  // Infer the signature from the first leaf's path, then check every callable
  // overload, even a parent or common handler hidden by a leaf.
  using first = typelist_element_t<0, state_list>;
  template<typename Context, typename Event>
  using signature = typename handler_t<first, Context, Event>::traits;

  template<typename Output, typename Context, typename Event, typename... State>
  static consteval bool valid_handler()
  {
    if constexpr (!has_handler<Context, Event, State...>)
      return true;
    else {
      using traits = typename handler<Context, Event, State...>::traits;
      return traits::valid
          && std::same_as<Output, typename traits::output_type>;
    }
  }

  template<typename Context, typename Event, typename... States>
  static consteval bool valid_results(typelist<States...>)
  {
    using Output = typename signature<Context, Event>::output_type;
    return valid_handler<Output, Context, Event>()
        && (valid_handler<Output, Context, Event, States>() && ...);
  }

  template<typename Context>
  static constexpr void apply(Context& ctx,
                              state_type& path,
                              next_state_type&& next)
  {
    std::visit(
        [&]<typename Target>(Target&& target) {
          if constexpr (listed_in<Target, state_list>) {
            auto const from = path.leaf_.index();
            leave(ctx, path, 1 + typelist_index_v<Target, state_list>);
            enter<Target>(ctx, path, from, std::move(target));
          }
        },
        std::move(next));
  }
public:
  template<listed_in<state_list> Leaf,
           context_for<state_type> Context,
           typename... Args>
    requires has_actions<Context> && std::constructible_from<Leaf, Args...>
  static constexpr void start(Context& ctx, Args&&... args)
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (path.active()) EMB_PANIC("fsm: already active");
    enter<Leaf>(ctx, path, 0, std::forward<Args>(args)...);
  }

  template<context_for<state_type> Context, typename State>
    requires has_actions<Context>
          && listed_in<std::remove_cvref_t<State>, state_list>
          && std::constructible_from<std::remove_cvref_t<State>, State>
  static constexpr void start(Context& ctx, State&& state)
  {
    start<std::remove_cvref_t<State>>(ctx, std::forward<State>(state));
  }

  template<context_for<state_type> Context>
    requires has_actions<Context>
          && Layout::hierarchical
          && std::default_initializable<typename Layout::initial_state>
  static constexpr void start(Context& ctx)
  {
    start<typename Layout::initial_state>(ctx);
  }

  template<context_for<state_type> Context>
    requires has_actions<Context>
  static constexpr void stop(Context& ctx)
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (!path.active()) EMB_PANIC("fsm: stop while inactive");
    leave(ctx, path, 0);
  }

  template<context_for<state_type> Context, typename Event>
    requires has_actions<Context>
          && (!std::is_void_v<handler_t<Leaves, Context, Event>> && ...)
          && (valid_results<Context, Event>(nodes{}))
  static constexpr auto dispatch(Context& ctx, Event const& event) ->
      typename signature<Context, Event>::output_type
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (!path.active()) EMB_PANIC("fsm: dispatch while inactive");
    using Output = typename signature<Context, Event>::output_type;
    static constexpr std::array handlers{
        &handler_t<Leaves, Context, Event>::invoke...};
    auto const handle = handlers[path.leaf_.index() - 1];
    if constexpr (std::is_void_v<Output>)
      apply(ctx, path, handle(path, event, ctx));
    else {
      auto r = handle(path, event, ctx);
      apply(ctx, path, std::move(r.transition));
      return Output(std::move(r.output));
    }
  }
};

} // namespace detail
} // namespace emb::fsm

#endif
