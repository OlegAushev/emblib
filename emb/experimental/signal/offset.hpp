#pragma once

#include <emb/experimental/signal/path.hpp>

#include <concepts>

namespace emb::experimental::signal {

// Adds delta on the forward pass and subtracts it on the inverse pass.
template<typename T>
struct offset {
  using signal_stage_tag = void;
  T delta;

  friend constexpr auto signal_forward(offset const& s, std::same_as<T> auto x)
    requires requires {
      { x + s.delta } -> std::same_as<T>;
    }
  {
    return x + s.delta;
  }

  friend constexpr auto signal_inverse(offset const& s, std::same_as<T> auto y)
    requires requires {
      { y - s.delta } -> std::same_as<T>;
    }
  {
    return y - s.delta;
  }
};

} // namespace emb::experimental::signal
