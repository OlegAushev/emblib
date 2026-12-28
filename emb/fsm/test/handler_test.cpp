#include <emb/fsm/state_machine.hpp>

namespace {
using namespace emb::fsm;

struct fallback {};
struct partial {};
struct hidden {};
struct bad {};
struct wrong_reference {};
struct converted {};
struct mutable_only {};
struct other {};

using next = transition<struct root>;
struct convertible {
  operator next() const;
};

struct root {
  using child_states = emb::typelist<struct group, struct idle>;
  using initial_state = idle;
  next react(fallback const&);
  next react(bad const&);
  next react(wrong_reference const&);
  next react(converted const&);
  next react(mutable_only&);
};
struct group {
  using parent_state = root;
  using child_states = emb::typelist<struct busy>;
  using initial_state = busy;
  void react(hidden const&);
  next react(partial const&);
  next react(this auto const&, fallback const&);
};
struct busy {
  using parent_state = group;
  next react(hidden const&);
  void react(bad const&);
  next& react(wrong_reference const&);
  convertible react(converted const&);
};
struct idle {
  using parent_state = root;
  next react(hidden const&);
};

using machine = state_machine<root>;
using storage = machine::state_type;

template<typename Input, typename Path = storage>
concept processable = requires(Path& p, Input const& input) {
  machine::process<Input>(p, input);
};

static_assert(handles_input<group, fallback> && !handles_input<busy, fallback>);
static_assert(processable<fallback> && !processable<fallback, node<root>>);
static_assert(!processable<partial> && !processable<other>);
static_assert(handles_input<busy, hidden> && !handles_input<group, hidden>);
static_assert(!processable<hidden> && !processable<bad>);
static_assert(!processable<wrong_reference> && !processable<converted>);
static_assert(!handles_input<busy, converted> && !handles_input<busy, bad>);
static_assert(!handles_input<root, mutable_only> && !processable<mutable_only>);
static_assert(!handles_input<root, fallback&>
              && !handles_input<root, fallback&&>);
static_assert(!processable<fallback&> && !processable<fallback&&>);
static_assert(!processable<mutable_only&> && !processable<mutable_only&&>);
static_assert(!handles_input<root, void> && !handles_input<other, fallback>);
static_assert(noexcept(machine::start(std::declval<storage&>())));
static_assert(noexcept(machine::process(std::declval<storage&>(), fallback{})));
static_assert(noexcept(machine::stop(std::declval<storage&>())));
static_assert(noexcept(machine::transition_to<group>()));
static_assert(noexcept(machine::propagate())
              && noexcept(machine::no_transition()));

template<typename State>
struct owner {
  using child_states = emb::typelist<State>;
  using initial_state = State;
};
struct neither {
  using parent_state = owner<neither>;
};
struct entry {
  using parent_state = owner<entry>;
  void enter(this node<entry> const&);
};
struct exit_only {
  using parent_state = owner<exit_only>;
  void leave(this auto&);
};
struct both {
  using parent_state = owner<both>;
  void enter();
  void leave() const;
};
struct bad_entry {
  using parent_state = owner<bad_entry>;
  bool enter();
};
struct bad_exit {
  using parent_state = owner<bad_exit>;
  int leave(this auto const&);
};
template<typename S>
concept startable =
    requires(path<owner<S>>& p) { state_machine<owner<S>>::start(p); };
static_assert(startable<neither>
              && startable<entry>
              && startable<exit_only>
              && startable<both>);
static_assert(!startable<bad_entry> && !startable<bad_exit>);
} // namespace
