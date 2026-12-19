#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/machine.hpp>
#include <emb/fsm/hierarchy.hpp>

namespace emb::fsm {

// Exactly one leaf and its ancestors are active. Only leaves have IDs and
// appear in state_list, state(), visit() and state_id(). Every state, including
// the root, defines on_entry(Derived&) and on_exit(Derived&). Call start_fsm()
// and stop_fsm() in the derived constructor and destructor.
// Dispatch, forced transitions, startup and shutdown run to completion.
// Re-entering any of them on the same machine calls emb::panic().
template<typename Derived, typename Tree>
class hierarchical_state_machine
    : public detail::machine_base<Derived, leaf_states_t<Tree>> {
  using base = detail::machine_base<Derived, leaf_states_t<Tree>>;
  using tree_traits = detail::hierarchy<Tree>;
  using initial_state = initial_leaf_t<Tree, typename tree_traits::root>;
  using nodes = all_states_t<Tree>;
  static_assert(detail::check_actions<Derived>(nodes{}));

protected:
  using base::base;

  constexpr hierarchical_state_machine()
    requires std::default_initializable<initial_state>
      : base(initial_state{})
  {
  }

public:
  using typename base::state_list;
  using typename base::state_type;
  using fsm_type = hierarchical_state_machine;
  using next_state_type = event_result_t<Tree>;

  // Returns true if any of the named states is the leaf or one of its ancestors.
  template<typename... State>
    requires detail::state_query<nodes, State...>
  [[nodiscard]] constexpr bool in_state() const
  {
    return (contains<State>(this->state_.index()) || ...);
  }

  // Both transition functions follow initial children to a leaf before
  // finding the common ancestor. The arguments construct that leaf.
  template<listed_in<nodes> State, typename... Args>
    requires std::constructible_from<initial_leaf_t<Tree, State>, Args...>
  [[nodiscard]] static constexpr next_state_type transition_to(Args&&... args)
  {
    return next_state_type(std::in_place_type<initial_leaf_t<Tree, State>>,
                           std::forward<Args>(args)...);
  }

  template<listed_in<nodes> State, typename... Args>
    requires std::constructible_from<initial_leaf_t<Tree, State>, Args...>
  constexpr void force_transition(Args&&... args)
  {
    auto const guard = this->guard_execution();
    transition(initial_leaf_t<Tree, State>(std::forward<Args>(args)...));
  }

  [[nodiscard]] static constexpr next_state_type no_transition()
  {
    return no_transition_t{};
  }

  [[nodiscard]] static constexpr next_state_type propagate()
  {
    return propagate_t{};
  }

private:
  template<typename State>
  static constexpr bool contains(std::size_t index)
  {
    using leaves = typename tree_traits::template lookup<State>::leaves;
    constexpr auto first =
        typelist_index_v<typelist_element_t<0, leaves>, state_list>;
    return index >= first && index < first + leaves::size;
  }

  template<typename Event>
  using handler = next_state_type (*)(Derived&, Event const&);

  // Resolve absent handlers at compile time. Leaves inheriting a handler
  // share one table entry point, including the code for explicit propagation.
  // Static lambdas keep calls through the table constexpr on GCC for move-only
  // results.
  template<typename State, typename Event>
  static consteval handler<Event> handler_for()
  {
    if constexpr (std::same_as<State, void>) {
      if constexpr (detail::has_common_handler<Derived, Event const&>) {
        return [](Derived& ctx, Event const& e) static -> next_state_type {
          return on_event(ctx, e);
        };
      }
      return nullptr;
    }
    else if constexpr (detail::has_state_handler<State,
                                                 Derived,
                                                 Event const&>) {
      return [](Derived& ctx, Event const& e) static -> next_state_type {
        next_state_type result = State::on_event(ctx, e);
        constexpr auto parent = handler_for<parent_t<Tree, State>, Event>();
        if constexpr (parent != nullptr) {
          if (std::holds_alternative<propagate_t>(result))
            return parent(ctx, e);
        }
        return result;
      };
    }
    else {
      return handler_for<parent_t<Tree, State>, Event>();
    }
  }

  template<typename Event, typename... Leaves>
  static consteval bool handles_all(typelist<Leaves...>)
  {
    return ((handler_for<Leaves, Event>() != nullptr) && ...);
  }

public:
  // A missing handler or propagate() passes the same event to the parent.
  // After the root the free on_event, if present, has the last word.
  // Propagation past the last handler ends without a transition.
  template<typename Event>
    requires(detail::valid_handler_results<Derived,
                                           Event const&,
                                           next_state_type>(nodes{}))
         && (handles_all<Event>(state_list{}))
  constexpr void dispatch(Event const& event)
  {
    auto const guard = this->guard_execution();
    static constexpr auto handlers =
        []<typename... Leaves>(typelist<Leaves...>) {
          return std::array{handler_for<Leaves, Event>()...};
        }(state_list{});
    apply(handlers.at(this->state_.index())(this->get_context(), event));
  }

protected:
  constexpr void start_fsm()
  {
    auto const guard = this->guard_execution();
    enter(std::variant_npos);
  }

  constexpr void stop_fsm()
  {
    auto const guard = this->guard_execution();
    leave(std::variant_npos);
  }

private:
  // Stop just below the first ancestor containing the other leaf (the LCA).
  // Testing the parent makes a self-transition exit and re-enter just the leaf.
  template<typename State>
  constexpr void enter_path(std::size_t from)
  {
    using parent = parent_t<Tree, State>;
    if constexpr (!std::same_as<parent, void>) {
      if (!contains<parent>(from)) enter_path<parent>(from);
    }
    State::on_entry(this->get_context());
  }

  template<typename State>
  constexpr void leave_path(std::size_t to)
  {
    State::on_exit(this->get_context());
    using parent = parent_t<Tree, State>;
    if constexpr (!std::same_as<parent, void>) {
      if (!contains<parent>(to)) leave_path<parent>(to);
    }
  }

  constexpr void enter(std::size_t from)
  {
    this->visit([&]<typename S>(S const&) { enter_path<S>(from); });
  }

  constexpr void leave(std::size_t to)
  {
    this->visit([&]<typename S>(S const&) { leave_path<S>(to); });
  }

  template<typename Target>
  constexpr void transition(Target&& target)
  {
    // Visiting the paths independently avoids instantiating every pair.
    auto const from = this->state_.index();
    leave(typelist_index_v<Target, state_list>);
    this->state_.template emplace<Target>(std::move(target));
    enter(from);
  }

  constexpr void apply(next_state_type next)
  {
    std::visit(
        [&]<typename Target>(Target&& target) {
          if constexpr (listed_in<Target, state_list>) {
            transition(std::move(target));
          }
        },
        std::move(next));
  }
};

} // namespace emb::fsm

#endif
