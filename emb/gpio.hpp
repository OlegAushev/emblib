#pragma once

#include <emb/signal/digital.hpp>

#include <concepts>

namespace emb::gpio {

template<typename T>
concept input = requires(T const t) {
  { t.read() } -> std::same_as<signal::state>;
  { t.read_level() } -> std::same_as<signal::level>;
};

template<typename T>
concept output = requires(T t, T const ct, signal::state s, signal::level lvl) {
  { ct.read() } -> std::same_as<signal::state>;
  { t.set(s) } -> std::same_as<void>;
  { t.set() } -> std::same_as<void>;
  { t.reset() } -> std::same_as<void>;
  { t.toggle() } -> std::same_as<void>;
  { ct.read_level() } -> std::same_as<signal::level>;
  { t.set_level(lvl) } -> std::same_as<void>;
};

} // namespace emb::gpio
