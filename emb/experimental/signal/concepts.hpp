#pragma once

#include <emb/experimental/signal/operations.hpp>

#include <concepts>
#include <type_traits>

namespace emb::experimental::signal {

template<typename S, typename X>
concept forward_stage_for = std::invocable<decltype(forward), S const&, X>;

template<typename S, typename Y>
concept inverse_stage_for = std::invocable<decltype(inverse), S const&, Y>;

// The round trip must recover the input type. The error in the value depends
// on the stage, e.g. the resolution of a quantizer.
template<typename S, typename X>
concept bidirectional_stage_for =
    forward_stage_for<S, X> && requires(S const& s, X x) {
      { inverse(s, forward(s, x)) } -> std::same_as<std::remove_cvref_t<X>>;
    };

} // namespace emb::experimental::signal
