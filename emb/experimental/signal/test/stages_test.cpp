#include <emb/experimental/signal.hpp>
#include <emb/units/electrical.hpp>
#include <emb/units/pressure.hpp>

#include <cstdint>
#include <limits>
#include <type_traits>

namespace {

namespace s = emb::experimental::signal;
using namespace emb::units;
using code = std::uint16_t;

static_assert(s::bidirectional_stage_for<decltype(s::identity), code>);
static_assert(s::bidirectional_stage_for<decltype(s::negate), float>);
static_assert(!s::forward_stage_for<decltype(s::negate), code>);
static_assert(!s::inverse_stage_for<decltype(s::negate), unsigned>);
static_assert(s::inverse(s::negate, amp_f32{2.f}) == amp_f32{-2.f});

constexpr auto gain = s::scale(-2.f);
static_assert(s::forward(gain, amp_f32{2.f}) == amp_f32{-4.f});
static_assert(s::inverse(gain, volt_f32{-6.f}) == volt_f32{3.f});
static_assert(s::round_trips(gain | s::offset(3.f), 8.f, 1e-6f));

template<typename K>
concept scalable = requires(K k) { s::scale(k); };

static_assert(scalable<float> && scalable<double>);
static_assert(!scalable<int> && !scalable<unsigned>);
static_assert(!scalable<amp_f32>);

// With binary32 these products differ from division by 13.
constexpr auto resistance = s::scale(ohm_f32{13.f});
constexpr auto conductance = s::scale(1 / ohm_f32{13.f});
static_assert(s::bidirectional_stage_for<decltype(resistance), amp_f32>);
static_assert(s::bidirectional_stage_for<decltype(conductance), volt_f32>);
static_assert(!s::forward_stage_for<decltype(resistance), volt_f32>);
static_assert(!s::inverse_stage_for<decltype(resistance), amp_f32>);
static_assert(s::inverse(s::scale(13.f), 3.f) == 3.f * (1 / 13.f));
static_assert(s::inverse(resistance, volt_f32{3.f})
              == s::forward(conductance, volt_f32{3.f}));

constexpr auto hall = s::proportional(amp_f32{500.f}, amp_f32{0.1f});
constexpr auto current =
    s::negate | hall | resistance | s::offset(volt_f32{1.65f});
static_assert(emb::approx(s::forward(current, amp_f32{500.f}),
                          volt_f32{0.35f},
                          volt_f32{1e-6f}));
static_assert(s::round_trips(current, amp_f32{-500.f}, amp_f32{1e-3f}));

// A falling characteristic, with extrapolation past the rated interval.
constexpr auto pressure =
    s::affine(s::point{megapascal_f32{0.f}, amp_f32{0.020f}},
              s::point{megapascal_f32{2.5f}, amp_f32{0.004f}});
static_assert(emb::approx(s::forward(pressure, megapascal_f32{5.f}),
                          amp_f32{-0.012f},
                          amp_f32{1e-7f}));
static_assert(emb::approx(s::inverse(pressure, amp_f32{0.012f}),
                          megapascal_f32{1.25f},
                          megapascal_f32{1e-5f}));

constexpr auto quantizer = s::stage<volt_f32, code>(
    [](volt_f32 v) { return static_cast<code>(v.value * 1000.f); },
    [](code x) { return volt_f32{x / 1000.f}; });
static_assert(s::inverse(quantizer, code{1500}) == volt_f32{1.5f});
static_assert(!s::inverse_stage_for<decltype(quantizer), int>);
static_assert(!s::inverse_stage_for<decltype(quantizer), float>);
static_assert(s::round_trips(quantizer, volt_f32{1.0005f}, volt_f32{0.001f}));
static_assert(!s::round_trips(quantizer, volt_f32{1.0005f}, volt_f32{0.0001f}));

constexpr auto active_low = s::logic(s::polarity::active_low);
static_assert(s::forward(active_low, s::state::active) == s::level::low);
static_assert(s::inverse(active_low, s::level::high) == s::state::inactive);

// Creation checks run in constant evaluation even in a release build.
template<auto Make>
concept constant_stage =
    requires { typename std::bool_constant<(Make(), true)>; };

static_assert(constant_stage<[] { return s::scale(1.f); }>);
static_assert(!constant_stage<[] { return s::scale(0.f); }>);
static_assert(!constant_stage<[] { return s::scale(ohm_f32{}); }>);
static_assert(!constant_stage<[] { return s::scale(siemens_f32{}); }>);
static_assert(!constant_stage<[] {
  return s::scale(std::numeric_limits<float>::infinity());
}>);
static_assert(!constant_stage<[] {
  return s::scale(std::numeric_limits<float>::denorm_min());
}>);
static_assert(
    !constant_stage<[] { return s::proportional(amp_f32{}, volt_f32{1.f}); }>);
static_assert(
    !constant_stage<[] { return s::proportional(amp_f32{1.f}, volt_f32{}); }>);
static_assert(!constant_stage<[] {
  return s::affine(s::point{amp_f32{}, volt_f32{}},
                   s::point{amp_f32{1.f}, volt_f32{}});
}>);

} // namespace
