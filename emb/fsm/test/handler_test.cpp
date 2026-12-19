#include <emb/fsm/command.hpp>
#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

#include <utility>

namespace {

using namespace emb::fsm;

struct flat;
struct nested;
struct bad_leaf {};
struct bad_parent {};
struct bad_common {};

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
  static constexpr void on_entry(auto&) {}
  static constexpr void on_exit(auto&) {}
  static void on_event(flat&, bad_leaf&&) {}
  static void on_event(nested&, bad_leaf const&) {}
  static constexpr propagate_t on_event(nested&, bad_parent const&)
  {
    return {};
  }
};

struct root {
  static constexpr void on_entry(nested&) {}
  static constexpr void on_exit(nested&) {}
  static constexpr no_transition_t on_event(nested&, bad_leaf const&)
  {
    return {};
  }
  static constexpr int on_event(nested&, bad_parent const&)
  {
    return 0;
  }
  static constexpr propagate_t on_event(nested&, bad_common const&)
  {
    return {};
  }
};

struct flat : finite_state_machine<flat, emb::typelist<leaf>> {
  constexpr flat() : fsm_type(leaf{}) {}
};

struct nested
    : hierarchical_state_machine<nested, composite<root, initial<leaf>>> {};

constexpr auto on_event(flat&, bad_leaf const&)
{
  return std::nullopt;
}

constexpr auto on_event(nested&, bad_parent const&)
{
  return no_transition_t{};
}

constexpr void on_event(auto&, bad_common const&) {}

template<typename Machine, typename Event>
concept dispatchable =
    requires(Machine& m, Event&& e) { m.dispatch(std::forward<Event>(e)); };

// Neither a common handler nor a parent can mask a broken leaf handler.
static_assert(dispatchable<flat, bad_leaf const&>); // only the free overload
static_assert(!dispatchable<flat, bad_leaf>);
static_assert(!dispatchable<flat, bad_common>);
static_assert(!dispatchable<nested, bad_leaf>);
static_assert(command::readable<channel, flat>);
static_assert(command::readable<channel, nested>);
static_assert(!command::deliverable<channel, flat>);
static_assert(!command::deliverable<channel, nested>);

// A handler reachable only through propagate() must also have a valid result.
static_assert(!dispatchable<nested, bad_parent>);
static_assert(!dispatchable<nested, bad_common>);

} // namespace
