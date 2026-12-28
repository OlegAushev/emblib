#include <emb/fsm/state_machine.hpp>

#include <string_view>

namespace {
using machine = emb::fsm::state_machine<struct root>;
using next = emb::fsm::transition<root>;
struct reset_stage {};
struct restart {};
struct advance {};
struct bubble {};

struct root {
  using child_states = emb::typelist<struct procedure, struct idle>;
  using initial_state = procedure;
  int now = 0;
  int destroyed = 0;
  constexpr next react(restart const&);
  constexpr next react(reset_stage const&);
  constexpr next react(advance const&);
};
struct procedure {
  using parent_state = root;
  using child_states = emb::typelist<struct first, struct second>;
  using initial_state = first;
  int deadline;
  int* destroyed = nullptr;
  constexpr ~procedure()
  {
    if (destroyed) ++*destroyed;
  }
  constexpr void enter(this auto& self)
  {
    self.deadline = self.root().now + 100;
    self.destroyed = &self.root().destroyed;
  }
  constexpr next react(bubble const&);
};
struct first {
  using parent_state = procedure;
  int deadline;
  constexpr void enter(this auto& self)
  {
    self.deadline = self.root().now + 10;
  }
};
struct second {
  using parent_state = procedure;
};
struct idle {
  using parent_state = root;
  constexpr next react(bubble const&);
};
constexpr next root::react(restart const&)
{
  return machine::transition_to<procedure>();
}
constexpr next root::react(reset_stage const&)
{
  return machine::transition_to<first>();
}
constexpr next root::react(advance const&)
{
  return machine::transition_to<second>();
}
constexpr next procedure::react(bubble const&)
{
  return machine::propagate();
}
constexpr next idle::react(bubble const&)
{
  return machine::no_transition();
}

// Reaching the same leaf via two different targets must not reset the
// procedure's deadline when only its first stage is requested.
static_assert([] {
  machine::state_type p;
  machine::start(p);
  auto& r = p.root();
  auto* session = p.get_if<procedure>();
  r.now = 3;
  machine::process(p, advance{});
  machine::process(p, bubble{}); // No matching ancestor.
  if (!p.is<second>() || p.get_if<procedure>() != session) return false;
  r.now = 6;
  machine::process(p, reset_stage{});
  if (p.get<first>().deadline != 16
      || p.get<procedure>().deadline != 100
      || r.destroyed != 0)
    return false;
  machine::process(p, advance{});
  r.now = 9;
  machine::process(p, restart{});
  bool ok = p.get<first>().deadline == 19
         && p.get<procedure>().deadline == 109
         && r.destroyed == 1;
  machine::stop(p);
  return ok && r.destroyed == 2;
}());

struct log {
  char chars[3]{};
  unsigned size = 0;
  constexpr log() = default;
  log(log&&) = default;
  log& operator=(log&&) = default;
};
struct append {
  constexpr append() = default;
  append(append const&) = delete;
  int calls = 0;
  template<typename S>
  constexpr log operator()(log result, emb::fsm::node<S>& s) &
  {
    ++calls;
    if constexpr (std::same_as<S, root>)
      result.chars[result.size++] = 'R';
    else if constexpr (std::same_as<S, procedure>)
      result.chars[result.size++] = 'P';
    else
      result.chars[result.size++] = 'L';
    ++s.root().now;
    return result;
  }
};
static_assert([] {
  machine::state_type p;
  machine::start(p);
  append visitor;
  auto result = p.fold_active(log{}, std::move(visitor));
  bool ok = visitor.calls == 3
         && std::string_view(result.chars, result.size) == "RPL";
  std::as_const(p).for_each_active([&](auto& s) {
    using N = std::remove_cvref_t<decltype(s)>;
    static_assert(std::same_as<decltype(s),
                               emb::fsm::node<typename N::state_type> const&>);
    ok &= s.root().now == 3;
  });
  machine::stop(p);
  return ok;
}());
} // namespace
