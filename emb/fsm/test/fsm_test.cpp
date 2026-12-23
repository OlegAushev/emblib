#include <emb/fsm/fsm.hpp>

namespace {

struct open {};
struct reopen {
  int width;
};
struct close {};
struct update {};
struct width {
  int scale = 1;
};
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
  int count = 0;
};
struct closed {
  static constexpr auto id = position::closed;
};
struct destroyed {
  static constexpr auto id = position::destroyed;
};

using fsm =
    emb::fsm::finite_state_machine<emb::typelist<opened, closed, destroyed>>;
using result = fsm::next_state_type;
using storage = fsm::state_type;

struct context {
  int open_entries = 0;
  int open_exits = 0;
  int last_width = 0;
  int closed_entries = 0;
  int closed_exits = 0;
  int updates = 0;
private:
  storage path;
  friend constexpr storage& state_of(context& c)
  {
    return c.path;
  }
  friend constexpr storage const& state_of(context const& c)
  {
    return c.path;
  }
};

constexpr void on_entry(opened&, context& c)
{
  ++c.open_entries;
}
constexpr void on_exit(opened& s, context& c)
{
  c.last_width = s.width;
  ++c.open_exits;
}
constexpr void on_entry(closed&, context& c)
{
  ++c.closed_entries;
}
constexpr void on_exit(closed&, context& c)
{
  ++c.closed_exits;
}
constexpr void on_entry(destroyed&, context&) {}
constexpr void on_exit(destroyed&, context&) {}

constexpr result on_event(opened& s, open const&, context&)
{
  ++s.count;
  return {};
}
constexpr auto on_event(opened&, close const&, context const&)
{
  return fsm::transition_to<closed>();
}
constexpr auto on_event(closed&, open const&, context const&)
{
  return opened{};
}
constexpr result on_event(closed&, close const&, context const&)
{
  return {};
}
constexpr result on_event(destroyed&, open const&, context const&)
{
  return {};
}
constexpr result on_event(destroyed&, close const&, context const&)
{
  return {};
}
constexpr result on_event(destroyed&, update const&, context const&)
{
  return {};
}
constexpr auto on_event(update const&, context& c)
{
  ++c.updates;
  return fsm::no_transition();
}
constexpr auto on_event(destroy const&, context const&)
{
  return destroyed{};
}
constexpr auto on_event(reopen const& e, context const&)
{
  return fsm::transition_to<opened>(e.width);
}

constexpr void on_notification(opened& s, update const&, context&)
{
  ++s.count;
}
constexpr void on_notification(update const&, context& c)
{
  ++c.updates;
}

constexpr int on_query(opened const& s, width const& q, context const&)
{
  return s.width * q.scale;
}
constexpr int on_query(width const&, context const&)
{
  return 0;
}

template<typename... S>
concept query = requires(storage const& s) { s.is_any_of<S...>(); };
template<typename S>
concept single = requires(storage const& s) {
  s.is<S>();
  s.get<S>();
  s.get_if<S>();
};
template<typename E>
concept dispatchable =
    requires(context& c, E const& e) { fsm::dispatch(c, e); };
template<typename S>
concept with_width = requires { fsm::transition_to<S>(3); };

static_assert(!std::is_default_constructible_v<fsm>);
static_assert(!std::is_copy_constructible_v<storage>);
static_assert(!std::is_move_constructible_v<storage>);
static_assert(!std::is_copy_assignable_v<storage>);
static_assert(!std::is_move_assignable_v<storage>);
static_assert(!std::is_assignable_v<storage&, opened>);
static_assert(single<opened> && !single<unknown>);
static_assert(query<opened, closed, destroyed> && !query<opened>);
static_assert(!query<>
              && !query<opened, unknown>
              && !query<opened, closed, opened>);
static_assert(!dispatchable<unknown>);
static_assert(with_width<opened> && !with_width<closed>);
static_assert(
    std::same_as<decltype(std::declval<storage const&>().get<opened>()),
                 opened const&>);

constexpr bool transitions()
{
  context c;
  auto& path = state_of(c);
  if (path.active()
      || path.try_id()
      || path.get_if<closed>()
      || path.is_any_of<opened, closed>())
    return false;
  fsm::start(c, closed{});
  if (!path.is<closed>()
      || path.id() != position::closed
      || c.closed_entries != 1)
    return false;
  fsm::dispatch(c, update{});
  fsm::dispatch(c, open{});
  if (!path.is_any_of<opened, destroyed>()
      || path.try_id() != position::open
      || c.closed_exits != 1
      || c.open_entries != 1)
    return false;
  fsm::dispatch(c, open{});
  fsm::dispatch(c, update{});
  if (path.get<opened>().count != 1
      || c.open_entries != 1
      || c.open_exits != 0
      || c.updates != 2)
    return false;
  fsm::dispatch(c, close{});
  fsm::dispatch(c, close{});
  if (c.open_exits != 1 || c.closed_entries != 2 || c.closed_exits != 1)
    return false;
  fsm::dispatch(c, open{});
  fsm::dispatch(c, destroy{});
  fsm::dispatch(c, update{}); // The read-only state handler wins.
  if (c.updates != 2 || c.open_exits != 2 || !path.is<destroyed>())
    return false;
  fsm::stop(c);
  return !path.active() && !path.try_id() && !path.get_if<destroyed>();
}

constexpr bool self_transition()
{
  context c;
  auto& path = state_of(c);
  fsm::start<opened>(c, 2);
  fsm::dispatch(c, open{});
  fsm::dispatch(c, reopen{3});
  if (c.last_width != 2 || path.get<opened>().count != 0) return false;
  fsm::dispatch(c, reopen{path.get<opened>().width});
  auto const id = path.visit([](auto const& s) { return s.id; });
  if (id != position::open
      || path.get_if<opened>()->width != 3
      || c.last_width != 3
      || c.open_exits != 2
      || c.open_entries != 3)
    return false;
  fsm::stop(c);
  return c.open_exits == 3;
}

static_assert(transitions());
static_assert(self_transition());

constexpr bool notifications()
{
  context c;
  fsm::start(c, closed{});
  fsm::notify(c, update{});
  if (c.updates != 1 || !state_of(c).is<closed>()) return false;
  fsm::dispatch(c, open{});
  fsm::notify(c, update{});
  fsm::dispatch(c, update{}); // Same input, independent handlers.
  if (c.updates != 2
      || state_of(c).get<opened>().count != 1
      || c.open_entries != 1
      || c.open_exits != 0)
    return false;
  fsm::stop(c);
  return true;
}

static_assert(notifications());

constexpr bool queries()
{
  context c;
  auto const& view = c;
  fsm::start(c, closed{});
  if (fsm::query(view, width{}) != 0) return false;
  fsm::dispatch(c, reopen{3});
  auto const previous = fsm::query(view, width{2});
  fsm::dispatch(c, close{});
  if (previous != 6 || fsm::query(view, width{}) != 0) return false;
  fsm::stop(c);
  return true;
}

static_assert(queries());

} // namespace
