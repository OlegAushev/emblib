#include "model.hpp"

#include <cstdlib>
#include <exception>
#include <string_view>

namespace {
using namespace test;
emb::fsm::node<root>* saved;

void inspect_path()
{
  (void)owner->is<leaf>();
}
void inspect_node()
{
  (void)saved->get_if<leaf>();
}

// If an operation unexpectedly returns, skip cleanup: a later failure in
// the destructor must not be mistaken for the check under test.
[[noreturn]] void missed()
{
  std::_Exit(EXIT_FAILURE);
}

int exercise(std::string_view name)
{
  if (name == "visitor_exception") {
    machine::state_type path;
    machine::start(path);
    try {
      std::as_const(path).visit(
          [&](auto&) { path.for_each_active([](auto&) { throw 1; }); });
      missed();
    }
    catch (int) {
      machine::process(path, tick{});
    }
    machine::stop(path);
    return path.root().calls == 1 ? EXIT_SUCCESS : EXIT_FAILURE;
  }

  std::set_terminate([] { std::_Exit(EXIT_SUCCESS); });
  if (name == "root_ctor") on_root_construction = inspect_path;
  if (name == "root_dtor") on_root_destruction = inspect_path;
  {
    machine::state_type p{&p};
    saved = &p.root();
    if (name == "inactive_stop") machine::stop(p);
    if (name == "inactive_process") machine::process(p, tick{});
    if (name == "inactive_visit") p.visit([](auto&) {});
    if (name == "inactive_walk") p.for_each_active([](auto&) {});
    if (name == "inactive_fold")
      (void)p.fold_active(0, [](int n, auto&) { return n; });
    if (name == "child_ctor_path") on_construction = inspect_path;
    if (name == "child_ctor_node") on_construction = inspect_node;
    if (name != "root_dtor") machine::start(p);
    if (name == "double_start") machine::start(p);
    if (name == "recursive_process") {
      on_tick = [] {
        on_tick = nullptr;
        machine::process(*owner, tick{});
      };
      machine::process(p, tick{});
    }
    if (name == "nested_stop") p.visit([&](auto&) { machine::stop(p); });
    if (name == "child_dtor_path" || name == "child_dtor_node") {
      on_destruction = name == "child_dtor_path" ? inspect_path : inspect_node;
      machine::process(p, tick{});
    }
    if (name != "active_destructor" && name != "root_dtor") missed();
  }
  missed();
}
} // namespace

int main(int argc, char** argv)
{
  return argc == 2 ? exercise(argv[1]) : EXIT_FAILURE;
}
