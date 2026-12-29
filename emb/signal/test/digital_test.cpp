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

struct source {
  emb::signal::state read() const;
};

struct sink {
  void set(emb::signal::state);
};

struct raw_line {
  emb::signal::level read() const;
  void set(emb::signal::level);
};

struct wrong_signature {
  emb::signal::state read();
  bool set(emb::signal::state);
};

struct lvalue_only {
  void set(emb::signal::state&);
};

static_assert(emb::signal::input<source>);
static_assert(!emb::signal::output<source>);
static_assert(emb::signal::output<sink>);
static_assert(!emb::signal::input<sink>);
static_assert(!emb::signal::input<raw_line>);
static_assert(!emb::signal::output<raw_line>);
static_assert(!emb::signal::input<wrong_signature>);
static_assert(!emb::signal::input<wrong_signature&>);
static_assert(!emb::signal::output<wrong_signature>);
static_assert(!emb::signal::output<lvalue_only>);

} // namespace
