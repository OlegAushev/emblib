#include <emb/fsm/fsm.hpp>

#include <type_traits>
#include <utility>

namespace {

using namespace emb::fsm;
enum class operation {
  process,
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
template<typename M>
struct context;
using machine = state_machine<struct root>;
struct root {
  using child_states = emb::typelist<struct leaf>;
  using initial_state = leaf;
  context<machine>& owner;
};
struct leaf {
  using parent_state = root;
  int visits = 0;
  constexpr void enter(this node<leaf>& self);
  constexpr void leave(this node<leaf>& self);
  constexpr transition<root> react(this node<leaf>& self, tick const&);
};

template<typename M>
struct context {
  typename M::state_type path{*this};
  context* target = nullptr;
  operation inner{};
  int trigger = 1;
  int calls = 0;

  constexpr void invoke(operation op)
  {
    auto count = [this](int n, auto&) {
      callback();
      return n + 1;
    };
    switch (op) {
    case operation::process:
      M::process(path, tick{});
      break;
    case operation::start:
      M::start(path);
      break;
    case operation::stop:
      M::stop(path);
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
    path.visit([](leaf& s) { ++s.visits; });
    if (path.template is<leaf>()) ++calls;
    // Only attempt one nested call. Without a guard it would finish normally.
    if (target && calls == trigger) target->invoke(inner);
  }
};

constexpr void leaf::enter(this node<leaf>& self)
{
  self.root().owner.callback();
}
constexpr void leaf::leave(this node<leaf>& self)
{
  self.root().owner.callback();
}
constexpr transition<root> leaf::react(this node<leaf>& self, tick const&)
{
  self.root().owner.callback();
  return machine::transition_to<leaf>();
}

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
  // A missed guard must not be masked by the active-path destructor.
  c.target = nullptr;
  if (c.path.active()) M::stop(c.path);
  return true;
}

// Reaching EMB_PANIC prevents constant evaluation, including with NDEBUG.
template<typename M,
         bool Active,
         operation Outer,
         operation Inner = operation::process,
         int Trigger = 0>
concept allowed = requires {
  typename std::bool_constant<run<M, Active, Outer, Inner, Trigger>()>;
};

template<typename M, operation Outer, int Trigger = 1>
consteval bool guarded()
{
  using enum operation;
  constexpr bool active = Outer != start;
  return !allowed<M, active, Outer, process, Trigger>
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
  static_assert(!allowed<M, false, process>
                && !allowed<M, false, stop>
                && !allowed<M, false, visit>
                && !allowed<M, false, const_visit>
                && !allowed<M, false, for_each_active>
                && !allowed<M, false, const_for_each_active>
                && !allowed<M, false, fold_active>
                && !allowed<M, false, const_fold_active>);
  static_assert(!allowed<M, true, start>);
  static_assert(guarded<M, process>()
                && guarded<M, process, 2>()
                && guarded<M, process, 3>());
  static_assert(guarded<M, start>() && guarded<M, stop>());
  static_assert(guarded<M, visit>() && guarded<M, const_visit>());
  static_assert(guarded<M, for_each_active>()
                && guarded<M, const_for_each_active>());
  static_assert(guarded<M, fold_active>() && guarded<M, const_fold_active>());
  {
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
  if (visits != 1) return false; // Incremented by enter.
  a.path.visit([](auto& s) {
    static_assert(std::is_same_v<decltype(s), node<leaf>&>);
    ++s.visits;
  });
  auto& observed = std::as_const(a.path).visit([](auto& s) -> auto& {
    static_assert(std::is_same_v<decltype(s), node<leaf> const&>);
    return s.visits;
  });
  static_assert(std::is_same_v<decltype(observed), int const&>);
  if (&observed != &visits || observed != 2) return false;
  a.target = &b;
  a.trigger = 2;
  a.invoke(process);
  if (a.calls != 4 || b.calls != 4) return false;
  a.invoke(stop);
  a.invoke(start);
  a.invoke(stop);
  b.invoke(stop);
  return a.calls == 7 && b.calls == 5;
}

static_assert(execution<machine>());

template<typename M>
concept can_abandon = requires {
  typename std::bool_constant<[] {
    context<M> c;
    M::start(c.path);
    return true;
  }()>;
};
static_assert(!can_abandon<machine>);

} // namespace
