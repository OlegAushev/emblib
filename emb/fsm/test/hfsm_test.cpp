#include <emb/fsm/command.hpp>
#include <emb/fsm/hfsm.hpp>

#include <string_view>
#include <type_traits>
#include <utility>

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
  static constexpr char entry = Enter;
  static constexpr char exit = Exit;
};

struct root : actions<'P', 'p'> {};

struct running : actions<'R', 'r'> {
  constexpr running() = default;
  running(running&&) = delete;
  int count = 0;
};

struct starting : actions<'S', 's'> {};

template<int Id, char Enter, char Exit>
struct leaf : actions<Enter, Exit> {
  static constexpr int id = Id;
  using source = command_source;
};

struct idle : leaf<0, 'I', 'i'> {};
struct warm : leaf<1, 'W', 'w'> {};
struct ready : leaf<2, 'D', 'd'> {};

struct active : leaf<3, 'A', 'a'> {
  int const power;
  constexpr explicit active(int p) : power(p) {}
  explicit active(active&&) = default;
};

using fsm = hierarchical_state_machine<tree>;
struct machine {
  log& trace;
  fsm::state_type path{};
  friend constexpr auto& state_of(machine& m)
  {
    return m.path;
  }
  friend constexpr auto const& state_of(machine const& m)
  {
    return m.path;
  }
};

template<typename S>
constexpr void on_entry(S&, machine& m)
{
  m.trace.add(S::entry);
}

template<typename S>
constexpr void on_exit(S&, machine& m)
{
  m.trace.add(S::exit);
}

constexpr result on_event(root&, run const&, machine const&)
{
  return fsm::transition_to<running>();
}

constexpr result on_event(root&, restart const&, machine const&)
{
  return fsm::transition_to<root>();
}

constexpr no_transition_t on_event(running& s, run const&, machine&)
{
  ++s.count;
  return {};
}

constexpr no_transition_t on_event(running&, partial const&, machine&)
{
  return {};
}

constexpr result on_event(active&, restart const&, machine const&)
{
  return fsm::transition_to<running>();
}

constexpr result on_event(idle&, advance const&, machine&)
{
  return ready{};
}

constexpr result on_event(warm&, advance const&, machine&)
{
  return ready{};
}

constexpr result on_event(ready&, advance const&, machine&)
{
  return fsm::transition_to<active>(42);
}

constexpr result on_event(active& s, run const&, machine&)
{
  return fsm::transition_to<active>(s.power + 1);
}

constexpr result on_event(warm&, cancel const& e, machine& m)
{
  m.trace.add('1');
  return e.enabled ? fsm::propagate() : fsm::no_transition();
}

constexpr result on_event(running&, cancel const&, machine& m)
{
  m.trace.add('2');
  return propagate_t{};
}

constexpr result on_event(root&, cancel const&, machine& m)
{
  m.trace.add('3');
  return fsm::propagate();
}

constexpr propagate_t on_event(root&, bubble const&, machine& m)
{
  m.trace.add('B');
  return {};
}

constexpr result on_event(cancel const&, machine& m)
{
  m.trace.add('4');
  return idle{};
}

constexpr result on_event(advance const&, machine const&)
{
  return {};
}

static_assert(!std::is_default_constructible_v<fsm>);
static_assert(!std::is_constructible_v<fsm, active>);
static_assert(!std::is_copy_constructible_v<fsm::state_type>);
static_assert(!std::is_move_constructible_v<fsm::state_type>);
static_assert(!std::is_copy_assignable_v<fsm::state_type>);
static_assert(!std::is_move_assignable_v<fsm::state_type>);
static_assert(!std::is_assignable_v<fsm::state_type&, active>);

static_assert(
    std::same_as<fsm::state_list, emb::typelist<idle, active, ready, warm>>);
static_assert(std::same_as<parent_t<tree, root>, void>);
static_assert(std::same_as<parent_t<tree, warm>, starting>);
static_assert(std::same_as<initial_leaf_t<tree, running>, warm>);
static_assert(std::same_as<initial_leaf_t<tree, active>, active>);
static_assert(command::deliverable<channel, machine>);

template<typename... S>
concept query = requires(machine const& m) { m.path.is_any_of<S...>(); };

template<typename E>
concept dispatchable =
    requires(machine& m, E const& e) { fsm::dispatch(m, e); };

static_assert(query<idle, starting, root>);
static_assert(!query<> && !query<running, running> && !query<warm, unknown>);
static_assert(!dispatchable<unknown> && !dispatchable<partial>);

template<typename State, typename... Args>
concept can_request =
    requires(Args... args) { fsm::transition_to<State>(args...); };

static_assert(can_request<active, int> && !can_request<active>);
static_assert(can_request<running> && !can_request<running, int>);

constexpr bool paths()
{
  log l;
  {
    machine m{l};
    fsm::start(m);
    if (l.read() != "PI" || m.path.id() != 0) return false;
    command::deliver<channel>(m);
    if (l.read() != "iRSW" || m.path.id() != 1) return false;
    if (!m.path.is<root>()
        || !m.path.is<running>()
        || !m.path.is_any_of<starting, idle>()
        || !m.path.is<warm>()
        || m.path.is_any_of<ready, active>())
      return false;
    auto* session = m.path.get_if<running>();
    fsm::dispatch(m, run{}); // consumed by running
    fsm::dispatch(m, advance{});
    if (l.read() != "wD" || !m.path.is<ready>()) return false;
    fsm::dispatch(m, advance{});
    if (l.read() != "dsA" || m.path.get<active>().power != 42) return false;
    command::deliver<channel>(m);
    if (l.read() != "aA" || m.path.get<active>().power != 43) return false;
    fsm::dispatch(m, restart{}); // active targets its ancestor running
    if (session != m.path.get_if<running>() || session->count != 1)
      return false;
    if (l.read() != "aSW") return false;
    fsm::dispatch(m, restart{}); // warm inherits the root's restart
    if (l.read() != "wsrI") return false;
    if (m.path.get_if<running>()) return false;
    fsm::dispatch(m, advance{});
    if (m.path.get<running>().count != 0) return false;
    if (l.read() != "iRSD") return false;
    fsm::stop(m);
    if (m.path.active() || m.path.is<root>()) return false;
  }
  return l.read() == "dsrp";
}

constexpr bool propagation()
{
  log l;
  machine m{l};
  fsm::start(m);
  fsm::dispatch(m, run{});
  l.read();
  fsm::dispatch(m, cancel{false});
  if (l.read() != "1" || !m.path.is<warm>()) return false;
  fsm::dispatch(m,
                bubble{}); // propagate past the root without a common handler
  if (l.read() != "B" || !m.path.is<warm>()) return false;
  fsm::dispatch(m, cancel{true});
  if (l.read() != "1234wsrI" || !m.path.is<idle>()) return false;
  fsm::stop(m);
  return true;
}

static_assert(paths());
static_assert(propagation());

struct inspector {
  log visited;
  constexpr inspector() = default;
  inspector(inspector const&) = delete;

  template<typename S>
  constexpr void operator()(S& s) &
  {
    static_assert(!std::is_const_v<S>);
    visited.add(S::entry);
    if constexpr (std::same_as<S, running>) ++s.count;
  }
};

constexpr bool active_path()
{
  log l;
  machine m{l};
  inspector inspect;
  fsm::start(m);
  m.path.for_each_active(inspect);
  if (inspect.visited.read() != "PI") return false;
  fsm::dispatch(m, run{});
  m.path.for_each_active(inspect);
  if (inspect.visited.read() != "PRSW" || m.path.get<running>().count != 1)
    return false;
  fsm::dispatch(m, advance{});
  std::as_const(m.path).for_each_active([&]<typename S>(S&) {
    static_assert(std::is_const_v<S>);
    inspect.visited.add(S::entry);
  });
  if (inspect.visited.read() != "PRSD") return false;
  fsm::dispatch(m, advance{});
  m.path.for_each_active(std::move(inspect)); // Still called as an lvalue.
  if (inspect.visited.read() != "PRA" || m.path.get<running>().count != 2)
    return false;
  fsm::stop(m);
  return true;
}

static_assert(active_path());

struct path_log : log {
  constexpr explicit path_log(char prefix)
  {
    add(prefix);
  }
  constexpr path_log(path_log&&) = default;
  constexpr path_log& operator=(path_log&&) = default;
};

struct append_entry {
  int calls = 0;
  constexpr append_entry() = default;
  append_entry(append_entry const&) = delete;

  template<typename S>
  constexpr path_log operator()(path_log path, S& s) &
  {
    static_assert(!std::is_const_v<S>);
    ++calls;
    path.add(S::entry);
    if constexpr (std::same_as<S, running>) ++s.count;
    return path;
  }
};

constexpr bool fold_path()
{
  log l;
  machine m{l};
  fsm::start(m, warm{});
  append_entry append;
  auto path = m.path.fold_active(path_log{'>'}, std::move(append));
  if (path.read() != ">PRSW"
      || append.calls != 4
      || m.path.get<running>().count != 1)
    return false;

  // The root has no id. A false result must still reach the leaf.
  int calls = 0;
  auto const& states = m.path;
  bool all_have_id = states.fold_active(true, [&]<typename S>(bool all, S& s) {
    static_assert(std::is_const_v<S>);
    ++calls;
    return all && requires { s.id; };
  });
  fsm::stop(m);
  return !all_have_id && calls == 4;
}

static_assert(fold_path());

// Starting directly in a non-initial leaf enters its ancestors and makes
// their handlers available without entering the default branch.
constexpr bool explicit_start()
{
  log l;
  machine m{l};
  fsm::start(m, active{7});
  if (l.read() != "PRA" || m.path.get<active>().power != 7) return false;
  fsm::dispatch(m, advance{});    // common handler, read-only context
  fsm::dispatch(m, cancel{true}); // inherited handler, mutable context
  if (l.read() != "234arI" || !m.path.is<idle>()) return false;
  fsm::stop(m);
  return true;
}

static_assert(explicit_start());

namespace lifetime {

struct top {};
template<char Destruction>
struct branch {
  log* trace = nullptr;
  constexpr ~branch()
  {
    if (trace) trace->add(Destruction);
  }
};
using left = branch<'L'>;
using right = branch<'R'>;

struct child {
  static constexpr int id = 0;
  static constexpr bool has_entry_action = false;
  static constexpr bool has_exit_action = true;
  log* trace = nullptr;
  constexpr ~child()
  {
    if (trace) trace->add('D');
  }
};
struct other {
  static constexpr int id = 1;
  log* trace;
  constexpr explicit other(log& l) : trace(&l) {}
  constexpr other(other&& o) : trace(std::exchange(o.trace, nullptr)) {}
  constexpr ~other()
  {
    if (trace) trace->add('E');
  }
};
using graph = composite<top,
                        initial<composite<left, initial<child>>>,
                        composite<right, initial<other>>>;
using model = hierarchical_state_machine<graph>;
struct ctx {
  model::state_type path;
  log trace;
  friend constexpr auto& state_of(ctx& c)
  {
    return c.path;
  }
  friend constexpr auto const& state_of(ctx const& c)
  {
    return c.path;
  }
};

constexpr void on_entry(top&, ctx& c)
{
  if (c.path.id() == 0 && c.path.is<left>() && c.path.get_if<child>())
    c.trace.add('T');
}
constexpr void on_entry(left& s, ctx& c)
{
  s.trace = &c.trace;
  c.path.get<child>().trace = &c.trace;
}
constexpr void on_exit(child&, ctx& c)
{
  c.trace.add('a');
}
constexpr void on_exit(left&, ctx& c)
{
  if (c.path.get<child>().trace == &c.trace && c.path.id() == 0)
    c.trace.add('b');
}
constexpr void on_entry(right& s, ctx& c)
{
  s.trace = &c.trace;
  if (c.path.id() == 1
      && !c.path.is<left>()
      && c.path.get<other>().trace == s.trace)
    c.trace.add('c');
}
constexpr void on_entry(other&, ctx& c)
{
  c.trace.add('d');
}
constexpr void on_exit(other&, ctx& c)
{
  c.trace.add('e');
}
constexpr void on_exit(right&, ctx& c)
{
  c.trace.add('f');
}
constexpr void on_exit(top&, ctx& c)
{
  if (c.path.id() == 1 && c.path.is<right>() && c.path.is<other>())
    c.trace.add('g');
}
constexpr auto on_event(advance const&, ctx& c)
{
  return model::transition_to<right>(c.trace);
}
constexpr bool phases()
{
  ctx c;
  model::start(c);
  model::dispatch(c, advance{});
  model::stop(c);
  return c.trace.read() == "TabDLcdefgER"
      && !c.path.active()
      && !c.path.is<top>();
}
static_assert(phases());
} // namespace lifetime

} // namespace
