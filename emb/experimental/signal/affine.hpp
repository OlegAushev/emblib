#pragma once

#include <emb/experimental/signal/stage.hpp>
#include <emb/panic.hpp>
#include <emb/units/quantity.hpp>

#include <cmath>
#include <concepts>

namespace emb::experimental::signal {

template<units::quantity_specialization In, units::quantity_specialization Out>
struct point {
  In input;
  Out output;
};

// A straight line through two finite calibration points. The inputs must
// differ and the outputs must differ. Either axis may run in descending
// order. Both directions extrapolate outside the calibration interval.
template<typename In, typename Out>
  requires std::same_as<typename In::value_type, typename Out::value_type>
[[nodiscard]] constexpr auto affine(point<In, Out> a, point<In, Out> b)
{
  EMB_PRE(std::isfinite(a.input.value) && std::isfinite(b.input.value));
  EMB_PRE(std::isfinite(a.output.value) && std::isfinite(b.output.value));
  EMB_PRE(a.input != b.input && a.output != b.output);

  auto const line = [](auto x0, auto x1, auto y0, auto y1) {
    auto const slope = (y1 - y0).value / (x1 - x0).value;
    auto const intercept = y0.value - slope * x0.value;
    return [=](decltype(x0) x) {
      return decltype(y0){slope * x.value + intercept};
    };
  };
  return stage<In, Out>(line(a.input, b.input, a.output, b.output),
                        line(a.output, b.output, a.input, b.input));
}

} // namespace emb::experimental::signal
