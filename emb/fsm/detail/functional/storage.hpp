#pragma once

#if __cplusplus >= 202300

#include <emb/meta/typelist.hpp>
#include <emb/panic.hpp>

#include <concepts>
#include <type_traits>
#include <utility>
#include <variant>

namespace emb::fsm::detail::functional {

// Copying, moving and assigning a state value follow the rules of the variant.
template<typename Machine, typename... States>
class storage {
  static_assert((std::is_move_constructible_v<States> && ...),
                "every state must be move-constructible");
  friend Machine;
  using state_list = typelist<States...>;
  std::variant<States...> state_;

  template<typename S, typename... Args>
  constexpr explicit storage(std::in_place_type_t<S> tag, Args&&... args)
      : state_(tag, std::forward<Args>(args)...)
  {
  }
public:
  using machine_type = Machine;

  template<typename S>
    requires listed_in<std::remove_cvref_t<S>, state_list>
          && std::constructible_from<std::remove_cvref_t<S>, S>
  constexpr storage(S&& state)
      : state_(std::in_place_type<std::remove_cvref_t<S>>,
               std::forward<S>(state))
  {
  }

  template<listed_in<state_list> S>
  [[nodiscard]] constexpr bool is() const noexcept
  {
    return std::holds_alternative<S>(state_);
  }

  template<listed_in<state_list>... S>
    requires(sizeof...(S) >= 2) && duplicate_free_typelist<typelist<S...>>
  [[nodiscard]] constexpr bool is_any_of() const noexcept
  {
    return (is<S>() || ...);
  }

  template<listed_in<state_list> S>
  [[nodiscard]] constexpr S const* get_if() const noexcept
  {
    return std::get_if<S>(&state_);
  }

  template<listed_in<state_list> S>
  [[nodiscard]] constexpr S const& get(this auto& self)
  {
    auto const* s = self.template get_if<S>();
    EMB_PRE(s != nullptr);
    return *s;
  }

  template<typename Visitor>
  constexpr decltype(auto) visit(Visitor&& visitor) const
  {
    return std::visit(std::forward<Visitor>(visitor), state_);
  }
};

} // namespace emb::fsm::detail::functional

#endif
