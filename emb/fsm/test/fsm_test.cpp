#include <emb/fsm/fsm.hpp>

#include <concepts>
#include <utility>

namespace {

struct open {};
struct reopen {
  int width;
};
struct close {};
struct tick {};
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
  static constexpr bool has_entry_action = false;
  static constexpr bool has_exit_action = false;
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
  int ticks = 0;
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

constexpr void enter(opened&, context& c)
{
  ++c.open_entries;
}
constexpr void leave(opened& s, context& c)
{
  c.last_width = s.width;
  ++c.open_exits;
}
constexpr void enter(closed&, context& c)
{
  ++c.closed_entries;
}
constexpr void leave(closed&, context& c)
{
  ++c.closed_exits;
}

constexpr result react(opened& s, open const&, context&)
{
  ++s.count;
  return {};
}
constexpr auto react(opened&, close const&, context const&)
{
  return fsm::transition_to<closed>();
}
constexpr auto react(closed&, open const&, context const&)
{
  return opened{};
}
constexpr result react(closed&, close const&, context const&)
{
  return {};
}
constexpr result react(destroyed&, open const&, context const&)
{
  return {};
}
constexpr result react(destroyed&, close const&, context const&)
{
  return {};
}
constexpr result react(destroyed&, tick const&, context const&)
{
  return {};
}
constexpr auto react(tick const&, context& c)
{
  ++c.ticks;
  return fsm::no_transition();
}
constexpr auto react(destroy const&, context const&)
{
  return destroyed{};
}
constexpr auto react(reopen const& e, context const&)
{
  return fsm::transition_to<opened>(e.width);
}

template<typename... S>
concept query = requires(storage const& s) { s.is_any_of<S...>(); };
template<typename S>
concept single = requires(storage const& s) {
  s.is<S>();
  s.get<S>();
  s.get_if<S>();
};
template<typename Input>
concept processable =
    requires(context& c, Input const& input) { fsm::process(c, input); };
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
static_assert(!processable<unknown>);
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
  fsm::process(c, tick{});
  fsm::process(c, open{});
  if (!path.is_any_of<opened, destroyed>()
      || path.try_id() != position::open
      || c.closed_exits != 1
      || c.open_entries != 1)
    return false;
  fsm::process(c, open{});
  fsm::process(c, tick{});
  if (path.get<opened>().count != 1
      || c.open_entries != 1
      || c.open_exits != 0
      || c.ticks != 2)
    return false;
  fsm::process(c, close{});
  fsm::process(c, close{});
  if (c.open_exits != 1 || c.closed_entries != 2 || c.closed_exits != 1)
    return false;
  fsm::process(c, open{});
  fsm::process(c, destroy{});
  fsm::process(c, tick{}); // The read-only state handler wins.
  if (c.ticks != 2 || c.open_exits != 2 || !path.is<destroyed>()) return false;
  fsm::stop(c);
  return !path.active() && !path.try_id() && !path.get_if<destroyed>();
}

constexpr bool self_transition()
{
  context c;
  auto& path = state_of(c);
  fsm::start<opened>(c, 2);
  fsm::process(c, open{});
  fsm::process(c, reopen{3});
  if (c.last_width != 2 || path.get<opened>().count != 0) return false;
  fsm::process(c, reopen{path.get<opened>().width});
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

constexpr bool active_leaf()
{
  context c;
  fsm::start(c, opened{});
  auto& path = state_of(c);
  int calls = 0;
  path.for_each_active([&](auto& s) {
    ++calls;
    if constexpr (std::same_as<decltype(s), opened&>) ++s.count;
  });
  if (calls != 1 || path.get<opened>().count != 1) return false;
  fsm::process(c, close{});
  std::as_const(path).for_each_active([&](auto& s) {
    if constexpr (std::same_as<decltype(s), closed const&>) ++calls;
  });
  fsm::stop(c);
  return calls == 2;
}

static_assert(active_leaf());

constexpr bool fold_leaf()
{
  context c;
  fsm::start(c, opened{});
  auto& path = state_of(c);
  auto count = path.fold_active(7, [](int n, auto& s) {
    if constexpr (std::same_as<decltype(s), opened&>) ++s.count;
    return n + 1;
  });
  if (count != 8 || path.get<opened>().count != 1) return false;
  fsm::process(c, close{});
  auto matches = std::as_const(path).fold_active(0, [](int, auto& s) {
    return std::same_as<decltype(s), closed const&>;
  });
  static_assert(std::same_as<decltype(matches), int>);
  fsm::stop(c);
  return matches == 1;
}

static_assert(fold_leaf());

} // namespace
