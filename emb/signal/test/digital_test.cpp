#include <emb/signal/digital.hpp>

namespace {

using enum emb::signal::level;
using enum emb::signal::polarity;
using enum emb::signal::state;

static_assert((!low) == high);
static_assert((!high) == low);

static_assert(to_state(low, active_high) == inactive);
static_assert(to_state(high, active_high) == active);
static_assert(to_state(low, active_low) == active);
static_assert(to_state(high, active_low) == inactive);

static_assert(to_level(inactive, active_high) == low);
static_assert(to_level(active, active_high) == high);
static_assert(to_level(inactive, active_low) == high);
static_assert(to_level(active, active_low) == low);

} // namespace
