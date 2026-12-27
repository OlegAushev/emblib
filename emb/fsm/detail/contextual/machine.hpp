#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/contextual/handler_lookup.hpp>
#include <emb/fsm/detail/contextual/storage.hpp>
#include <emb/fsm/transition.hpp>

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
  // Both dispatch tables have one entry per leaf. Check the index here:
  // a debug std::array subscript can embed the full machine type in the
  // assertion string for every input type.
  static constexpr std::size_t leaf_index(state_type const& path)
  {
    auto const index = path.leaf_.index() - 1;
    EMB_PRE(index < sizeof...(Leaves));
    return index;
  }

  enum class phase {
    exit,
    destroy,
    construct,
    entry
  };

  // Stop below the first ancestor containing the other leaf (the LCA).
  // Always visit the leaf itself, even on a self-transition. At startup and
  // shutdown variant_npos lies outside every subtree's range of leaf indices.
  // Only the leaf takes arguments. Siblings share each parent's four walks.
  template<typename S, phase Phase, typename Context, typename... Args>
  static constexpr void
  walk(state_type& path, std::size_t other, Context& ctx, Args&&... args)
  {
    if constexpr (Phase == phase::exit && exit_action_is<S, true>)
      leave(path.template get<S>(), ctx);
    if constexpr (Phase == phase::destroy)
      path.template slot<S>().template emplace<0>();

    using parent = typename Layout::template parent<S>;
    if constexpr (!std::same_as<parent, void>) {
      if (!Layout::template contains<parent>(other))
        walk<parent, Phase>(path, other, ctx);
    }

    if constexpr (Phase == phase::construct)
      path.template slot<S>().template emplace<S>(std::forward<Args>(args)...);
    if constexpr (Phase == phase::entry && entry_action_is<S, true>)
      enter(path.template get<S>(), ctx);
  }

  template<typename Leaf, typename Context>
  static constexpr void leave_path_from(state_type& path,
                                        std::size_t to,
                                        Context& ctx)
  {
    // Every exit action can still inspect the entire old path.
    walk<Leaf, phase::exit>(path, to, ctx);
    walk<Leaf, phase::destroy>(path, to, ctx);
  }

  template<typename Context>
  static constexpr void leave_path(state_type& path,
                                   std::size_t to,
                                   Context& ctx)
  {
    // Separate source and target selection avoids instantiating all pairs.
    using action = void (*)(state_type&, std::size_t, Context&);
    static constexpr action exits[]{&leave_path_from<Leaves, Context>...};
    exits[leaf_index(path)](path, to, ctx);
  }

  template<typename Leaf, typename Context, typename... Args>
  static constexpr void
  enter_path(state_type& path, std::size_t from, Context& ctx, Args&&... args)
  {
    // Construct the entire new path before the first entry action.
    walk<Leaf, phase::construct>(path, from, ctx, std::forward<Args>(args)...);
    walk<Leaf, phase::entry>(path, from, ctx);
  }

  template<typename Context>
  static constexpr void apply(state_type& path,
                              next_state_type&& next,
                              Context& ctx)
  {
    std::visit(
        [&]<typename Target>(Target&& target) {
          if constexpr (listed_in<Target, state_list>) {
            auto const from = leaf_index(path);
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
      using action = next_state_type (*)(state_type&, Input const&, Context&);
      static constexpr action table[]{
          &lookup::template nearest<Leaves>::invoke...};
      return table[leaf_index(path)](path, input, ctx);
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
