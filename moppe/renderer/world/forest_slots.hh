#ifndef MOPPE_RENDERER_WORLD_FOREST_SLOTS_HH
#define MOPPE_RENDERER_WORLD_FOREST_SLOTS_HH

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace moppe::nhal::detail {
  // One CPU record travels with each GPU block, from the upload queue
  // to the resident tile. A live bit distinguishes any tree ID (including
  // zero) from a vacant lane or an already felled tree.
  class ForestBlock {
  public:
    static constexpr std::uint32_t size = 64;
    std::uint32_t number = 0;

    void plant (std::uint32_t lane, std::uint32_t id) {
      m_ids.at (lane) = id;
      m_smallest = std::min (m_smallest, id);
      m_largest = std::max (m_largest, id);
      m_live |= std::uint64_t { 1 } << lane;
    }

    struct Address {
      std::uint32_t row;  // Trees waiting for upload are in tile order.
      std::uint32_t slot; // Their GPU blocks may be scattered.
    };

    // The only reverse lookup is a local or reported felling. Tree IDs
    // follow the planting grid, so most blocks need just a range check.
    static bool
    fell (std::span<ForestBlock> tile, std::uint32_t id, auto&& remove) {
      bool found = false;
      for (std::uint32_t b = 0; b < tile.size (); ++b) {
        auto& block = tile[b];
        if (id < block.m_smallest || id > block.m_largest)
          continue;
        const auto end = block.m_ids.end ();
        auto it = block.m_ids.begin ();
        while ((it = std::find (it, end, id)) != end) {
          const auto lane = std::uint32_t (it - block.m_ids.begin ());
          const auto bit = std::uint64_t { 1 } << lane;
          if (block.m_live & bit) {
            remove (Address { b * size + lane, block.number * size + lane });
            block.m_live &= ~bit;
            found = true;
          }
          ++it;
        }
      }
      return found;
    }

  private:
    std::uint32_t m_smallest = ~0u, m_largest = 0;
    std::array<std::uint32_t, size> m_ids {};
    std::uint64_t m_live = 0;
  };
}

#endif
