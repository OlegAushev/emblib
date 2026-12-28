#include <emb/fsm/state_machine.hpp>

#include <string_view>

namespace {
using emb::fsm::node;
using machine = emb::fsm::state_machine<struct root>;
using next = emb::fsm::transition<root>;
enum class target {
  warm,
  starting,
  running,
  work,
  off
};
struct input {
  target to;
  constexpr explicit input(target t) : to(t) {}
  input(input const&) = delete;
};

struct root {
  using child_states = emb::typelist<struct off, struct running>;
  using initial_state = off;
  char trace[16]{};
  unsigned size = 0;
  int starts = 0;
  input const* seen = nullptr;

  constexpr void add(char c)
  {
    trace[size++] = c;
  }
  constexpr std::string_view read()
  {
    return {trace, std::exchange(size, 0u)};
  }
  constexpr void enter()
  {
    add('P');
  }
  constexpr void leave()
  {
    add('p');
  }
  constexpr next react(input const&);
};
struct off {
  using parent_state = root;
  constexpr void enter(this auto& self)
  {
    self.parent().add('I');
  }
  constexpr void leave(this auto& self)
  {
    self.root().add('i');
  }
};
struct running {
  using parent_state = root;
  using child_states = emb::typelist<struct starting, struct work>;
  using initial_state = starting;
  int count;
  constexpr void enter(this node<running>& self);
  constexpr void leave(this node<running>& self);
};
struct work {
  using parent_state = running;
};
struct starting {
  using parent_state = running;
  using child_states = emb::typelist<struct warm>;
  using initial_state = warm;
  int generation = 0;
  constexpr void enter(this auto& self)
  {
    self.root().add('S');
    self.generation = ++self.root().starts;
  }
  constexpr void leave(this auto& self)
  {
    self.root().add('s');
  }
};
struct warm {
  using parent_state = starting;
  using active = node<warm>;
  int attempts;
  constexpr warm() = default;
  warm(warm&&) = delete;
  constexpr void enter(this active& self);
  constexpr void leave(this active& self);
  constexpr next react(this active& self, input const& in);
};

constexpr void running::enter(this node<running>& self)
{
  if (!self.is<warm>()) EMB_PANIC("new path missing");
  self.parent().add('R');
}
constexpr void running::leave(this node<running>& self)
{
  if (!self.is_any_of<warm, work>()) EMB_PANIC("old path missing");
  self.parent().add('r');
}
constexpr void warm::enter(this active& self)
{
  self.root().add('W');
}
constexpr void warm::leave(this active& self)
{
  self.root().add('w');
}
constexpr next warm::react(this active& self, input const& in)
{
  self.root().seen = &in;
  ++self.ancestor<running>().count;
  return machine::propagate();
}
constexpr next root::react(input const& in)
{
  if (seen && seen != &in) EMB_PANIC("input copied");
  seen = nullptr;
  switch (in.to) {
  case target::off:
    return machine::transition_to<off>();
  case target::warm:
    return machine::transition_to<warm>();
  case target::starting:
    return machine::transition_to<starting>();
  case target::running:
    return machine::transition_to<running>();
  case target::work:
    return machine::transition_to<work>();
  }
  return machine::no_transition();
}

using path = machine::state_type;
static_assert(machine::depth == 3 && !machine::is_flat && sizeof(next) == 1);
static_assert(!std::is_default_constructible_v<next>);
static_assert(!std::is_move_constructible_v<path>
              && !std::is_copy_constructible_v<path>);
static_assert(!std::is_constructible_v<node<warm>, node<starting>&>);
static_assert(!std::is_constructible_v<node<root>>);
static_assert(!std::is_move_constructible_v<node<starting>>);
static_assert(emb::fsm::handles_input<warm, input>);
static_assert(!emb::fsm::handles_input<off, input>);
static_assert(std::same_as<
              decltype(std::declval<node<warm> const&>().ancestor<running>()),
              node<running> const&>);
static_assert(std::same_as<decltype(std::declval<node<warm> const&>().parent()),
                           node<starting> const&>);
static_assert(std::same_as<decltype(std::declval<node<warm> const&>().root()),
                           node<root> const&>);
static_assert(
    std::same_as<decltype(std::declval<path const&>().root().get_if<warm>()),
                 node<warm> const*>);

constexpr bool reentry()
{
  path a, b;
  if (a.active() || a.is<root>() || a.get_if<warm>()) return false;
  machine::start(a);
  machine::start(b);
  auto& r = a.root();
  if (r.read() != "PI") return false;
  machine::process(a, input{target::running});
  if (r.read() != "iRSW") return false;
  a.get<warm>().attempts = 42;
  machine::process(a, input{target::warm});
  if (r.read() != "wW" || a.get<warm>().attempts || r.starts != 1) return false;
  machine::process(a, input{target::starting});
  if (r.read() != "wsSW" || a.get<running>().count != 2 || r.starts != 2)
    return false;
  machine::process(a, input{target::running});
  if (r.read() != "wsrRSW" || a.get<running>().count || r.starts != 3)
    return false;
  int visits = 0;
  auto result = std::as_const(a).fold_active(true, [&](bool, auto& s) {
    static_assert(std::is_const_v<std::remove_reference_t<decltype(s)>>);
    ++visits;
    return &s.root() != &r;
  });
  if (visits != 4 || result || !b.is<off>()) return false;
  machine::process(a, input{target::work});
  if (r.read() != "ws" || !a.is<work>()) return false;
  machine::stop(a);
  if (r.read() != "rp" || a.active()) return false;
  machine::start(a);
  machine::stop(a);
  machine::stop(b);
  return r.read() == "PIip" && r.starts == 3 && b.root().read() == "PIip";
}
static_assert(reentry());
} // namespace
