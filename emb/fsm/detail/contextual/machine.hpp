#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/contextual/handler_lookup.hpp>
#include <emb/fsm/detail/contextual/storage.hpp>
#include <emb/fsm/transition.hpp>

#include <array>

namespace emb::fsm::detail::contextual {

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
           && std::same_as<decltype(enter(s, ctx)), void>)
              || (entry_action_is<State, false>
                  && !requires { enter(s, ctx); });
  requires(exit_action_is<State, true>
           && std::same_as<decltype(leave(s, ctx)), void>)
              || (exit_action_is<State, false> && !requires { leave(s, ctx); });
};

template<typename Context, typename... States>
consteval bool check_actions(typelist<States...>)
{
  return (state_actions<Context, States> && ...);
}

// One guard spans the handler, state replacement and all exit and entry actions.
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
  // Always visit the leaf itself, even on a self-transition. At startup and
  // shutdown variant_npos lies outside every subtree's range of leaf indices.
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
  static constexpr void leave_path_from(state_type& path,
                                        std::size_t to,
                                        Context& ctx)
  {
    // Every exit action can still inspect the entire old path.
    walk<Leaf, false>(to, [&]<typename S> {
      if constexpr (exit_action_is<S, true>) leave(path.template get<S>(), ctx);
    });
    walk<Leaf, false>(to, [&]<typename S> {
      path.template slot<S>().template emplace<0>();
    });
  }

  template<typename Context>
  static constexpr void leave_path(state_type& path,
                                   std::size_t to,
                                   Context& ctx)
  {
    // Separate source and target selection avoids instantiating all pairs.
    static constexpr std::array exits{&leave_path_from<Leaves, Context>...};
    exits[path.leaf_.index() - 1](path, to, ctx);
  }

  template<typename Leaf, typename Context, typename... Args>
  static constexpr void
  enter_path(state_type& path, std::size_t from, Context& ctx, Args&&... args)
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
        enter(path.template get<S>(), ctx);
    });
  }

  template<typename Context>
  static constexpr void apply(state_type& path,
                              next_state_type&& next,
                              Context& ctx)
  {
    std::visit(
        [&]<typename Target>(Target&& target) {
          if constexpr (listed_in<Target, state_list>) {
            auto const from = path.leaf_.index() - 1;
            leave_path(path, typelist_index_v<Target, state_list>, ctx);
            enter_path<Target>(path, from, ctx, std::move(target));
          }
        },
        std::move(next));
  }

  template<typename Context, typename Input>
  struct handlers {
    template<typename... State>
    using result_t = decltype(react(std::declval<State&>()...,
                                    std::declval<Input const&>(),
                                    std::declval<Context&>()));
    using lookup = handler_lookup<Layout, handlers>;

    template<typename... State>
    struct handler {
      static constexpr next_state_type invoke(state_type& path,
                                              Input const& input,
                                              Context& ctx)
      {
        next_state_type next = react(path.template get<State>()..., input, ctx);
        if constexpr (Layout::hierarchical && sizeof...(State) != 0) {
          using parent = typename Layout::template parent<State...>;
          using up = typename lookup::template nearest<parent>;
          if constexpr (!std::is_void_v<up>) {
            if (std::holds_alternative<propagate_t>(next))
              return up::invoke(path, input, ctx);
          }
        }
        return next;
      }
    };

    template<typename... State>
    static consteval bool valid()
    {
      if constexpr (lookup::template has<State...>)
        return std::convertible_to<result_t<State...>, next_state_type>;
      else
        return true;
    }

    template<typename... States>
    static consteval bool accepts(typelist<States...>)
    {
      return (!std::is_void_v<typename lookup::template nearest<Leaves>> && ...)
          && valid()
          && (valid<States>() && ...);
    }

    static constexpr next_state_type invoke(state_type& path,
                                            Input const& input,
                                            Context& ctx)
    {
      // Leaves inheriting a handler share the same table entry point.
      static constexpr std::array table{
          &lookup::template nearest<Leaves>::invoke...};
      return table[path.leaf_.index() - 1](path, input, ctx);
    }
  };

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
    enter_path<Leaf>(path, std::variant_npos, ctx, std::forward<Args>(args)...);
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
    leave_path(path, std::variant_npos, ctx);
  }

  template<context_for<state_type> Context, typename Input>
    requires has_actions<Context>
          && (handlers<Context, Input>::accepts(nodes{}))
  static constexpr void process(Context& ctx, Input const& input)
  {
    auto& path = state_of(ctx);
    execution_guard guard(path.executing_);
    if (!path.active()) EMB_PANIC("fsm: process while inactive");
    apply(path, handlers<Context, Input>::invoke(path, input, ctx), ctx);
  }
};

} // namespace emb::fsm::detail::contextual

#endif
