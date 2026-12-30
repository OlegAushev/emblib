#pragma once

#include <emb/experimental/signal/path.hpp>

#include <concepts>
#include <functional>
#include <type_traits>
#include <utility>

namespace emb::experimental::signal {

template<typename In, typename Out, typename F, typename G>
struct function_stage {
  using signal_stage_tag = void;
  [[no_unique_address]] F f;
  [[no_unique_address]] G g;

  friend constexpr Out signal_forward(function_stage const& s,
                                      std::same_as<In> auto x)
  {
    return std::invoke(s.f, std::move(x));
  }

  friend constexpr In signal_inverse(function_stage const& s,
                                     std::same_as<Out> auto y)
  {
    return std::invoke(s.g, std::move(y));
  }
};

// Builds a stage from two functions, e.g. stage<volt_f32, std::uint16_t>(
// adc::forward, adc::inverse). Both endpoints are exact, including raw codes.
template<typename In, typename Out, typename F, typename G>
  requires std::same_as<std::invoke_result_t<F const&, In>, Out>
        && std::same_as<std::invoke_result_t<G const&, Out>, In>
[[nodiscard]] constexpr auto stage(F f, G g)
{
  return function_stage<In, Out, F, G>{std::move(f), std::move(g)};
}

// Runs a type-preserving pipe step only on the measuring pass, for example
// on_inverse(pipe::store(last_voltage)). Every inverse call runs the step,
// including the one in round_trips().
template<pipe::some_pipeable P>
struct on_inverse {
  using signal_stage_tag = void;
  [[no_unique_address]] P step;

  friend constexpr auto signal_forward(on_inverse const&, auto x)
    requires std::same_as<pipe::output_t<P, decltype(x)>, decltype(x)>
  {
    return x;
  }

  friend constexpr auto signal_inverse(on_inverse const& s, auto y)
    requires std::same_as<pipe::output_t<P, decltype(y)>, decltype(y)>
  {
    return s.step(std::move(y));
  }
};

template<pipe::some_pipeable P>
[[nodiscard]] constexpr auto on_forward(P step)
{
  return signal::reverse(on_inverse{std::move(step)});
}

} // namespace emb::experimental::signal
