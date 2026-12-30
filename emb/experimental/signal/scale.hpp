#pragma once

#include <emb/experimental/signal/path.hpp>
#include <emb/meta/scalar_wrapper.hpp>
#include <emb/panic.hpp>

#include <cmath>
#include <concepts>

namespace emb::experimental::signal {

// Both passes multiply. Compute 1 / gain once at construction, with its own
// unit (e.g. siemens for ohms). Both coefficients must be finite and nonzero.
// Multiplying by the rounded reciprocal can differ from direct division.
template<typename K>
  requires requires(K k) {
    { scalar_of(k) } -> std::floating_point;
    { scalar_of(1 / k) } -> std::floating_point;
  }
class scale {
  K gain_;
  decltype(1 / gain_) inverse_gain_;

  static constexpr auto checked(auto k)
  {
    EMB_PRE(std::isfinite(scalar_of(k)) && scalar_of(k) != 0);
    return k;
  }
public:
  using signal_stage_tag = void;

  constexpr explicit scale(K gain)
      : gain_{checked(gain)}, inverse_gain_{checked(1 / gain_)}
  {
  }

  friend constexpr auto signal_forward(scale const& s, auto x)
      -> decltype(x * s.gain_)
  {
    return x * s.gain_;
  }

  friend constexpr auto signal_inverse(scale const& s, auto y)
      -> decltype(y * s.inverse_gain_)
  {
    return y * s.inverse_gain_;
  }
};

} // namespace emb::experimental::signal
