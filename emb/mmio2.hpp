#pragma once

#include <emb/meta.hpp>

#include <bit>
#include <cassert>
#include <concepts>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <type_traits>
#include <utility>

namespace emb::mmio2 {

// The concept `register_value<T>` is satisfied if and only if `T` is
// `std::uint8_t`, `std::uint16_t`, `std::uint32_t` or `std::uint64_t`,
// without cv-qualification.
template<typename T>
concept register_value = emb::
    same_as_any<T, std::uint8_t, std::uint16_t, std::uint32_t, std::uint64_t>;

// The concept `field_value<T>` is satisfied if and only if `T` is an integral
// type or a scoped enumeration type.
template<typename T>
concept field_value = std::integral<T> || std::is_scoped_enum_v<T>;

// The concept `device_register<T>` is satisfied if and only if `T` is a
// register type, i.e. `std::uint8_t`, `std::uint16_t`, `std::uint32_t` or
// `std::uint64_t`, possibly cv-qualified. Other types of the same width are
// not register types. An object of a register type is a register.
template<typename T>
concept device_register = register_value<std::remove_cv_t<T>>;

// Unqualified value type of a register of type `Reg`.
template<device_register Reg>
using register_value_t = std::remove_cv_t<Reg>;

// The concept `writable_register<Reg>` is satisfied if and only if `Reg`
// satisfies `device_register` and is not const-qualified.
template<typename Reg>
concept writable_register = device_register<Reg> && !std::is_const_v<Reg>;

// The class `unchecked_t` tags constructors that accept run-time arguments
// subject to the same validity requirements as their compile-time counterparts.
// These constructors assert their preconditions, which still apply when
// `NDEBUG` disables assertions.
struct unchecked_t {
  explicit constexpr unchecked_t() = default;
};

// The `unchecked_t` tag for constructing a mask or an update from arguments
// known to be valid.
inline constexpr unchecked_t unchecked{};

namespace detail {

constexpr auto to_integer(field_value auto value)
{
  if constexpr (std::is_scoped_enum_v<decltype(value)>)
    return std::to_underlying(value);
  else
    return value;
}

// The class template `basic_mask` stores a nonzero mask of type `T` whose set
// bits select register bits and whose value satisfies `Validator`.
template<register_value T, auto Validator>
class basic_mask {
public:
  // Register value type in which the mask is represented.
  using value_type = T;

  // Constructs a mask from `mask` at compile time. Constant evaluation fails
  // unless `valid(mask)` is `true`.
  consteval basic_mask(std::integral auto mask) : value_(static_cast<T>(mask))
  {
    if (!valid(mask)) std::abort();
  }

  // Constructs a mask from `mask` without requiring a constant expression.
  // Requires `valid(mask)`.
  constexpr basic_mask(unchecked_t, std::integral auto mask)
      : value_(static_cast<T>(mask))
  {
    assert(valid(mask));
  }

  // Returns the mask with its bits in their register positions.
  constexpr value_type value() const
  {
    return value_;
  }

  // Checks whether `mask` is positive, is representable in `T`, and satisfies
  // `Validator` after conversion to `T`.
  static constexpr bool valid(std::integral auto mask)
  {
    return mask > 0
        && std::in_range<T>(+mask)
        && Validator(static_cast<T>(mask));
  }
private:
  T value_;
};

inline constexpr auto any_mask = [](auto) { return true; };

inline constexpr auto contiguous_mask = [](auto mask) {
  auto const x = mask >> std::countr_zero(mask);
  using M = decltype(x);
  return (x & (x + M{1})) == M{0};
};

inline constexpr auto single_bit_mask = [](auto mask) {
  return std::has_single_bit(mask);
};

} // namespace detail

// Nonzero mask selecting any combination of bits in a register of value
// type `T`.
template<register_value T>
using mask = detail::basic_mask<T, detail::any_mask>;

// Nonzero mask selecting a contiguous field in a register of value type `T`.
template<register_value T>
using field_mask = detail::basic_mask<T, detail::contiguous_mask>;

// Mask selecting exactly one bit in a register of value type `T`.
template<register_value T>
using flag_mask = detail::basic_mask<T, detail::single_bit_mask>;

// The class template `field_update` holds a field mask and a value that fits
// in that field, shifted into position for writing to a register.
template<register_value T>
class field_update {
public:
  // Register value type in which the mask and encoded value are represented.
  using value_type = T;

  // Constructs an update for `mask` from the unshifted `value` at compile
  // time. Constant evaluation fails unless `valid(mask, value)` is `true`.
  consteval field_update(field_mask<T> mask, field_value auto value)
      : mask_(mask.value())
  {
    if (!valid(mask, value)) std::abort();
    encoded_ = encode(mask, value);
  }

  // Constructs an update for `mask` from the unshifted `value` without
  // requiring a constant expression. Requires `valid(mask, value)`.
  constexpr field_update(unchecked_t,
                         field_mask<T> mask,
                         field_value auto value)
      : mask_(mask.value())
  {
    assert(valid(mask, value));
    encoded_ = encode(mask, value);
  }

  // Returns the mask selecting the field to update.
  constexpr value_type mask() const
  {
    return mask_;
  }

  // Returns the field value shifted to the lowest set bit of `mask()`, with
  // zeros outside the field.
  constexpr value_type encoded() const
  {
    return encoded_;
  }

  // Checks whether `value` is nonnegative and fits in the number of bits
  // selected by `mask`. For a scoped enumeration, uses the underlying value.
  static constexpr bool valid(field_mask<T> mask, field_value auto value)
  {
    auto const v = detail::to_integer(value);

    return std::in_range<T>(+v)
        && static_cast<T>(v)
               <= (mask.value() >> std::countr_zero(mask.value()));
  }
private:
  T mask_;
  T encoded_;

  static constexpr T encode(field_mask<T> mask, field_value auto value)
  {
    auto const v = static_cast<T>(detail::to_integer(value));
    return static_cast<T>((v << std::countr_zero(mask.value())) & mask.value());
  }
};

// The class template `register_update` holds the combined mask and encoded
// values of one or more non-overlapping fields of a register. Construction
// from a list is linear in the number of fields and retains no references
// to the list elements.
template<register_value T>
class register_update {
public:
  // Register value type in which the combined mask and values are represented.
  using value_type = T;

  // Combines `fields` into one update at compile time. Constant evaluation
  // fails unless `valid(fields)` is `true`.
  consteval register_update(std::initializer_list<field_update<T>> fields)
  {
    if (!valid(fields)) std::abort();
    combine(fields);
  }

  // Combines `fields` into one update without requiring a constant expression.
  // Requires `valid(fields)`.
  constexpr register_update(unchecked_t,
                            std::initializer_list<field_update<T>> fields)
  {
    assert(valid(fields));
    combine(fields);
  }

  // Constructs an update with the mask and encoded value of `field`. For a
  // run-time `field`, `register_update<T>(field)` selects this overload;
  // `register_update<T>{field}` selects the `consteval` list constructor.
  constexpr register_update(field_update<T> field)
      : mask_(field.mask()), encoded_(field.encoded())
  {
  }

  // Constructs a single-field update for `mask` from the unshifted `value` at
  // compile time. Constant evaluation fails unless
  // `field_update<T>::valid(mask, value)` is `true`.
  consteval register_update(field_mask<T> mask, field_value auto value)
      : register_update(field_update<T>{mask, value})
  {
  }

  // Constructs a single-field update for `mask` from the unshifted `value`
  // without requiring a constant expression. Requires
  // `field_update<T>::valid(mask, value)`.
  constexpr register_update(unchecked_t,
                            field_mask<T> mask,
                            field_value auto value)
      : register_update(field_update<T>{unchecked, mask, value})
  {
  }

  // Returns the bitwise OR of the field masks, selecting all bits to update.
  constexpr value_type mask() const
  {
    return mask_;
  }

  // Returns the bitwise OR of the encoded field values, with zeros outside
  // `mask()`.
  constexpr value_type encoded() const
  {
    return encoded_;
  }

  // Checks whether `fields` is nonempty and no two field masks have a set bit
  // in common. Stops at the first overlap.
  static constexpr bool valid(std::initializer_list<field_update<T>> fields)
  {
    if (fields.size() == 0) return false;

    T used{};

    for (auto const& field : fields) {
      if ((used & field.mask()) != 0) return false;
      used |= field.mask();
    }

    return true;
  }

private:
  T mask_{};
  T encoded_{};

  constexpr void combine(std::initializer_list<field_update<T>> fields)
  {
    for (auto const& field : fields) {
      mask_ |= field.mask();
      encoded_ |= field.encoded();
    }
  }
};

// The class template `register_snapshot` holds a saved value and a reference to
// a writable register. Modifiers return new snapshots of the same register
// without accessing the register or changing `*this`. Only `write()` writes the
// saved value back. The register must still be alive when `write()` is called.
template<writable_register Reg>
class [[nodiscard]] register_snapshot {
public:
  // Unqualified value type of the register.
  using value_type = register_value_t<Reg>;

  // Constructs a snapshot of `reg` by reading it once.
  explicit register_snapshot(Reg& reg) : reg_(reg), value_(reg) {}

  // Returns a snapshot with the bits selected by `update.mask()` taken from
  // `update.encoded()` and all other bits taken from the saved value.
  constexpr register_snapshot modify(register_update<value_type> update) const
  {
    return {
        reg_,
        static_cast<value_type>((value_ & ~update.mask()) | update.encoded())};
  }

  // Returns a snapshot with the bits selected by `bits` set.
  constexpr register_snapshot set(mask<value_type> bits) const
  {
    return {reg_, static_cast<value_type>(value_ | bits.value())};
  }

  // Returns a snapshot with the bits selected by `bits` cleared.
  constexpr register_snapshot clear(mask<value_type> bits) const
  {
    return {reg_, static_cast<value_type>(value_ & ~bits.value())};
  }

  // Returns a snapshot with the bits selected by `bits` inverted.
  constexpr register_snapshot toggle(mask<value_type> bits) const
  {
    return {reg_, static_cast<value_type>(value_ ^ bits.value())};
  }

  // Returns `set(bits)` if `cond` is `true`; otherwise returns `clear(bits)`.
  constexpr register_snapshot set_or_clear(mask<value_type> bits,
                                           bool cond) const
  {
    return cond ? set(bits) : clear(bits);
  }

  // Writes the entire saved value to the register once without reading it.
  // Changes to the register since the snapshot was taken are not merged.
  void write() const
  {
    reg_ = value_;
  }

private:
  constexpr register_snapshot(Reg& reg, value_type value)
      : reg_(reg), value_(value)
  {
  }

  Reg& reg_;
  value_type value_;
};

// Reads `reg` once and returns a snapshot bound to `reg`.
template<writable_register Reg>
[[nodiscard]] register_snapshot<Reg> read(Reg& reg)
{
  return register_snapshot<Reg>{reg};
}

// Returns the value of the field of `reg` selected by `mask`, shifted down
// to bit zero. Reads `reg` once.
template<device_register Reg>
[[nodiscard]] register_value_t<Reg> read(Reg const& reg,
                                         field_mask<register_value_t<Reg>> mask)
{
  return static_cast<register_value_t<Reg>>((reg & mask.value())
                                            >> std::countr_zero(mask.value()));
}

// Writes `update.encoded()` to `reg` once without reading `reg`. Bits outside
// `update.mask()` are written as zeros.
template<writable_register Reg>
void write(Reg& reg, register_update<register_value_t<Reg>> update)
{
  reg = update.encoded();
}

// Checks whether any of the bits of `reg` selected by `mask` are set. Reads
// `reg` once.
template<device_register Reg>
[[nodiscard]] bool test_any(Reg const& reg, mask<register_value_t<Reg>> mask)
{
  return (reg & mask.value()) != 0;
}

// Checks whether all of the bits of `reg` selected by `mask` are set. Reads
// `reg` once.
template<device_register Reg>
[[nodiscard]] bool test_all(Reg const& reg, mask<register_value_t<Reg>> mask)
{
  return (reg & mask.value()) == mask.value();
}

// Checks whether the flag of `reg` selected by `mask` is set. Reads `reg` once.
template<device_register Reg>
[[nodiscard]] bool test(Reg const& reg, flag_mask<register_value_t<Reg>> mask)
{
  return (reg & mask.value()) != 0;
}

// Clears the flags of `reg` selected by `mask` if writing one clears them.
// Writes `reg` once without reading it: the selected bits are written as ones
// and all other bits as zeros. This also clears any ordinary read-write bits
// outside `mask`.
template<writable_register Reg>
void clear_w1(Reg& reg, mask<register_value_t<Reg>> mask)
{
  reg = mask.value();
}

// Clears the flags of `reg` selected by `mask` if writing zero clears them.
// Writes `reg` once without reading it: the selected bits are written as zeros
// and all other bits as ones. This also sets any ordinary read-write bits
// outside `mask`.
template<writable_register Reg>
void clear_w0(Reg& reg, mask<register_value_t<Reg>> mask)
{
  reg = static_cast<register_value_t<Reg>>(~mask.value());
}

} // namespace emb::mmio2
