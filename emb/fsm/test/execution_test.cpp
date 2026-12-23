#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

namespace {

using namespace emb::fsm;
enum class operation {
  dispatch,
  notify,
  query,
  start,
  stop,
  visit
};
struct tick {
  constexpr tick() = default;
  tick(tick const&) = delete;
};
struct root {};
struct leaf {
  static constexpr int id = 1;
};

using flat = finite_state_machine<emb::typelist<leaf>>;
using nested = hierarchical_state_machine<composite<root, initial<leaf>>>;

template<typename M>
struct context {
  typename M::state_type path;
  struct probe {
    context* observer = nullptr;
  };
  context* target = nullptr;
  operation inner{};
  int trigger = 1;
  int calls = 0;

  friend constexpr auto& state_of(context& c)
  {
    return c.path;
  }
  friend constexpr auto const& state_of(context const& c)
  {
    return c.path;
  }

  constexpr void invoke(operation op)
  {
    switch (op) {
    case operation::dispatch:
      M::dispatch(*this, tick{});
      break;
    case operation::notify:
      M::notify(*this, tick{});
      break;
    case operation::query:
      (void)M::query(*this, probe{this});
      break;
    case operation::start:
      M::start(*this, leaf{});
      break;
    case operation::stop:
      M::stop(*this);
      break;
    case operation::visit:
      path.visit([this](leaf const&) { callback(); });
      break;
    }
  }

  constexpr void callback()
  {
    // Nested inspections must leave the enclosing operation guarded.
    auto const id = path.visit([](auto const& s) { return s.id; });
    if (path.template is<leaf>() && id == M::query(*this, probe{})) ++calls;
    // Only attempt one nested call. Without a guard it would finish normally.
    if (target && calls == trigger) target->invoke(inner);
  }

  friend constexpr void on_entry(root&, context&) {}
  friend constexpr void on_exit(root&, context&) {}
  friend constexpr void on_entry(leaf&, context& c)
  {
    c.callback();
  }
  friend constexpr void on_exit(leaf&, context& c)
  {
    c.callback();
  }
  friend constexpr auto on_event(leaf&, tick const&, context& c)
  {
    c.callback();
    return M::template transition_to<leaf>();
  }
  friend constexpr void on_notification(leaf&, tick const&, context& c)
  {
    c.callback();
  }
  friend constexpr int on_query(leaf const& s, probe const& p, context const&)
  {
    // A callback can hold a mutable alias even though the context is const.
    if (p.observer) p.observer->callback();
    return s.id;
  }
};

template<typename M, bool Active, operation Outer, operation Inner, int Trigger>
constexpr bool run()
{
  context<M> c;
  if constexpr (Active) c.invoke(operation::start);
  c.calls = 0;
  c.target = &c;
  c.inner = Inner;
  c.trigger = Trigger;
  c.invoke(Outer);
  return true;
}

// Reaching EMB_PANIC prevents constant evaluation, including with NDEBUG.
template<typename M,
         bool Active,
         operation Outer,
         operation Inner = operation::dispatch,
         int Trigger = 0>
concept allowed = requires {
  typename std::bool_constant<run<M, Active, Outer, Inner, Trigger>()>;
};

template<typename M, operation Outer, int Trigger = 1>
constexpr bool guarded =
    !allowed<M, Outer != operation::start, Outer, operation::dispatch, Trigger>
    && !allowed<M, Outer != operation::start, Outer, operation::notify, Trigger>
    && !allowed<M, Outer != operation::start, Outer, operation::start, Trigger>
    && !allowed<M, Outer != operation::start, Outer, operation::stop, Trigger>
    && allowed<M, Outer != operation::start, Outer, operation::query, Trigger>
    && allowed<M, Outer != operation::start, Outer, operation::visit, Trigger>;

template<typename M>
constexpr bool execution()
{
  using enum operation;
  static_assert(!allowed<M, false, dispatch>
                && !allowed<M, false, notify>
                && !allowed<M, false, query>
                && !allowed<M, false, stop>
                && !allowed<M, false, visit>);
  static_assert(!allowed<M, true, start>);
  static_assert(guarded<M, dispatch>
                && guarded<M, dispatch, 2>
                && guarded<M, dispatch, 3>);
  static_assert(guarded<M, start>
                && guarded<M, stop>
                && guarded<M, visit>
                && guarded<M, notify>
                && guarded<M, query>);
  static_assert(
      !requires(context<M>& c) { c.path.leaf_.template emplace<leaf>(); });
  context<M> a, b;
  a.invoke(start);
  b.invoke(start);
  a.path.visit(
      [](auto& s) { static_assert(std::is_same_v<decltype(s), leaf const&>); });
  a.target = &b;
  a.trigger = 2;
  a.invoke(dispatch);
  if (a.calls != 4 || b.calls != 4) return false;
  a.invoke(stop);
  a.invoke(start);
  a.invoke(stop);
  b.invoke(stop);
  return a.calls == 7 && b.calls == 5;
}

static_assert(execution<flat>());
static_assert(execution<nested>());

// A second, unrelated context uses the same machine and a different set of
// handlers. The leaf and root must receive the very same event object.
struct relay {
  nested::state_type current;
  context<nested> receiver;
  tick const* seen = nullptr;

  friend constexpr auto& state_of(relay& r)
  {
    return r.current;
  }
  friend constexpr auto const& state_of(relay const& r)
  {
    return r.current;
  }
};

constexpr void on_entry(root&, relay&) {}
constexpr void on_exit(root&, relay&) {}
constexpr void on_entry(leaf&, relay&) {}
constexpr void on_exit(leaf&, relay&) {}

constexpr propagate_t on_event(leaf&, tick const& e, relay& r)
{
  r.seen = &e;
  return {};
}
void on_event(leaf&, tick&, relay&) = delete;
void on_event(leaf&, tick&&, relay&) = delete;

constexpr no_transition_t on_event(root&, tick const& e, relay& r)
{
  if (r.seen != &e) return {};
  if (!state_of(r.receiver).active()) nested::start(r.receiver);
  nested::dispatch(r.receiver, e);
  r.seen = nullptr;
  return {};
}

constexpr bool forward_event()
{
  relay r;
  nested::start(r);
  tick event;
  nested::dispatch(r, event);
  nested::dispatch(r, tick{});
  nested::stop(r.receiver);
  nested::stop(r);
  return r.receiver.calls == 8 && !r.seen;
}
static_assert(forward_event());

} // namespace
