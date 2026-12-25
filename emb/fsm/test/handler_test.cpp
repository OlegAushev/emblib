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
struct entry_only : idle {
  static constexpr bool has_entry_action = true;
  static constexpr bool has_exit_action = false;
};
struct exit_only : idle {
  static constexpr bool has_entry_action = false;
};
struct wrong_flag : idle {
  static constexpr int has_exit_action = 0;
};
struct mutable_flag : idle {
  static inline bool has_entry_action = true;
};
struct wrong_result : idle {};

constexpr int on_entry(wrong_result&, auto&)
{
  return 0;
}

template<typename State>
using fsm = finite_state_machine<emb::typelist<State>>;

template<typename State, bool Entry, bool Exit, bool ConstAccess = true>
struct owner {
  typename fsm<State>::state_type path;
  friend constexpr auto& state_of(owner& c)
  {
    return c.path;
  }
  friend constexpr auto const& state_of(owner const& c)
    requires ConstAccess
  {
    return c.path;
  }
  friend constexpr void on_entry(State&, owner&)
    requires Entry
  {
  }
  friend constexpr void on_exit(State&, owner&)
    requires Exit
  {
  }
};

template<typename State, bool Entry, bool Exit, bool ConstAccess = true>
concept startable = requires(owner<State, Entry, Exit, ConstAccess>& ctx) {
  fsm<State>::start(ctx, State{});
};

static_assert(startable<idle, true, true>);
static_assert(!startable<idle, true, true, false>);
static_assert(!startable<idle, false, true>);
static_assert(!startable<idle, true, false>);
static_assert(startable<entry_only, true, false>);
static_assert(!startable<entry_only, false, false>);
static_assert(!startable<entry_only, true, true>);
static_assert(startable<exit_only, false, true>);
static_assert(!startable<exit_only, false, false>);
static_assert(!startable<exit_only, true, true>);
static_assert(!startable<wrong_flag, true, false>);
static_assert(!startable<mutable_flag, true, true>);
static_assert(!startable<wrong_result, false, true>);

} // namespace actions
} // namespace
