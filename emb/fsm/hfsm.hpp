#pragma once

#if __cplusplus >= 202300

#include <emb/fsm/hierarchy.hpp>

namespace emb::fsm {

namespace detail {

template<typename Tree>
struct tree_layout : hierarchy<Tree> {
  static constexpr bool hierarchical = true;
  using result = event_result_t<Tree>;
  using initial_state = initial_leaf_t<Tree, typename hierarchy<Tree>::root>;

  template<typename S>
  using target = initial_leaf_t<Tree, S>;
  template<typename S>
  using parent = parent_t<Tree, S>;
  template<typename S>
  static constexpr auto depth = hierarchy<Tree>::template lookup<S>::depth;

  template<typename S>
  static constexpr bool contains(std::size_t index)
  {
    using leaves = typename hierarchy<Tree>::template lookup<S>::leaves;
    constexpr auto first =
        1
        + typelist_index_v<typelist_element_t<0, leaves>, leaf_states_t<Tree>>;
    return index >= first && index < first + leaves::size;
  }

  static_assert(
      []<typename... S>(typelist<S...>) {
        return (
            (listed_in<S, leaf_states_t<Tree>> || std::default_initializable<S>)
            && ...);
      }(all_states_t<Tree>{}),
      "composite states must be default-initializable");
};

} // namespace detail

// start(ctx) follows the initial children. start(ctx, leaf) selects an
// explicit leaf. Each node requires on_entry(state, ctx) and on_exit(state, ctx)
// by default. Setting its static constexpr bool has_entry_action or
// has_exit_action to false requires the corresponding overload to be absent.
// A missing on_event(state, event, ctx) or propagate() passes the event to the
// parent, then to on_event(event, ctx). For handlers returning reaction<Output>,
// dispatch returns the last handler's output after the transition.
// A transition keeps the common ancestors alive. All exit actions see the old
// path, all entry actions see the new one.
template<typename Tree>
using hierarchical_state_machine = detail::machine<detail::tree_layout<Tree>>;

// Functional updates follow the same path and propagation rules as events.
// update(node, input) receives const references. The common update(input)
// follows the root. Construction and destruction require no entry or exit actions.
template<typename Tree>
using functional_hierarchical_state_machine =
    detail::machine<detail::tree_layout<Tree>, detail::functional_policy>;

} // namespace emb::fsm

#endif
