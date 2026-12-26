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

// Use the same ADL call for validation and execution. Only the context
// policy can pass mutable state and context references to react.
struct context_policy {
  template<typename... Args>
  static constexpr auto invoke(Args&... args) -> decltype(react(args...))
  {
    return react(args...);
  }
};

struct functional_policy {
  template<typename... Args>
  static constexpr auto invoke(Args const&... args) -> decltype(react(args...))
  {
    return react(args...);
  }
};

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
template<typename Layout,
         typename Policy = context_policy,
         typename Leaves = typename Layout::leaves>
class machine;

template<typename Layout, typename Policy, typename... Leaves>
class machine<Layout, Policy, typelist<Leaves...>> {
  using nodes = typename Layout::states;
  static constexpr bool functional = std::same_as<Policy, functional_policy>;
public:
  machine() = delete;
  using state_list = typelist<Leaves...>;
  using next_state_type = typename Layout::result;
  using state_type = storage<machine, Layout, state_list, functional>;

private:
  template<typename Output>
  struct output_reaction {
    next_state_type transition;
    Output output;
  };

public:
  // reaction<void> is exactly the transition variant. Otherwise process
  // returns the last handler's output after applying the transition.
  template<typename Output>
    requires std::same_as<Output, void>
              || (std::is_object_v<Output>
                  && std::is_move_constructible_v<Output>)
  using reaction = std::conditional_t<std::same_as<Output, void>,
                                      next_state_type,
                                      output_reaction<Output>>;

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
  template<typename Owner>
  static consteval bool valid_owner()
  {
    if constexpr (functional)
      return std::same_as<Owner, state_type>;
    else if constexpr (context_for<Owner, state_type>)
      return check_actions<Owner>(nodes{});
    else
      return false;
  }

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
  struct handler_traits<output_reaction<Output>> {
    using type = output_reaction<Output>;
    using output_type = Output;
    static constexpr bool valid = true;

    static constexpr auto const& transition(type const& r)
    {
      return r.transition;
    }
  };

  // Context is empty for a functional machine. Its tables and path operations
  // take no context argument, and neither action flags nor hooks are inspected.
  template<typename... Context>
  struct execution {
    template<typename Leaf>
    static constexpr void leave_path_from(state_type& path,
                                          std::size_t to,
                                          Context&... ctx)
    {
      // Every exit action can still inspect the entire old path.
      if constexpr (!functional) {
        walk<Leaf, false>(to, [&]<typename S> {
          if constexpr (exit_action_is<S, true>)
            leave(path.template get<S>(), ctx...);
        });
      }
      walk<Leaf, false>(to, [&]<typename S> {
        path.template slot<S>().template emplace<0>();
      });
    }

    static constexpr void leave_path(state_type& path,
                                     std::size_t to,
                                     Context&... ctx)
    {
      if constexpr (functional && !Layout::hierarchical) {
        // No ancestors or exit actions. On a transition, emplacing the new
        // leaf destroys the old one. Only stop needs to clear the slot here.
        if (to == 0) path.leaf_.template emplace<0>();
      }
      else {
        // Separate source and target selection avoids instantiating all pairs.
        static constexpr std::array exits{&leave_path_from<Leaves>...};
        exits[path.leaf_.index() - 1](path, to, ctx...);
      }
    }

    template<typename Leaf, typename... Args>
    static constexpr void enter_path(state_type& path,
                                     std::size_t from,
                                     Context&... ctx,
                                     Args&&... args)
    {
      // Construct the entire new path before the first entry action.
      walk<Leaf, true>(from, [&]<typename S> {
        if constexpr (std::same_as<S, Leaf>)
          path.leaf_.template emplace<S>(std::forward<Args>(args)...);
        else
          path.template slot<S>().template emplace<S>();
      });
      if constexpr (!functional) {
        walk<Leaf, true>(from, [&]<typename S> {
          if constexpr (entry_action_is<S, true>)
            enter(path.template get<S>(), ctx...);
        });
      }
    }

    static constexpr void apply(state_type& path,
                                next_state_type&& next,
                                Context&... ctx)
    {
      std::visit(
          [&]<typename Target>(Target&& target) {
            if constexpr (listed_in<Target, state_list>) {
              auto const from = path.leaf_.index();
              leave_path(path,
                         1 + typelist_index_v<Target, state_list>,
                         ctx...);
              enter_path<Target>(path, from, ctx..., std::move(target));
            }
          },
          std::move(next));
    }

    template<typename Input, typename... State>
    using handler_return_t =
        decltype(Policy::invoke(std::declval<State&>()...,
                                std::declval<Input const&>(),
                                std::declval<Context&>()...));

    template<typename Input, typename... State>
    static constexpr bool has_handler =
        requires { typename handler_return_t<Input, State...>; };

    // State is empty for the common handler. The table points directly to the
    // nearest handler, so leaves that inherit one share the same entry point.
    template<typename Input, typename... State>
    struct handler {
      using traits = handler_traits<handler_return_t<Input, State...>>;
      using R = typename traits::type;

      static constexpr R invoke(state_type& path,
                                Input const& input,
                                Context&... ctx)
      {
        if constexpr (Layout::hierarchical && sizeof...(State) != 0) {
          using parent = typename Layout::template parent<State...>;
          using up = decltype(handler_for<parent, Input>());
          if constexpr (!std::is_void_v<up>) {
            R r = Policy::invoke(path.template get<State>()..., input, ctx...);
            if (std::holds_alternative<propagate_t>(traits::transition(r)))
              return up::invoke(path, input, ctx...);
            return r;
          }
        }
        return Policy::invoke(path.template get<State>()..., input, ctx...);
      }
    };

    // Deduce void for an unhandled path so coverage checks do not depend on
    // function addresses under sanitizer instrumentation.
    template<typename State, typename Input>
    static consteval auto handler_for()
    {
      if constexpr (std::same_as<State, void>) {
        if constexpr (has_handler<Input>) return handler<Input>{};
      }
      else if constexpr (has_handler<Input, State>)
        return handler<Input, State>{};
      else
        return handler_for<typename Layout::template parent<State>, Input>();
    }

    template<typename State, typename Input>
    using handler_t = decltype(handler_for<State, Input>());

    template<typename Input>
    using output_t = typename handler_t<typelist_element_t<0, state_list>,
                                        Input>::traits::output_type;

    template<typename Input, typename... State>
    static consteval bool valid_handler()
    {
      if constexpr (!has_handler<Input, State...>)
        return true;
      else {
        using traits = typename handler<Input, State...>::traits;
        return traits::valid
            && std::same_as<output_t<Input>, typename traits::output_type>;
      }
    }

    // Even a hidden parent or common handler must agree with the first path.
    template<typename Input, typename... States>
    static consteval bool accepts(typelist<States...>)
    {
      if constexpr ((std::is_void_v<handler_t<Leaves, Input>> || ...))
        return false;
      else
        return valid_handler<Input>()
            && (valid_handler<Input, States>() && ...);
    }

    template<typename Leaf, typename... Args>
    static constexpr void start(state_type& path,
                                Context&... ctx,
                                Args&&... args)
    {
      execution_guard guard(path.executing_);
      if (path.active()) EMB_PANIC("fsm: already active");
      enter_path<Leaf>(path, 0, ctx..., std::forward<Args>(args)...);
    }

    static constexpr void stop(state_type& path, Context&... ctx)
    {
      execution_guard guard(path.executing_);
      if (!path.active()) EMB_PANIC("fsm: stop while inactive");
      leave_path(path, 0, ctx...);
    }

    template<typename Input>
    static constexpr output_t<Input> process(state_type& path,
                                             Input const& input,
                                             Context&... ctx)
    {
      execution_guard guard(path.executing_);
      if (!path.active()) EMB_PANIC("fsm: process while inactive");
      static constexpr std::array handlers{
          &handler_t<Leaves, Input>::invoke...};
      auto const handle = handlers[path.leaf_.index() - 1];
      using Output = output_t<Input>;
      if constexpr (std::is_void_v<Output>)
        apply(path, handle(path, input, ctx...), ctx...);
      else {
        auto r = handle(path, input, ctx...);
        apply(path, std::move(r.transition), ctx...);
        return Output(std::move(r.output));
      }
    }
  };

public:
  template<listed_in<state_list> Leaf, typename Owner, typename... Args>
    requires(valid_owner<Owner>()) && std::constructible_from<Leaf, Args...>
  static constexpr void start(Owner& owner, Args&&... args)
  {
    if constexpr (functional)
      execution<>::template start<Leaf>(owner, std::forward<Args>(args)...);
    else
      execution<Owner>::template start<Leaf>(state_of(owner),
                                             owner,
                                             std::forward<Args>(args)...);
  }

  template<typename Owner, typename State>
    requires(valid_owner<Owner>())
         && listed_in<std::remove_cvref_t<State>, state_list>
         && std::constructible_from<std::remove_cvref_t<State>, State>
  static constexpr void start(Owner& owner, State&& state)
  {
    start<std::remove_cvref_t<State>>(owner, std::forward<State>(state));
  }

  template<typename Owner>
    requires(valid_owner<Owner>())
         && Layout::hierarchical
         && std::default_initializable<typename Layout::initial_state>
  static constexpr void start(Owner& owner)
  {
    start<typename Layout::initial_state>(owner);
  }

  template<typename Owner>
    requires(valid_owner<Owner>())
  static constexpr void stop(Owner& owner)
  {
    if constexpr (functional)
      execution<>::stop(owner);
    else
      execution<Owner>::stop(state_of(owner), owner);
  }

  template<typename Context, typename Input>
    requires(!functional)
         && (valid_owner<Context>())
         && (execution<Context>::template accepts<Input>(nodes{}))
  static constexpr auto process(Context& ctx, Input const& input) ->
      typename execution<Context>::template output_t<Input>
  {
    return execution<Context>::process(state_of(ctx), input, ctx);
  }

  template<typename Input>
    requires functional && (execution<>::template accepts<Input>(nodes{}))
  static constexpr auto process(state_type& state, Input const& input) ->
      typename execution<>::template output_t<Input>
  {
    return execution<>::process(state, input);
  }
};

} // namespace detail
} // namespace emb::fsm

#endif
