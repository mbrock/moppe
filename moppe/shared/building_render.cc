#include <moppe/shared/building_render.hh>
#include <moppe/shared/mesh_primitives.hh>

namespace moppe::game::mesh_primitives {

  void emit_fence (render::DrawList& dl,
                   meters_t x0,
                   meters_t x1,
                   meters_t z,
                   const RailFence& fence,
                   const std::function<meters_t (meters_t)>& ground) {
    if (x1 <= x0)
      return;
    const auto width = x1 - x0;
    const auto r = fence.depth / 2;
    const auto n =
      std::max (1, int (std::round (scalar_value (width / fence.spacing))));
    const auto x_at = [&] (int i) {
      return x0 + width * (static_cast<float> (i) / n);
    };
    meters_t previous {};
    for (int i = 0; i <= n; ++i) {
      const auto x = x_at (i);
      const auto y = ground ? ground (x) : m0;
      emit_box (dl,
                x - r,
                y - .4f * u::m,
                z - r,
                x + r,
                y + fence.height,
                z + r,
                fence.colour);
      if (i && ground) {
        const auto run = x - x_at (i - 1), rise = y - previous;
        const auto span = length (plan_displacement (run, rise));
        const auto slope =
          std::atan2 (meters_value (rise), meters_value (run)) * u::rad;
        for (auto h : { .30f, .66f }) {
          const auto lift = fence.height * (h / .88f);
          dl.push ();
          dl.translate (displacement (x_at (i - 1), previous + lift, z));
          dl.rotate (slope, 0, 0, 1);
          emit_box (dl,
                    m0,
                    m0,
                    -.6f * r,
                    span,
                    fence.height * (.09f / .88f),
                    .6f * r,
                    fence.colour);
          dl.pop ();
        }
      }
      previous = y;
    }
    if (!ground)
      for (auto h : { .30f, .66f })
        emit_box (dl,
                  x0,
                  fence.height * (h / .88f),
                  z - .6f * r,
                  x1,
                  fence.height * ((h + .09f) / .88f),
                  z + .6f * r,
                  fence.colour);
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
                     meters_t bevel,
                     meters_t spacing) {
    const std::array<meters_t, 3> low { x0, y0, z0 }, high { x1, y1, z1 };
    const meters_t cut =
      std::min (bevel, 0.45f * std::min ({ x1 - x0, y1 - y0, z1 - z0 }));
    // Bits 0, 1 and 2 select the high X, Y and Z faces of a corner.
    const auto sign = [] (int corner, int axis) {
      return (corner & (1 << axis)) ? 1 : -1;
    };
    const auto point = [&] (int corner, int face) {
      std::array<meters_t, 3> xyz;
      for (int i = 0; i < 3; ++i) {
        const int s = sign (corner, i);
        xyz[i] = (s > 0 ? high[i] : low[i]) - (face == i ? m0 : s * cut);
      }
      return displacement (xyz[0], xyz[1], xyz[2]);
    };
    const std::array<direction_t, 3> axes { axis_x, world_up, axis_z };
    dl.set_texture (tile, true);
    dl.color (color);
    for (int i = 0; i < 3; ++i) {
      const int j = (i + 1) % 3, k = (i + 2) % 3;
      for (int c = 0; c < 8; ++c) {
        const int cj = c ^ (1 << j), ck = c ^ (1 << k);
        const direction_t face = sign (c, i) * axes[i];
        if (sign (c, j) < 0 && sign (c, k) < 0)
          building_face<4> (dl,
                            { point (c, i),
                              point (cj, i),
                              point (cj ^ (1 << k), i),
                              point (ck, i) },
                            face,
                            spacing);
        if (cut == m0)
          continue;
        const auto edge = face + sign (c, j) * axes[j];
        if (sign (c, k) < 0)
          building_face<4> (
            dl,
            { point (c, i), point (ck, i), point (ck, j), point (c, j) },
            unit_direction (normalized (direction_value (edge))));
        if (i == 0)
          building_face<3> (dl,
                            { point (c, i), point (c, j), point (c, k) },
                            unit_direction (normalized (
                              direction_value (edge + sign (c, k) * axes[k]))));
      }
    }
    dl.set_texture (nullptr);
  }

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
                        const render::Texture* tile) {
    const grade_t slope =
      ((ridge_y - eave_y) / half_w).numerical_value_in (one) * grade[one];
    const auto height = [&] (meters_t x) {
      return ridge_y - x * slope.numerical_value_in (one);
    };
    const DisplayColor flashing (0.25f, 0.27f, 0.29f);
    const std::array<std::pair<meters_t, meters_t>, 5> profile {
      { { m0, thickness + 0.075f * u::m },
        { 0.075f * u::m, thickness + 0.065f * u::m },
        { 0.19f * u::m, thickness },
        { half_w - 0.045f * u::m, thickness },
        { half_w, thickness - 0.035f * u::m } }
    };
    const displacement_t run = along (axis_z, z1 - z0);
    for (int side : { -1, 1 }) {
      for (std::size_t i = 1; i < profile.size (); ++i) {
        const auto [a, ta] = profile[i - 1];
        const auto [b, tb] = profile[i];
        const displacement_t p = displacement (side * a, height (a) + ta, z0);
        const displacement_t q = displacement (side * b, height (b) + tb, z0);
        const direction_t normal =
          direction_of (displacement (side * (y_of (p) - y_of (q)), b - a, m0));
        dl.color (i == 3 ? roof_color : flashing);
        dl.set_texture (i == 3 ? tile : nullptr, true);
        building_face<4> (dl, { p, q, q + run, p + run }, normal);
        dl.set_texture (nullptr);
        dl.color (trim);
        for (int end : { -1, 1 }) {
          const auto z = end > 0 ? z1 : z0;
          building_face<4> (dl,
                            { displacement (side * a, height (a), z),
                              displacement (side * b, height (b), z),
                              displacement (side * b, y_of (q), z),
                              displacement (side * a, y_of (p), z) },
                            end * axis_z);
        }
      }
      dl.color (trim);
      const meters_t lip = eave_y + profile.back ().second;
      building_face<4> (dl,
                        { displacement (side * half_w, eave_y, z0),
                          displacement (side * half_w, eave_y, z1),
                          displacement (side * half_w, lip, z1),
                          displacement (side * half_w, lip, z0) },
                        side * axis_x);
      building_face<4> (
        dl,
        { displacement (m0, ridge_y, z0),
          displacement (m0, ridge_y, z1),
          displacement (side * half_w, eave_y, z1),
          displacement (side * half_w, eave_y, z0) },
        direction_of (displacement (side * (eave_y - ridge_y), -half_w, m0)));
    }
  }

  // Appends a solid triangular gable wall at `z0..z1` spanning `-half_w` to
  // `+half_w` from `base_y` up to `ridge_y`.
  void emit_gable_end (render::DrawList& dl,
                       meters_t half_w,
                       meters_t base_y,
                       meters_t ridge_y,
                       meters_t z0,
                       meters_t z1,
                       DisplayColor color,
                       const render::Texture* tile) {
    dl.color (color);
    dl.set_texture (tile, true);
    for (int side : { -1, 1 }) {
      const meters_t z = side < 0 ? z0 : z1;
      building_face<3> (dl,
                        { displacement (-half_w, base_y, z),
                          displacement (half_w, base_y, z),
                          displacement (m0, ridge_y, z) },
                        side * axis_z);
    }
    dl.set_texture (nullptr);
  }

}
