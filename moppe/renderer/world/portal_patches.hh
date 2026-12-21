// Only terrain above a bore may need to discard pixels. Index the source
// lattice so every periodic copy and both sides of a LOD change agree.
#ifndef MOPPE_RENDERER_WORLD_PORTAL_PATCHES_HH
#define MOPPE_RENDERER_WORLD_PORTAL_PATCHES_HH

#include <moppe/render/renderer.hh>
#include <moppe/renderer/world/terrain_grid.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  class PortalPatches {
  public:
    void rebuild (const render::TerrainParams& t,
                  std::span<const std::array<float, 4>> rows) {
      m_occupied.clear ();
      m_width = t.width / patch;
      const int height = t.height / patch;
      if (m_width <= 0 || height <= 0 || t.scale[0] <= 0 || t.scale[2] <= 0)
        return;
      const meters_t sx = tile * t.scale[0] * u::m;
      const meters_t sz = tile * t.scale[2] * u::m;
      constexpr auto stride = render::Renderer::RoadSetup::rows_per_segment;
      for (std::size_t i = 0; i + stride <= rows.size (); i += stride) {
        if (rows[i + 1][3] != 6.f)
          continue;
        if (m_occupied.empty ())
          m_occupied.resize (std::size_t (m_width) * height);
        // road-search rejects every candidate beyond 11.5 m. Include
        // rounding at the seam and the full reach past both endpoints.
        constexpr meters_t pad = 12.f * u::m;
        const auto& [ax, az, bx, bz] = rows[i];
        const int x0 = cell (std::min (ax, bx) * u::m - pad, sx);
        const int x1 = cell (std::max (ax, bx) * u::m + pad, sx);
        const int z0 = cell (std::min (az, bz) * u::m - pad, sz);
        const int z1 = cell (std::max (az, bz) * u::m + pad, sz);
        for (int z = z0; z <= z1; ++z)
          for (int x = x0; x <= x1; ++x) {
            const int ix = terrain::wrap_index (x, m_width * tiles);
            const int iz = terrain::wrap_index (z, height * tiles);
            m_occupied[(iz / tiles) * m_width + ix / tiles] |=
              std::uint64_t { 1 } << ((iz % tiles) * tiles + ix % tiles);
          }
      }
    }

    bool intersects (const render::ChunkDraw& c) const {
      if (m_occupied.empty ())
        return false;
      if (c.cells < patch) {
        const auto mask = m_occupied[(c.z0 / patch) * m_width + c.x0 / patch];
        if (!mask)
          return false;
        const unsigned n = c.cells / tile;
        const auto bits = ((1U << n) - 1) << ((c.x0 % patch) / tile);
        const unsigned start = (c.z0 % patch) / tile;
        for (unsigned row = start; row < start + n; ++row)
          if ((mask >> (row * tiles)) & bits)
            return true;
        return false;
      }
      for (int z = c.z0; z < c.z0 + c.cells; z += patch)
        for (int x = c.x0; x < c.x0 + c.cells; x += patch)
          if (m_occupied[(z / patch) * m_width + x / patch])
            return true;
      return false;
    }

    // Break only a patch containing an aperture into smaller draws.
    // Keep the sample spacing, wrap offset and morph identical. These
    // are ordinary index strips, down to four quads at the last LOD.
    static constexpr int max_parts = 64;
    void split (render::ChunkDraw c, auto visit) const {
      const int span = std::min<int> (
        c.cells,
        std::max (
          { tile, int (c.cells) / tiles, int (8 * lod_step[int (c.lod)]) }));
      const int x0 = c.x0, z0 = c.z0, size = c.cells;
      c.cells = span;
      for (int z = z0; z < z0 + size; z += span)
        for (int x = x0; x < x0 + size; x += span) {
          c.x0 = x;
          c.z0 = z;
          visit (c, intersects (c));
        }
    }

  private:
    static int cell (meters_t at, meters_t step) {
      return int (std::floor ((at / step).numerical_value_in (one)));
    }
    static constexpr int patch = render::terrain_patch_cells;
    static constexpr int tiles = 8;
    static constexpr int tile = patch / tiles;
    int m_width = 0;
    std::vector<std::uint64_t> m_occupied;
  };
}

#endif
