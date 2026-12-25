#pragma once

#if __cplusplus >= 202300

#include <emb/meta/typelist.hpp>
#include <emb/panic.hpp>

#include <array>
#include <functional>
#include <optional>
#include <tuple>
#include <utility>
#include <variant>

namespace emb::fsm::detail {

// A visit can run inside a handler or another visit. Keep the outer guard
// in force when the nested visit returns.
class [[nodiscard]] inspection_guard {
  bool& executing_;
  bool const previous_;
public:
  constexpr explicit inspection_guard(bool& executing) noexcept
      : executing_(executing), previous_(std::exchange(executing, true))
  {
  }
  inspection_guard(inspection_guard const&) = delete;
  inspection_guard& operator=(inspection_guard const&) = delete;
  constexpr ~inspection_guard()
  {
    executing_ = previous_;
  }
};

template<typename S>
concept state_with_id = requires {
  requires std::integral<std::remove_cv_t<decltype(S::id)>>
               || std::is_enum_v<std::remove_cv_t<decltype(S::id)>>;
  typename std::integral_constant<decltype(S::id), S::id>;
};

template<typename First, typename... Rest>
consteval bool check_state_ids()
{
  static_assert(
      state_with_id<First> && (state_with_id<Rest> && ...),
      "every leaf must declare a static integral or enum constant id");
  using id_type = std::remove_cv_t<decltype(First::id)>;
  static_assert(
      (std::same_as<id_type, std::remove_cv_t<decltype(Rest::id)>> && ...),
      "all State::id values must have the same type");
  constexpr std::array ids{First::id, Rest::id...};
  for (auto i = 0uz; i < ids.size(); ++i) {
    for (auto j = i + 1; j < ids.size(); ++j) {
      if (ids[i] == ids[j]) return false;
    }
  }
  return true;
}

template<typename Machine, typename Layout, typename Leaves, bool ReadOnly>
class storage;

// Only the machine can replace nodes. The extra alternative in each slot
// represents an inactive level and is never passed to a visitor.
template<typename Machine, typename Layout, bool ReadOnly, typename... Leaves>
class storage<Machine, Layout, typelist<Leaves...>, ReadOnly> {
  static_assert(check_state_ids<Leaves...>(),
                "State::id values must be unique");
  static_assert((std::is_move_constructible_v<Leaves> && ...),
                "every leaf must be move-constructible");
  friend Machine;
  using nodes = typename Layout::states;
  using first = typelist_element_t<0, typelist<Leaves...>>;
  [[no_unique_address]] typename Layout::levels levels_;
  std::variant<std::monostate, Leaves...> leaf_;
  mutable bool executing_ = false;

  // Functional states can only be replaced by applying a reaction. Keep the
  // machine's private slots writable while exposing const nodes to callers.
  constexpr auto& view(this auto& self)
  {
    if constexpr (ReadOnly)
      return std::as_const(self);
    else
      return self;
  }

  template<typename S>
  constexpr auto& slot(this auto& self)
  {
    if constexpr (listed_in<S, typelist<Leaves...>>)
      return self.leaf_;
    else
      return std::get<Layout::template depth<S>>(self.levels_);
  }
public:
  using machine_type = Machine;
  using state_id_type = std::remove_cv_t<decltype(first::id)>;

  constexpr storage() = default;
  storage(storage const&) = delete;
  storage& operator=(storage const&) = delete;
  storage(storage&&) = delete;
  storage& operator=(storage&&) = delete;

  [[nodiscard]] constexpr bool active() const noexcept
  {
    return leaf_.index() != 0 && !leaf_.valueless_by_exception();
  }

  [[nodiscard]] constexpr state_id_type id() const
  {
    EMB_PRE(active());
    static constexpr std::array ids{Leaves::id...};
    return ids[leaf_.index() - 1];
  }

  [[nodiscard]] constexpr std::optional<state_id_type> try_id() const
  {
    if (!active()) return std::nullopt;
    return id();
  }

  template<listed_in<nodes> S>
  [[nodiscard]] constexpr bool is() const noexcept
  {
    return std::holds_alternative<S>(slot<S>());
  }

  template<listed_in<nodes>... S>
    requires(sizeof...(S) >= 2) && duplicate_free_typelist<typelist<S...>>
  [[nodiscard]] constexpr bool is_any_of() const noexcept
  {
    return (is<S>() || ...);
  }

  template<listed_in<nodes> S>
  [[nodiscard]] constexpr auto* get_if(this auto& self) noexcept
  {
    return std::get_if<S>(&self.view().template slot<S>());
  }

  template<listed_in<nodes> S>
  [[nodiscard]] constexpr auto& get(this auto& self)
  {
    auto* s = self.template get_if<S>();
    EMB_PRE(s != nullptr);
    return *s;
  }

  template<typename Visitor>
  constexpr decltype(auto) visit(this auto& self, Visitor&& visitor)
  {
    inspection_guard guard(self.executing_);
    if (!self.active()) EMB_PANIC("fsm: visit while inactive");
    using first_ref = decltype(self.template get<first>());
    using result = std::invoke_result_t<Visitor, first_ref>;
    return std::visit(
        [&]<typename S>(S& s) -> result {
          if constexpr (std::same_as<std::remove_const_t<S>, std::monostate>)
            std::unreachable();
          else {
            static_assert(
                std::same_as<result, std::invoke_result_t<Visitor, S&>>,
                "the visitor must return the same type for every leaf");
            return std::invoke(std::forward<Visitor>(visitor), s);
          }
        },
        self.view().leaf_);
  }

  // Visit each active state from root to leaf under a single inspection guard.
  // Invoke the same visitor as an lvalue at every level.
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

  // Fold the active path from root to leaf, keeping the accumulator type T.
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
