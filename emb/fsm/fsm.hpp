#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/machine.hpp>

#include <optional>

namespace emb::fsm {

// Each state declares an id and both on_entry(Derived&) and on_exit(Derived&).
// Call start_fsm() and stop_fsm() in the derived constructor and destructor.
// The current state handles each event for which it declares an overload.
// Otherwise the machine calls the free on_event found by argument-dependent
// lookup. An empty result consumes the event without leaving the state.
// Dispatch, forced transitions, startup and shutdown run to completion.
// Re-entering any of them on the same machine calls emb::panic().
template<typename Derived, typename StateList>
class finite_state_machine : public detail::machine_base<Derived, StateList> {};

template<typename Derived, typename... States>
class finite_state_machine<Derived, typelist<States...>>
    : public detail::machine_base<Derived, typelist<States...>> {
  using base = detail::machine_base<Derived, typelist<States...>>;
  static_assert(detail::check_actions<Derived>(typelist<States...>{}));
protected:
  using base::base;
public:
  using typename base::state_list;
  using typename base::state_type;
  using fsm_type = finite_state_machine;
  using next_state_type = std::optional<state_type>;

  template<typename Event>
    requires(detail::valid_handler_results<Derived, Event, next_state_type>(
                state_list{}))
         && (detail::has_common_handler<Derived, Event>
             || (detail::has_state_handler<States, Derived, Event> && ...))
  constexpr void dispatch(Event&& event)
  {
    auto const guard = this->guard_execution();
    auto& ctx = this->get_context();
    auto next = this->visit([&]<typename S>(S const&) -> next_state_type {
      if constexpr (detail::has_state_handler<S, Derived, Event>) {
        return S::on_event(ctx, std::forward<Event>(event));
      }
      else {
        return on_event(ctx, std::forward<Event>(event));
      }
    });
    if (next) {
      leave();
      std::visit(
          [this]<typename State>(State&& target) {
            this->state_.template emplace<State>(std::move(target));
          },
          std::move(*next));
      enter();
    }
  }

  template<listed_in<state_list> State, typename... Args>
    requires std::constructible_from<State, Args...>
  constexpr void force_transition(Args&&... args)
  {
    auto const guard = this->guard_execution();
    leave();
    // The arguments may refer to the leaf that emplace() destroys.
    this->state_.template emplace<State>(State(std::forward<Args>(args)...));
    enter();
  }

  template<listed_in<state_list> State, typename... Args>
    requires std::constructible_from<State, Args...>
  [[nodiscard]] static constexpr next_state_type transition_to(Args&&... args)
  {
    return next_state_type(std::in_place,
                           std::in_place_type<State>,
                           std::forward<Args>(args)...);
  }

  [[nodiscard]] static constexpr next_state_type no_transition()
  {
    return std::nullopt;
  }

  template<typename... State>
    requires detail::state_query<state_list, State...>
  [[nodiscard]] constexpr bool in_state() const
  {
    return (std::holds_alternative<State>(this->state_) || ...);
  }
protected:
  constexpr void start_fsm()
  {
    auto const guard = this->guard_execution();
    enter();
  }

  constexpr void stop_fsm()
  {
    auto const guard = this->guard_execution();
    leave();
  }
private:
  constexpr void enter()
  {
    this->visit(
        [this]<typename S>(S const&) { S::on_entry(this->get_context()); });
  }

  constexpr void leave()
  {
    this->visit(
        [this]<typename S>(S const&) { S::on_exit(this->get_context()); });
  }
};

} // namespace emb::fsm

#endif
