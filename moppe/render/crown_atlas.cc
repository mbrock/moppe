#include <moppe/render/crown_atlas.hh>

#include <moppe/render/tree_archetypes.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace moppe::render {
  namespace {
    // All coordinates here are in the packed tree's local frame or
    // texel space. Bounds are fitted to the foliage, excluding wood.
    using CrownSpan = quantity<span_coordinate[one], float>;
    struct CrownPoint {
      CrownSpan x, y;
      proportion_t shade;
    };

    struct CrownTexel {
      pixels_t x, y;
      proportion_t shade;
    };

    using CrownImage = std::vector<std::uint8_t>;

    void project_crown (CrownImage& image,
                        const TreeArchetypeLibrary& lib,
                        const TreeArchetypeSlice& slice,
                        int col,
                        int row,
                        bool above) {
      constexpr auto tile = CrownAtlas::tile;
      constexpr auto side = CrownAtlas::size;
      const auto begin = slice.first_index + slice.wood_index_count;
      const auto end = slice.first_index + slice.index_count;
      if (begin == end)
        return;

      // Four fixed azimuths. Keep the two projections of a given tree
      // in register so its outline stays put while the camera climbs.
      constexpr std::array<CrownSpan, 4> dx { 1.0f * span_coordinate[one],
                                              0.6f * span_coordinate[one],
                                              0.0f * span_coordinate[one],
                                              -0.8f * span_coordinate[one] };
      constexpr std::array<CrownSpan, 4> dz { 0.0f * span_coordinate[one],
                                              0.8f * span_coordinate[one],
                                              1.0f * span_coordinate[one],
                                              0.6f * span_coordinate[one] };
      auto point = [&] (std::uint32_t slot) {
        const auto& v = lib.vertices[lib.indices[slot]];
        const auto& p = v.pos_scale;
        const auto& n = v.norm_ao;
        const CrownSpan u = p[0] * dx[col] + p[2] * dz[col];
        const CrownSpan z = p[2] * dx[col] - p[0] * dz[col];
        const proportion_t shade =
          n[3] * (0.50f + 0.25f * n[1] + 0.25f * (p[3] - 1.0f)) *
          proportion[one];
        return CrownPoint { u, above ? z : p[1] * span_coordinate[one], shade };
      };
      auto lo = point (begin);
      auto hi = lo;
      for (auto k = begin + 1; k < end; ++k) {
        const auto p = point (k);
        lo.x = std::min (lo.x, p.x);
        lo.y = std::min (lo.y, p.y);
        hi.x = std::max (hi.x, p.x);
        hi.y = std::max (hi.y, p.y);
      }
      constexpr auto extent = (tile - 4.0f) * u::px;
      constexpr auto epsilon = 0.001f * span_coordinate[one];
      const auto sx = extent / std::max (hi.x - lo.x, epsilon);
      const auto sy = extent / std::max (hi.y - lo.y, epsilon);
      auto texel = [&] (std::uint32_t slot) {
        const auto p = point (slot);
        return CrownTexel { 2.0f * u::px + (p.x - lo.x) * sx,
                            2.0f * u::px + (p.y - lo.y) * sy,
                            p.shade };
      };

      // Orthographic union of the branch triangles. In a stack of
      // overlapping sprays, retain the most exposed one.
      for (auto k = begin; k < end; k += 3) {
        const auto a = texel (k);
        const auto b = texel (k + 1);
        const auto c = texel (k + 2);
        const pixels_t ux = b.x - a.x, uy = b.y - a.y;
        const pixels_t vx = c.x - a.x, vy = c.y - a.y;
        const auto det = ux * vy - uy * vx;
        if (abs (det) < 1e-6f * u::px * u::px)
          continue;
        const int x0 = int (pixels_value (std::min ({ a.x, b.x, c.x })));
        const int x1 = int (pixels_value (std::max ({ a.x, b.x, c.x })));
        const int y0 = int (pixels_value (std::min ({ a.y, b.y, c.y })));
        const int y1 = int (pixels_value (std::max ({ a.y, b.y, c.y })));
        for (int y = y0; y <= y1; ++y) {
          for (int x = x0; x <= x1; ++x) {
            const pixels_t px = (float (x) + 0.5f) * u::px - a.x;
            const pixels_t py = (float (y) + 0.5f) * u::px - a.y;
            const auto u = (px * vy - py * vx) / det;
            const auto v = (ux * py - uy * px) / det;
            if (u < 0.0f * one || v < 0.0f * one || u + v > 1.0f * one)
              continue;
            const proportion_t shade =
              a.shade + u * (b.shade - a.shade) + v * (c.shade - a.shade);
            const int index = (row * tile + y) * side + col * tile + x;
            auto* p = &image[4 * index + (above ? 2 : 0)];
            p[0] = 255;
            p[1] = std::max (
              p[1],
              std::uint8_t (
                std::clamp (shade.numerical_value_in (one), 0.0f, 1.0f) *
                255.0f));
          }
        }
      }
    }
  }

  CrownAtlas build_crown_atlas (const TreeArchetypeLibrary& lib) {
    if (!lib.variants ||
        lib.boughs.size () != std::size_t (forest_species_count) * lib.variants)
      throw std::invalid_argument ("missing boughs for the crown atlas");
    CrownAtlas atlas;
    int side = CrownAtlas::size;
    atlas.mips.front ().resize (side * side * 4);
    constexpr std::array rows { ForestSpecies::Conifer,
                                ForestSpecies::Broadleaf,
                                ForestSpecies::Pine,
                                ForestSpecies::Broadleaf };
    for (int row = 0; row < CrownAtlas::grid; ++row) {
      for (int col = 0; col < CrownAtlas::grid; ++col) {
        const auto variant = (col + row) % lib.variants;
        const auto& tree =
          lib.boughs[std::size_t (rows[row]) * lib.variants + variant];
        for (bool above : { false, true })
          project_crown (atlas.mips.front (), lib, tree, col, row, above);
      }
    }

    for (std::size_t level = 1; level < atlas.mips.size (); ++level) {
      const auto& src = atlas.mips[level - 1];
      auto& dst = atlas.mips[level];
      side /= 2;
      dst.resize (side * side * 4);
      const int stride = side * 8;
      for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
          for (int c = 0; c < 4; ++c) {
            const auto* p = &src[(y * side * 2 + x) * 8 + c];
            dst[(y * side + x) * 4 + c] =
              std::uint8_t ((p[0] + p[4] + p[stride] + p[stride + 4] + 2) / 4);
          }
        }
      }
    }
    return atlas;
  }
}
