#include <emb/fsm/command.hpp>
#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

namespace {
using namespace emb::fsm;

struct bad_leaf {};
struct bad_parent {};
struct bad_common {};
struct rvalue_only {};
struct source {
  static constexpr bad_leaf value(auto, auto const&)
  {
    return {};
  }
};
struct channel {
  using command = bad_leaf;
  template<typename S>
  using control = typename S::control;
};
struct leaf {
  static constexpr int id = 0;
  using control = source;
};
struct root {};
using flat = finite_state_machine<emb::typelist<leaf>>;
using nested = hierarchical_state_machine<composite<root, initial<leaf>>>;

template<typename Machine>
struct context {
  typename Machine::state_storage path;
  friend constexpr auto& state_of(context& c)
  {
    return c.path;
  }
  friend constexpr auto const& state_of(context const& c)
  {
    return c.path;
  }
};

constexpr void on_entry(auto&, auto&) {}
constexpr void on_exit(auto&, auto&) {}
constexpr void on_event(auto&, leaf&, bad_leaf const&) {}
constexpr no_transition_t on_event(auto&, root&, bad_leaf const&)
{
  return {};
}
constexpr no_transition_t on_event(auto&, bad_leaf const&)
{
  return {};
}
constexpr propagate_t on_event(auto&, leaf&, bad_parent const&)
{
  return {};
}
constexpr int on_event(auto&, root&, bad_parent const&)
{
  return 0;
}
constexpr no_transition_t on_event(auto&, bad_parent const&)
{
  return {};
}
constexpr propagate_t on_event(auto&, root&, bad_common const&)
{
  return {};
}
constexpr void on_event(auto&, bad_common const&) {}
constexpr no_transition_t on_event(auto&, rvalue_only&&)
{
  return {};
}

template<typename Machine, typename Event>
concept dispatchable = requires(context<Machine>& c, Event e) {
  Machine::dispatch(c, std::move(e));
};

static_assert(!dispatchable<flat, rvalue_only>
              && !dispatchable<nested, rvalue_only>);
static_assert(!dispatchable<flat, bad_leaf> && !dispatchable<nested, bad_leaf>);
static_assert(!dispatchable<flat, bad_common>
              && !dispatchable<nested, bad_common>);
static_assert(!dispatchable<nested, bad_parent>);
static_assert(command::readable<channel, context<flat>>);
static_assert(command::readable<channel, context<nested>>);
static_assert(!command::deliverable<channel, context<flat>>);
static_assert(!command::deliverable<channel, context<nested>>);
static_assert(!command::readable<channel, int>);
static_assert(!command::deliverable<channel, int>);

namespace actions {

struct idle {
  static constexpr int id = 0;
};
using fsm = finite_state_machine<emb::typelist<idle>>;

template<bool ConstAccess, bool Entry, bool Exit>
struct owner {
  fsm::state_storage path;
  friend constexpr auto& state_of(owner& c)
  {
    return c.path;
  }
  friend constexpr auto const& state_of(owner const& c)
    requires ConstAccess
  {
    return c.path;
  }
  friend constexpr void on_entry(owner&, idle&)
    requires Entry
  {
  }
  friend constexpr void on_exit(owner&, idle&)
    requires Exit
  {
  }
};

template<typename C>
concept startable = requires(C& ctx) { fsm::start(ctx, idle{}); };

static_assert(startable<owner<true, true, true>>);
static_assert(!startable<owner<false, true, true>>);
static_assert(!startable<owner<true, false, true>>);
static_assert(!startable<owner<true, true, false>>);

} // namespace actions
} // namespace
