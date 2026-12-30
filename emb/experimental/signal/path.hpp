#pragma once

#include <emb/experimental/signal/concepts.hpp>
#include <emb/math/numeric.hpp>
#include <emb/units/quantity.hpp>

#include <concepts>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

namespace emb::experimental::signal {

namespace detail {

// A user stage need only provide an ADL hook for the input in question.
// Keep ordinary signal values and already directed pipe steps out of `|`.
template<typename S>
concept stage_operand = (std::is_class_v<S> || std::is_enum_v<S>)
                     && !units::quantity_specialization<S>
                     && !pipe::some_pipeable<S>;

template<typename S>
concept library_stage = requires { typename S::signal_stage_tag; };

} // namespace detail

// Stages are stored once, in physical order. Each direction is checked
// independently when an input type is supplied, including in requires
// expressions. A path has no default direction.
template<detail::stage_operand... Stages>
  requires(sizeof...(Stages) > 0)
class path {
  using tuple_type = std::tuple<Stages...>;
  static constexpr auto count = sizeof...(Stages);

  template<typename Op, std::size_t I>
  static constexpr auto index =
      std::same_as<Op, detail::forward_fn> ? I : count - 1 - I;

  template<typename Op, typename X, std::size_t I = 0>
  static consteval bool accepts()
  {
    using stage_type = std::tuple_element_t<index<Op, I>, tuple_type>;
    if constexpr (!std::invocable<Op, stage_type const&, X>) {
      return false;
    }
    else if constexpr (I + 1 == count) {
      return true;
    }
    else {
      using next = std::invoke_result_t<Op, stage_type const&, X>;
      return accepts<Op, next, I + 1>();
    }
  }

  template<std::size_t I = 0, typename Op>
  constexpr auto run(Op op, auto x) const
  {
    auto const& s = std::get<index<Op, I>>(stages);
    if constexpr (I + 1 == count) {
      return op(s, x);
    }
    else {
      return run<I + 1>(op, op(s, x));
    }
  }
public:
  using signal_stage_tag = void;

  tuple_type stages;

  friend constexpr auto signal_forward(path const& p, auto x)
    requires(accepts<detail::forward_fn, decltype(x)>())
  {
    return p.run(forward, x);
  }

  friend constexpr auto signal_inverse(path const& p, auto y)
    requires(accepts<detail::inverse_fn, decltype(y)>())
  {
    return p.run(inverse, y);
  }
};

template<typename... S>
path(std::tuple<S...>) -> path<S...>;

namespace detail {

template<typename S>
constexpr auto stages_of(S s)
{
  return std::tuple<S>{std::move(s)};
}

template<typename... S>
constexpr auto stages_of(path<S...> p)
{
  return std::move(p.stages);
}

} // namespace detail

// Use compose(a, b) for two external stages: neither brings this namespace
// into argument-dependent lookup. compose(a) also lets a start a chain.
template<detail::stage_operand... S>
  requires(sizeof...(S) > 0)
[[nodiscard]] constexpr auto compose(S... stages)
{
  return path{std::tuple_cat(detail::stages_of(std::move(stages))...)};
}

template<detail::stage_operand L, detail::stage_operand R>
  requires(detail::library_stage<L> || detail::library_stage<R>)
[[nodiscard]] constexpr auto operator|(L l, R r)
{
  return signal::compose(std::move(l), std::move(r));
}

// Swaps the two directions, including their availability on a one-way stage.
template<detail::stage_operand S>
struct reversed {
  using signal_stage_tag = void;
  [[no_unique_address]] S original;

  friend constexpr auto signal_forward(reversed const& r, auto x)
    requires inverse_stage_for<S, decltype(x)>
  {
    return inverse(r.original, x);
  }

  friend constexpr auto signal_inverse(reversed const& r, auto x)
    requires forward_stage_for<S, decltype(x)>
  {
    return forward(r.original, x);
  }
};

template<detail::stage_operand S>
[[nodiscard]] constexpr auto reverse(S s)
{
  return reversed<S>{std::move(s)};
}

template<typename S, typename T>
  requires bidirectional_stage_for<S, T>
constexpr bool round_trips(S const& s, T x, T tolerance)
{
  return emb::approx(inverse(s, forward(s, x)), x, tolerance);
}

} // namespace emb::experimental::signal
