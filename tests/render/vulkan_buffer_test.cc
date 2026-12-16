#include <moppe/nhal/vulkan/vulkan_device.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <span>
#include <vector>

// The garage alone once took over 12,000 driver allocations on a
// device with a limit of 4,096. Exercise a comparable working set without
// a surface, a single shader or synchronous setup work per buffer.
MOPPE_TEST (vulkan_many_buffers_keep_their_bytes_across_handle_reuse) {
  using namespace moppe::nhal;
  auto device = create_vulkan_device ({}, 16, 16, Format::rgba8_unorm);
  MOPPE_CHECK (device->info ().max_storage_buffer_range > 0);
  constexpr std::size_t count = 12288;
  std::vector<Buffer> tiles;
  for (std::size_t i = 0; i < count; ++i)
    tiles.push_back (device->create_buffer ({ 100 + 4 * (i % 512) }));

  // Several simultaneously mapped upload slices, plus one bigger than
  // a page. A duplicate mapping or an offset error clobbers a neighbour.
  std::vector<Buffer> mapped;
  for (unsigned i = 0; i < 80; ++i) {
    auto b =
      device->create_buffer ({ i == 79 ? 3u << 20 : 65536u, Memory::upload });
    mapped.push_back (b);
    std::memset (device->contents (b), i + 1, 65536);
  }

  std::array<std::byte, 192> initial {};
  initial.fill (std::byte { 31 });
  const auto seed = device->create_buffer ({ initial.size () }, initial);
  for (unsigned round = 0; round < 8; ++round) {
    MOPPE_CHECK (device->begin_frame ());
    const auto copy = device->allocate (64);
    std::memset (copy.data, 90 + round, 64);
    for (unsigned j = 0; j < 20; ++j) {
      auto& tile = tiles[round * 20 + j];
      device->copy_to_buffer (tile, 4, copy);
      device->destroy (tile);
      tile = device->create_buffer ({ 256 });
    }
    device->copy_to_buffer (tiles.back (), 4, copy);
    auto& old = mapped[round];
    device->copy_to_buffer (old, 4, copy);
    device->destroy (old);
    old = device->create_buffer ({ 65536, Memory::upload });
    std::memset (device->contents (old), round + 1, 65536);
    device->end_frame ();
  }
  std::array<std::byte, 64> seen {};
  device->read_buffer (tiles.back (), 4, seen);
  for (auto b : seen)
    MOPPE_CHECK (b == std::byte { 97 });
  device->read_buffer (seed, 64, seen);
  for (auto b : seen)
    MOPPE_CHECK (b == std::byte { 31 });
  device->destroy (seed);
  for (unsigned i = 0; i < mapped.size (); ++i) {
    auto* bytes = static_cast<std::byte*> (device->contents (mapped[i]));
    MOPPE_CHECK (std::all_of (bytes, bytes + 65536, [i] (std::byte b) {
      return std::to_integer<unsigned> (b) == i + 1;
    }));
    device->destroy (mapped[i]);
  }
  for (auto b : tiles)
    device->destroy (b);
  device->wait_idle ();
}
