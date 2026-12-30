#pragma once

#include <emb/units/quantity.hpp>

#include <emb/i18n.hpp>

#include <concepts>
#include <type_traits>

namespace emb {
namespace units {

namespace tags {

// Unit tag of the ampere, whose symbol is "A", in Russian "А": U+0410, the
// Cyrillic capital letter A.
struct amp {
  static constexpr i18n::text symbol = {"A", "А"};
};

// Unit tag of the volt, whose symbol is "V", in Russian "В".
struct volt {
  static constexpr i18n::text symbol = {"V", "В"};
};

// Unit tag of the ohm, whose symbol is "Ω": U+03A9, the Greek capital letter
// omega, into which NFC normalization turns U+2126, the ohm sign; in Russian
// "Ом".
struct ohm {
  static constexpr i18n::text symbol = {"Ω", "Ом"};
};

// Unit tag of the siemens, the unit of electrical conductance.
struct siemens {
  static constexpr i18n::text symbol = {"S", "См"};
};

} // namespace tags

// `amp` is an alias template for a `quantity` that holds an electric current
// in amperes.
template<std::floating_point T>
using amp = quantity<T, tags::amp>;

// `volt` is an alias template for a `quantity` that holds a voltage in volts.
template<std::floating_point T>
using volt = quantity<T, tags::volt>;

// `ohm` is an alias template for a `quantity` that holds a resistance in ohms.
template<std::floating_point T>
using ohm = quantity<T, tags::ohm>;

template<std::floating_point T>
using siemens = quantity<T, tags::siemens>;

// `amp_f32` is `amp` with a numerical value of type `float`.
using amp_f32 = amp<float>;

// `volt_f32` is `volt` with a numerical value of type `float`.
using volt_f32 = volt<float>;

// `ohm_f32` is `ohm` with a numerical value of type `float`.
using ohm_f32 = ohm<float>;

using siemens_f32 = siemens<float>;

// Resistance and conductance are reciprocals. As with seconds and hertz,
// the denominator determines the representation even for an integer numerator.
template<std::floating_point T, typename V>
  requires std::is_arithmetic_v<V>
constexpr siemens<T> operator/(V lhs, ohm<T> rhs)
{
  return siemens<T>{static_cast<T>(lhs) / rhs.value};
}

template<std::floating_point T, typename V>
  requires std::is_arithmetic_v<V>
constexpr ohm<T> operator/(V lhs, siemens<T> rhs)
{
  return ohm<T>{static_cast<T>(lhs) / rhs.value};
}

// Ohm's law: U = IR, I = UG.
template<std::floating_point T>
constexpr volt<T> operator*(amp<T> i, ohm<T> r)
{
  return volt<T>{i.value * r.value};
}

template<std::floating_point T>
constexpr volt<T> operator*(ohm<T> r, amp<T> i)
{
  return i * r;
}

template<std::floating_point T>
constexpr amp<T> operator*(volt<T> v, siemens<T> g)
{
  return amp<T>{v.value * g.value};
}

template<std::floating_point T>
constexpr amp<T> operator*(siemens<T> g, volt<T> v)
{
  return v * g;
}

template<std::floating_point T>
constexpr amp<T> operator/(volt<T> v, ohm<T> r)
{
  return amp<T>{v.value / r.value};
}

template<std::floating_point T>
constexpr volt<T> operator/(amp<T> i, siemens<T> g)
{
  return volt<T>{i.value / g.value};
}

} // namespace units
} // namespace emb
