#pragma once

#include <emb/experimental/signal/path.hpp>
#include <emb/panic.hpp>

#include <concepts>
#include <limits>

namespace emb::experimental::signal {

struct identity_t {
  using signal_stage_tag = void;

  friend constexpr auto signal_forward(identity_t, auto x)
  {
    return x;
  }

  friend constexpr auto signal_inverse(identity_t, auto x)
  {
    return x;
  }
};

inline constexpr identity_t identity{};

// Unsigned ADC codes and types promoted by unary minus have no
// type-preserving sign reversal.
template<typename T>
concept sign_reversible = !std::unsigned_integral<T> && requires(T x) {
  { -x } -> std::same_as<T>;
};

struct negate_t {
  using signal_stage_tag = void;

  friend constexpr auto signal_forward(negate_t, sign_reversible auto x)
  {
    using T = decltype(x);
    if constexpr (std::signed_integral<T>) {
      EMB_PRE(x != std::numeric_limits<T>::min());
    }
    return -x;
  }

  friend constexpr auto signal_inverse(negate_t s, sign_reversible auto x)
  {
    return signal_forward(s, x);
  }
};

inline constexpr negate_t negate{};

} // namespace emb::experimental::signal
