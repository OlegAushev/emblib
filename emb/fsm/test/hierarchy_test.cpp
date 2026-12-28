#include <emb/fsm/state_machine.hpp>

namespace {
using namespace emb::fsm;
struct root {
  using child_states = emb::typelist<struct off, struct on>;
  using initial_state = on;
};
struct off {
  using parent_state = root;
};
struct on {
  using parent_state = root;
  using child_states = emb::typelist<struct slow, struct fast>;
  using initial_state = fast;
};
struct slow {
  using parent_state = on;
};
struct fast {
  using parent_state = on;
};
struct unknown {};

static_assert(
    std::same_as<all_states_t<root>, emb::typelist<root, off, on, slow, fast>>);
static_assert(
    std::same_as<leaf_states_t<root>, emb::typelist<off, slow, fast>>);
static_assert(!state_machine<root>::is_flat && state_machine<root>::depth == 2);
static_assert([] {
  path<root> p;
  state_machine<root>::start(p);
  auto& leaf = p.get<fast>();
  auto const& c = std::as_const(leaf);
  static_assert(std::same_as<decltype(leaf.parent()), node<on>&>);
  static_assert(std::same_as<decltype(c.parent()), node<on> const&>);
  static_assert(std::same_as<decltype(c.ancestor<root>()), node<root> const&>);
  static_assert(std::same_as<decltype(c.root().get<on>()), node<on> const&>);
  bool ok = &leaf.root() == &p.root()
         && &leaf.ancestor<root>() == &leaf.root()
         && &leaf.parent() == p.get_if<on>()
         && c.parent().get_if<fast>() == &leaf
         && !p.is_any_of<slow, off>();
  state_machine<root>::stop(p);
  return ok;
}());

template<typename S>
concept has_parent = requires(node<S>& s) { s.parent(); };
template<typename S, typename T>
concept ancestor = requires(node<S>& s) { s.template ancestor<T>(); };
template<typename S, typename T>
concept accessible = requires(node<S>& s) {
  s.template is<T>();
  s.template get_if<T>();
  s.template get<T>();
};
template<typename... S>
concept query = requires(path<root>& p) { p.is_any_of<S...>(); };
template<typename S, typename... Args>
concept target =
    requires(Args... args) { state_machine<root>::transition_to<S>(args...); };
template<typename M>
concept start_at = requires(typename M::state_type& p) { M::start(p, fast{}); };
template<typename M>
concept start_as =
    requires(typename M::state_type& p) { M::template start<slow>(p); };
template<typename S>
concept forged = requires(node<root>& parent) { node<S>({}, parent); };
static_assert(!has_parent<root> && has_parent<fast>);
static_assert(ancestor<fast, on>
              && ancestor<fast, root>
              && !ancestor<fast, fast>);
static_assert(!ancestor<fast, slow>
              && !ancestor<on, fast>
              && !ancestor<fast, unknown>);
static_assert(accessible<on, slow>
              && !accessible<on, off>
              && !accessible<on, root>);
static_assert(!accessible<on, on> && !accessible<root, unknown>);
static_assert(query<on, slow>
              && !query<on>
              && !query<>
              && !query<off, off>
              && !query<on, unknown>);
static_assert(target<on>
              && target<fast>
              && !target<root>
              && !target<unknown>
              && !target<fast, int>);
static_assert(!start_at<state_machine<root>> && !start_as<state_machine<root>>);
static_assert(!forged<off>
              && !std::default_initializable<detail::construction_key>);
static_assert(!std::convertible_to<off, transition<root>>);

struct cycle {
  using child_states = emb::typelist<cycle>;
  using initial_state = cycle;
};
struct duplicate {
  using child_states = emb::typelist<struct repeated, repeated>;
  using initial_state = repeated;
};
struct repeated {
  using parent_state = duplicate;
};
struct empty {
  using child_states = emb::typelist<>;
  using initial_state = off;
};
struct missing {
  using child_states = emb::typelist<off>;
};
struct wrong_parent {
  using child_states = emb::typelist<off>;
  using initial_state = off;
};
struct wrong_initial {
  using child_states = emb::typelist<struct only>;
  using initial_state = off;
};
struct only {
  using parent_state = wrong_initial;
};
struct broken {
  using child_states = emb::typelist<struct stray>;
  using initial_state = stray;
};
struct stray {
  using parent_state = broken;
  using initial_state = unknown;
};
static_assert(!detail::valid_tree<cycle>() && !detail::valid_tree<duplicate>());
static_assert(!detail::valid_tree<empty>() && !detail::valid_tree<missing>());
static_assert(!detail::valid_tree<wrong_initial>()
              && !detail::valid_tree<wrong_parent>());
static_assert(!detail::valid_tree<broken>() && !detail::valid_tree<on>());
} // namespace
