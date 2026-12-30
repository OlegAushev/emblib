#include <emb/experimental/signal.hpp>
#include <emb/units/electrical.hpp>

#include <concepts>
#include <functional>

namespace {

namespace s = emb::experimental::signal;
namespace p = emb::pipe;
using namespace emb::units;

// External stages can supply either free functions or hidden friends.
namespace board {

struct trim {
  amp_f32 zero;
};

constexpr amp_f32 signal_forward(trim t, amp_f32 x)
{
  return x + t.zero;
}

constexpr amp_f32 signal_inverse(trim t, amp_f32 y)
{
  return y - t.zero;
}

// The only ADL hooks are signal_forward and signal_inverse.
void compose(trim, s::identity_t) = delete;

struct sense_only {
  friend constexpr amp_f32 signal_inverse(sense_only, volt_f32 v)
  {
    return amp_f32{v.value / 2.f};
  }
};

struct members_only {
  static constexpr float forward(float x)
  {
    return x;
  }

  static constexpr float inverse(float y)
  {
    return y;
  }
};

} // namespace board

static_assert(!s::forward_stage_for<board::members_only, float>);
static_assert(!s::inverse_stage_for<board::members_only, float>);
static_assert(s::bidirectional_stage_for<board::trim, amp_f32>);
static_assert(!s::forward_stage_for<board::trim, volt_f32>);
static_assert(
    s::forward_stage_for<decltype(board::trim{} | s::identity), amp_f32>);

constexpr auto one_way =
    s::compose(board::trim{amp_f32{1.f}}, board::sense_only{});
static_assert(s::inverse_stage_for<decltype(one_way), volt_f32>);
static_assert(!s::forward_stage_for<decltype(one_way), amp_f32>);
static_assert(!s::bidirectional_stage_for<decltype(one_way), amp_f32>);
static_assert(!std::invocable<decltype(s::forward(one_way)), amp_f32>);
static_assert(s::inverse(one_way, volt_f32{6.f}) == amp_f32{2.f});
constexpr auto other_way = s::reverse(one_way);
static_assert(s::forward(other_way, volt_f32{6.f}) == amp_f32{2.f});
static_assert(!s::inverse_stage_for<decltype(other_way), amp_f32>);

constexpr auto r = s::scale(ohm_f32{2.f});
constexpr auto bias = s::offset(volt_f32{1.f});
constexpr auto sensor = board::trim{amp_f32{1.f}} | r | bias;
static_assert(!std::invocable<decltype(sensor), amp_f32>);
static_assert(s::bidirectional_stage_for<decltype(sensor), amp_f32>);
static_assert(s::forward(sensor, amp_f32{2.f}) == volt_f32{7.f});
static_assert(s::inverse(sensor, volt_f32{7.f}) == amp_f32{2.f});
static_assert(s::forward(s::reverse(sensor), volt_f32{7.f}) == amp_f32{2.f});
static_assert(s::inverse(s::reverse(sensor), amp_f32{2.f}) == volt_f32{7.f});
static_assert(std::same_as<decltype(board::trim{} | (r | bias)),
                           decltype((board::trim{} | r) | bias)>);

// The mismatch is in the middle of the path in both directions.
constexpr auto mismatch = s::negate | r | s::offset(amp_f32{}) | s::identity;
static_assert(!s::forward_stage_for<decltype(mismatch), amp_f32>);
static_assert(!s::inverse_stage_for<decltype(mismatch), amp_f32>);
static_assert(!std::invocable<decltype(s::forward(mismatch)), amp_f32>);
static_assert(!std::invocable<decltype(s::inverse(mismatch)), amp_f32>);

template<typename L, typename R>
concept pipes_into = requires(L l, R right) { l | right; };

using observer = decltype(p::tap([](auto const&) {}));
static_assert(!pipes_into<decltype(sensor), observer>);
static_assert(!pipes_into<observer, decltype(sensor)>);
static_assert(!pipes_into<decltype(sensor), decltype(s::inverse(r))>);
static_assert(!pipes_into<amp_f32, decltype(r)>);
static_assert(!pipes_into<decltype(r), volt_f32>);
static_assert(!pipes_into<float, decltype(s::identity)>);
static_assert(pipes_into<decltype(s::inverse(sensor)), observer>);

static_assert([] {
  auto path = sensor;
  auto const snapshot = s::inverse(path);
  auto const live = s::inverse(std::cref(path));
  std::get<0>(path.stages).zero = amp_f32{2.f};
  return snapshot(volt_f32{7.f}) == amp_f32{2.f}
      && live(volt_f32{7.f}) == amp_f32{1.f};
}());

static_assert([] {
  unsigned calls = 0;
  volt_f32 seen{};
  auto const observer_step = p::tap([&](volt_f32 v) {
    ++calls;
    seen = v;
  });
  auto const path = r | s::on_inverse(observer_step) | bias;
  auto const measure = s::inverse(bias) | observer_step | s::inverse(r);
  if (calls != 0) return false;
  auto const v = s::forward(path, amp_f32{3.f});
  if (calls != 0 || v != volt_f32{7.f}) return false;
  auto const i = s::inverse(path, v);
  if (calls != 1 || seen != volt_f32{6.f}) return false;
  return measure(v) == i && calls == 2;
}());

static_assert([] {
  volt_f32 seen{};
  auto const path = r | s::on_forward(p::store(seen)) | bias;
  if (s::inverse(path, volt_f32{7.f}) != amp_f32{3.f}) return false;
  if (seen != volt_f32{}) return false;
  return s::forward(path, amp_f32{3.f}) == volt_f32{7.f}
      && seen == volt_f32{6.f};
}());

constexpr auto change_unit = s::on_inverse(s::inverse(r));
static_assert(!s::inverse_stage_for<decltype(change_unit), volt_f32>);

} // namespace
