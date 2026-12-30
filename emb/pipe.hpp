#pragma once

#include <concepts>
#include <cstddef>
#include <functional>
#include <tuple>
#include <type_traits>
#include <utility>

namespace emb::pipe {

// `|` composes two steps. Call the resulting step to run the pipeline:
//
//   auto transform = clarke_transform | store(ctx.I.ab) | park_transform(theta);
//   ctx.I.dq = transform(ctx.I.phase);
template<typename Self>
struct pipeable {};

template<typename P>
concept some_pipeable =
    std::derived_from<std::remove_cvref_t<P>, pipeable<std::remove_cvref_t<P>>>;

// A step is invoked as const: a pipeline is a value that can be stored, copied
// and applied twice, so a step that has to change something holds a reference
// to it, the way store() does.
template<typename P, typename In>
concept pipeable_for =
    some_pipeable<P> && std::invocable<std::remove_reference_t<P> const&, In>;

template<typename P, typename In>
  requires pipeable_for<P, In>
using output_t = std::invoke_result_t<std::remove_reference_t<P> const&, In>;

// ---------------------------------------------------------------- composition

// Two steps piped together make a step, so a pipeline is a value in its own
// right: it can be named, stored next to the thing it belongs to, handed
// around and tested without a value to run through it.
template<some_pipeable... P>
  requires(sizeof...(P) > 0)
class composed : public pipeable<composed<P...>> {
  // Check each intermediate type before instantiating run(), so an ill-typed
  // chain simply fails std::invocable for that input.
  template<std::size_t I, typename In>
  static consteval bool accepts()
  {
    using step = std::tuple_element_t<I, std::tuple<P...>>;
    if constexpr (!pipeable_for<step, In>) {
      return false;
    }
    else if constexpr (I + 1 == sizeof...(P)) {
      using out = output_t<step, In>;
      return !std::is_reference_v<out>
          || std::convertible_to<out, std::decay_t<out>>;
    }
    else {
      return accepts<I + 1, output_t<step, In>>();
    }
  }
public:
  std::tuple<P...> steps;

  constexpr explicit composed(std::tuple<P...> s) : steps{std::move(s)} {}

  constexpr auto operator()(auto&& in) const
    requires(accepts<0, decltype(in)>())
  {
    return run<0>(std::forward<decltype(in)>(in));
  }
private:
  // by value: an intermediate result belongs to the step that produced it, and
  // a reference to it would not outlive the step that comes next
  template<std::size_t I>
  constexpr auto run(auto&& v) const
  {
    auto const& step = std::get<I>(steps);
    if constexpr (I + 1 == sizeof...(P)) {
      return step(std::forward<decltype(v)>(v));
    }
    else {
      return run<I + 1>(step(std::forward<decltype(v)>(v)));
    }
  }
};

namespace detail {

template<typename P>
constexpr auto steps_of(P p)
{
  return std::tuple<P>{std::move(p)};
}

template<typename... P>
constexpr auto steps_of(composed<P...> c)
{
  return std::move(c).steps;
}

template<typename... P>
constexpr auto make_composed(std::tuple<P...> steps)
{
  return composed<P...>{std::move(steps)};
}

} // namespace detail

// ------------------------------------------------------------------ operator|

// two steps: compose them, flattened, so a chain of N steps is one type with N
// members rather than N nested ones
template<some_pipeable L, some_pipeable R>
[[nodiscard]] constexpr auto operator|(L l, R r)
{
  return detail::make_composed(std::tuple_cat(detail::steps_of(std::move(l)),
                                              detail::steps_of(std::move(r))));
}

// -------------------------------------------------------------------- lifting

// Lifts a plain callable -- a lambda, a function pointer -- into a step. This
// is the one way in for anything that does not derive from pipeable itself.
template<typename F>
class fn_t : public pipeable<fn_t<F>> {
  [[no_unique_address]] F f_;
public:
  constexpr explicit fn_t(F f) : f_{std::move(f)} {}

  constexpr decltype(auto) operator()(auto&& in) const
    requires std::invocable<F const&, decltype(in)>
  {
    return std::invoke(f_, std::forward<decltype(in)>(in));
  }
};

template<typename F>
[[nodiscard]] constexpr auto fn(F&& f)
{
  return fn_t<std::decay_t<F>>{std::forward<F>(f)};
}

// Binds the trailing arguments of a callable that takes more than one, leaving
// a step of one argument.
//
// `with(f, m)` copies m when the step is built. Pass std::ref(m) to read
// the value at the time the step runs instead.
template<typename F, typename... A>
[[nodiscard]] constexpr auto with(F&& f, A&&... a)
{
  return pipe::fn(std::bind_back(std::forward<F>(f), std::forward<A>(a)...));
}

// Builds a step each time the pipeline reaches it. In
//
//   auto pipeline = store(m) | defer([&] { return step(m); });
//
// step(m) sees the value store() just wrote. Capturing m by value would
// instead copy it when the pipeline is built.
template<typename F>
class defer_t : public pipeable<defer_t<F>> {
  F make_;
public:
  constexpr explicit defer_t(F make) : make_{std::move(make)} {}

  // by value: the step lives only for this call, a reference into it would not
  // outlive it
  constexpr auto operator()(auto&& in) const
    requires pipeable_for<std::invoke_result_t<F const&>, decltype(in)>
  {
    auto const step = make_();
    return step(std::forward<decltype(in)>(in));
  }
};

template<typename F>
[[nodiscard]] constexpr auto defer(F&& make)
{
  return defer_t<std::decay_t<F>>{std::forward<F>(make)};
}

// --------------------------------------------------------------- side effects

// Looks at what passes and hands it on unchanged.
template<typename F>
class tap_t : public pipeable<tap_t<F>> {
  F f_;
public:
  constexpr explicit tap_t(F f) : f_{std::move(f)} {}

  constexpr auto operator()(auto in) const
    requires std::invocable<F const&, decltype(in) const&>
  {
    std::invoke(f_, std::as_const(in));
    return in;
  }
};

template<typename F>
[[nodiscard]] constexpr auto tap(F&& f)
{
  return tap_t<std::decay_t<F>>{std::forward<F>(f)};
}

// Writes what passes into dest and hands it on unchanged. The step holds a
// reference, so a pipeline built with it must not outlive its destination.
template<typename T>
[[nodiscard]] constexpr auto store(T& dest)
{
  return tap([&dest](auto const& value)
               requires std::assignable_from<T&, decltype(value)>
             { dest = value; });
}

} // namespace emb::pipe
