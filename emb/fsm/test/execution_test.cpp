#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

namespace {

using namespace emb::fsm;
enum class operation {
  dispatch,
  start,
  stop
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
  typename M::state_storage path;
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
    case operation::start:
      M::start(*this, leaf{});
      break;
    case operation::stop:
      M::stop(*this);
      break;
    }
  }

  constexpr void callback()
  {
    if (path.template is<leaf>() && path.id() == leaf::id) ++calls;
    // Only attempt one nested call. Without a guard it would finish normally.
    if (target && calls == trigger) target->invoke(inner);
  }

  friend constexpr void on_entry(context&, root&) {}
  friend constexpr void on_exit(context&, root&) {}
  friend constexpr void on_entry(context& c, leaf&)
  {
    c.callback();
  }
  friend constexpr void on_exit(context& c, leaf&)
  {
    c.callback();
  }
  friend constexpr auto on_event(context& c, leaf&, tick const&)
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
constexpr bool guarded =
    !allowed<M, Outer != operation::start, Outer, operation::dispatch, Trigger>
    && !allowed<M, Outer != operation::start, Outer, operation::start, Trigger>
    && !allowed<M, Outer != operation::start, Outer, operation::stop, Trigger>;

template<typename M>
constexpr bool execution()
{
  using enum operation;
  static_assert(!allowed<M, false, dispatch> && !allowed<M, false, stop>);
  static_assert(!allowed<M, true, start>);
  static_assert(guarded<M, dispatch>
                && guarded<M, dispatch, 2>
                && guarded<M, dispatch, 3>);
  static_assert(guarded<M, start> && guarded<M, stop>);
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

} // namespace
