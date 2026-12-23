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
  typename Machine::state_type path;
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
constexpr void on_event(leaf&, bad_leaf const&, auto&) {}
constexpr no_transition_t on_event(root&, bad_leaf const&, auto&)
{
  return {};
}
constexpr no_transition_t on_event(bad_leaf const&, auto&)
{
  return {};
}
constexpr propagate_t on_event(leaf&, bad_parent const&, auto&)
{
  return {};
}
constexpr int on_event(root&, bad_parent const&, auto&)
{
  return 0;
}
constexpr no_transition_t on_event(bad_parent const&, auto&)
{
  return {};
}
constexpr propagate_t on_event(root&, bad_common const&, auto&)
{
  return {};
}
constexpr void on_event(bad_common const&, auto&) {}
constexpr no_transition_t on_event(rvalue_only&&, auto&)
{
  return {};
}

constexpr no_transition_t on_notification(leaf&, bad_leaf const&, auto&)
{
  return {};
}
constexpr void on_notification(bad_leaf const&, auto&) {}
constexpr propagate_t on_notification(root&, bad_parent const&, auto&)
{
  return {};
}
constexpr void on_notification(bad_parent const&, auto&) {}
constexpr int on_notification(bad_common const&, auto&)
{
  return 0;
}
constexpr void on_notification(rvalue_only&&, auto&) {}

template<typename Machine, typename Event>
concept notifiable = requires(context<Machine>& c, Event e) {
  Machine::notify(c, std::move(e));
};
static_assert(!notifiable<flat, bad_leaf> && !notifiable<nested, bad_leaf>);
static_assert(notifiable<flat, bad_parent> && !notifiable<nested, bad_parent>);
static_assert(!notifiable<flat, bad_common> && !notifiable<nested, bad_common>);
static_assert(!notifiable<flat, rvalue_only>);

struct by_ref {};
struct by_rvalue_ref {};
struct mutable_state {};
struct mutable_context {};
struct mutable_input {};
constexpr auto& on_query(by_ref const&, auto const& c)
{
  return c;
}
constexpr auto&& on_query(by_rvalue_ref const&, auto const& c)
{
  return std::move(c);
}
constexpr bool on_query(leaf&, mutable_state const&, auto const&)
{
  return true;
}
constexpr bool on_query(mutable_context const&, context<flat>&)
{
  return true;
}
constexpr bool on_query(mutable_input&, auto const&)
{
  return true;
}
constexpr void on_query(bad_common const&, auto const&) {}
constexpr void on_query(leaf const&, bad_leaf const&, auto const&) {}
constexpr int on_query(bad_leaf const&, auto const&)
{
  return 1;
}
constexpr short on_query(root const&, bad_parent const&, auto const&)
{
  return 1;
}
constexpr int on_query(bad_parent const&, auto const&)
{
  return 1;
}

template<typename Machine, typename Request>
concept queryable =
    requires(context<Machine>& c, Request q) { Machine::query(c, q); };
static_assert(!queryable<flat, by_ref> && !queryable<nested, by_rvalue_ref>);
static_assert(!queryable<flat, mutable_state>
              && !queryable<flat, mutable_context>
              && !queryable<flat, mutable_input>);
static_assert(!queryable<flat, bad_common> && !queryable<nested, bad_leaf>);
static_assert(queryable<flat, bad_parent> && !queryable<nested, bad_parent>);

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
  fsm::state_type path;
  friend constexpr auto& state_of(owner& c)
  {
    return c.path;
  }
  friend constexpr auto const& state_of(owner const& c)
    requires ConstAccess
  {
    return c.path;
  }
  friend constexpr void on_entry(idle&, owner&)
    requires Entry
  {
  }
  friend constexpr void on_exit(idle&, owner&)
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
