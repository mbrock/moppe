// Fine heights can arrive several times between two drawable frames.
// Each atlas slot needs only its most recent occupant.
#ifndef MOPPE_RENDERER_WORLD_FINE_UPLOADS_HH
#define MOPPE_RENDERER_WORLD_FINE_UPLOADS_HH

#include <moppe/render/renderer.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  struct PendingFineTile {
    int slot_x = 0;
    int slot_z = 0;
    int tile_side = 0;
    std::vector<float> heights;

    // The mask packs two rows of the eight-wide atlas per word.
    std::size_t word () const {
      return static_cast<std::size_t> (slot_z / 2);
    }
    unsigned bit () const {
      return 1u << ((slot_z % 2) * 8 + slot_x);
    }
  };

  inline void
  queue_fine_tile (std::vector<PendingFineTile>& pending,
                   int slot_x,
                   int slot_z,
                   int tile_side,
                   std::span<const terrain::SurfaceElevation> heights) {
    if (slot_x < 0 || slot_x >= 8 || slot_z < 0 || slot_z >= 8 ||
        tile_side <= 0 ||
        heights.size () < std::size_t (tile_side) * std::size_t (tile_side))
      return;
    static_assert (sizeof (terrain::SurfaceElevation) == sizeof (float));
    PendingFineTile* target = nullptr;
    for (PendingFineTile& queued : pending) {
      if (queued.slot_x == slot_x && queued.slot_z == slot_z) {
        target = &queued;
        break;
      }
    }
    if (!target) {
      pending.emplace_back ();
      target = &pending.back ();
      target->slot_x = slot_x;
      target->slot_z = slot_z;
    }
    target->tile_side = tile_side;
    target->heights.resize (heights.size ());
    for (std::size_t i = 0; i < heights.size (); ++i)
      target->heights[i] = terrain::surface_elevation_value (heights[i]);
  }

  // At startup a distant opening shot can replace the player's nine
  // tiles before the first upload. Discard evicted slots before we
  // take a batch. Keep overlapping slots in their original order.
  inline void
  retain_fine_tiles (std::vector<PendingFineTile>& pending,
                     const render::Renderer::FineTerrainWindow& window) {
    std::erase_if (pending, [&] (const PendingFineTile& tile) {
      return (window.valid_mask[tile.word ()] & tile.bit ()) == 0;
    });
  }
} // namespace moppe::nhal::world
#endif
