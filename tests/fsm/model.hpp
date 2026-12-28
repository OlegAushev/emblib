#pragma once

#include <emb/fsm/state_machine.hpp>

namespace test {

using machine = emb::fsm::state_machine<struct root>;
using next = emb::fsm::transition<root>;
struct tick {};

struct root {
  using child_states = emb::typelist<struct leaf>;
  using initial_state = leaf;
  explicit root(emb::fsm::path<root>* path = nullptr);
  ~root();
  int calls = 0;
};
struct leaf {
  using parent_state = root;
  using node = emb::fsm::node<leaf>;
  leaf();
  ~leaf();
  next react(this node& self, tick const&);
};

extern machine::state_type* owner;
extern void (*on_root_construction)();
extern void (*on_root_destruction)();
extern void (*on_construction)();
extern void (*on_destruction)();
extern void (*on_tick)();

} // namespace test
