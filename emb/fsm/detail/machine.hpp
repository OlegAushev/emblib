#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/state_storage.hpp>

namespace emb::fsm {

struct no_transition_t {};
struct propagate_t {};

namespace detail {

template<typename Context, typename Storage>
concept context_for = requires(Context& ctx, Context const& c) {
  { state_of(ctx) } -> std::same_as<Storage&>;
  { state_of(c) } -> std::same_as<Storage const&>;
};

template<typename Context, typename State>
concept state_actions = requires(Context& ctx, State& s) {
  { on_entry(ctx, s) } -> std::same_as<void>;
  { on_exit(ctx, s) } -> std::same_as<void>;
};

template<typename Context, typename... States>
consteval bool check_actions(typelist<States...>)
{
  return (state_actions<Context, States> && ...);
}

// Only an absent overload permits fallback. A callable handler returning a
// wrong type must reject dispatch, including handlers reached by propagation.
template<typename Context, typename Event, typename... State>
concept has_handler = requires(Context& ctx, Event const& e, State&... s) {
  on_event(ctx, s..., e);
};

template<typename Result, typename Context, typename Event, typename... State>
concept valid_handler = !has_handler<Context, Event, State...>
                     || requires(Context& ctx, Event const& e, State&... s) {
                          {
                            on_event(ctx, s..., e)
                          } -> std::convertible_to<Result>;
                        };

template<typename Result, typename Context, typename Event, typename... States>
consteval bool valid_results(typelist<States...>)
{
  return valid_handler<Result, Context, Event>
      && (valid_handler<Result, Context, Event, States> && ...);
}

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
  using state_storage = storage<machine, Layout, state_list>;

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
                                   state_storage& path,
                                   std::size_t to)
  {
    // Every exit action can still inspect the entire old path.
    walk<Leaf, false>(to, [&]<typename S> {
      on_exit(ctx, path.template get<S>());
    });
    walk<Leaf, false>(to, [&]<typename S> {
      path.template slot<S>().template emplace<0>();
    });
  }

  template<typename Context>
  static constexpr void leave(Context& ctx, state_storage& path, std::size_t to)
  {
    // Separate source and target dispatch avoids instantiating all pairs.
    static constexpr std::array exits{&leave_path<Leaves, Context>...};
    exits[path.leaf_.index() - 1](ctx, path, to);
  }

  template<typename Leaf, typename Context, typename... Args>
  static constexpr void
  enter(Context& ctx, state_storage& path, std::size_t from, Args&&... args)
  {
    // Construct the entire new path before the first entry action.
    walk<Leaf, true>(from, [&]<typename S> {
      if constexpr (std::same_as<S, Leaf>)
        path.leaf_.template emplace<S>(std::forward<Args>(args)...);
      else
        path.template slot<S>().template emplace<S>();
    });
    walk<Leaf, true>(from, [&]<typename S> {
      on_entry(ctx, path.template get<S>());
    });
  }

  template<typename Context, typename Event>
  using handler = next_state_type (*)(Context&, state_storage&, Event const&);

  // Leaves inheriting a handler share the same table entry point, including
  // explicit propagation. The two-argument ADL overload follows the root.
  // Deduce nullptr_t for an unhandled event: comparing instrumented function
  // addresses with nullptr need not be a constant expression on GCC.
  template<typename State, typename Context, typename Event>
  static consteval auto handler_for()
  {
    if constexpr (std::same_as<State, void>) {
      if constexpr (has_handler<Context, Event>) {
        return [](Context& ctx, state_storage&, Event const& e) static
                   -> next_state_type { return on_event(ctx, e); };
      }
      else
        return nullptr;
    }
    else {
      using parent = typename Layout::template parent<State>;
      if constexpr (has_handler<Context, Event, State>) {
        return [](Context& ctx,
                  state_storage& path,
                  Event const& e) static -> next_state_type {
          next_state_type next = on_event(ctx, path.template get<State>(), e);
          if constexpr (Layout::hierarchical) {
            constexpr auto up = handler_for<parent, Context, Event>();
            if constexpr (!std::is_null_pointer_v<decltype(up)>) {
              if (std::holds_alternative<propagate_t>(next))
                return up(ctx, path, e);
            }
          }
          return next;
        };
      }
      else
        return handler_for<parent, Context, Event>();
    }
  }

  template<typename Context>
  static constexpr void apply(Context& ctx,
                              state_storage& path,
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
           context_for<state_storage> Context,
           typename... Args>
    requires has_actions<Context> && std::constructible_from<Leaf, Args...>
  static constexpr void start(Context& ctx, Args&&... args)
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (path.active()) EMB_PANIC("fsm: already active");
    enter<Leaf>(ctx, path, 0, std::forward<Args>(args)...);
  }

  template<context_for<state_storage> Context, typename State>
    requires has_actions<Context>
          && listed_in<std::remove_cvref_t<State>, state_list>
          && std::constructible_from<std::remove_cvref_t<State>, State>
  static constexpr void start(Context& ctx, State&& state)
  {
    start<std::remove_cvref_t<State>>(ctx, std::forward<State>(state));
  }

  template<context_for<state_storage> Context>
    requires has_actions<Context>
          && Layout::hierarchical
          && std::default_initializable<typename Layout::initial_state>
  static constexpr void start(Context& ctx)
  {
    start<typename Layout::initial_state>(ctx);
  }

  template<context_for<state_storage> Context>
    requires has_actions<Context>
  static constexpr void stop(Context& ctx)
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (!path.active()) EMB_PANIC("fsm: stop while inactive");
    leave(ctx, path, 0);
  }

  template<context_for<state_storage> Context, typename Event>
    requires has_actions<Context>
          && (valid_results<next_state_type, Context, Event>(nodes{}))
          && (!std::is_null_pointer_v<
                  decltype(handler_for<Leaves, Context, Event>())>
              && ...)
  static constexpr void dispatch(Context& ctx, Event const& event)
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (!path.active()) EMB_PANIC("fsm: dispatch while inactive");
    static constexpr std::array<handler<Context, Event>, sizeof...(Leaves)>
        handlers{handler_for<Leaves, Context, Event>()...};
    auto const handle = handlers[path.leaf_.index() - 1];
    apply(ctx, path, handle(ctx, path, event));
  }
};

} // namespace detail
} // namespace emb::fsm

#endif
