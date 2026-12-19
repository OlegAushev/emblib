#include <emb/fsm/fsm.hpp>

#include <type_traits>

namespace {

struct switch_machine;
struct open {};
struct reopen {
  int width;
};
struct close {};
struct update {};
struct destroy {};
struct unknown {};

enum class position {
  open,
  closed,
  destroyed
};

struct opened {
  static constexpr auto id = position::open;
  int const width = 1;
  static constexpr void on_entry(switch_machine&);
  static constexpr void on_exit(switch_machine&);
  static constexpr auto on_event(switch_machine const&, open const&)
  {
    return std::nullopt;
  }
  static constexpr auto on_event(switch_machine const&, close const&);
};

struct closed {
  static constexpr auto id = position::closed;
  static constexpr void on_entry(switch_machine&);
  static constexpr void on_exit(switch_machine&);
  static constexpr auto on_event(switch_machine const&, open const&)
  {
    return opened{};
  }
  static constexpr auto on_event(switch_machine const&, close const&)
  {
    return std::nullopt;
  }
};

struct destroyed {
  static constexpr auto id = position::destroyed;
  static constexpr void on_entry(switch_machine&) {}
  static constexpr void on_exit(switch_machine&) {}
  static constexpr auto on_event(switch_machine const&, open const&)
  {
    return std::nullopt;
  }
  static constexpr auto on_event(switch_machine const&, close const&)
  {
    return std::nullopt;
  }
  static constexpr auto on_event(switch_machine const&, update const&)
  {
    return std::nullopt;
  }
};

using states = emb::typelist<opened, closed, destroyed>;

struct switch_machine : emb::fsm::finite_state_machine<switch_machine, states> {
  int open_entries = 0;
  int open_exits = 0;
  int last_width = 0;
  int closed_entries = 0;
  int closed_exits = 0;
  int updates = 0;

  constexpr switch_machine() : fsm_type(closed{})
  {
    start_fsm();
  }
  constexpr ~switch_machine()
  {
    stop_fsm();
  }
};

constexpr void opened::on_entry(switch_machine& s)
{
  ++s.open_entries;
}

constexpr void opened::on_exit(switch_machine& s)
{
  s.last_width = std::get<opened>(s.state()).width;
  ++s.open_exits;
}

constexpr auto opened::on_event(switch_machine const&, close const&)
{
  return switch_machine::transition_to<closed>();
}

constexpr void closed::on_entry(switch_machine& s)
{
  ++s.closed_entries;
}

constexpr void closed::on_exit(switch_machine& s)
{
  ++s.closed_exits;
}

constexpr auto on_event(switch_machine& s, update const&)
{
  ++s.updates;
  return s.no_transition();
}

constexpr auto on_event(switch_machine const&, destroy const&)
{
  return destroyed{};
}

constexpr auto on_event(switch_machine const& s, reopen const& e)
{
  return s.transition_to<opened>(e.width);
}

struct visitor {
  constexpr auto operator()(opened const&) const
  {
    return position::open;
  }
  constexpr auto operator()(closed const&) const
  {
    return position::closed;
  }
  constexpr auto operator()(destroyed const&) const
  {
    return position::destroyed;
  }
};

template<typename... S>
concept query = requires(switch_machine const& s) { s.in_state<S...>(); };

template<typename E>
concept dispatchable =
    requires(switch_machine& s, E const& e) { s.dispatch(e); };

using fsm = switch_machine::fsm_type;
static_assert(!std::is_constructible_v<fsm, closed>);
static_assert(!std::is_copy_constructible_v<fsm>);
static_assert(!std::is_move_constructible_v<fsm>);
static_assert(!std::is_copy_assignable_v<fsm>);
static_assert(!std::is_move_assignable_v<fsm>);
static_assert(!std::is_assignable_v<fsm&, opened>);

static_assert(query<opened> && query<opened, closed, destroyed>);
static_assert(!query<> && !query<unknown> && !query<opened, unknown>);
static_assert(!query<opened, opened> && !query<opened, closed, opened>);
static_assert(!dispatchable<unknown>);

template<typename State>
concept can_request = requires { switch_machine::transition_to<State>(3); };

template<typename State>
concept can_force =
    requires(switch_machine& s) { s.force_transition<State>(3); };

static_assert(can_request<opened> && can_force<opened>);
static_assert(!can_request<closed> && !can_force<closed>);

constexpr bool self_transition()
{
  switch_machine s;
  s.force_transition<opened>(2);
  s.dispatch(reopen{3});
  if (s.last_width != 2 || std::get<opened>(s.state()).width != 3) return false;
  s.force_transition<opened>(std::get<opened>(s.state()).width);
  return s.last_width == 3
      && std::get<opened>(s.state()).width == 3
      && s.open_exits == 2
      && s.open_entries == 3;
}

static_assert(self_transition());

constexpr bool transitions()
{
  switch_machine s;
  if (!s.in_state<closed>()
      || s.state_id() != position::closed
      || s.visit(visitor{}) != position::closed
      || s.closed_entries != 1)
    return false;
  s.dispatch(update{});
  s.force_transition<opened>();
  if (!s.in_state<opened>()
      || s.state_id() != position::open
      || s.visit(visitor{}) != position::open
      || s.closed_exits != 1
      || s.open_entries != 1)
    return false;

  // Consuming an event without transitioning must not repeat the actions.
  s.dispatch(open{});
  s.dispatch(update{});
  if (s.open_entries != 1 || s.open_exits != 0 || s.updates != 2) return false;
  s.dispatch(close{});
  s.dispatch(close{});
  if (!s.in_state<closed>()
      || s.open_exits != 1
      || s.closed_entries != 2
      || s.closed_exits != 1)
    return false;

  s.dispatch(open{});
  if (s.open_entries != 2 || s.closed_exits != 2) return false;
  s.dispatch(destroy{});
  s.dispatch(update{}); // the state's read-only handler wins
  return s.in_state<destroyed>()
      && s.state_id() == position::destroyed
      && s.visit(visitor{}) == position::destroyed
      && s.open_exits == 2
      && s.updates == 2;
}

constexpr bool queries()
{
  switch_machine s;
  if (!s.in_state<closed, opened>() || s.in_state<opened, destroyed>())
    return false;
  s.dispatch(open{});
  if (s.in_state<closed>() || !s.in_state<opened, destroyed>()) return false;
  s.dispatch(destroy{});
  return !s.in_state<closed, opened>()
      && s.in_state<opened, destroyed>()
      && s.in_state<opened, closed, destroyed>();
}

static_assert(transitions());
static_assert(queries());

} // namespace
