#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/layout.hpp>
#include <emb/panic.hpp>

#include <functional>

namespace emb::fsm::detail {

// Both storages define is, get_if and visit. They determine the lifetime
// and constness of the objects exposed by all other queries.
template<typename Layout>
struct inspection {
  template<listed_in<typename Layout::states>... S>
    requires(sizeof...(S) >= 2) && duplicate_free_typelist<typelist<S...>>
  [[nodiscard]] constexpr bool is_any_of(this auto const& self) noexcept
  {
    return (self.template is<S>() || ...);
  }

  template<listed_in<typename Layout::states> S>
  [[nodiscard]] constexpr auto& get(this auto& self)
  {
    auto* s = self.template get_if<S>();
    EMB_PRE(s != nullptr);
    return *s;
  }

  // A single leaf visit covers the whole walk, including the ancestors.
  template<typename Visitor>
  constexpr void for_each_active(this auto& self, Visitor&& visitor)
  {
    self.visit([&](this auto const& walk, auto& state) -> void {
      using S = std::remove_cvref_t<decltype(state)>;
      using parent = typename Layout::template parent<S>;
      if constexpr (!std::same_as<parent, void>)
        walk(self.template get<parent>());
      std::invoke(visitor, state);
    });
  }

  template<typename T, typename F>
  [[nodiscard]] constexpr T fold_active(this auto& self, T init, F&& f)
  {
    self.for_each_active(
        [&](auto& state) { init = std::invoke(f, std::move(init), state); });
    return init;
  }
};

} // namespace emb::fsm::detail

#endif
