#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/path.hpp>
#include <emb/fsm/transition.hpp>

namespace emb::fsm {

namespace detail {

template<typename Input>
consteval bool complete_input()
{
  static_assert(requires { sizeof(Input); }, "fsm: incomplete input type");
  return true;
}

template<typename I>
concept input_type = std::is_object_v<I> && complete_input<I>();

template<typename S, typename I>
concept reacts = requires(fsm::node<S>& s, I const& input) { s.react(input); };

template<typename S>
concept actions =
    (!requires(fsm::node<S>& s) { s.enter(); } ||
     requires(fsm::node<S>& s) { { s.enter() } -> std::same_as<void>; })
    && (!requires(fsm::node<S>& s) { s.leave(); } ||
        requires(fsm::node<S>& s) { { s.leave() } -> std::same_as<void>; });

template<typename S, typename Input>
consteval auto nearest()
{
  if constexpr (reacts<S, Input>)
    return std::type_identity<S>{};
  else if constexpr (child<S>)
    return nearest<typename S::parent_state, Input>();
  else
    return std::type_identity<void>{};
}

template<typename S, typename Input>
using handler_t = typename decltype(nearest<S, Input>())::type;

} // namespace detail

// Only the local reaction counts. The machine checks path coverage separately.
template<typename State, typename Input>
concept handles_input = detail::input_type<Input>
                     && std::is_class_v<State>
                     && detail::valid_tree<detail::root_t<State>>()
                     && listed_in<State, all_states_t<detail::root_t<State>>>
                     && requires(node<State>& s, Input const& input) {
                          {
                            s.react(input)
                          } -> std::same_as<transition<detail::root_t<State>>>;
                        };

// A static machine for a complete tree of states. Root owns the common data
// and reactions; each instance has its own nonmovable state_type.
template<typename Root>
class state_machine {
  using tree = detail::hierarchy<Root>;
  using states = typename tree::states;
  using phase = detail::phase;
  // The root's preorder index (0) is never a legal target.
  static constexpr auto bubble = states::size;
  template<typename S>
  static constexpr auto id = typelist_index_v<S, states>;

public:
  state_machine() = delete;
  using state_type = path<Root>;
  using state_list = typename tree::leaves;
  using next_state_type = transition<Root>;
  static constexpr auto depth = tree::depth;
  static constexpr bool is_flat = depth == 1;

  // Reenter T even if it is already active, then follow its initial children.
  template<listed_in<states> T>
    requires(!std::same_as<T, Root>)
  static constexpr next_state_type transition_to() noexcept
  {
    return next_state_type(id<T>);
  }

  // Consume the input without changing the path.
  static constexpr next_state_type no_transition() noexcept
  {
    return next_state_type(0);
  }

  // Continue with the next matching ancestor, if any.
  static constexpr next_state_type propagate() noexcept
  {
    return next_state_type(bubble);
  }

private:
  static constexpr bool valid_actions = []<typename... S>(typelist<S...>) {
    return (detail::actions<S> && ...);
  }(states{});

  template<typename Input, typename... S, typename... L>
  static consteval bool accepts(typelist<S...>, typelist<L...>)
  {
    // A malformed reaction must not silently forward to an ancestor. Check
    // even those ancestors which are shadowed for every leaf.
    return ((!detail::reacts<S, Input> || handles_input<S, Input>) && ...)
        && (!std::is_void_v<detail::handler_t<L, Input>> && ...);
  }

  template<typename S, typename Input>
  static constexpr next_state_type invoke(state_type& p, Input const& input)
  {
    auto next = p.template get<S>().react(input);
    if constexpr (detail::child<S>) {
      using up = detail::handler_t<typename S::parent_state, Input>;
      if constexpr (!std::is_void_v<up>) {
        if (next.target_ == bubble) return invoke<up>(p, input);
      }
    }
    return next;
  }

  template<typename Input, typename... L>
  static constexpr next_state_type dispatch(state_type& p,
                                            Input const& input,
                                            typelist<L...>)
  {
    using fn = next_state_type (*)(state_type&, Input const&);
    static constexpr fn handlers[]{
        &invoke<detail::handler_t<L, Input>, Input>...};
    return handlers[p.leaf_](p, input);
  }

  // The first strict ancestor of the target is the last retained node.
  // Preorder makes that test a range check even for an unbalanced tree.
  template<typename S>
  static constexpr std::size_t leave(node<S>& s, std::size_t target)
  {
    if (id<S> < target && target < id<S> + detail::subtree<S>::states::size)
      return id<S>;
    if constexpr (requires { s.leave(); }) s.leave();
    if constexpr (detail::child<S>)
      return leave(s.up_, target);
    else
      return states::size;
  }

  template<typename S>
  static constexpr void destroy(node<S>& s, std::size_t keep)
  {
    if constexpr (detail::child<S>) {
      if (id<S> == keep) return;
      auto& parent = s.up_;
      parent.children_.template emplace<0>();
      destroy(parent, keep);
    }
  }

  template<typename Leaf>
  static constexpr std::size_t exit_from(state_type& p, std::size_t target)
  {
    auto& leaf = p.template get<Leaf>();
    auto keep = leave(leaf, target);
    p.phase_ = phase::rebuilding;
    destroy(leaf, keep);
    p.leaf_ = state_list::size;
    return keep;
  }

  template<typename... L>
  static constexpr std::size_t exit_path(state_type& p,
                                         std::size_t target,
                                         typelist<L...>)
  {
    using fn = std::size_t (*)(state_type&, std::size_t);
    static constexpr fn exits[]{&exit_from<L>...};
    return exits[p.leaf_](p, target);
  }

  template<typename S>
  static constexpr node<S>& construct(state_type& p, std::size_t keep)
  {
    if constexpr (detail::child<S>) {
      if (id<S> == keep) return *p.root_.template find<S>();
      auto& parent = construct<typename S::parent_state>(p, keep);
      return parent.children_.template emplace<node<S>>(
          detail::construction_key{},
          parent);
    }
    else
      return p.root_;
  }

  template<typename S>
  static constexpr void enter(node<S>& s, std::size_t keep)
  {
    if (id<S> == keep) return;
    if constexpr (detail::child<S>) enter(s.up_, keep);
    if constexpr (requires { s.enter(); }) s.enter();
  }

  template<typename Leaf>
  static constexpr void enter_at(state_type& p, std::size_t keep)
  {
    auto& leaf = construct<Leaf>(p, keep);
    p.leaf_ = typelist_index_v<Leaf, state_list>;
    p.phase_ = phase::executing;
    enter(leaf, keep);
  }

  // Resolve the initial leaf only after computing the retention boundary.
  // Separate exit and entry tables avoid instantiating every pair of paths.
  template<typename... S>
  static constexpr void apply(state_type& p,
                              next_state_type next,
                              typelist<S...>)
  {
    if (next.target_ == 0 || next.target_ == bubble) return;
    auto keep = exit_path(p, next.target_, state_list{});
    using fn = void (*)(state_type&, std::size_t);
    static constexpr fn entries[]{
        &enter_at<typename detail::subtree<S>::initial_leaf>...};
    entries[next.target_](p, keep);
  }

public:
  // Activate the initial path. The root already exists and survives stop().
  static constexpr void start(state_type& p) noexcept
    requires valid_actions
  {
    detail::operation guard(p.phase_);
    if (p.active()) EMB_PANIC("fsm: already active");
    p.phase_ = phase::rebuilding;
    enter_at<typename tree::initial_leaf>(p, states::size);
  }

  // Leave every active state, then destroy the descendants of the root.
  static constexpr void stop(state_type& p) noexcept
    requires valid_actions
  {
    detail::operation guard(p.phase_);
    if (!p.active()) EMB_PANIC("fsm: stop while inactive");
    exit_path(p, 0, state_list{});
  }

  // Dispatch from the active leaf up, then apply at most one transition.
  template<detail::input_type Input>
    requires valid_actions && (accepts<Input>(states{}, state_list{}))
  static constexpr void process(state_type& p, Input const& input) noexcept
  {
    detail::operation guard(p.phase_);
    if (!p.active()) EMB_PANIC("fsm: process while inactive");
    apply(p, dispatch(p, input, state_list{}), states{});
  }
};

} // namespace emb::fsm

#endif
