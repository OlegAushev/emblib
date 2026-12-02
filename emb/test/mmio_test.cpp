#include <emb/mmio.hpp>
#include <emb/mmio2.hpp>

#include <concepts>
#include <cstdint>

namespace {

using compat_update = emb::mmio2::register_update<std::uint32_t>;

static_assert(
    std::same_as<compat_update, emb::mmio::register_update<std::uint32_t>>);

// Register access is not constexpr; check both call forms without executing them.
static_assert(requires(std::uint32_t& reg, compat_update update) {
  emb::mmio::read(reg).modify(update).write();
  emb::mmio::write(reg, update);
});

} // namespace
