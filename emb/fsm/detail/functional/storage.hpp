#pragma once

#if __cplusplus >= 202300

#include <emb/meta/typelist.hpp>
#include <emb/panic.hpp>

#include <functional>
#include <utility>
#include <variant>

namespace emb::fsm::detail::functional {

template<typename Machine, typename Layout, typename Leaves>
class storage;

// A value always denotes one leaf. Its special members follow those of the
// variant; the hierarchy adds neither per-instance data nor an inactive slot.
template<typename Machine, typename Layout, typename... Leaves>
class storage<Machine, Layout, typelist<Leaves...>> {
  static_assert((std::is_move_constructible_v<Leaves> && ...),
                "every leaf must be move-constructible");
  friend Machine;
  using nodes = typename Layout::states;
  std::variant<Leaves...> leaf_;

  template<typename S, typename... Args>
  constexpr explicit storage(std::in_place_type_t<S> tag, Args&&... args)
      : leaf_(tag, std::forward<Args>(args)...)
  {
  }

  constexpr std::size_t index() const
  {
    if (leaf_.valueless_by_exception()) EMB_PANIC("fsm: valueless state");
    return leaf_.index();
  }
public:
  using machine_type = Machine;

  template<listed_in<nodes> S>
  [[nodiscard]] constexpr bool is() const noexcept
  {
    if constexpr (listed_in<S, typelist<Leaves...>>)
      return std::holds_alternative<S>(leaf_);
    else
      return Layout::template contains<S>(index());
  }

  template<listed_in<nodes>... S>
    requires(sizeof...(S) >= 2) && duplicate_free_typelist<typelist<S...>>
  [[nodiscard]] constexpr bool is_any_of(this auto const& self) noexcept
  {
    return (self.template is<S>() || ...);
  }

  template<listed_in<nodes> S>
  [[nodiscard]] constexpr S const* get_if() const noexcept
  {
    if constexpr (listed_in<S, typelist<Leaves...>>)
      return std::get_if<S>(&leaf_);
    else {
      static constexpr S marker{};
      return is<S>() ? &marker : nullptr;
    }
  }

  template<listed_in<nodes> S>
  [[nodiscard]] constexpr S const& get(this auto& self)
  {
    auto const* s = self.template get_if<S>();
    EMB_PRE(s != nullptr);
    return *s;
  }

  template<typename Visitor>
  constexpr decltype(auto) visit(Visitor&& visitor) const
  {
    return std::visit(std::forward<Visitor>(visitor), leaf_);
  }

  template<typename Visitor>
  constexpr void for_each_active(this auto& self, Visitor&& visitor)
  {
    self.visit([&]<typename S>(this auto const& walk, S const& state) -> void {
      using parent = typename Layout::template parent<S>;
      if constexpr (!std::same_as<parent, void>)
        walk(self.template get<parent>());
      std::invoke(visitor, state);
    });
  }

  template<typename T, typename F>
  [[nodiscard]] constexpr T fold_active(this auto& self, T init, F&& f)
  {
    self.for_each_active([&](auto const& state) {
      init = std::invoke(f, std::move(init), state);
    });
    return init;
  }
};

} // namespace emb::fsm::detail::functional

#endif
