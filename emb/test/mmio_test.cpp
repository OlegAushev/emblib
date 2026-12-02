#include <emb/mmio.hpp>

#include <cstdint>

namespace {

// Register access is not constexpr; check both call forms without executing them.
static_assert(requires(std::uint32_t& reg,
                       emb::mmio::register_update<std::uint32_t> update) {
  emb::mmio::read(reg).modify(update).write();
  emb::mmio::write(reg, update);
});

} // namespace
