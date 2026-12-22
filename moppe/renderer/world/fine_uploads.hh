// Fine heights can arrive several times between two drawable frames.
// Each atlas slot needs only its most recent occupant.
#ifndef MOPPE_RENDERER_WORLD_FINE_UPLOADS_HH
#define MOPPE_RENDERER_WORLD_FINE_UPLOADS_HH

#include <moppe/render/renderer.hh>
#include <moppe/renderer/world/material_cache.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  // An atlas slot keeps its world tile until the scrolling window
  // passes it. Reduce the result to the map before asking the cache
  // for periodic copies, even when the window straddles the seam.
  inline int fine_slot_tile (int origin, int slot, int side, int count) {
    return (origin + (slot - origin % side + side) % side) % count;
  }

  inline void
  dirty_fine_window (MaterialCache& cache,
                     const render::TerrainParams& grid,
                     const render::Renderer::FineTerrainWindow& old,
                     const render::Renderer::FineTerrainWindow& now) {
    const int side = now.window_side;
    const int cells = now.tile_coarse_cells;
    if (side != old.window_side || cells != old.tile_coarse_cells) {
      cache.invalidate_rings ();
      return;
    }
    if (side <= 0 || cells <= 0 ||
        (old.origin_tx == now.origin_tx && old.origin_tz == now.origin_tz &&
         old.valid_mask == now.valid_mask))
      return;
    const int nx = grid.width / cells, nz = grid.height / cells;
    if (!nx || !nz)
      return;
    auto dirty = [&] (int x, int z) {
      cache.dirty_tile (
        x, z, cells, grid.scale[0] * u::m, grid.scale[2] * u::m);
    };
    for (int sz = 0; sz < std::min (side, 8); ++sz) {
      const int z0 = fine_slot_tile (old.origin_tz, sz, side, nz);
      const int z1 = fine_slot_tile (now.origin_tz, sz, side, nz);
      for (int sx = 0; sx < std::min (side, 8); ++sx) {
        const int x0 = fine_slot_tile (old.origin_tx, sx, side, nx);
        const int x1 = fine_slot_tile (now.origin_tx, sx, side, nx);
        const int bit = (sz % 2) * 8 + sx;
        if (x0 != x1 || z0 != z1) {
          // The window fade moves even if both slots lack a fine
          // sample. Their common neighbours gain or lose an edge.
          dirty (x0, z0);
          dirty (x1, z1);
        } else if (((old.valid_mask[sz / 2] ^ now.valid_mask[sz / 2]) >> bit) &
                   1) {
          dirty (x0, z0);
        }
      }
    }
  }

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
