#include <emb/fsm/hierarchy.hpp>

#include <concepts>
#include <variant>

namespace {
using namespace emb::fsm;

// Applications declare the tree and handler result before defining any
// states or choosing an execution model.
struct root;
struct off;
struct on;
struct slow;
struct fast;
using tree = composite<root, off, initial<composite<on, initial<slow>, fast>>>;

static_assert(
    std::same_as<all_states_t<tree>, emb::typelist<root, off, on, slow, fast>>);
static_assert(
    std::same_as<leaf_states_t<tree>, emb::typelist<off, slow, fast>>);
static_assert(std::same_as<parent_t<tree, fast>, on>);
static_assert(std::same_as<initial_leaf_t<tree, root>, slow>);
static_assert(
    std::same_as<next_state_t<tree>,
                 std::variant<no_transition_t, propagate_t, off, slow, fast>>);

} // namespace
