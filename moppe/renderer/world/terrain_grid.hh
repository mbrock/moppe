// The sampling lattice and the index strip are independent. Changing
// the number of quads per draw must leave every sample on the lattice.
#ifndef MOPPE_RENDERER_WORLD_TERRAIN_GRID_HH
#define MOPPE_RENDERER_WORLD_TERRAIN_GRID_HH

#include <moppe/render/renderer.hh>

#include <algorithm>
#include <bit>

namespace moppe::nhal::world {

  constexpr int chunk_cells = render::terrain_chunk_cells;
  constexpr int lod_count = int (render::TerrainLod::Count);
  constexpr float lod_step[lod_count] = { 0.25f, 1.0f, 2.0f, 4.0f, 8.0f };

  // Cells count intervals in the original height map. Quads count
  // intervals after subdivision or decimation. Each strip covers a
  // square with a power-of-two side, shared with the water surface.
  struct TerrainGrid {
    int cells;
    int quads;

    constexpr int row () const {
      return quads + 1;
    }

    constexpr int strip () const {
      return std::countr_zero (unsigned (quads));
    }
  };

  constexpr TerrainGrid terrain_grid (int cells, int lod, int max_quads) {
    const int side = std::min (cells, int (max_quads * lod_step[lod]));
    return { side, int (side / lod_step[lod]) };
  }

  constexpr TerrainGrid water_grid (int grid) {
    return terrain_grid (render::terrain_patch_cells, grid, chunk_cells);
  }

} // namespace moppe::nhal::world

#endif
