#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/detail/inspection.hpp>

namespace emb::fsm::detail {

template<typename Machine, typename Layout, typename Leaves>
class functional_storage;

// A value always denotes one leaf. Its special members follow those of the
// variant; the hierarchy adds neither per-instance data nor an inactive slot.
template<typename Machine, typename Layout, typename... Leaves>
class functional_storage<Machine, Layout, typelist<Leaves...>>
    : public inspection<Layout> {
  static_assert(check_state_ids<Leaves...>(),
                "State::id values must be unique");
  static_assert((std::is_move_constructible_v<Leaves> && ...),
                "every leaf must be move-constructible");
  friend Machine;
  using nodes = typename Layout::states;
  using first = typelist_element_t<0, typelist<Leaves...>>;
  std::variant<Leaves...> leaf_;

  template<typename S, typename... Args>
  constexpr explicit functional_storage(std::in_place_type_t<S> tag,
                                        Args&&... args)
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
  using state_id_type = std::remove_cv_t<decltype(first::id)>;

  [[nodiscard]] constexpr state_id_type id() const
  {
    static constexpr std::array ids{Leaves::id...};
    return ids[index()];
  }

  template<listed_in<nodes> S>
  [[nodiscard]] constexpr bool is() const noexcept
  {
    if constexpr (listed_in<S, typelist<Leaves...>>)
      return std::holds_alternative<S>(leaf_);
    else
      return Layout::template contains<S>(index());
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

  template<typename Visitor>
  constexpr decltype(auto) visit(Visitor&& visitor) const
  {
    return std::visit(std::forward<Visitor>(visitor), leaf_);
  }
};

} // namespace emb::fsm::detail

#endif
