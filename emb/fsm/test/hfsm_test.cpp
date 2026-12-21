#include <emb/fsm/command.hpp>
#include <emb/fsm/hfsm.hpp>

#include <string_view>
#include <type_traits>

namespace {

using namespace emb::fsm;

struct machine;
struct root;
struct idle;
struct running;
struct starting;
struct warm;
struct ready;
struct active;

using tree =
    composite<root,
              initial<idle>,
              composite<running,
                        active,
                        initial<composite<starting, ready, initial<warm>>>>>;
using result = event_result_t<tree>;

struct run {};
struct restart {};
struct advance {};
struct cancel {
  bool enabled;
};
struct partial {};
struct bubble {};
struct unknown {};

struct command_source {
  template<typename Channel>
  static constexpr run value(Channel, machine const&)
  {
    return {};
  }
};

struct channel {
  using command = run;
  template<typename S>
  using control = typename S::source;
};

struct log {
  char entries[32]{};
  std::size_t size = 0;

  constexpr void add(char c)
  {
    entries[size++] = c;
  }
  constexpr std::string_view read()
  {
    return {entries, std::exchange(size, 0)};
  }
};

template<char Enter, char Exit>
struct actions {
  static constexpr void on_entry(machine&);
  static constexpr void on_exit(machine&);
};

struct root : actions<'P', 'p'> {
  static constexpr result on_event(machine const&, run const&);
  static constexpr result on_event(machine const&, restart const&);
  static constexpr result on_event(machine&, cancel const&);
  static constexpr propagate_t on_event(machine&, bubble const&);
};

struct running : actions<'R', 'r'> {
  running() = delete; // A transition to running constructs warm instead.
  static constexpr no_transition_t on_event(machine&, run const&)
  {
    return {};
  }
  static constexpr result on_event(machine&, cancel const&);
  static constexpr no_transition_t on_event(machine&, partial const&)
  {
    return {};
  }
};

struct starting : actions<'S', 's'> {};

template<int Id, char Enter, char Exit>
struct leaf : actions<Enter, Exit> {
  static constexpr int id = Id;
  using source = command_source;
};

struct idle : leaf<0, 'I', 'i'> {
  static constexpr result on_event(machine&, advance const&);
};

struct warm : leaf<1, 'W', 'w'> {
  static constexpr result on_event(machine&, advance const&);
  static constexpr result on_event(machine&, cancel const&);
};

struct ready : leaf<2, 'D', 'd'> {
  static constexpr result on_event(machine&, advance const&);
};

struct active : leaf<3, 'A', 'a'> {
  int const power;
  constexpr explicit active(int p) : power(p) {}
  explicit active(active&&) = default;
  static constexpr result on_event(machine&, run const&);
  static constexpr result on_event(machine const&, restart const&);
};

struct machine : hierarchical_state_machine<machine, tree> {
  log& trace;
  constexpr explicit machine(log& l) : trace(l)
  {
    start_fsm();
  }
  constexpr machine(log& l, active a) : fsm_type(std::move(a)), trace(l)
  {
    start_fsm();
  }
  constexpr ~machine()
  {
    stop_fsm();
  }
};

template<char Enter, char Exit>
constexpr void actions<Enter, Exit>::on_entry(machine& m)
{
  m.trace.add(Enter);
}

template<char Enter, char Exit>
constexpr void actions<Enter, Exit>::on_exit(machine& m)
{
  m.trace.add(Exit);
}

constexpr result root::on_event(machine const&, run const&)
{
  return machine::transition_to<running>();
}

constexpr result root::on_event(machine const&, restart const&)
{
  return machine::transition_to<root>();
}

constexpr result active::on_event(machine const&, restart const&)
{
  return machine::transition_to<running>();
}

constexpr result idle::on_event(machine&, advance const&)
{
  return ready{};
}

constexpr result warm::on_event(machine&, advance const&)
{
  return ready{};
}

constexpr result ready::on_event(machine&, advance const&)
{
  return machine::transition_to<active>(42);
}

constexpr result active::on_event(machine& m, run const&)
{
  return m.transition_to<active>(std::get<active>(m.state()).power + 1);
}

constexpr result warm::on_event(machine& m, cancel const& e)
{
  m.trace.add('1');
  return e.enabled ? m.propagate() : m.no_transition();
}

constexpr result running::on_event(machine& m, cancel const&)
{
  m.trace.add('2');
  return propagate_t{};
}

constexpr result root::on_event(machine& m, cancel const&)
{
  m.trace.add('3');
  return m.propagate();
}

constexpr propagate_t root::on_event(machine& m, bubble const&)
{
  m.trace.add('B');
  return {};
}

constexpr result on_event(machine& m, cancel const&)
{
  m.trace.add('4');
  return idle{};
}

constexpr result on_event(machine const&, advance const&)
{
  return {};
}

using fsm = machine::fsm_type;
static_assert(!std::is_default_constructible_v<fsm>);
static_assert(!std::is_constructible_v<fsm, active>);
static_assert(!std::is_copy_constructible_v<fsm>);
static_assert(!std::is_move_constructible_v<fsm>);
static_assert(!std::is_copy_assignable_v<fsm>);
static_assert(!std::is_move_assignable_v<fsm>);
static_assert(!std::is_assignable_v<fsm&, active>);

static_assert(std::same_as<machine::state_list,
                           emb::typelist<idle, active, ready, warm>>);
static_assert(std::same_as<parent_t<tree, root>, void>);
static_assert(std::same_as<parent_t<tree, warm>, starting>);
static_assert(std::same_as<initial_leaf_t<tree, running>, warm>);
static_assert(std::same_as<initial_leaf_t<tree, active>, active>);
static_assert(command::deliverable<channel, machine>);

template<typename... S>
concept query = requires(machine const& m) { m.in_state<S...>(); };

template<typename E>
concept dispatchable = requires(machine& m, E const& e) { m.dispatch(e); };

static_assert(query<idle, starting, root>);
static_assert(!query<> && !query<running, running> && !query<warm, unknown>);
static_assert(!dispatchable<unknown> && !dispatchable<partial>);

template<typename State, typename... Args>
concept can_request =
    requires(Args... args) { machine::transition_to<State>(args...); };

static_assert(can_request<active, int> && !can_request<active>);
static_assert(can_request<running> && !can_request<running, int>);

constexpr bool paths()
{
  log l;
  {
    machine m(l);
    if (l.read() != "PI" || m.state_id() != 0) return false;
    command::deliver<channel>(m);
    if (l.read() != "iRSW" || m.state_id() != 1) return false;
    if (!m.in_state<root>()
        || !m.in_state<running>()
        || !m.in_state<starting, idle>()
        || !m.in_state<warm>()
        || m.in_state<ready, active>())
      return false;
    m.dispatch(run{}); // consumed by running
    m.dispatch(advance{});
    if (l.read() != "wD" || !m.in_state<ready>()) return false;
    m.dispatch(advance{});
    if (l.read() != "dsA" || std::get<active>(m.state()).power != 42)
      return false;
    command::deliver<channel>(m);
    if (l.read() != "aA" || std::get<active>(m.state()).power != 43)
      return false;
    m.dispatch(restart{}); // active targets its ancestor running
    if (l.read() != "aSW") return false;
    m.dispatch(restart{}); // warm inherits the root's restart
    if (l.read() != "wsrI") return false;
    m.dispatch(advance{});
    if (l.read() != "iRSD") return false;
  }
  return l.read() == "dsrp";
}

constexpr bool propagation()
{
  log l;
  machine m(l);
  m.dispatch(run{});
  l.read();
  m.dispatch(cancel{false});
  if (l.read() != "1" || !m.in_state<warm>()) return false;
  m.dispatch(bubble{}); // propagate past the root without a common handler
  if (l.read() != "B" || !m.in_state<warm>()) return false;
  m.dispatch(cancel{true});
  return l.read() == "1234wsrI" && m.in_state<idle>();
}

static_assert(paths());
static_assert(propagation());

// Starting directly in a non-initial leaf enters its ancestors and makes
// their handlers available without entering the default branch.
constexpr bool explicit_start()
{
  log l;
  machine m(l, active{7});
  if (l.read() != "PRA" || std::get<active>(m.state()).power != 7) return false;
  m.dispatch(advance{});    // common handler, read-only context
  m.dispatch(cancel{true}); // inherited handler, mutable context
  return l.read() == "234arI" && m.in_state<idle>();
}

static_assert(explicit_start());

} // namespace
