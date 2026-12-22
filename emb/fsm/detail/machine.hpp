#pragma once

#if __cplusplus >= 202300

#include <emb/meta/typelist.hpp>
#include <emb/panic.hpp>

#include <array>
#include <concepts>
#include <type_traits>
#include <utility>
#include <variant>

namespace emb::fsm {

template<typename Derived, typename StateList>
class finite_state_machine;

template<typename Derived, typename Tree>
class hierarchical_state_machine;

namespace detail {

template<typename State, typename Context>
concept entry_action = requires(Context& ctx) {
  { State::on_entry(ctx) } -> std::same_as<void>;
};

template<typename State, typename Context>
concept exit_action = requires(Context& ctx) {
  { State::on_exit(ctx) } -> std::same_as<void>;
};

// Check each state separately so the diagnostic names the offending state.
template<typename State, typename Context>
consteval bool check_state_actions()
{
  static_assert(entry_action<State, Context>,
                "every state must define static void on_entry(context&)");
  static_assert(exit_action<State, Context>,
                "every state must define static void on_exit(context&)");
  return true;
}

template<typename Context, typename... States>
consteval bool check_actions(typelist<States...>)
{
  return (check_state_actions<States, Context>() && ...);
}

template<typename State>
concept state_with_id = requires {
  State::id;
  requires std::integral<std::remove_cv_t<decltype(State::id)>>
               || std::is_enum_v<std::remove_cv_t<decltype(State::id)>>;
  requires requires {
    std::integral_constant<decltype(State::id), State::id>{};
  };
};

template<typename... States>
consteval bool are_ids_unique()
{
  if constexpr (sizeof...(States) <= 1) {
    return true;
  }
  else {
    constexpr std::array ids = {States::id...};
    for (auto i = 0uz; i < ids.size(); ++i) {
      for (auto j = i + 1; j < ids.size(); ++j) {
        if (ids[i] == ids[j]) {
          return false;
        }
      }
    }
    return true;
  }
}

template<typename... States>
consteval bool check_state_ids()
{
  static_assert(sizeof...(States) > 0, "at least one state is required");
  static_assert(
      (state_with_id<States> && ...),
      "every leaf must declare a static integral or enum constant id");
  if constexpr (sizeof...(States) > 0 && (state_with_id<States> && ...)) {
    using first = typelist_element_t<0, typelist<States...>>;
    using id_type = std::remove_cv_t<decltype(first::id)>;
    constexpr bool same_type =
        (std::same_as<id_type, std::remove_cv_t<decltype(States::id)>> && ...);
    static_assert(same_type, "all State::id values must have the same type");
    if constexpr (same_type) {
      static_assert(are_ids_unique<States...>(),
                    "State::id values must be unique");
    }
  }
  return true;
}

// Only an absent overload permits fallback. A callable overload with a bad
// result must reject dispatch, even if another handler could take the event.
template<typename State, typename Context, typename Event>
concept has_state_handler = requires(Context& ctx, Event&& event) {
  State::on_event(ctx, std::forward<Event>(event));
};

template<typename Context, typename Event>
concept has_common_handler = requires(Context& ctx, Event&& event) {
  on_event(ctx, std::forward<Event>(event));
};

template<typename State, typename Context, typename Event, typename Result>
concept valid_state_result = requires(Context& ctx, Event&& event) {
  {
    State::on_event(ctx, std::forward<Event>(event))
  } -> std::convertible_to<Result>;
};

template<typename Context, typename Event, typename Result>
concept valid_common_result = requires(Context& ctx, Event&& event) {
  { on_event(ctx, std::forward<Event>(event)) } -> std::convertible_to<Result>;
};

template<typename Context, typename Event, typename Result, typename... States>
consteval bool valid_handler_results(typelist<States...>)
{
  return (!has_common_handler<Context, Event>
          || valid_common_result<Context, Event, Result>)
      && ((!has_state_handler<States, Context, Event>
           || valid_state_result<States, Context, Event, Result>)
          && ...);
}

template<typename List, typename... States>
concept state_query = sizeof...(States) > 0
                   && (listed_in<States, List> && ...)
                   && duplicate_free_typelist<typelist<States...>>;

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

// Both machines store and expose just the active leaf. In particular, a
// visitor and a command channel see exactly the types in state_list.
template<typename Derived, typename StateList>
class machine_base {
  static_assert(typelist_specialization<StateList>,
                "the state list must be emb::typelist<States...>");
};

template<typename Derived, typename... States>
class machine_base<Derived, typelist<States...>> {
  static_assert(check_state_ids<States...>());
  static_assert((std::is_move_constructible_v<States> && ...),
                "every leaf must be move-constructible");
public:
  using state_list = typelist<States...>;
  using context_type = Derived;
  using state_type = std::variant<States...>;
protected:
  template<listed_in<state_list> State>
  constexpr explicit machine_base(State&& initial_state)
      : state_(std::in_place_type<State>, std::forward<State>(initial_state))
  {
  }

  constexpr context_type& get_context()
  {
    return static_cast<context_type&>(*this);
  }

  constexpr execution_guard guard_execution() noexcept
  {
    return execution_guard(executing_);
  }
public:
  machine_base(machine_base const&) = delete;
  machine_base& operator=(machine_base const&) = delete;
  machine_base(machine_base&&) = delete;
  machine_base& operator=(machine_base&&) = delete;

  [[nodiscard]] constexpr state_type const& state() const
  {
    return state_;
  }

  template<typename Visitor>
  constexpr decltype(auto) visit(Visitor&& visitor) const
  {
    return std::visit(std::forward<Visitor>(visitor), state_);
  }

  [[nodiscard]] constexpr auto state_id() const
  {
    return visit([]<typename S>(S const&) { return S::id; });
  }
private:
  // A derived context must not bypass exit and entry by replacing the leaf.
  template<typename, typename>
  friend class ::emb::fsm::finite_state_machine;
  template<typename, typename>
  friend class ::emb::fsm::hierarchical_state_machine;

  state_type state_;
  bool executing_ = false;
};

} // namespace detail
} // namespace emb::fsm

#endif
