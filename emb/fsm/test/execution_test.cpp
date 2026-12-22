#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

#include <type_traits>

namespace {

using namespace emb::fsm;

enum class operation {
  dispatch,
  start,
  stop
};

struct tick {};

struct root {
  static constexpr void on_entry(auto&) {}
  static constexpr void on_exit(auto&) {}
};

struct leaf {
  static constexpr int id = 1;
  static constexpr void on_entry(auto& m)
  {
    m.callback();
  }
  static constexpr void on_exit(auto& m)
  {
    m.callback();
  }
  static constexpr auto on_event(auto& m, tick const&)
  {
    m.callback();
    return m.template transition_to<leaf>();
  }
};

template<typename M>
using flat = finite_state_machine<M, emb::typelist<leaf>>;
template<typename M>
using nested = hierarchical_state_machine<M, composite<root, initial<leaf>>>;

template<template<typename> typename Base>
struct machine : Base<machine<Base>> {
  machine* target = nullptr;
  operation inner{};
  int trigger = 1;
  int calls = 0;

  constexpr machine() : Base<machine>(leaf{}) {}

  // A check outside the context would also reject protected storage.
  static consteval bool can_replace_state()
  {
    return requires(machine& m) { m.state_.template emplace<leaf>(); };
  }

  constexpr void invoke(operation op)
  {
    switch (op) {
    case operation::dispatch:
      this->dispatch(tick{});
      break;
    case operation::start:
      this->start_fsm();
      break;
    case operation::stop:
      this->stop_fsm();
      break;
    }
  }

  constexpr void callback()
  {
    if (this->template in_state<leaf>() && this->state_id() == leaf::id)
      ++calls;
    // Only attempt one nested call. Without a guard it would finish normally.
    if (target && calls == trigger) target->invoke(inner);
  }
};

template<typename M>
constexpr bool reenter(operation outer, operation inner, int trigger)
{
  M m;
  m.target = &m;
  m.inner = inner;
  m.trigger = trigger;
  m.invoke(outer);
  return true;
}

// Reaching EMB_PANIC prevents constant evaluation.
template<typename M, operation Outer, operation Inner, int Trigger>
concept allows_reentry = requires {
  typename std::bool_constant<reenter<M>(Outer, Inner, Trigger)>;
};

template<typename M, operation Outer, int Trigger = 1>
constexpr bool guarded = !allows_reentry<M, Outer, operation::dispatch, Trigger>
                      && !allows_reentry<M, Outer, operation::start, Trigger>
                      && !allows_reentry<M, Outer, operation::stop, Trigger>;

template<typename M>
constexpr bool execution()
{
  using enum operation;
  static_assert(guarded<M, dispatch>);    // on_event
  static_assert(guarded<M, dispatch, 2>); // on_exit
  static_assert(guarded<M, dispatch, 3>); // on_entry
  static_assert(guarded<M, start>);
  static_assert(guarded<M, stop>);

  static_assert(!M::can_replace_state());
  M a, b;
  static_assert(
      std::is_same_v<decltype(a.state()), typename M::state_type const&>);
  a.visit(
      [](auto& s) { static_assert(std::is_same_v<decltype(s), leaf const&>); });

  a.target = &b;
  a.inner = dispatch;
  a.invoke(dispatch);
  if (a.calls != 3 || b.calls != 3) return false;
  a.invoke(stop);
  a.invoke(start);
  return a.calls == 5;
}

static_assert(execution<machine<flat>>());
static_assert(execution<machine<nested>>());

} // namespace
