#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/hierarchy.hpp>
#include <emb/panic.hpp>

#include <functional>
#include <memory>
#include <utility>
#include <variant>

namespace emb::fsm {

template<typename Root>
class state_machine;
template<typename Root>
class path;
template<typename State>
class node;

namespace detail {

// emplace needs a public constructor. Only the owner and its machine have
// the key to create a linked node.
class construction_key {
  template<typename>
  friend class fsm::path;
  template<typename>
  friend class fsm::state_machine;
  explicit constexpr construction_key() = default;
public:
  construction_key(construction_key const&) = delete;
};

enum class phase : std::uint8_t {
  idle,
  executing,
  rebuilding
};

constexpr void check_read(phase current) noexcept
{
  if (current == phase::rebuilding)
    EMB_PANIC("fsm: access during reconstruction");
}

class [[nodiscard]] operation {
  phase& current_;
  phase previous_;
public:
  constexpr explicit operation(phase& current, bool inspect = false) noexcept
      : current_(current), previous_(current)
  {
    check_read(current);
    if (!inspect && current != phase::idle)
      EMB_PANIC("fsm: recursive execution");
    current = phase::executing;
  }
  operation(operation const&) = delete;
  constexpr ~operation()
  {
    current_ = previous_;
  }
};

template<typename S>
struct links {
  using parent = phase;
};

template<child S>
struct links<S> {
  using parent = fsm::node<typename S::parent_state>;
};

template<typename... C>
auto child_slot(typelist<C...>)
    -> std::variant<std::monostate, fsm::node<C>...>;

template<typename S>
struct children {
  struct type {};
};

template<branch S>
struct children<S> {
  using type = decltype(child_slot(typename S::child_states{}));
};

} // namespace detail

// A node lives at a fixed address inside its parent's child slot. The root
// links to the owner's phase instead, so saved node references also see the
// guard while the tree is being modified.
template<typename State>
class node : public State {
  template<typename>
  friend class node;
  template<typename>
  friend class path;
  template<typename>
  friend class state_machine;

  using link = typename detail::links<State>::parent;
  link& up_;
  [[no_unique_address]] typename detail::children<State>::type children_;

  constexpr void check() const noexcept
  {
    if constexpr (detail::child<State>)
      up_.check();
    else
      detail::check_read(up_);
  }

  // The machine also uses this walk between emplace calls, when no public
  // inspection is allowed. Stop at the first inactive edge.
  template<typename T>
  constexpr auto* find(this auto& self) noexcept
  {
    if constexpr (std::same_as<T, State>)
      return std::addressof(self);
    else {
      auto* p = self.template find<typename T::parent_state>();
      return p ? std::get_if<node<T>>(&p->children_) : nullptr;
    }
  }

public:
  using state_type = State;

  template<typename... Args>
  constexpr node(detail::construction_key&&, link& up, Args&&... args)
      : State(std::forward<Args>(args)...), up_(up)
  {
  }
  node(node const&) = delete;
  node(node&&) = delete;
  node& operator=(node const&) = delete;
  node& operator=(node&&) = delete;

  [[nodiscard]] constexpr auto& parent(this auto& self) noexcept
    requires detail::child<State>
  {
    self.check();
    return std::forward_like<decltype(self)>(self.up_);
  }

  [[nodiscard]] constexpr auto& root(this auto& self) noexcept
  {
    // Follow only live parent links. Check the phase once, at the root.
    if constexpr (detail::child<State>)
      return std::forward_like<decltype(self)>(self.up_.root());
    else {
      self.check();
      return self;
    }
  }

  template<typename T>
    requires(detail::descendant<State, T>
             && std::same_as<detail::root_t<T>, detail::root_t<State>>)
  [[nodiscard]] constexpr auto& ancestor(this auto& self) noexcept
  {
    if constexpr (std::same_as<T, typename State::parent_state>)
      return self.parent();
    else
      return std::forward_like<decltype(self)>(self.up_.template ancestor<T>());
  }

  template<detail::descendant<State> T>
  [[nodiscard]] constexpr auto* get_if(this auto& self) noexcept
  {
    self.check();
    return self.template find<T>();
  }

  template<detail::descendant<State> T>
  [[nodiscard]] constexpr auto& get(this auto& self) noexcept
  {
    auto* p = self.template get_if<T>();
    EMB_PRE(p);
    return *p;
  }

  template<detail::descendant<State> T>
  [[nodiscard]] constexpr bool is() const noexcept
  {
    return get_if<T>() != nullptr;
  }

  template<detail::descendant<State>... T>
    requires(sizeof...(T) >= 2) && duplicate_free_typelist<typelist<T...>>
  [[nodiscard]] constexpr bool is_any_of() const noexcept
  {
    return (is<T>() || ...);
  }
};

// The leaf index selects a dispatch table entry. The actual objects and all
// branch discriminators are owned by root_. Phase outlives even the root.
template<typename Root>
class path {
  friend class state_machine<Root>;
  using leaves = leaf_states_t<Root>;
  using states = all_states_t<Root>;
  mutable detail::phase phase_ = detail::phase::rebuilding;
  detail::index_t<leaves::size> leaf_ = leaves::size;
  node<Root> root_;

  template<typename Self, typename Visitor, typename... S>
  static constexpr decltype(auto) visit_leaf(Self& self,
                                             Visitor&& f,
                                             typelist<S...>)
  {
    using first = typelist_element_t<0, leaves>;
    using result =
        std::invoke_result_t<Visitor, decltype(self.template get<first>())>;
    using action = result (*)(Self&, Visitor&&);
    static constexpr action table[]{
        +[](Self& p, Visitor&& fn) -> decltype(auto) {
          return std::invoke(std::forward<Visitor>(fn), p.template get<S>());
        }...};
    return table[self.leaf_](self, std::forward<Visitor>(f));
  }

public:
  using machine_type = state_machine<Root>;

  template<typename... Args>
    requires std::constructible_from<Root, Args...>
  constexpr explicit path(Args&&... args)
      : root_(detail::construction_key{}, phase_, std::forward<Args>(args)...)
  {
    phase_ = detail::phase::idle;
  }

  path(path const&) = delete;
  path(path&&) = delete;
  path& operator=(path const&) = delete;
  path& operator=(path&&) = delete;

  constexpr ~path()
  {
    if (phase_ != detail::phase::idle || active())
      EMB_PANIC("fsm: destroying active path");
    phase_ = detail::phase::rebuilding;
  }

  [[nodiscard]] constexpr bool active() const noexcept
  {
    detail::check_read(phase_);
    return leaf_ != leaves::size;
  }

  [[nodiscard]] constexpr auto& root(this auto& self) noexcept
  {
    detail::check_read(self.phase_);
    return self.root_;
  }

  template<listed_in<states> T>
  [[nodiscard]] constexpr auto* get_if(this auto& self) noexcept
  {
    return self.active() ? self.root_.template find<T>() : nullptr;
  }

  template<listed_in<states> T>
  [[nodiscard]] constexpr auto& get(this auto& self) noexcept
  {
    auto* p = self.template get_if<T>();
    EMB_PRE(p);
    return *p;
  }

  template<listed_in<states> T>
  [[nodiscard]] constexpr bool is() const noexcept
  {
    return get_if<T>() != nullptr;
  }

  template<listed_in<states>... T>
    requires(sizeof...(T) >= 2) && duplicate_free_typelist<typelist<T...>>
  [[nodiscard]] constexpr bool is_any_of() const noexcept
  {
    return (is<T>() || ...);
  }

  // Invoke the visitor on the active leaf and preserve its result category.
  template<typename Visitor>
  constexpr decltype(auto) visit(this auto& self, Visitor&& visitor)
  {
    detail::operation guard(self.phase_, true);
    if (!self.active()) EMB_PANIC("fsm: visit while inactive");
    return visit_leaf(self, std::forward<Visitor>(visitor), leaves{});
  }

  // Call the same visitor as an lvalue for each node, starting at the root.
  template<typename Visitor>
  constexpr void for_each_active(this auto& self, Visitor&& visitor)
  {
    self.visit([&](this auto const& walk, auto& s) -> void {
      // visit already guards the entire traversal.
      using S = typename std::remove_cvref_t<decltype(s)>::state_type;
      if constexpr (detail::child<S>)
        walk(std::forward_like<decltype(s)>(s.up_));
      std::invoke(visitor, s);
    });
  }

  template<typename T, typename F>
  [[nodiscard]] constexpr T fold_active(this auto& self, T init, F&& f)
  {
    self.for_each_active(
        [&](auto& s) { init = std::invoke(f, std::move(init), s); });
    return init;
  }
};

} // namespace emb::fsm

#endif
