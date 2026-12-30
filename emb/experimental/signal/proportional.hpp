#pragma once

#include <emb/experimental/signal/stage.hpp>
#include <emb/panic.hpp>
#include <emb/units/quantity.hpp>

#include <cmath>
#include <concepts>

namespace emb::experimental::signal {

// A line through the origin and one rated point. Both coordinates must be
// finite and nonzero. The characteristic extends beyond the rated point.
template<units::quantity_specialization In, units::quantity_specialization Out>
  requires std::same_as<typename In::value_type, typename Out::value_type>
[[nodiscard]] constexpr auto proportional(In input, Out output)
{
  EMB_PRE(std::isfinite(input.value) && input != In{});
  EMB_PRE(std::isfinite(output.value) && output != Out{});
  return stage<In, Out>(
      [k = output.value / input.value](In x) { return Out{k * x.value}; },
      [k = input.value / output.value](Out y) { return In{k * y.value}; });
}

} // namespace emb::experimental::signal
