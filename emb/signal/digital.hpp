#pragma once

#include <concepts>
#include <cstdint>
#include <type_traits>

namespace emb::signal {

// The physical level of a digital signal, independent of its polarity.
enum class level : std::int32_t {
  low = 0,
  high = 1
};

// The polarity specifies which level represents the active state.
enum class polarity : std::int32_t {
  active_low = 0,
  active_high = 1
};

// The logical state of a digital signal after accounting for its polarity.
enum class state : std::int32_t {
  inactive = 0,
  active = 1
};

// Returns the opposite level.
constexpr level operator!(level lvl)
{
  return lvl == level::low ? level::high : level::low;
}

// Returns `state::active` if `l` is the active level for polarity `p`,
// otherwise `state::inactive`.
constexpr state to_state(level l, polarity p)
{
  bool const active = (l == level::high) == (p == polarity::active_high);
  return active ? state::active : state::inactive;
}

// Returns the level that represents state `s` for polarity `p`.
constexpr level to_level(state s, polarity p)
{
  bool const high = (s == state::active) == (p == polarity::active_high);
  return high ? level::high : level::low;
}

// A digital input can be read through a const reference.
template<typename T>
concept input = requires(std::remove_reference_t<T> const& t) {
  { t.read() } -> std::same_as<state>;
};

// A digital output accepts a logical state. It need not support readback.
template<typename T>
concept output = requires(T& t) {
  { t.set(state::active) } -> std::same_as<void>;
};

} // namespace emb::signal
