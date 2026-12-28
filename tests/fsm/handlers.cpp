#include "model.hpp"

namespace test {

machine::state_type* owner = nullptr;
void (*on_root_construction)() = nullptr;
void (*on_root_destruction)() = nullptr;
void (*on_construction)() = nullptr;
void (*on_destruction)() = nullptr;
void (*on_tick)() = nullptr;

root::root(machine::state_type* path)
{
  owner = path;
  if (on_root_construction) on_root_construction();
}
root::~root()
{
  if (on_root_destruction) on_root_destruction();
}
leaf::leaf()
{
  if (on_construction) on_construction();
}
leaf::~leaf()
{
  if (on_destruction) on_destruction();
}

next leaf::react(this node& self, tick const&)
{
  ++self.root().calls;
  if (on_tick) on_tick();
  return machine::transition_to<leaf>();
}

} // namespace test
