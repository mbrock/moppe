#pragma once

#include <moppe/correct_math.hh>
#include <moppe/render/flower_meshes.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::render {
  // Integrate light through a porous crown. Work once per specimen on
  // the packed mesh, before the sprays are folded for the distant views.
  // All three ranges then carry the same visibility at a shared tip.
  class CanopyVisibility {
    static constexpr int side = 24;
    static constexpr int layer = side * side;
    meters_t m_pitch {};
    std::vector<magnitude_t> m_area;

    // Both deposition and reconstruction use the same tent kernel.
    // Convert physical offsets to grid cells only at lookup.
    template <class Visit>
    void visit (displacement_t at, Visit fn) const {
      const auto half = .5f * (side - 1);
      const auto p = displacement_value (at) / meters_value (m_pitch) +
                     Vec3 (half, half, half);
      const int x = int (p[0]), y = int (p[1]), z = int (p[2]);
      const auto dx = p[0] - x, dy = p[1] - y, dz = p[2] - z;
      const int start = x + side * y + layer * z;
      for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 2; ++j)
          for (int i = 0; i < 2; ++i)
            fn (start + k * layer + j * side + i,
                (k ? dz : 1 - dz) * (j ? dy : 1 - dy) * (i ? dx : 1 - dx));
    }

    void deposit (displacement_t a, displacement_t b, displacement_t c) {
      // Three equal weights inside the triangle integrate projected
      // area, including sub-cell needles. Edge-on leaves admit light.
      const auto ab = displacement_value (b - a) / meters_value (m_pitch);
      const auto ac = displacement_value (c - a) / meters_value (m_pitch);
      const magnitude_t area = std::abs (cross (ab, ac)[2]) / 6.f * one;
      const auto mid = (a + b + c) * (1.f / 6.f);
      for (const auto& tip : { a, b, c })
        visit (mid + tip * .5f, [&] (int i, auto w) { m_area[i] += area * w; });
    }

    proportion_t visibility (displacement_t p) const {
      // Bias towards the light past the area of the leaf itself.
      magnitude_t depth {};
      visit (p + displacement (meters_t {}, meters_t {}, 1.5f * m_pitch),
             [&] (int i, auto w) { depth += m_area[i] * w; });
      return cr::exp (-.65f * scalar_value (depth)) * proportion[one];
    }

  public:
    // Indices still refer to the full library. Only the new specimen
    // participates in this integral. The window never sees its neighbours.
    void bake (std::span<FlowerVertex> vertices,
               std::span<const std::uint32_t> indices,
               std::uint32_t first) {
      if (vertices.empty ())
        return;
      const auto point = [] (const FlowerVertex& v) {
        return Vec3 (v.pos_part[0], v.pos_part[1], v.pos_part[2]);
      };
      auto low = point (vertices.front ()), high = low;
      for (const auto& v : vertices)
        for (int i = 0; i < 3; ++i) {
          low[i] = std::min (float (low[i]), v.pos_part[i]);
          high[i] = std::max (float (high[i]), v.pos_part[i]);
        }
      const auto centre = (low + high) * .5f;
      const meters_t diameter = length (high - low) * u::m;
      if (diameter <= meters_t {})
        return;
      // A three-cell border accommodates the bias and both tent taps
      // even when a diagonal of the box points straight at the sky.
      m_pitch = diameter / (side - 6);
      std::vector<displacement_t> projected (vertices.size ());
      std::vector<proportion_t> sky (vertices.size ());
      const std::array views { Vec3 (0, 1, 0),
                               Vec3 (.8f, .6f, 0),
                               Vec3 (-.8f, .6f, 0),
                               Vec3 (0, .6f, .8f),
                               Vec3 (0, .6f, -.8f) };
      for (const auto& w : views) {
        const auto u = w[0] == 0 ? Vec3 (1, 0, 0) : Vec3 (0, 0, 1);
        const auto v = cross (w, u);
        for (std::size_t i = 0; i < vertices.size (); ++i) {
          const auto d = point (vertices[i]) - centre;
          projected[i] =
            displacement (Vec3 (dot (d, u), dot (d, v), dot (d, w)));
        }
        m_area.assign (layer * side, magnitude_t {});
        for (std::size_t j = 0; j < indices.size (); j += 3)
          deposit (projected[indices[j] - first],
                   projected[indices[j + 1] - first],
                   projected[indices[j + 2] - first]);
        for (int j = layer * (side - 1) - 1; j >= 0; --j)
          m_area[j] += m_area[j + layer];
        for (std::size_t i = 0; i < vertices.size (); ++i)
          sky[i] += visibility (projected[i]) / float (views.size ());
      }
      // Preserve authored shading within a spray and the diffuse floor
      // for light scattered through several layers of foliage.
      for (std::size_t i = 0; i < vertices.size (); ++i) {
        auto& ao = vertices[i].norm_ao[3];
        ao = .4f + (ao - .4f) * sky[i].numerical_value_in (one);
      }
    }
  };
}
