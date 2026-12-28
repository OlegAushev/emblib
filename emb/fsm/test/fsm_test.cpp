#include <emb/fsm/fsm.hpp>

namespace {

using machine = emb::fsm::state_machine<struct door>;
using next = emb::fsm::transition<door>;
struct open {
  int width;
};
struct close {};
struct tick {};
struct ignore {};

struct door {
  using child_states = emb::typelist<struct opened, struct closed>;
  using initial_state = closed;
  int width;
  int ticks = 0;
  int exits = 0;
  constexpr explicit door(int initial) : width(initial) {}
  door(door&&) = delete;
  constexpr next react(open const&);
  constexpr next react(close const&);
  constexpr next react(tick const&);
  constexpr next react(ignore const&);
};
struct opened {
  using parent_state = door;
  int width;
  int count = 0;
  constexpr void enter(this auto& self)
  {
    self.width = self.parent().width;
  }
  constexpr void leave(this auto& self)
  {
    ++self.root().exits;
  }
  constexpr next react(tick const&);
  constexpr next react(this auto const& self, ignore const&);
};
struct closed {
  using parent_state = door;
  constexpr next react(close const&);
};

constexpr next door::react(open const& cmd)
{
  width = cmd.width;
  return machine::transition_to<opened>();
}
constexpr next door::react(close const&)
{
  return machine::transition_to<closed>();
}
constexpr next door::react(tick const&)
{
  ++ticks;
  return machine::propagate(); // End of the path.
}
constexpr next door::react(ignore const&)
{
  return machine::propagate();
}
constexpr next closed::react(close const&)
{
  return machine::no_transition();
}
constexpr next opened::react(tick const&)
{
  ++count;
  return machine::propagate();
}
constexpr next opened::react(this auto const& self, ignore const&)
{
  return self.count ? machine::no_transition() : machine::propagate();
}

using path = machine::state_type;
static_assert(machine::is_flat && machine::depth == 1);
static_assert(!std::default_initializable<machine>);
static_assert(!std::is_assignable_v<path&, path&&>);
static_assert(std::same_as<machine::state_list, emb::typelist<opened, closed>>);
static_assert([] {
  path p{3};
  machine::start(p);
  if (!p.is<closed>() || p.root().width != 3) return false;
  machine::process(p, close{});
  machine::process(p, tick{});
  machine::process(p, open{42});
  auto& s = p.get<opened>();
  if (s.width != 42 || &s.parent() != &p.root()) return false;
  machine::process(p, tick{});
  machine::process(p, ignore{});
  if (s.count != 1 || p.root().ticks != 2) return false;
  machine::process(p, open{7});
  if (p.get<opened>().count || p.get<opened>().width != 7) return false;
  machine::process(p, close{});
  bool ok = p.root().exits == 2 && p.is<closed>();
  machine::stop(p);
  return ok && !p.active() && !p.root().is<closed>();
}());
} // namespace
