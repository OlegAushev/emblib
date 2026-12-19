#include <emb/fsm/fsm.hpp>
#include <emb/fsm/hfsm.hpp>

#include <type_traits>

namespace {

using namespace emb::fsm;

enum class operation {
  dispatch,
  force,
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

  constexpr void invoke(operation op)
  {
    switch (op) {
    case operation::dispatch:
      this->dispatch(tick{});
      break;
    case operation::force:
      this->template force_transition<leaf>();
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
template<typename M, operation Outer, operation Inner, int Trigger = 1>
concept allows_reentry = requires {
  typename std::bool_constant<reenter<M>(Outer, Inner, Trigger)>;
};

template<typename M>
constexpr bool execution()
{
  using enum operation;
  static_assert(!allows_reentry<M, dispatch, dispatch>);
  static_assert(!allows_reentry<M, dispatch, force>);
  static_assert(!allows_reentry<M, dispatch, force, 2>); // on_exit
  static_assert(!allows_reentry<M, dispatch, force, 3>); // on_entry
  static_assert(!allows_reentry<M, force, dispatch>);
  static_assert(!allows_reentry<M, force, dispatch, 2>);
  static_assert(!allows_reentry<M, start, force>);
  static_assert(!allows_reentry<M, stop, dispatch>);
  static_assert(!allows_reentry<M, dispatch, start>);
  static_assert(!allows_reentry<M, dispatch, stop>);

  M a, b;
  a.target = &b;
  a.inner = dispatch;
  a.invoke(dispatch);
  if (a.calls != 3 || b.calls != 3) return false;
  a.invoke(force);
  a.invoke(stop);
  a.invoke(start);
  return a.calls == 7;
}

static_assert(execution<machine<flat>>());
static_assert(execution<machine<nested>>());

} // namespace
