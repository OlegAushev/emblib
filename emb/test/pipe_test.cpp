#include <emb/pipe.hpp>

#include <cassert>
#include <functional>
#include <type_traits>

// deliberately outside emb and without a single using-declaration: a chain has
// to compile on the strength of the steps alone
namespace {

using emb::pipe::defer;
using emb::pipe::fn;
using emb::pipe::store;
using emb::pipe::tap;
using emb::pipe::with;

struct twice : emb::pipe::pipeable<twice> {
  static constexpr float operator()(float x)
  {
    return x * 2.f;
  }
};

struct add_one : emb::pipe::pipeable<add_one> {
  static constexpr float operator()(float x)
  {
    return x + 1.f;
  }
};

struct to_int : emb::pipe::pipeable<to_int> {
  static constexpr int operator()(float x)
  {
    return static_cast<int>(x);
  }
};

// a step that copies its argument where it is constructed
struct offset : emb::pipe::pipeable<offset> {
  float k;

  constexpr explicit offset(float k_) : k{k_} {}

  constexpr float operator()(float x) const
  {
    return x + k;
  }
};

// a callable that is not a step, and the same thing lifted into one
struct plain {
  constexpr float operator()(float x) const
  {
    return x + 100.f;
  }
};

template<typename T, typename P>
concept pipes_into = requires(T t, P p) { t | p; };

// ---- what may be piped -----------------------------------------------------

static_assert(emb::pipe::some_pipeable<twice>);
static_assert(!emb::pipe::some_pipeable<plain>);

static_assert(pipes_into<twice, decltype(fn(plain{}))>);
static_assert(!pipes_into<float, twice>);
static_assert(!pipes_into<float, decltype(fn(plain{}))>);
static_assert(!pipes_into<twice, plain>);
static_assert(!pipes_into<plain, twice>);
static_assert(!pipes_into<plain, decltype(tap([](auto const&) {}))>);
static_assert(!pipes_into<char const*, twice>);
static_assert(!pipes_into<float, plain>);
static_assert((1 | 2) == 3);

// ---- what a step accepts ---------------------------------------------------

static_assert(emb::pipe::pipeable_for<to_int, float>);
static_assert(!emb::pipe::pipeable_for<to_int, char const*>);
static_assert(std::is_same_v<emb::pipe::output_t<to_int, float>, int>);

struct mutable_step : emb::pipe::pipeable<mutable_step> {
  int operator()(int);
};

static_assert(!emb::pipe::pipeable_for<mutable_step&, int>);
static_assert(!std::invocable<decltype(mutable_step{} | twice{}), int>);

// ---- composition -----------------------------------------------------------

// a chain of steps is a step, flattened into one type rather than nested ones
static_assert(emb::pipe::some_pipeable<decltype(twice{} | add_one{})>);
static_assert(std::is_same_v<decltype(twice{} | add_one{} | to_int{}),
                             emb::pipe::composed<twice, add_one, to_int>>);
static_assert(std::is_same_v<decltype((twice{} | add_one{}) | to_int{}),
                             decltype(twice{} | (add_one{} | to_int{}))>);

// and steps that carry nothing compose into a chain that costs nothing to
// carry: the distinct pipeable<Self> bases let the empty steps overlap
static_assert(sizeof(twice{} | add_one{} | to_int{}) == 1);

// A bad input, an incompatible intermediate result and a void intermediate
// all fail at the call boundary, including in a requires expression.
constexpr auto text = fn([](float) { return "text"; });
constexpr auto sink = fn([](float) {});
static_assert(!std::invocable<decltype(twice{} | add_one{}), char const*>);
static_assert(!std::invocable<decltype(twice{} | text | add_one{}), float>);
static_assert(!std::invocable<decltype(sink | twice{}), float>);
static_assert(std::invocable<decltype(twice{} | sink), float>);

constexpr bool test_composition()
{
  assert(twice{}(3.f) == 6.f);
  assert((twice{} | add_one{})(3.f) == 7.f);

  // composition is associative and the order is left to right
  assert((twice{} | add_one{} | to_int{})(3.f) == 7);
  assert((add_one{} | twice{} | to_int{})(3.f) == 8);

  // a pipeline is a value: name it once, apply it twice
  [[maybe_unused]] constexpr auto pipeline = twice{} | add_one{};
  assert(pipeline(1.f) == 3.f);
  assert(pipeline(10.f) == 21.f);

  return true;
}

// ---- lifting ---------------------------------------------------------------

constexpr bool test_fn()
{
  assert(fn(plain{})(1.f) == 101.f);
  assert(fn([](float x) { return x * 3.f; })(1.f) == 3.f);
  assert((twice{} | fn(plain{}))(1.f) == 102.f);

  // a step may change the type the chain carries
  assert(fn([](float x) { return static_cast<int>(x) * 2; })(2.5f) == 4);

  return true;
}

// ---- side effects ----------------------------------------------------------

constexpr bool test_store_and_tap()
{
  [[maybe_unused]] float seen = 0.f;
  [[maybe_unused]] float kept = 0.f;

  auto const pipeline =
      twice{} | store(kept) | tap([&](float x) { seen = x + 1.f; }) | add_one{};
  assert(kept == 0.f && seen == 0.f);
  [[maybe_unused]] float const out = pipeline(3.f);

  assert(out == 7.f);
  assert(kept == 6.f); // what passed, unchanged
  assert(seen == 7.f); // the observer saw the same value

  // store writes wherever the value is assignable, not only to its own type
  [[maybe_unused]] double wide = 0.;
  assert(store(wide)(2.f) == 2.f);
  assert(wide == 2.);

  return true;
}

// ---- bound arguments -------------------------------------------------------

constexpr float scale(float x, float k)
{
  return x * k;
}

constexpr bool test_with()
{
  // by value: the argument is copied where with() is written
  {
    float k = 2.f;
    [[maybe_unused]] auto const step = with(scale, k);
    k = 10.f;
    assert(step(3.f) == 6.f);
  }

  // std::ref: the argument is read at the moment the step runs
  {
    float k = 2.f;
    [[maybe_unused]] auto const step = with(scale, std::ref(k));
    k = 10.f;
    assert(step(3.f) == 30.f);
  }

  // more than one bound argument, in the order written
  [[maybe_unused]] auto const step =
      with([](float x, float a, float b) { return (x + a) * b; }, 2.f, 10.f);
  assert(step(1.f) == 30.f);

  return true;
}

// ---- deferred construction -------------------------------------------------

static_assert(
    emb::pipe::some_pipeable<decltype(defer([] { return twice{}; }))>);

// the factory has to make a step, and one that takes what the chain carries
static_assert(
    emb::pipe::pipeable_for<decltype(defer([] { return twice{}; })), float>);
static_assert(
    !emb::pipe::pipeable_for<decltype(defer([] { return plain{}; })), float>);
static_assert(!emb::pipe::pipeable_for<decltype(defer([] { return to_int{}; })),
                                       char const*>);

constexpr bool test_defer()
{
  // a step built where it is written keeps what it was given then; a deferred
  // one is built when it runs
  {
    float k = 2.f;
    [[maybe_unused]] auto const early = offset{k};
    [[maybe_unused]] auto const late = defer([&] { return offset{k}; });
    k = 10.f;
    assert(early(1.f) == 3.f);
    assert(late(1.f) == 11.f);
  }

  // in a chain: the step sees what an earlier step stored
  {
    [[maybe_unused]] float m = 0.f;
    [[maybe_unused]] float const out =
        (twice{} | store(m) | defer([&] { return offset{m}; }))(3.f);
    assert(m == 6.f);
    assert(out == 12.f);
  }

  // the factory runs every time the step does
  {
    [[maybe_unused]] int made = 0;
    [[maybe_unused]] auto const step = defer([&] {
      ++made;
      return twice{};
    });
    assert(step(1.f) == 2.f);
    assert(step(2.f) == 4.f);
    assert(made == 2);
  }

  // what the factory makes may be a pipeline, and the result composes
  assert(defer([] { return twice{} | add_one{}; })(1.f) == 3.f);
  assert((add_one{} | defer([] { return twice{}; }) | to_int{})(1.f) == 4);

  return true;
}

static_assert(test_composition());
static_assert(test_fn());
static_assert(test_store_and_tap());
static_assert(test_with());
static_assert(test_defer());

} // namespace
