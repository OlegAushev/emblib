#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

#include <type_traits>
#include <utility>

namespace {

using namespace emb::fsm;
enum class operation {
  dispatch,
  start,
  stop,
  visit,
  const_visit,
  for_each_active,
  const_for_each_active,
  fold_active,
  const_fold_active
};
struct tick {
  constexpr tick() = default;
  tick(tick const&) = delete;
};
struct root {};
struct leaf {
  static constexpr int id = 1;
  int visits = 0;
};

using flat = finite_state_machine<emb::typelist<leaf>>;
using nested = hierarchical_state_machine<composite<root, initial<leaf>>>;

template<typename M>
struct context {
  typename M::state_type path;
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
    auto count = [this](int n, auto&) {
      callback();
      return n + 1;
    };
    switch (op) {
    case operation::dispatch:
      M::dispatch(*this, tick{});
      break;
    case operation::start:
      M::start(*this, leaf{});
      break;
    case operation::stop:
      M::stop(*this);
      break;
    case operation::visit:
      path.visit([this](leaf&) { callback(); });
      break;
    case operation::const_visit:
      std::as_const(path).visit([this](leaf const&) { callback(); });
      break;
    case operation::for_each_active:
      path.for_each_active([this](auto&) { callback(); });
      break;
    case operation::const_for_each_active:
      std::as_const(path).for_each_active([this](auto const&) { callback(); });
      break;
    case operation::fold_active:
      (void)path.fold_active(0, count);
      break;
    case operation::const_fold_active:
      (void)std::as_const(path).fold_active(0, count);
      break;
    }
  }

  constexpr void callback()
  {
    // A nested visit must leave the enclosing operation guarded.
    auto const id = path.visit([](leaf& s) {
      ++s.visits;
      return s.id;
    });
    if (path.template is<leaf>() && id == path.id()) ++calls;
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
consteval bool guarded()
{
  using enum operation;
  constexpr bool active = Outer != start;
  return !allowed<M, active, Outer, dispatch, Trigger>
      && !allowed<M, active, Outer, start, Trigger>
      && !allowed<M, active, Outer, stop, Trigger>
      && allowed<M, active, Outer, visit, Trigger>
      && allowed<M, active, Outer, const_visit, Trigger>
      && allowed<M, active, Outer, for_each_active, Trigger>
      && allowed<M, active, Outer, const_for_each_active, Trigger>
      && allowed<M, active, Outer, fold_active, Trigger>
      && allowed<M, active, Outer, const_fold_active, Trigger>;
}

template<typename M>
constexpr bool execution()
{
  using enum operation;
  static_assert(!allowed<M, false, dispatch>
                && !allowed<M, false, stop>
                && !allowed<M, false, visit>
                && !allowed<M, false, const_visit>
                && !allowed<M, false, for_each_active>
                && !allowed<M, false, const_for_each_active>
                && !allowed<M, false, fold_active>
                && !allowed<M, false, const_fold_active>);
  static_assert(!allowed<M, true, start>);
  static_assert(guarded<M, dispatch>()
                && guarded<M, dispatch, 2>()
                && guarded<M, dispatch, 3>());
  static_assert(guarded<M, start>() && guarded<M, stop>());
  static_assert(guarded<M, visit>() && guarded<M, const_visit>());
  static_assert(guarded<M, for_each_active>()
                && guarded<M, const_for_each_active>());
  static_assert(guarded<M, fold_active>() && guarded<M, const_fold_active>());
  if constexpr (std::same_as<M, nested>) {
    // Check the leaf after the visitor has already returned from the root.
    static_assert(guarded<M, for_each_active, 2>()
                  && guarded<M, const_for_each_active, 2>());
    static_assert(guarded<M, fold_active, 2>()
                  && guarded<M, const_fold_active, 2>());
  }
  static_assert(
      !requires(context<M>& c) { c.path.leaf_.template emplace<leaf>(); });
  context<M> a, b;
  a.invoke(start);
  b.invoke(start);
  auto& visits = a.path.visit(&leaf::visits);
  static_assert(std::is_same_v<decltype(visits), int&>);
  if (visits != 1) return false; // Updated from on_entry.
  a.path.visit([](auto& s) {
    static_assert(std::is_same_v<decltype(s), leaf&>);
    ++s.visits;
  });
  auto& observed = std::as_const(a.path).visit([](auto& s) -> auto& {
    static_assert(std::is_same_v<decltype(s), leaf const&>);
    return s.visits;
  });
  static_assert(std::is_same_v<decltype(observed), int const&>);
  if (&observed != &visits || observed != 2) return false;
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
