#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/handler.hpp>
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

template<typename Context, typename State>
concept state_actions = requires(State& s, Context& ctx) {
  { on_entry(s, ctx) } -> std::same_as<void>;
  { on_exit(s, ctx) } -> std::same_as<void>;
};

template<typename Context, typename... States>
consteval bool check_actions(typelist<States...>)
{
  return (state_actions<Context, States> && ...);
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
      on_entry(path.template get<S>(), ctx);
    });
  }

  template<typename Operation, typename Context, typename Input>
  using handlers = handler_set<Layout, Operation, Context, Input>;

  // Only the resolved owner specializes the wrapper. Leaves inheriting a
  // handler share its entry point, including the rest of the propagation path.
  template<typename Operation,
           typename Path,
           typename Context,
           typename Input,
           typename... State>
  static consteval auto make_handler(typelist<State...>)
  {
    return +[](Path& path,
               Input const& input,
               Context& ctx) static -> decltype(auto) {
      if constexpr (std::same_as<Operation, event_operation>) {
        next_state_type next =
            Operation::call(path.template get<State>()..., input, ctx);
        if constexpr (Layout::hierarchical && sizeof...(State) != 0) {
          using node = typelist_element_t<0, typelist<State...>>;
          using parent = typename Layout::template parent<node>;
          using set = handlers<Operation, Context, Input>;
          using above = typename set::template owner<parent>;
          if constexpr (!std::is_void_v<above>) {
            constexpr auto up =
                make_handler<Operation, Path, Context, Input>(above{});
            if (std::holds_alternative<propagate_t>(next))
              return up(path, input, ctx);
          }
        }
        return next;
      }
      else
        return Operation::call(path.template get<State>()..., input, ctx);
    };
  }

  template<typename Operation, typename Path, typename Context, typename Input>
  static constexpr decltype(auto) invoke(Path& path,
                                         Input const& input,
                                         Context& ctx)
  {
    using set = handlers<Operation, Context, Input>;
    static constexpr std::array table{
        make_handler<Operation, Path, Context, Input>(
            typename set::template owner<Leaves>{})...};
    return table[path.leaf_.index() - 1](path, input, ctx);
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
          && handlers<event_operation, Context, Event>::valid
  static constexpr void dispatch(Context& ctx, Event const& event)
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (!path.active()) EMB_PANIC("fsm: dispatch while inactive");
    apply(ctx, path, invoke<event_operation>(path, event, ctx));
  }

  template<context_for<state_type> Context, typename Event>
    requires handlers<notification_operation, Context, Event>::valid
  static constexpr void notify(Context& ctx, Event const& event)
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (!path.active()) EMB_PANIC("fsm: notify while inactive");
    invoke<notification_operation>(path, event, ctx);
  }

  template<context_for<state_type> Context, typename Query>
    requires handlers<query_operation, Context const, Query>::valid
  [[nodiscard]] static constexpr decltype(auto) query(Context const& ctx,
                                                      Query const& request)
  {
    auto const& path = state_of(ctx);
    inspection_guard guard(path.executing_);
    if (!path.active()) EMB_PANIC("fsm: query while inactive");
    return invoke<query_operation>(path, request, ctx);
  }
};

} // namespace detail
} // namespace emb::fsm

#endif
