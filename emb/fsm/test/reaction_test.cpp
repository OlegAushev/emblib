#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

#include <concepts>
#include <utility>

namespace {

using namespace emb::fsm;

struct idle {
  static constexpr int id = 0;
};
struct running {
  static constexpr int id = 1;
  int remaining;
};
struct root {};
using flat = finite_state_machine<emb::typelist<idle, running>>;
using nested =
    hierarchical_state_machine<composite<root, initial<idle>, running>>;

template<typename Machine>
struct context {
  typename Machine::state_type path;
  int entries = 0;
  int exits = 0;

  friend constexpr auto& state_of(context& c)
  {
    return c.path;
  }
  friend constexpr auto const& state_of(context const& c)
  {
    return c.path;
  }
};

constexpr void on_entry(auto&, auto& c)
{
  ++c.entries;
}
constexpr void on_exit(auto&, auto& c)
{
  ++c.exits;
}

struct start {
  int ticks;
};
struct tick {};
struct stop {};

template<typename M>
constexpr auto on_event(start const& e, context<M>&) ->
    typename M::template reaction<bool>
{
  if (e.ticks <= 0) return {{}, false};
  return {.transition = running{e.ticks}, .output = true};
}

template<typename M>
constexpr auto on_event(idle const&, tick const&, context<M> const&) ->
    typename M::template reaction<int>
{
  return {{}, 0};
}

template<typename M>
constexpr auto on_event(running& s, tick const&, context<M>&) ->
    typename M::template reaction<int>
{
  if (--s.remaining == 0) return {idle{}, 0};
  return {M::no_transition(), s.remaining};
}

constexpr idle on_event(running&, stop const&, auto&)
{
  return {};
}
constexpr no_transition_t on_event(stop const&, auto&)
{
  return {};
}

template<typename M>
constexpr bool replies()
{
  context<M> c;
  static_assert(std::same_as<decltype(M::dispatch(c, start{1})), bool>);
  static_assert(std::same_as<decltype(M::dispatch(c, tick{})), int>);
  static_assert(std::same_as<decltype(M::dispatch(c, stop{})), void>);
  M::start(c, idle{});
  auto const entries = c.entries;
  if (M::dispatch(c, start{0}) || c.entries != entries || c.exits != 0)
    return false;
  if (M::dispatch(c, tick{}) != 0) return false;
  if (!M::dispatch(c, start{2}) || !c.path.template is<running>()) return false;
  if (M::dispatch(c, tick{}) != 1 || c.entries != entries + 1 || c.exits != 1)
    return false;
  if (M::dispatch(c, tick{}) != 0 || !c.path.template is<idle>()) return false;
  M::stop(c);
  return c.entries == entries + 2 && c.exits == c.entries;
}

static_assert(replies<flat>());
static_assert(replies<nested>());

// The same machine and event can have a different output in another context.
struct other_context : context<flat> {};

constexpr flat::reaction<int> on_event(start const& e, other_context&)
{
  return {{}, e.ticks};
}

static_assert(std::same_as<
              decltype(flat::dispatch(std::declval<other_context&>(), start{})),
              int>);

// Neither default construction nor assignment is available. The last move
// observes whether dispatch has already entered the target state.
struct receipt {
  int const& entries;
  int observed;
  int const source;
  constexpr receipt(int const& n, int s) : entries(n), observed(n), source(s) {}
  constexpr explicit receipt(receipt&& r) : receipt(r.entries, r.source) {}
};

enum class request {
  leaf,
  parent,
  common
};
struct bubble {};
using reply = nested::reaction<receipt>;

constexpr reply on_event(idle&, request const& e, context<nested>& c)
{
  if (e == request::leaf) return {{}, {c.entries, 1}};
  return {nested::propagate(), {c.entries, 1}};
}
constexpr reply on_event(root&, request const& e, context<nested>& c)
{
  if (e == request::parent) return {{}, {c.entries, 2}};
  return {nested::propagate(), {c.entries, 2}};
}
constexpr reply on_event(request const&, context<nested>& c)
{
  return {running{3}, {c.entries, 3}};
}
constexpr reply on_event(root&, bubble const&, context<nested>& c)
{
  return {nested::propagate(), {c.entries, 4}};
}

constexpr bool propagation()
{
  context<nested> c;
  nested::start(c);
  if (nested::dispatch(c, request::leaf).source != 1) return false;
  if (nested::dispatch(c, request::parent).source != 2) return false;
  if (!c.path.is<idle>() || c.entries != 2) return false;
  auto r = nested::dispatch(c, request::common);
  if (r.source != 3 || r.observed != 3 || !c.path.is<running>()) return false;
  // No common handler: the last output survives propagation past the root.
  if (nested::dispatch(c, bubble{}).source != 4 || c.exits != 1) return false;
  nested::stop(c);
  return true;
}

static_assert(propagation());

struct mixed {};
struct mismatch {};
struct hidden_common {};
struct hidden_parent {};
struct partial {};

constexpr flat::reaction<int> on_event(idle&, mixed const&, context<flat>&)
{
  return {{}, 1};
}
constexpr flat::next_state_type on_event(running&, mixed const&, context<flat>&)
{
  return {};
}
constexpr flat::reaction<int> on_event(idle&, mismatch const&, context<flat>&)
{
  return {{}, 1};
}
constexpr flat::reaction<long> on_event(running&,
                                        mismatch const&,
                                        context<flat>&)
{
  return {{}, 2};
}
constexpr flat::reaction<int> on_event(auto&,
                                       hidden_common const&,
                                       context<flat>&)
{
  return {{}, 1};
}
constexpr idle on_event(hidden_common const&, context<flat>&)
{
  return {};
}
constexpr nested::reaction<int> on_event(auto&,
                                         hidden_parent const&,
                                         context<nested>&)
{
  return {{}, 1};
}
constexpr nested::reaction<bool> on_event(root&,
                                          hidden_parent const&,
                                          context<nested>&)
{
  return {{}, true};
}
constexpr nested::reaction<int> on_event(idle&,
                                         partial const&,
                                         context<nested>&)
{
  return {{}, 1};
}

template<typename M, typename E>
concept dispatchable = requires(context<M>& c, E e) { M::dispatch(c, e); };

static_assert(!dispatchable<flat, mixed>);
static_assert(!dispatchable<flat, mismatch>);
static_assert(!dispatchable<flat, hidden_common>);
static_assert(!dispatchable<nested, hidden_parent>);
static_assert(!dispatchable<nested, partial>);

} // namespace
