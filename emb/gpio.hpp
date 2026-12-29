#pragma once

#include <emb/signal/digital.hpp>

#include <concepts>

namespace emb::gpio {

template<typename T>
concept input = signal::input<T> && requires(T const& t) {
  { t.read_level() } -> std::same_as<signal::level>;
};

template<typename T>
concept output =
    signal::output<T> && input<T> && requires(T& t, signal::level lvl) {
      { t.set() } -> std::same_as<void>;
      { t.reset() } -> std::same_as<void>;
      { t.toggle() } -> std::same_as<void>;
      { t.set_level(lvl) } -> std::same_as<void>;
    };

} // namespace emb::gpio
