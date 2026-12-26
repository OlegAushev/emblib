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

constexpr void enter(auto&, auto& c)
{
  ++c.entries;
}
constexpr void leave(auto&, auto& c)
{
  ++c.exits;
}

struct start {
  int ticks;
};
struct tick {};
struct stop {};

template<typename M>
constexpr auto react(start const& e, context<M>&) ->
    typename M::template reaction<bool>
{
  if (e.ticks <= 0) return {{}, false};
  return {.transition = running{e.ticks}, .output = true};
}

template<typename M>
constexpr auto react(idle const&, tick const&, context<M> const&) ->
    typename M::template reaction<int>
{
  return {{}, 0};
}

template<typename M>
constexpr auto react(running& s, tick const&, context<M>&) ->
    typename M::template reaction<int>
{
  if (--s.remaining == 0) return {idle{}, 0};
  return {M::no_transition(), s.remaining};
}

constexpr idle react(running&, stop const&, auto&)
{
  return {};
}
constexpr no_transition_t react(stop const&, auto&)
{
  return {};
}

template<typename M>
constexpr bool replies()
{
  context<M> c;
  static_assert(std::same_as<decltype(M::process(c, start{1})), bool>);
  static_assert(std::same_as<decltype(M::process(c, tick{})), int>);
  static_assert(std::same_as<decltype(M::process(c, stop{})), void>);
  M::start(c, idle{});
  auto const entries = c.entries;
  if (M::process(c, start{0}) || c.entries != entries || c.exits != 0)
    return false;
  if (M::process(c, tick{}) != 0) return false;
  if (!M::process(c, start{2}) || !c.path.template is<running>()) return false;
  if (M::process(c, tick{}) != 1 || c.entries != entries + 1 || c.exits != 1)
    return false;
  if (M::process(c, tick{}) != 0 || !c.path.template is<idle>()) return false;
  M::stop(c);
  return c.entries == entries + 2 && c.exits == c.entries;
}

static_assert(replies<flat>());
static_assert(replies<nested>());

// The same machine and input can have a different output in another context.
struct other_context : context<flat> {};

constexpr flat::reaction<int> react(start const& e, other_context&)
{
  return {{}, e.ticks};
}

static_assert(std::same_as<
              decltype(flat::process(std::declval<other_context&>(), start{})),
              int>);

// Neither default construction nor assignment is available. The last move
// observes whether process has already entered the target state.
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

constexpr reply react(idle&, request const& e, context<nested>& c)
{
  if (e == request::leaf) return {{}, {c.entries, 1}};
  return {nested::propagate(), {c.entries, 1}};
}
constexpr reply react(root&, request const& e, context<nested>& c)
{
  if (e == request::parent) return {{}, {c.entries, 2}};
  return {nested::propagate(), {c.entries, 2}};
}
constexpr reply react(request const&, context<nested>& c)
{
  return {running{3}, {c.entries, 3}};
}
constexpr reply react(root&, bubble const&, context<nested>& c)
{
  return {nested::propagate(), {c.entries, 4}};
}

constexpr bool propagation()
{
  context<nested> c;
  nested::start(c);
  if (nested::process(c, request::leaf).source != 1) return false;
  if (nested::process(c, request::parent).source != 2) return false;
  if (!c.path.is<idle>() || c.entries != 2) return false;
  auto r = nested::process(c, request::common);
  if (r.source != 3 || r.observed != 3 || !c.path.is<running>()) return false;
  // No common handler: the last output survives propagation past the root.
  if (nested::process(c, bubble{}).source != 4 || c.exits != 1) return false;
  nested::stop(c);
  return true;
}

static_assert(propagation());

struct mixed {};
struct mismatch {};
struct hidden_common {};
struct hidden_parent {};
struct partial {};

constexpr flat::reaction<int> react(idle&, mixed const&, context<flat>&)
{
  return {{}, 1};
}
constexpr flat::next_state_type react(running&, mixed const&, context<flat>&)
{
  return {};
}
constexpr flat::reaction<int> react(idle&, mismatch const&, context<flat>&)
{
  return {{}, 1};
}
constexpr flat::reaction<long> react(running&, mismatch const&, context<flat>&)
{
  return {{}, 2};
}
constexpr flat::reaction<int> react(auto&, hidden_common const&, context<flat>&)
{
  return {{}, 1};
}
constexpr idle react(hidden_common const&, context<flat>&)
{
  return {};
}
constexpr nested::reaction<int> react(auto&,
                                      hidden_parent const&,
                                      context<nested>&)
{
  return {{}, 1};
}
constexpr nested::reaction<bool> react(root&,
                                       hidden_parent const&,
                                       context<nested>&)
{
  return {{}, true};
}
constexpr nested::reaction<int> react(idle&, partial const&, context<nested>&)
{
  return {{}, 1};
}

template<typename M, typename Input>
concept processable =
    requires(context<M>& c, Input input) { M::process(c, input); };

static_assert(!processable<flat, mixed>);
static_assert(!processable<flat, mismatch>);
static_assert(!processable<flat, hidden_common>);
static_assert(!processable<nested, hidden_parent>);
static_assert(!processable<nested, partial>);

} // namespace
