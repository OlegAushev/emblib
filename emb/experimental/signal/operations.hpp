#pragma once

#include <emb/pipe.hpp>

#include <concepts>
#include <functional>
#include <type_traits>
#include <utility>

namespace emb::experimental::signal {

namespace detail {

// Only ADL supplies the two operations. Either hook may be absent.
void signal_forward() = delete;
void signal_inverse() = delete;

template<typename S>
constexpr S const& unwrap(S const& s) noexcept
{
  return s;
}

template<typename S>
constexpr S const& unwrap(std::reference_wrapper<S> s) noexcept
{
  return s.get();
}

template<typename T>
concept signal_value = std::is_object_v<T>;

struct forward_fn {
  template<typename S, typename X>
    requires requires(S const& s, X x) {
      { signal_forward(detail::unwrap(s), x) } -> signal_value;
    }
  constexpr auto operator()(S const& s, X x) const
      noexcept(noexcept(signal_forward(detail::unwrap(s), x)))
  {
    return signal_forward(detail::unwrap(s), x);
  }

  template<typename S>
  [[nodiscard]] constexpr auto operator()(S s) const
  {
    return pipe::fn(std::bind_front(*this, std::move(s)));
  }
};

struct inverse_fn {
  template<typename S, typename Y>
    requires requires(S const& s, Y y) {
      { signal_inverse(detail::unwrap(s), y) } -> signal_value;
    }
  constexpr auto operator()(S const& s, Y y) const
      noexcept(noexcept(signal_inverse(detail::unwrap(s), y)))
  {
    return signal_inverse(detail::unwrap(s), y);
  }

  template<typename S>
  [[nodiscard]] constexpr auto operator()(S s) const
  {
    return pipe::fn(std::bind_front(*this, std::move(s)));
  }
};

} // namespace detail

// forward(s, x) models the physical direction, e.g. current to ADC code.
// inverse(s, y) reconstructs the input, subject to rounding and saturation.
// Define signal_forward(s, x) and/or signal_inverse(s, y) in the namespace
// of the stage or as hidden friends. Each takes a const stage and returns
// a value. The one-argument forms return a pipe step that owns its stage.
// Pass std::cref(s) to observe a stage that outlives the step instead.
inline constexpr detail::forward_fn forward{};
inline constexpr detail::inverse_fn inverse{};

} // namespace emb::experimental::signal
