#pragma once

#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace moppe::game::mesh_primitives {
  // Two rails between regularly spaced posts along local X. The
  // optional profile supplies the ground at each post in that frame.
  struct RailFence {
    meters_t height = .88f * u::m;
    meters_t depth = .10f * u::m;
    meters_t spacing = 1.4f * u::m;
    DisplayColor colour { .91f, .90f, .86f };
  };
  void emit_fence (render::DrawList&,
                   meters_t x0,
                   meters_t x1,
                   meters_t z,
                   const RailFence& = {},
                   const std::function<meters_t (meters_t)>& ground = {});

  // The same planar projection as the farm assemblies. Positions here
  // are still in the structure's own metre frame, before placement.
  template <std::size_t N>
  void building_face (render::DrawList& dl,
                      std::array<displacement_t, N> points,
                      const direction_t& normal,
                      meters_t spacing = meters_t {}) {
    if (dot (cross (displacement_value (points[1] - points[0]),
                    displacement_value (points[2] - points[0])),
             direction_value (normal)) < 0.0f)
      std::reverse (points.begin (), points.end ());
    dl.normal (normal);
    dl.begin (N == 3 ? render::Prim::Triangles : render::Prim::Quads);
    const auto vertex = [&] (const displacement_t& p) {
      model_mesh::project_uv (dl, p, normal);
      dl.vertex (p);
    };
    if constexpr (N == 4) {
      if (spacing > meters_t {}) {
        // All sampled faces are parallelograms. Retain the metre UVs
        // while giving the occlusion under the eaves room to fall off.
        const auto across = points[1] - points[0];
        const auto down = points[3] - points[0];
        const auto steps = [&] (const displacement_t& d) {
          return std::max (
            1,
            static_cast<int> (std::ceil (length (displacement_value (d)) /
                                         meters_value (spacing))));
        };
        const int nx = steps (across), ny = steps (down);
        const auto at = [&] (int x, int y) {
          return points[0] + across * (static_cast<float> (x) / nx) +
                 down * (static_cast<float> (y) / ny);
        };
        for (int j = 0; j < ny; ++j)
          for (int i = 0; i < nx; ++i) {
            vertex (at (i, j));
            vertex (at (i + 1, j));
            vertex (at (i + 1, j + 1));
            vertex (at (i, j + 1));
          }
        dl.end ();
        return;
      }
    }
    for (const auto& p : points)
      vertex (p);
    dl.end ();
  }

  // Six flat faces with optional cut arrises. Every bevel joins the
  // face boundary and its neighbours, including at the eight corners.
  void building_box (render::DrawList& dl,
                     meters_t x0,
                     meters_t y0,
                     meters_t z0,
                     meters_t x1,
                     meters_t y1,
                     meters_t z1,
                     DisplayColor color,
                     const render::Texture* tile,
                     meters_t bevel = {},
                     meters_t spacing = {});

  // A folded ridge and hem return at the eave. Each profile interval
  // owns one strip of the roof. The pan seams are in the mipmapped tile.
  void emit_gable_roof (render::DrawList& dl,
                        meters_t half_w,
                        meters_t z0,
                        meters_t z1,
                        meters_t eave_y,
                        meters_t ridge_y,
                        meters_t thickness,
                        DisplayColor roof_color,
                        DisplayColor trim,
                        const render::Texture* tile);

  // Appends a solid triangular gable wall at `z0..z1` spanning `-half_w` to
  // `+half_w` from `base_y` up to `ridge_y`.
  void emit_gable_end (render::DrawList& dl,
                       meters_t half_w,
                       meters_t base_y,
                       meters_t ridge_y,
                       meters_t z0,
                       meters_t z1,
                       DisplayColor color,
                       const render::Texture* tile);

}
