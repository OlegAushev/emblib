#pragma once

#include <emb/experimental/signal/stage.hpp>
#include <emb/signal/digital.hpp>

namespace emb::experimental::signal {

using emb::signal::level;
using emb::signal::polarity;
using emb::signal::state;

// Maps the logical state to the physical pin level for this polarity.
[[nodiscard]] constexpr auto logic(polarity p)
{
  return stage<state, level>([p](state x) { return to_level(x, p); },
                             [p](level y) { return to_state(y, p); });
}

} // namespace emb::experimental::signal
