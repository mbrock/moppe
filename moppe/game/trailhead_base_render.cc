// Procedural structure meshes, collision walls, and TrailheadBaseLandscape
// rendering for the trailhead garage, cottage, helipad, runway, and depot.
#include <moppe/game/trailhead_base.hh>

#include <moppe/game/farm_model.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/tiled_texture.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace trailhead_render_parts {
      using namespace mesh_primitives;

      direction_t level_dir (const Vec3& v) {
        return unit_direction (length2 (Vec3 (v[0], 0.0f, v[2])) > 1e-8f
                                 ? normalized (Vec3 (v[0], 0.0f, v[2]))
                                 : Vec3 (0.0f, 0.0f, 1.0f));
      }

      direction_t left_of (const direction_t& fwd) {
        const Vec3& f = direction_value (fwd);
        return unit_direction (Vec3 (f[2], 0.0f, -f[0]));
      }

      position_t shift (const position_t& at, const displacement_t& by) {
        return at + quantity_cast<isq::position_vector> (by);
      }

      meters_t flat_dist (const position_t& a, const position_t& b) {
        const plan_displacement_t d = plan (a) - plan (b);
        return hypot (x_of (d), z_of (d));
      }

      // Appends a vertical N-sided prism centered at `(cx, cz)` from `y0` to
      // `y1` with radius `r`.
      void emit_prism (render::DrawList& dl,
                       meters_t cx,
                       meters_t cz,
                       meters_t y0,
                       meters_t y1,
                       meters_t r,
                       int sides,
                       radians_t angle_offset,
                       DisplayColor side_color,
                       DisplayColor top_color) {
        std::vector<plan_position_t> ring (static_cast<std::size_t> (sides));
        for (int i = 0; i < sides; ++i) {
          const radians_t a =
            angle_offset + tau * (static_cast<float> (i) / sides);
          ring[static_cast<std::size_t> (i)] =
            plan_position (cx + r * libm::cos (a), cz + r * libm::sin (a));
        }
        dl.color (side_color);
        dl.begin (render::Prim::Quads);
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          const plan_position_t& q0 = ring[static_cast<std::size_t> (i)];
          const plan_position_t& q1 = ring[static_cast<std::size_t> (j)];
          const meters_t mx = 0.5f * (x_of (q0) + x_of (q1)) - cx;
          const meters_t mz = 0.5f * (z_of (q0) + z_of (q1)) - cz;
          const meters_t mlen = std::max (1e-4f * u::m, hypot (mx, mz));
          const auto normal =
            unit_direction (Vec3 ((mx / mlen).numerical_value_in (one),
                                  0.0f,
                                  (mz / mlen).numerical_value_in (one)));
          emit_normal (dl, normal);
          for (const auto& point :
               { displacement (x_of (q0), y0, z_of (q0)),
                 displacement (x_of (q0), y1, z_of (q0)),
                 displacement (x_of (q1), y1, z_of (q1)),
                 displacement (x_of (q1), y0, z_of (q1)) }) {
            model_mesh::project_uv (dl, point, normal);
            dl.vertex (point);
          }
        }
        dl.end ();

        dl.color (top_color);
        dl.begin (render::Prim::Triangles);
        emit_normal (dl, world_up);
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          const plan_position_t& q0 = ring[static_cast<std::size_t> (i)];
          const plan_position_t& q1 = ring[static_cast<std::size_t> (j)];
          for (const auto& point :
               { displacement (cx, y1, cz),
                 displacement (x_of (q1), y1, z_of (q1)),
                 displacement (x_of (q0), y1, z_of (q0)) }) {
            model_mesh::project_uv (dl, point, world_up);
            dl.vertex (point);
          }
        }
        dl.end ();
      }

      // Appends a flat painted annular ring at height `y` (inner radius `r0`,
      // outer radius `r1`).
      void emit_ring (render::DrawList& dl,
                      meters_t y,
                      meters_t r0,
                      meters_t r1,
                      int segments,
                      DisplayColor color) {
        dl.color (color);
        dl.begin (render::Prim::Quads);
        emit_normal (dl, world_up);
        for (int i = 0; i < segments; ++i) {
          const radians_t a0 = tau * (static_cast<float> (i) / segments);
          const radians_t a1 = tau * (static_cast<float> (i + 1) / segments);
          emit_vertex (dl, r0 * libm::cos (a0), y, r0 * libm::sin (a0));
          emit_vertex (dl, r1 * libm::cos (a0), y, r1 * libm::sin (a0));
          emit_vertex (dl, r1 * libm::cos (a1), y, r1 * libm::sin (a1));
          emit_vertex (dl, r0 * libm::cos (a1), y, r0 * libm::sin (a1));
        }
        dl.end ();
      }

      // The same planar projection as the farm assemblies. Positions here
      // are still in the structure's own metre frame, before placement.
      template <std::size_t N>
      void building_face (render::DrawList& dl,
                          std::array<displacement_t, N> points,
                          const direction_t& normal,
                          meters_t spacing = m0) {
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
          if (spacing > m0) {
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

      void window_glass (render::DrawList& dl,
                         std::array<displacement_t, 4> corners,
                         const direction_t& normal) {
        const auto opaque = dl.state ();
        auto glass = opaque;
        glass.glass = glass.blend = true;
        glass.depth_write = false;
        dl.state (glass);
        dl.material (0.0f, 0.16f, 0.38f);
        dl.color (DisplayColor (0.29f, 0.40f, 0.43f), 0.20f);
        building_face (dl, corners, normal);
        dl.state (opaque);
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
                         meters_t bevel = m0,
                         meters_t spacing = m0) {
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
                                unit_direction (normalized (direction_value (
                                  edge + sign (c, k) * axes[k]))));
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
            const displacement_t p =
              displacement (side * a, height (a) + ta, z0);
            const displacement_t q =
              displacement (side * b, height (b) + tb, z0);
            const direction_t normal = direction_of (
              displacement (side * (y_of (p) - y_of (q)), b - a, m0));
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
          building_face<4> (dl,
                            { displacement (m0, ridge_y, z0),
                              displacement (m0, ridge_y, z1),
                              displacement (side * half_w, eave_y, z1),
                              displacement (side * half_w, eave_y, z0) },
                            direction_of (displacement (
                              side * (eave_y - ridge_y), -half_w, m0)));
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

      void paving_face (render::DrawList& dl,
                        const std::array<displacement_t, 4>& points) {
        dl.begin (render::Prim::Triangles);
        for (auto tri : { std::array { 0, 1, 2 }, std::array { 0, 2, 3 } }) {
          auto n = cross (displacement_value (points[tri[1]] - points[tri[0]]),
                          displacement_value (points[tri[2]] - points[tri[0]]));
          if (n[1] < 0) {
            n = -n;
            std::swap (tri[1], tri[2]);
          }
          dl.normal (normalized (n));
          for (int i : tri) {
            const auto uv = displacement_value (points[i]) /
                            meters_value (model_mesh::material_repeat);
            dl.uv (uv[0], uv[2]);
            dl.vertex (points[i]);
          }
        }
        dl.end ();
      }

      // Compacted fill under a paved edge. The outer toe enters the actual
      // terrain. Shared corners close the fill even on a cross slope.
      template <class Deck, class Land>
      void gravel_edge (render::DrawList& dl,
                        meters_t hw,
                        meters_t z0,
                        meters_t z1,
                        const Deck& deck,
                        const Land& land,
                        const render::Texture* gravel) {
        dl.material (0.0f, 0.94f, 0.0f);
        dl.set_texture (gravel, true);
        constexpr meters_t spread = 1.15f * u::m;
        const auto corner = [&] (int i, meters_t out) {
          return plan_position ((i < 2 ? -1 : 1) * (hw + out),
                                (i == 1 || i == 2) ? z1 + out : z0 - out);
        };
        for (int side = 0; side < 4; ++side) {
          const int next = (side + 1) % 4;
          const auto a = corner (side, m0), b = corner (next, m0);
          const int steps = std::max (
            1,
            static_cast<int> (std::ceil (
              meters_value (hypot (x_of (b - a), z_of (b - a))) / 1.35f)));
          const auto at = [&] (int i, int band) {
            const auto t = static_cast<float> (i) / steps;
            const auto inner = a + (b - a) * t;
            const meters_t out =
              band == 0 ? m0
                        : (band == 1 ? spread * 0.42f : spread) *
                            (1.0f + 0.13f * libm::sin (tau * (3 * t + side)));
            const auto c = corner (side, out);
            const auto p = c + (corner (next, out) - c) * t;
            const meters_t top = deck (x_of (inner), z_of (inner));
            const meters_t soil = land (x_of (p), z_of (p));
            const auto y =
              band == 0 ? top
              : band == 1
                ? soil + 0.44f * std::max (m0, top - soil) + 0.014f * u::m
                : soil - 0.075f * u::m;
            return displacement (x_of (p), y, z_of (p));
          };
          for (int i = 0; i < steps; ++i)
            for (int band = 0; band < 2; ++band) {
              dl.color (band == 0 ? DisplayColor (0.46f, 0.42f, 0.35f)
                                  : DisplayColor (0.43f, 0.39f, 0.31f));
              paving_face (dl,
                           { at (i, band),
                             at (i + 1, band),
                             at (i + 1, band + 1),
                             at (i, band + 1) });
            }
        }
        dl.set_texture (nullptr);
      }

      // Concrete pier, steel base plate and four exposed anchor nuts.
      void column_foot (render::DrawList& dl,
                        meters_t x,
                        meters_t z,
                        meters_t base,
                        const render::Texture* aggregate) {
        dl.material (0.0f, 0.90f, 0.0f);
        building_box (dl,
                      x - .44f * u::m,
                      base - .20f * u::m,
                      z - .44f * u::m,
                      x + .44f * u::m,
                      base + .38f * u::m,
                      z + .44f * u::m,
                      DisplayColor (.62f, .59f, .53f),
                      aggregate,
                      .045f * u::m);
        dl.material (0.55f, 0.54f, 0.05f);
        building_box (dl,
                      x - .25f * u::m,
                      base + .38f * u::m,
                      z - .25f * u::m,
                      x + .25f * u::m,
                      base + .43f * u::m,
                      z + .25f * u::m,
                      DisplayColor (.36f, .39f, .43f),
                      nullptr,
                      .009f * u::m);
        for (int sx : { -1, 1 })
          for (int sz : { -1, 1 })
            emit_cyl_y (dl,
                        x + sx * .18f * u::m,
                        z + sz * .18f * u::m,
                        base + .42f * u::m,
                        base + .47f * u::m,
                        .035f * u::m,
                        .035f * u::m,
                        6,
                        DisplayColor (.47f, .51f, .51f));
      }

      template <class Land>
      void launch_apron (render::DrawList& dl,
                         int half,
                         const Land& land,
                         bool orbiter,
                         const render::Texture* concrete,
                         const render::Texture* gravel) {
        const auto h = half * u::m;
        const auto deck = [&] (meters_t x, meters_t z) {
          return land (x, z) + 0.09f * u::m;
        };
        gravel_edge (dl, h, -h, h, deck, land, gravel);
        std::vector<meters_t> cuts;
        for (int i = -half; i <= half; ++i)
          cuts.push_back (i * u::m);
        for (int sign : { -1, 1 }) {
          cuts.push_back (sign * (h - 1.16f * u::m));
          cuts.push_back (sign * 0.095f * u::m);
        }
        std::sort (cuts.begin (), cuts.end ());
        dl.material (0.0f, 0.85f, 0.0f);
        dl.set_texture (concrete, true);
        for (std::size_t i = 1; i < cuts.size (); ++i)
          for (std::size_t j = 1; j < cuts.size (); ++j) {
            const auto x0 = cuts[i - 1], x1 = cuts[i];
            const auto z0 = cuts[j - 1], z1 = cuts[j];
            const auto x = (x0 + x1) / 2, z = (z0 + z1) / 2;
            const auto edge = std::max (abs (x), abs (z));
            const bool line = edge > h - 1.16f * u::m && edge < h - 1 * u::m;
            const bool trench =
              orbiter && abs (x) < 2 * u::m && z < -3 * u::m && z > -10 * u::m;
            const bool centre =
              abs (x) < 0.095f * u::m && z > -3 * u::m && z < h - 2 * u::m;
            dl.color (trench    ? DisplayColor (0.25f, 0.23f, 0.21f)
                      : line    ? DisplayColor (0.80f, 0.60f, 0.19f)
                      : centre  ? DisplayColor (0.83f, 0.82f, 0.74f)
                      : orbiter ? DisplayColor (0.57f, 0.55f, 0.52f)
                                : DisplayColor (0.43f, 0.45f, 0.44f));
            const auto point = [&] (meters_t x, meters_t z) {
              return displacement (
                x, deck (x, z) - (trench ? 0.045f * u::m : m0), z);
            };
            paving_face (dl,
                         { point (x0, z0),
                           point (x0, z1),
                           point (x1, z1),
                           point (x1, z0) });
          }
        dl.set_texture (nullptr);
        if (orbiter) {
          dl.material (0.7f, 0.59f, 0.0f);
          for (meters_t z = -9.93f * u::m; z < -3 * u::m; z += 0.26f * u::m) {
            const auto rib = [&] (meters_t x, meters_t dz) {
              return displacement (x, land (x, z + dz) + 0.087f * u::m, z + dz);
            };
            dl.color (DisplayColor (0.34f, 0.32f, 0.29f));
            paving_face (dl,
                         { rib (-2 * u::m, m0),
                           rib (-2 * u::m, .085f * u::m),
                           rib (2 * u::m, .085f * u::m),
                           rib (2 * u::m, m0) });
          }
        }
      }

      void record_depot (render::DrawList& dl,
                         const FleetDepot& depot,
                         const BuildingMaterials& materials,
                         const render::Texture* concrete,
                         std::vector<mov::Trunk>& colliders,
                         const PlaceGround& ground) {
        const DisplayColor slate (0.25f, 0.32f, 0.35f);
        const DisplayColor red (0.56f, 0.18f, 0.12f);
        const DisplayColor steel (0.47f, 0.51f, 0.51f);
        const DisplayColor cream (0.90f, 0.86f, 0.72f);
        // Planning precedes the fine terrain tiles. Anchor baked geometry
        // to the same ground sample used to place the wheels and skids.
        const auto anchor = [&] (const position_t& p) {
          return terrain::at_elevation (plan (p), ground.ground (plan (p)));
        };
        const auto frame =
          structure_frame (anchor (depot.centre), depot.forward);
        auto high = ground.ground (plan (depot.centre));
        for (int i = 0; i < machine_count; ++i)
          if (static_cast<Machine> (i) != Machine::spaceship &&
              static_cast<Machine> (i) != Machine::nasa_shuttle)
            high = std::max (high, ground.ground (plan (depot.parking[i])));
        const meters_t roof =
          6.6f * u::m + quantity_cast<isq::height> (
                          high - ground.ground (plan (depot.centre)));
        dl.push ();
        dl.mult (frame);
        dl.material (0.38f, 0.56f, 0.12f);
        // A ground-following concrete apron keeps the wheels on the
        // physical terrain, even when the station stands on a gentle slope.
        const auto vertex_on_slab = [&] (
                                      meters_t x, meters_t z, meters_t lift) {
          const auto at = position (frame.transform_point (
            Vec3 (meters_value (x), 0, meters_value (z))));
          const meters_t y = quantity_cast<isq::height> (
            ground.ground (plan (at)) - ground.ground (plan (depot.centre)));
          dl.uv (meters_value (x) / meters_value (model_mesh::material_repeat),
                 meters_value (z) / meters_value (model_mesh::material_repeat));
          emit_vertex (dl, x, y + lift, z);
        };
        // Cut the bay lines into the apron. Both colours share vertices
        // on the same terrain profile, even across a convex patch of ground.
        std::vector<meters_t> cuts;
        for (int x = -44; x <= 44; x += 2)
          cuts.push_back (x * u::m);
        std::array<meters_t, 10> stripes;
        for (int bay = 1; bay <= 10; ++bay) {
          const meters_t x = -depot_half_width +
                             (bay <= 8 ? 6 * bay : 48 + 13 * (bay - 8)) * u::m;
          stripes[bay - 1] = x;
          cuts.push_back (x);
          cuts.push_back (x + 0.12f * u::m);
        }
        std::sort (cuts.begin (), cuts.end ());
        dl.material (0.0f, 0.87f, 0.0f);
        dl.set_texture (materials.aggregate.get (), true);
        emit_normal (dl, world_up);
        dl.begin (render::Prim::Quads);
        for (std::size_t i = 1; i < cuts.size (); ++i) {
          const auto x0 = cuts[i - 1], x1 = cuts[i];
          const bool line =
            std::find (stripes.begin (), stripes.end (), x0) != stripes.end ();
          for (int row = -16; row < 16; row += 2) {
            dl.color (line && row >= -14 && row < 14
                        ? cream
                        : DisplayColor (0.50f, 0.50f, 0.48f));
            const auto z = row * u::m, end = (row + 2) * u::m;
            vertex_on_slab (x0, z, 0.05f * u::m);
            vertex_on_slab (x0, end, 0.05f * u::m);
            vertex_on_slab (x1, end, 0.05f * u::m);
            vertex_on_slab (x1, z, 0.05f * u::m);
          }
        }
        dl.end ();
        dl.set_texture (nullptr);
        dl.material (0.38f, 0.56f, 0.12f);
        // A continuous clerestory admits daylight along the central aisle.
        for (int sign : { -1, 1 }) {
          const int side = sign;
          dl.push ();
          dl.translate (0, meters_value (roof), side * 6.9f);
          dl.rotate (side * 0.082f * u::rad, Vec3 (1, 0, 0));
          building_box (dl,
                        -depot_half_width,
                        0.0f * u::m,
                        -5.95f * u::m,
                        depot_half_width,
                        0.16f * u::m,
                        5.95f * u::m,
                        slate,
                        materials.folded_sheet.get (),
                        0.035f * u::m);
          dl.pop ();
          const auto z = side * depot_half_depth;
          building_box (dl,
                        -depot_half_width,
                        roof - 0.84f * u::m,
                        z - 0.10f * u::m,
                        depot_half_width,
                        roof - 0.42f * u::m,
                        z + 0.10f * u::m,
                        red,
                        nullptr,
                        0.018f * u::m);
        }
        building_box (dl,
                      -depot_half_width,
                      roof + 0.98f * u::m,
                      -1.6f * u::m,
                      depot_half_width,
                      roof + 1.12f * u::m,
                      1.6f * u::m,
                      cream,
                      nullptr,
                      0.018f * u::m);
        // A ribbon of glazing sits on the upstand between the two
        // roof pitches. The post line divides it into lights.
        for (int side : { -1, 1 }) {
          const meters_t z = side * 1.12f * u::m;
          const meters_t sill = roof + 0.64f * u::m, head = roof + 0.99f * u::m;
          building_box (dl,
                        -depot_half_width,
                        sill - 0.09f * u::m,
                        z - 0.075f * u::m,
                        depot_half_width,
                        sill + 0.02f * u::m,
                        z + 0.075f * u::m,
                        steel,
                        nullptr,
                        0.01f * u::m);
          window_glass (dl,
                        { displacement (-depot_half_width, sill, z),
                          displacement (depot_half_width, sill, z),
                          displacement (depot_half_width, head, z),
                          displacement (-depot_half_width, head, z) },
                        side * axis_z);
          dl.material (0.38f, 0.56f, 0.12f);
        }
        for (int i = 0; i <= 11; ++i) {
          const auto x = -depot_half_width +
                         (i < 9 ? i * 6.0f : 48.0f + (i - 8) * 13.0f) * u::m;
          for (int sign : { -1, 1 }) {
            const auto z = static_cast<float> (sign) * depot_half_depth;
            const auto at = position (frame.transform_point (
              Vec3 (meters_value (x), 0, meters_value (z))));
            const auto h = ground.ground (plan (at));
            const meters_t bottom = quantity_cast<isq::height> (
              h - ground.ground (plan (depot.centre)));
            building_box (dl,
                          x - 0.12f * u::m,
                          bottom - 0.20f * u::m,
                          z - 0.12f * u::m,
                          x + 0.12f * u::m,
                          roof - 0.45f * u::m,
                          z + 0.12f * u::m,
                          steel,
                          nullptr,
                          0.014f * u::m);
            // Concrete post shoe and the haunch carrying the eave beam.
            building_box (dl,
                          x - 0.23f * u::m,
                          bottom - 0.12f * u::m,
                          z - 0.23f * u::m,
                          x + 0.23f * u::m,
                          bottom + 0.40f * u::m,
                          z + 0.23f * u::m,
                          steel,
                          materials.aggregate.get (),
                          0.035f * u::m);
            dl.push ();
            dl.translate (
              meters_value (x), meters_value (roof) - 1.44f, meters_value (z));
            dl.rotate (-sign * 0.78f * u::rad, Vec3 (1, 0, 0));
            building_box (dl,
                          -0.086f * u::m,
                          m0,
                          -0.09f * u::m,
                          0.086f * u::m,
                          1.28f * u::m,
                          0.09f * u::m,
                          red,
                          nullptr,
                          0.012f * u::m);
            dl.pop ();
            mov::Trunk post;
            post.root = terrain::at_elevation (plan (at), h);
            post.axis = world_up;
            post.height = roof - bottom;
            post.radius = 0.18f * u::m;
            colliders.push_back (post);
          }
          building_box (dl,
                        x - 0.10f * u::m,
                        roof - 0.70f * u::m,
                        -depot_half_depth,
                        x + 0.10f * u::m,
                        roof - 0.44f * u::m,
                        depot_half_depth,
                        red,
                        nullptr,
                        0.018f * u::m);
          for (int sign : { -1, 1 }) {
            const auto z = static_cast<float> (sign) * 1.12f * u::m;
            building_box (dl,
                          x - 0.08f * u::m,
                          roof - 0.48f * u::m,
                          z - 0.08f * u::m,
                          x + 0.08f * u::m,
                          roof + 1.0f * u::m,
                          z + 0.08f * u::m,
                          steel,
                          nullptr,
                          0.014f * u::m);
          }
        }
        // Gable ends enclose the shed while both long sides stay open
        // for independent pull-out. High windows light the last bay.
        for (const int side : { -1, 1 }) {
          const meters_t x = static_cast<float> (side) * depot_half_width;
          for (int panel = -12; panel < 12; ++panel) {
            const auto z = static_cast<float> (panel) * u::m;
            const auto at = position (frame.transform_point (
              Vec3 (meters_value (x), 0, meters_value (z))));
            const meters_t foot = quantity_cast<isq::height> (
              ground.ground (plan (at)) - ground.ground (plan (depot.centre)));
            building_box (dl,
                          x - 0.075f * u::m,
                          foot - 0.3f * u::m,
                          z,
                          x + 0.075f * u::m,
                          roof - 2.4f * u::m,
                          z + 1.0f * u::m,
                          red,
                          materials.boards.get ());
            if (panel % 4 == 0)
              building_box (dl,
                            x - 0.10f * u::m,
                            roof - 2.4f * u::m,
                            z,
                            x + 0.10f * u::m,
                            roof - 0.4f * u::m,
                            z + 0.10f * u::m,
                            cream,
                            nullptr,
                            0.018f * u::m);
            mov::Trunk wall;
            wall.root =
              terrain::at_elevation (plan (at), ground.ground (plan (at)));
            wall.axis = world_up;
            wall.radius = 0.52f * u::m;
            wall.height = roof - foot;
            colliders.push_back (wall);
          }
        }
        dl.pop ();

        // Separate open-sky launch apron, with a service gantry set
        // clear of the shuttle's wing and three access platforms.
        const auto pad =
          structure_frame (anchor (depot.launch_pad), depot.forward);
        dl.push ();
        dl.mult (pad);
        const auto surface_y = [&] (meters_t x, meters_t z) {
          const auto p = position (
            pad.transform_point (Vec3 (meters_value (x), 0, meters_value (z))));
          return quantity_cast<isq::height> (
            ground.ground (plan (p)) - ground.ground (plan (depot.launch_pad)));
        };
        launch_apron (
          dl, 8, surface_y, false, concrete, materials.aggregate.get ());
        dl.material (0.52f, 0.57f, 0.06f);
        for (meters_t x : { 6.2f * u::m, 7.8f * u::m })
          for (meters_t z : { -3.2f * u::m, -1.3f * u::m }) {
            const auto base = surface_y (x, z);
            column_foot (dl, x, z, base, materials.aggregate.get ());
            emit_box (dl,
                      x - 0.10f * u::m,
                      base - 0.2f * u::m,
                      z - 0.10f * u::m,
                      x + 0.10f * u::m,
                      10.4f * u::m,
                      z + 0.10f * u::m,
                      steel);
            mov::Trunk leg;
            leg.root = position (pad.transform_point (
              Vec3 (meters_value (x), meters_value (base), meters_value (z))));
            leg.axis = world_up;
            leg.radius = 0.15f * u::m;
            leg.height = 10.4f * u::m - base;
            colliders.push_back (leg);
          }
        // Lattice bracing between tower columns and an access ladder.
        for (int level = 0; level < 5; ++level) {
          for (int sign : { -1, 1 }) {
            dl.push ();
            dl.translate (7.0f, 0.9f + 1.95f * level, -3.2f);
            dl.rotate (sign * 0.68f * u::rad, axis_z);
            dl.scale (0.075f, 2.48f, 0.075f);
            dl.color (steel);
            dl.cube (1.0f);
            dl.pop ();
          }
        }
        for (int rung = 1; rung < 31; ++rung) {
          const meters_t y = 0.32f * rung * u::m;
          emit_box (dl,
                    6.17f * u::m,
                    y,
                    -2.72f * u::m,
                    6.23f * u::m,
                    y + 0.04f * u::m,
                    -2.18f * u::m,
                    steel);
        }
        for (const meters_t z : { -2.72f * u::m, -2.18f * u::m })
          emit_box (dl,
                    6.17f * u::m,
                    m0,
                    z,
                    6.23f * u::m,
                    10.1f * u::m,
                    z + 0.04f * u::m,
                    steel);
        for (const meters_t y : { 3.0f * u::m, 6.4f * u::m, 9.8f * u::m }) {
          emit_box (dl,
                    5.1f * u::m,
                    y,
                    -3.6f * u::m,
                    8.2f * u::m,
                    y + 0.3f * u::m,
                    -0.9f * u::m,
                    red);
          for (const auto z : { -3.53f * u::m, -.97f * u::m }) {
            for (const auto x : { 5.18f * u::m, 6.70f * u::m, 8.12f * u::m })
              emit_box (dl,
                        x - .025f * u::m,
                        y + .30f * u::m,
                        z - .025f * u::m,
                        x + .025f * u::m,
                        y + 1.15f * u::m,
                        z + .025f * u::m,
                        steel);
            emit_box (dl,
                      5.15f * u::m,
                      y + 1.15f * u::m,
                      z - .025f * u::m,
                      8.15f * u::m,
                      y + 1.20f * u::m,
                      z + .025f * u::m,
                      cream);
          }
        }
        dl.pop ();

        // Dedicated NASA Launch Complex 39A (LC-39A) apron: 22x22 m concrete
        // blast pad with scorched flame trench, safety perimeter markings,
        // 16.5 m NASA Fixed Service Structure (FSS) gantry tower with White
        // Room crew-access swing arm, GOX vent arm, and four lightning masts.
        const auto npad =
          structure_frame (anchor (depot.nasa_pad), depot.forward);
        dl.push ();
        dl.mult (npad);
        const auto nsurf_y = [&] (meters_t x, meters_t z) {
          const auto p = position (npad.transform_point (
            Vec3 (meters_value (x), 0, meters_value (z))));
          return quantity_cast<isq::height> (
            ground.ground (plan (p)) - ground.ground (plan (depot.nasa_pad)));
        };
        const DisplayColor nasa_orange (0.86f, 0.28f, 0.10f);
        const DisplayColor white_room (0.93f, 0.93f, 0.91f);
        const DisplayColor tower_grey (0.36f, 0.39f, 0.43f);

        launch_apron (
          dl, 11, nsurf_y, true, concrete, materials.aggregate.get ());
        // Fixed Service Structure (FSS) gantry tower clear of port wing (+X).
        for (const meters_t x : { 7.6f * u::m, 10.2f * u::m })
          for (const meters_t z : { -1.2f * u::m, 1.8f * u::m }) {
            const auto base = nsurf_y (x, z);
            column_foot (dl, x, z, base, materials.aggregate.get ());
            emit_box (dl,
                      x - 0.14f * u::m,
                      base - 0.3f * u::m,
                      z - 0.14f * u::m,
                      x + 0.14f * u::m,
                      16.6f * u::m,
                      z + 0.14f * u::m,
                      tower_grey);
            mov::Trunk leg;
            leg.root = position (npad.transform_point (
              Vec3 (meters_value (x), meters_value (base), meters_value (z))));
            leg.axis = world_up;
            leg.radius = 0.22f * u::m;
            leg.height = 16.6f * u::m - base;
            colliders.push_back (leg);
          }
        // Central enclosed elevator core painted iconic NASA orange-red.
        building_box (dl,
                      8.45f * u::m,
                      nsurf_y (8.9f * u::m, 0.3f * u::m) - 0.2f * u::m,
                      -0.25f * u::m,
                      9.35f * u::m,
                      16.2f * u::m,
                      0.85f * u::m,
                      nasa_orange,
                      materials.folded_sheet.get (),
                      0.045f * u::m);
        // Six structural catwalk decks + cross-bracing on the FSS tower.
        for (int lvl = 0; lvl < 6; ++lvl) {
          const meters_t ly = (2.7f + 2.65f * static_cast<float> (lvl)) * u::m;
          emit_box (dl,
                    7.35f * u::m,
                    ly,
                    -1.45f * u::m,
                    10.45f * u::m,
                    ly + 0.24f * u::m,
                    2.05f * u::m,
                    lvl % 2 == 0 ? tower_grey : nasa_orange);
          // Handrails on the landings, with a gap at the access arm.
          for (const meters_t z : { -1.35f * u::m, 1.96f * u::m }) {
            for (meters_t x : { 7.46f * u::m, 8.90f * u::m, 10.36f * u::m })
              emit_box (dl,
                        x - .027f * u::m,
                        ly + .2f * u::m,
                        z - .027f * u::m,
                        x + .027f * u::m,
                        ly + 1.07f * u::m,
                        z + .027f * u::m,
                        steel);
            for (const meters_t rise : { .66f * u::m, 1.07f * u::m })
              emit_box (dl,
                        7.44f * u::m,
                        ly + rise,
                        z - .025f * u::m,
                        10.38f * u::m,
                        ly + rise + .045f * u::m,
                        z + .025f * u::m,
                        DisplayColor (0.78f, 0.59f, 0.22f));
          }
          for (const meters_t x : { 7.46f * u::m, 10.36f * u::m })
            for (const meters_t rise : { .66f * u::m, 1.07f * u::m })
              emit_box (dl,
                        x - .025f * u::m,
                        ly + rise,
                        -1.35f * u::m,
                        x + .025f * u::m,
                        ly + rise + .045f * u::m,
                        1.96f * u::m,
                        steel);
          // Cross-brace both pairs of faces; each diagonal spans one bay.
          for (int face = 0; face < 4; ++face)
            for (const int sign : { -1, 1 }) {
              const bool end = face < 2;
              dl.push ();
              dl.translate (end ? 8.9f : (face == 2 ? 7.6f : 10.2f),
                            meters_value (ly) - 1.27f,
                            end ? (face == 0 ? -1.2f : 1.8f) : 0.3f);
              dl.rotate (sign * (end ? 0.79f : 0.86f) * u::rad,
                         end ? axis_z : axis_x);
              dl.scale (0.085f, end ? 3.64f : 3.94f, 0.085f);
              dl.color (steel);
              dl.cube (1.0f);
              dl.pop ();
            }
        }
        // Retracted Orbiter Crew Access Arm + iconic NASA "White Room" aimed
        // toward the port crew hatch (parked safely clear of the wing!).
        emit_box (dl,
                  5.35f * u::m,
                  2.65f * u::m,
                  1.88f * u::m,
                  7.85f * u::m,
                  3.15f * u::m,
                  3.20f * u::m,
                  nasa_orange);
        building_box (dl,
                      4.55f * u::m,
                      2.50f * u::m,
                      2.28f * u::m,
                      5.40f * u::m,
                      3.42f * u::m,
                      3.38f * u::m,
                      white_room,
                      nullptr,
                      .065f * u::m);
        dl.material (0.32f, 0.24f, 0.44f);
        building_box (dl,
                      4.67f * u::m,
                      2.95f * u::m,
                      3.376f * u::m,
                      5.27f * u::m,
                      3.25f * u::m,
                      3.389f * u::m,
                      DisplayColor (.22f, .33f, .36f),
                      nullptr,
                      .009f * u::m);
        dl.material (0.40f, 0.55f, 0.10f);
        // High Gaseous Oxygen (GOX) vent arm truss ("Beanie Cap" arm).
        emit_box (dl,
                  5.90f * u::m,
                  10.45f * u::m,
                  0.10f * u::m,
                  7.90f * u::m,
                  10.85f * u::m,
                  0.60f * u::m,
                  white_room);
        // Tall lightning-arrester mast atop the FSS gantry tower.
        emit_cyl_y (dl,
                    8.90f * u::m,
                    0.30f * u::m,
                    16.50f * u::m,
                    21.60f * u::m,
                    0.16f * u::m,
                    0.05f * u::m,
                    8,
                    white_room);
        // Four perimeter lightning-arrester masts framing the launch pad.
        for (const meters_t mx : { -10.3f * u::m, 10.3f * u::m })
          for (const meters_t mz : { -10.3f * u::m, 10.3f * u::m }) {
            const auto mb = nsurf_y (mx, mz);
            emit_cyl_y (dl,
                        mx,
                        mz,
                        mb - 0.2f * u::m,
                        12.4f * u::m,
                        0.15f * u::m,
                        0.06f * u::m,
                        8,
                        white_room);
            emit_cyl_y (dl,
                        mx,
                        mz,
                        10.2f * u::m,
                        11.6f * u::m,
                        0.10f * u::m,
                        0.08f * u::m,
                        8,
                        nasa_orange);
            mov::Trunk mast;
            mast.root = position (npad.transform_point (
              Vec3 (meters_value (mx), meters_value (mb), meters_value (mz))));
            mast.axis = world_up;
            mast.radius = 0.20f * u::m;
            mast.height = 12.4f * u::m - mb;
            colliders.push_back (mast);
          }
        dl.pop ();
      }

      void record_garage (render::DrawList& dl,
                          const GaragePlan& g,
                          const BuildingMaterials& materials) {
        const meters_t hw = garage_half_width;
        const meters_t hd = garage_half_depth;
        const meters_t wh = garage_wall_height;
        const meters_t bhw = garage_bay_half_width;
        const meters_t bh = garage_bay_height;
        const meters_t fl = g.floor_height;
        const meters_t wt = 0.28f * u::m;

        const DisplayColor concrete (0.52f, 0.53f, 0.52f);
        const DisplayColor concrete_dark (0.39f, 0.40f, 0.41f);
        const DisplayColor plinth_stone (0.36f, 0.36f, 0.35f);
        const DisplayColor falu_red (0.49f, 0.13f, 0.10f);
        const DisplayColor bright_red (0.76f, 0.14f, 0.11f);
        const DisplayColor trim_white (0.91f, 0.90f, 0.85f);
        const DisplayColor inner_wall (0.82f, 0.80f, 0.75f);
        const DisplayColor roof_slate (0.19f, 0.21f, 0.24f);
        const DisplayColor wood_dark (0.28f, 0.20f, 0.14f);
        const DisplayColor hazard_yellow (0.92f, 0.72f, 0.12f);
        const DisplayColor dark_steel (0.16f, 0.17f, 0.19f);

        // Deep stone/concrete foundation plinth reaching down so sloped terrain
        // never reveals a gap beneath the slab.
        dl.material (0.0f, 0.88f, 0.0f);
        building_box (dl,
                      -hw - 0.25f * u::m,
                      -2.4f * u::m,
                      -hd - 0.25f * u::m,
                      hw + 0.25f * u::m,
                      fl - 0.045f * u::m,
                      hd + 0.35f * u::m,
                      plinth_stone,
                      materials.aggregate.get (),
                      0.035f * u::m);
        // Stripes are part of the slab's top face. The same sections
        // continue over the threshold and stop before the ramp breaks over.
        const auto paving = [&] (meters_t width,
                                 meters_t z0,
                                 meters_t z1,
                                 meters_t y0,
                                 meters_t y1,
                                 DisplayColor color,
                                 bool striped) {
          const std::array<meters_t, 6> xs { -width,        -1.73f * u::m,
                                             -1.57f * u::m, 1.57f * u::m,
                                             1.73f * u::m,  width };
          const direction_t normal =
            direction_of (displacement (m0, z1 - z0, y0 - y1));
          dl.set_texture (materials.aggregate.get (), true);
          for (int i = 0; i < 5; ++i) {
            dl.color (striped && (i == 1 || i == 3) ? hazard_yellow : color);
            building_face<4> (dl,
                              { displacement (xs[i], y0, z0),
                                displacement (xs[i], y1, z1),
                                displacement (xs[i + 1], y1, z1),
                                displacement (xs[i + 1], y0, z0) },
                              normal,
                              0.6f * u::m);
          }
          dl.color (color);
          for (int side : { -1, 1 }) {
            const auto x = side * width, bottom = -1.6f * u::m;
            building_face<4> (dl,
                              { displacement (x, y0, z0),
                                displacement (x, y1, z1),
                                displacement (x, bottom, z1),
                                displacement (x, bottom, z0) },
                              side * axis_x);
          }
          dl.set_texture (nullptr);
        };
        const auto floor = fl + 0.02f * u::m;
        paving (hw, -hd, -hd + 1.0f * u::m, floor, floor, concrete, false);
        paving (hw, -hd + 1.0f * u::m, hd, floor, floor, concrete, true);
        paving (
          3.1f * u::m, hd, hd + 2.8f * u::m, floor, floor, concrete_dark, true);
        paving (3.1f * u::m,
                hd + 2.8f * u::m,
                hd + 3.6f * u::m,
                floor,
                floor,
                concrete_dark,
                false);
        paving (3.1f * u::m,
                hd + 3.6f * u::m,
                hd + 6.2f * u::m,
                floor,
                -0.35f * u::m,
                concrete_dark,
                false);

        // Exterior Falu-red walls + light interior lining.
        dl.material (0.0f, 0.78f, 0.0f);
        building_box (dl,
                      -hw,
                      fl,
                      -hd,
                      hw,
                      wh,
                      -hd + wt,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      -hw + wt,
                      fl,
                      -hd + wt,
                      hw - wt,
                      wh - 0.1f * u::m,
                      -hd + wt + 0.04f * u::m,
                      inner_wall,
                      nullptr,
                      m0,
                      0.6f * u::m);
        // A window bay has a through opening in both skins, a recessed
        // pane, a projecting head and drip sill, and divided lights.
        for (int side : { -1, 1 }) {
          dl.push ();
          dl.translate (side * meters_value (hw), 0, 0);
          dl.rotate (side * 90.0f * u::deg, Vec3 (0, 1, 0));
          const auto wall =
            [&] (meters_t a, meters_t b, meters_t low, meters_t high) {
              building_box (dl,
                            a,
                            low,
                            -wt,
                            b,
                            high,
                            m0,
                            falu_red,
                            materials.boards.get (),
                            m0,
                            0.45f * u::m);
              building_box (dl,
                            a,
                            low,
                            -wt - 0.04f * u::m,
                            b,
                            high,
                            -wt,
                            inner_wall,
                            nullptr,
                            m0,
                            0.6f * u::m);
            };
          const auto sill = fl + 1.55f * u::m, head = fl + 2.75f * u::m;
          const meters_t end = hd - wt;
          wall (-end, end, fl, sill);
          wall (-end, end, head, wh);
          meters_t last = -end;
          for (int bay = 0; bay < 2; ++bay) {
            const meters_t center = (-2.0f + 4.0f * bay + side * 0.2f) * u::m;
            const auto a = center - 0.78f * u::m, b = center + 0.78f * u::m;
            wall (last, a, sill, head);
            last = b;
            const auto frame = [&] (meters_t x0,
                                    meters_t x1,
                                    meters_t y0,
                                    meters_t y1,
                                    meters_t nose) {
              building_box (dl,
                            x0,
                            y0,
                            -0.19f * u::m,
                            x1,
                            y1,
                            nose,
                            trim_white,
                            nullptr,
                            0.012f * u::m);
            };
            const meters_t rail = 0.085f * u::m;
            frame (a - 0.06f * u::m,
                   b + 0.06f * u::m,
                   sill,
                   sill + rail,
                   0.13f * u::m);
            frame (a - 0.03f * u::m,
                   b + 0.03f * u::m,
                   head - rail,
                   head,
                   0.07f * u::m);
            frame (a, a + rail, sill + rail, head - rail, 0.045f * u::m);
            frame (b - rail, b, sill + rail, head - rail, 0.045f * u::m);
            const auto mid = (sill + head) * 0.5f, bar = 0.027f * u::m;
            frame (center - bar,
                   center + bar,
                   sill + rail,
                   head - rail,
                   -0.038f * u::m);
            frame (
              a + rail, center - bar, mid - bar, mid + bar, -0.038f * u::m);
            frame (
              center + bar, b - rail, mid - bar, mid + bar, -0.038f * u::m);
            const meters_t left = a + rail, right = b - rail;
            const meters_t low = sill + rail, high = head - rail;
            const meters_t recess = -0.13f * u::m;
            window_glass (dl,
                          { displacement (left, low, recess),
                            displacement (right, low, recess),
                            displacement (right, high, recess),
                            displacement (left, high, recess) },
                          axis_z);
            dl.material (0.0f, 0.78f, 0.0f);
          }
          wall (last, end, sill, head);
          dl.pop ();
        }

        // Front wall (+Z) piers flanking the wide roll-up bay door, plus header
        // lintel above the bay opening.
        building_box (dl,
                      -hw,
                      fl,
                      hd - wt,
                      -bhw,
                      wh,
                      hd,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      bhw,
                      fl,
                      hd - wt,
                      hw,
                      wh,
                      hd,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);
        building_box (dl,
                      -bhw,
                      bh,
                      hd - wt,
                      bhw,
                      wh,
                      hd,
                      falu_red,
                      materials.boards.get (),
                      m0,
                      0.45f * u::m);

        // White vertical corner boards & crisp bay doorway surround trim.
        for (const meters_t cx : { -hw - 0.04f * u::m, hw - 0.18f * u::m })
          for (const meters_t cz : { -hd - 0.04f * u::m, hd - 0.18f * u::m })
            building_box (dl,
                          cx,
                          fl,
                          cz,
                          cx + 0.22f * u::m,
                          wh + 0.05f * u::m,
                          cz + 0.22f * u::m,
                          trim_white,
                          nullptr,
                          0.018f * u::m);
        building_box (dl,
                      -bhw - 0.14f * u::m,
                      fl,
                      hd - 0.30f * u::m,
                      -bhw + 0.014f * u::m,
                      bh - 0.014f * u::m,
                      hd + 0.06f * u::m,
                      trim_white,
                      nullptr,
                      0.018f * u::m);
        building_box (dl,
                      bhw - 0.014f * u::m,
                      fl,
                      hd - 0.30f * u::m,
                      bhw + 0.14f * u::m,
                      bh - 0.014f * u::m,
                      hd + 0.06f * u::m,
                      trim_white,
                      nullptr,
                      0.018f * u::m);
        building_box (dl,
                      -bhw - 0.14f * u::m,
                      bh - 0.014f * u::m,
                      hd - 0.30f * u::m,
                      bhw + 0.14f * u::m,
                      bh + 0.14f * u::m,
                      hd + 0.08f * u::m,
                      trim_white,
                      nullptr,
                      0.018f * u::m);

        // Safety bollards outside the doorway.
        for (const int side : { -1, 1 }) {
          const meters_t bx = static_cast<float> (side) * (bhw + 0.55f * u::m);
          dl.material (0.45f, 0.32f, 0.2f);
          emit_prism (dl,
                      bx,
                      hd + 0.85f * u::m,
                      fl,
                      fl + 0.92f * u::m,
                      0.11f * u::m,
                      8,
                      0.0f * u::rad,
                      hazard_yellow,
                      hazard_yellow);
          emit_prism (dl,
                      bx,
                      hd + 0.85f * u::m,
                      fl + 0.58f * u::m,
                      fl + 0.74f * u::m,
                      0.118f * u::m,
                      8,
                      0.0f * u::rad,
                      dark_steel,
                      dark_steel);
        }

        // Front & rear triangular gable walls up to ridge.
        dl.material (0.0f, 0.78f, 0.0f);
        const meters_t ridge_y = wh + 1.85f * u::m;
        emit_gable_end (
          dl, hw, wh, ridge_y, hd - wt, hd, falu_red, materials.boards.get ());
        emit_gable_end (dl,
                        hw,
                        wh,
                        ridge_y,
                        -hd,
                        -hd + wt,
                        falu_red,
                        materials.boards.get ());

        // Fire-station emblem plaque & overhead bay lamp above the bay door.
        dl.material (0.15f, 0.35f, 0.35f);
        emit_box (dl,
                  -1.55f * u::m,
                  wh + 0.25f * u::m,
                  hd + 0.02f * u::m,
                  1.55f * u::m,
                  wh + 0.95f * u::m,
                  hd + 0.10f * u::m,
                  trim_white);
        emit_box (dl,
                  -1.45f * u::m,
                  wh + 0.33f * u::m,
                  hd + 0.06f * u::m,
                  1.45f * u::m,
                  wh + 0.87f * u::m,
                  hd + 0.12f * u::m,
                  bright_red);
        emit_box (dl,
                  -0.11f * u::m,
                  wh + 0.40f * u::m,
                  hd + 0.11f * u::m,
                  0.11f * u::m,
                  wh + 0.80f * u::m,
                  hd + 0.14f * u::m,
                  trim_white);
        for (int side : { -1, 1 }) {
          const auto a = side < 0 ? -0.36f * u::m : 0.11f * u::m;
          const auto b = side < 0 ? -0.11f * u::m : 0.36f * u::m;
          emit_box (dl,
                    a,
                    wh + 0.52f * u::m,
                    hd + 0.11f * u::m,
                    b,
                    wh + 0.68f * u::m,
                    hd + 0.14f * u::m,
                    trim_white);
        }
        emit_prism (dl,
                    m0,
                    hd + 0.16f * u::m,
                    wh + 0.96f * u::m,
                    wh + 1.18f * u::m,
                    0.12f * u::m,
                    8,
                    0.0f * u::rad,
                    bright_red,
                    bright_red);
        emit_box (dl,
                  -0.08f * u::m,
                  bh + 0.18f * u::m,
                  hd + 0.02f * u::m,
                  0.08f * u::m,
                  bh + 0.26f * u::m,
                  hd + 0.46f * u::m,
                  dark_steel);
        emit_prism (dl,
                    m0,
                    hd + 0.44f * u::m,
                    bh + 0.06f * u::m,
                    bh + 0.18f * u::m,
                    0.18f * u::m,
                    8,
                    0.0f * u::rad,
                    dark_steel,
                    dark_steel);

        // Red Fire Alarm call box beside the bay door (+X pier).
        emit_box (dl,
                  bhw + 0.45f * u::m,
                  fl + 1.10f * u::m,
                  hd + 0.02f * u::m,
                  bhw + 0.82f * u::m,
                  fl + 1.56f * u::m,
                  hd + 0.18f * u::m,
                  bright_red);
        emit_box (dl,
                  bhw + 0.54f * u::m,
                  fl + 1.24f * u::m,
                  hd + 0.16f * u::m,
                  bhw + 0.73f * u::m,
                  fl + 1.42f * u::m,
                  hd + 0.21f * u::m,
                  trim_white);

        // Standing-seam dark slate metal gable roof with generous overhangs.
        dl.material (0.32f, 0.44f, 0.12f);
        emit_gable_roof (dl,
                         hw + 0.55f * u::m,
                         -hd - 0.55f * u::m,
                         hd + 0.55f * u::m,
                         wh - 0.22f * u::m,
                         ridge_y,
                         0.16f * u::m,
                         roof_slate,
                         trim_white,
                         materials.folded_sheet.get ());

        // A folded eaves gutter with a downpipe against each rear corner.
        // Leave the outlet below the shoe open against the foundation.
        const auto gutter_y = wh - 0.17f * u::m;
        dl.material (0.52f, 0.50f, 0.08f);
        for (int side : { -1, 1 }) {
          const auto outside = side * (hw + 0.55f * u::m);
          const auto pipe = side * (hw + 0.12f * u::m), z = -hd + 0.45f * u::m;
          building_box (dl,
                        outside - 0.09f * u::m,
                        gutter_y - 0.12f * u::m,
                        -hd - 0.54f * u::m,
                        outside + 0.09f * u::m,
                        gutter_y,
                        hd + 0.54f * u::m,
                        dark_steel,
                        nullptr,
                        0.046f * u::m);
          emit_cyl_y (dl,
                      pipe,
                      z,
                      fl + 0.22f * u::m,
                      gutter_y - 0.16f * u::m,
                      0.064f * u::m,
                      0.064f * u::m,
                      10,
                      dark_steel);
          const auto a = std::min (pipe, outside), b = std::max (pipe, outside);
          building_box (dl,
                        a - 0.065f * u::m,
                        gutter_y - 0.21f * u::m,
                        z - 0.065f * u::m,
                        b + 0.065f * u::m,
                        gutter_y - 0.10f * u::m,
                        z + 0.065f * u::m,
                        dark_steel,
                        nullptr,
                        0.027f * u::m);
        }

        // Interior rafters / tie beams.
        dl.material (0.0f, 0.82f, 0.0f);
        for (const meters_t tz :
             { -3.2f * u::m, -1.0f * u::m, 1.2f * u::m, 3.4f * u::m })
          emit_box (dl,
                    -hw + wt,
                    wh - 0.18f * u::m,
                    tz - 0.09f * u::m,
                    hw - wt,
                    wh,
                    tz + 0.09f * u::m,
                    wood_dark);

        // Interior workshop fittings: timber workbench & red rolling chest.
        emit_box (dl,
                  -2.6f * u::m,
                  fl + 0.82f * u::m,
                  -hd + wt + 0.06f * u::m,
                  0.8f * u::m,
                  fl + 0.92f * u::m,
                  -hd + wt + 0.82f * u::m,
                  wood_dark);
        for (const meters_t lx : { -2.5f * u::m, 0.7f * u::m })
          for (const meters_t lz :
               { -hd + wt + 0.14f * u::m, -hd + wt + 0.74f * u::m })
            emit_box (dl,
                      lx - 0.05f * u::m,
                      fl,
                      lz - 0.05f * u::m,
                      lx + 0.05f * u::m,
                      fl + 0.82f * u::m,
                      lz + 0.05f * u::m,
                      dark_steel);
        dl.material (0.30f, 0.32f, 0.35f);
        emit_box (dl,
                  1.2f * u::m,
                  fl,
                  -hd + wt + 0.08f * u::m,
                  2.45f * u::m,
                  fl + 1.18f * u::m,
                  -hd + wt + 0.72f * u::m,
                  bright_red);
        for (int d = 0; d < 4; ++d) {
          const meters_t dy =
            fl + 0.22f * u::m + static_cast<float> (d) * 0.24f * u::m;
          emit_box (dl,
                    1.42f * u::m,
                    dy,
                    -hd + wt + 0.71f * u::m,
                    2.23f * u::m,
                    dy + 0.04f * u::m,
                    -hd + wt + 0.76f * u::m,
                    trim_white);
        }
        // Overhead horizontal steel door tracks running back inside the ceiling
        for (const meters_t tx : { -bhw - 0.06f * u::m, bhw + 0.02f * u::m })
          emit_box (dl,
                    tx,
                    bh - 0.04f * u::m,
                    hd - 4.2f * u::m,
                    tx + 0.05f * u::m,
                    bh + 0.04f * u::m,
                    hd - wt,
                    dark_steel);
      }

      // Builds the baked concrete helipad with deep foundation skirt, yellow
      // aiming circle, bold painted "H", gentle ramp, 4 aviation light posts,
      // and white windsock mast in the helipad's local frame.
      void record_helipad (render::DrawList& dl,
                           const HelipadPlan& pad,
                           const PlaceGround& ground,
                           const render::Texture* tar,
                           const render::Texture* gravel) {
        const meters_t r = pad.radius;
        const meters_t dy = pad.deck_height;

        const DisplayColor skirt_concrete (0.38f, 0.39f, 0.40f);
        const DisplayColor asphalt (0.24f, 0.25f, 0.27f);
        const DisplayColor curb_light (0.64f, 0.65f, 0.63f);
        const DisplayColor safety_yellow (0.94f, 0.76f, 0.14f);
        const DisplayColor crisp_white (0.94f, 0.94f, 0.91f);
        const DisplayColor dark_steel (0.17f, 0.19f, 0.22f);
        const DisplayColor lamp_green (0.24f, 0.88f, 0.44f);

        const auto frame = structure_frame (pad.at, pad.forward);
        const auto land = [&] (meters_t x, meters_t z) -> meters_t {
          const auto p = position (frame.transform_point (
            displacement_value (displacement (x, m0, z))));
          return quantity_cast<isq::height> (
                   ground.ground (plan (p)).delta_from_zero ()) -
                 y_of (pad.at);
        };
        dl.material (0, 0.92f, 0);
        dl.set_texture (gravel, true);
        dl.color (DisplayColor (.45f, .42f, .35f));
        const auto fill = [&] (int i, bool toe) {
          const auto a = tau * (i % 16) / 16;
          const auto radius = toe
                                ? r + (1.25f + .17f * libm::sin (a * 5)) * u::m
                                : r + .35f * u::m;
          const auto x = radius * libm::cos (a), z = radius * libm::sin (a);
          return displacement (
            x, toe ? land (x, z) - .06f * u::m : dy - .08f * u::m, z);
        };
        for (int i = 0; i < 16; ++i)
          paving_face (dl,
                       { fill (i, false),
                         fill (i + 1, false),
                         fill (i + 1, true),
                         fill (i, true) });
        dl.material (0.0f, 0.86f, 0.0f);
        dl.set_texture (gravel, true);
        emit_prism (dl,
                    m0,
                    m0,
                    -2.5f * u::m,
                    dy - 0.02f * u::m,
                    r + 0.35f * u::m,
                    16,
                    0.0f * u::rad,
                    skirt_concrete,
                    curb_light);
        dl.set_texture (tar, true);
        emit_prism (dl,
                    m0,
                    m0,
                    dy - 0.04f * u::m,
                    dy,
                    r - 0.18f * u::m,
                    16,
                    0.0f * u::rad,
                    curb_light,
                    asphalt);

        dl.set_texture (nullptr);
        // Rest the ramp toe on both sides of the actual meadow slope.
        dl.color (curb_light);
        dl.set_texture (gravel, true);
        const auto toe_x = -r - 1.65f * u::m;
        paving_face (dl,
                     { displacement (-r + .05f * u::m, dy, -1.2f * u::m),
                       displacement (-r + .05f * u::m, dy, 1.2f * u::m),
                       displacement (toe_x,
                                     land (toe_x, 1.2f * u::m) + .025f * u::m,
                                     1.2f * u::m),
                       displacement (toe_x,
                                     land (toe_x, -1.2f * u::m) + .025f * u::m,
                                     -1.2f * u::m) });
        dl.set_texture (nullptr);

        // Crisp yellow aiming circle + white outer accent ring.
        const meters_t py = dy + 0.014f * u::m;
        emit_ring (
          dl, py, r - 1.45f * u::m, r - 1.05f * u::m, 32, safety_yellow);
        emit_ring (dl,
                   py - 0.002f * u::m,
                   r - 0.55f * u::m,
                   r - 0.38f * u::m,
                   32,
                   crisp_white);

        // Bold painted "H" right in the center (two legs + crossbar).
        const meters_t h_half_w = 1.25f * u::m;
        const meters_t h_half_l = 1.85f * u::m;
        const meters_t bar_w = 0.46f * u::m;
        emit_box (dl,
                  -h_half_w - 0.07f * u::m,
                  py - 0.004f * u::m,
                  -h_half_l - 0.07f * u::m,
                  -h_half_w + bar_w + 0.07f * u::m,
                  py + 0.004f * u::m,
                  h_half_l + 0.07f * u::m,
                  safety_yellow);
        emit_box (dl,
                  h_half_w - bar_w - 0.07f * u::m,
                  py - 0.004f * u::m,
                  -h_half_l - 0.07f * u::m,
                  h_half_w + 0.07f * u::m,
                  py + 0.004f * u::m,
                  h_half_l + 0.07f * u::m,
                  safety_yellow);
        emit_box (dl,
                  -h_half_w,
                  py - 0.004f * u::m,
                  -0.28f * u::m,
                  h_half_w,
                  py + 0.004f * u::m,
                  0.28f * u::m,
                  safety_yellow);

        emit_box (dl,
                  -h_half_w,
                  py + 0.004f * u::m,
                  -h_half_l,
                  -h_half_w + bar_w,
                  py + 0.012f * u::m,
                  h_half_l,
                  crisp_white);
        emit_box (dl,
                  h_half_w - bar_w,
                  py + 0.004f * u::m,
                  -h_half_l,
                  h_half_w,
                  py + 0.012f * u::m,
                  h_half_l,
                  crisp_white);
        emit_box (dl,
                  -h_half_w + bar_w - 0.02f * u::m,
                  py + 0.004f * u::m,
                  -0.21f * u::m,
                  h_half_w - bar_w + 0.02f * u::m,
                  py + 0.012f * u::m,
                  0.21f * u::m,
                  crisp_white);

        // Four corner aviation perimeter light bollards around the pad edge.
        dl.material (0.40f, 0.30f, 0.25f);
        for (int i = 0; i < 4; ++i) {
          const radians_t a =
            (0.785398f + 1.5707963f * static_cast<float> (i)) * u::rad;
          const meters_t lx = (r - 0.22f * u::m) * libm::cos (a);
          const meters_t lz = (r - 0.22f * u::m) * libm::sin (a);
          emit_prism (dl,
                      lx,
                      lz,
                      dy,
                      dy + 0.26f * u::m,
                      0.11f * u::m,
                      8,
                      0.0f * u::rad,
                      dark_steel,
                      dark_steel);
          emit_prism (dl,
                      lx,
                      lz,
                      dy + 0.26f * u::m,
                      dy + 0.42f * u::m,
                      0.09f * u::m,
                      8,
                      0.0f * u::rad,
                      lamp_green,
                      lamp_green);
        }

        // Tall white windsock mast at the edge of the helipad (+X, +Z corner).
        const meters_t mx = r + 0.45f * u::m;
        const meters_t mz = 0.8f * u::m;
        emit_prism (dl,
                    mx,
                    mz,
                    -1.2f * u::m,
                    dy + 0.25f * u::m,
                    0.24f * u::m,
                    8,
                    0.0f * u::rad,
                    skirt_concrete,
                    curb_light);
        emit_prism (dl,
                    mx,
                    mz,
                    dy,
                    dy + 4.25f * u::m,
                    0.055f * u::m,
                    8,
                    0.0f * u::rad,
                    crisp_white,
                    crisp_white);
      }

      // Builds the little house's cozy yard fittings (low white garden rail
      // fence, stacked birch firewood rack, and front porch lamp housing).
      void record_house_yard (render::DrawList& dl) {
        const DisplayColor fence_white (0.91f, 0.90f, 0.86f);
        const DisplayColor bark_birch (0.78f, 0.76f, 0.71f);
        const DisplayColor cut_wood (0.89f, 0.78f, 0.56f);
        const DisplayColor dark_steel (0.16f, 0.17f, 0.19f);

        dl.material (0.0f, 0.75f, 0.0f);
        const auto fence_run = [&] (meters_t x0, meters_t x1, meters_t z) {
          const int posts = std::max (2,
                                      static_cast<int> (std::round (
                                        meters_value (abs (x1 - x0)) / 1.4f)) +
                                        1);
          for (int i = 0; i < posts; ++i) {
            const proportion_t t =
              (posts > 1 ? static_cast<float> (i) / (posts - 1) : 0.0f) *
              proportion[one];
            const meters_t x = x0 + (x1 - x0) * t.numerical_value_in (one);
            emit_box (dl,
                      x - 0.05f * u::m,
                      -0.4f * u::m,
                      z - 0.05f * u::m,
                      x + 0.05f * u::m,
                      0.88f * u::m,
                      z + 0.05f * u::m,
                      fence_white);
          }
          const meters_t lo = std::min (x0, x1);
          const meters_t hi = std::max (x0, x1);
          emit_box (dl,
                    lo,
                    0.30f * u::m,
                    z - 0.03f * u::m,
                    hi,
                    0.39f * u::m,
                    z + 0.03f * u::m,
                    fence_white);
          emit_box (dl,
                    lo,
                    0.66f * u::m,
                    z - 0.03f * u::m,
                    hi,
                    0.75f * u::m,
                    z + 0.03f * u::m,
                    fence_white);
        };
        fence_run (-4.8f * u::m, -2.2f * u::m, 4.6f * u::m);
        fence_run (0.6f * u::m, 4.8f * u::m, 4.6f * u::m);

        // Stacked birch firewood pile beside the right side wall (+X).
        for (int row = 0; row < 4; ++row) {
          const meters_t y =
            0.08f * u::m + static_cast<float> (row) * 0.16f * u::m;
          for (int col = 0; col < 5; ++col) {
            const meters_t z =
              -1.3f * u::m + static_cast<float> (col) * 0.24f * u::m;
            emit_box (dl,
                      3.65f * u::m,
                      y,
                      z,
                      4.18f * u::m,
                      y + 0.14f * u::m,
                      z + 0.19f * u::m,
                      (row + col) % 2 == 0 ? bark_birch : cut_wood);
          }
        }
        emit_box (dl,
                  3.58f * u::m,
                  0.84f * u::m,
                  -1.42f * u::m,
                  4.28f * u::m,
                  0.91f * u::m,
                  -0.05f * u::m,
                  dark_steel);
        emit_box (dl,
                  -0.18f * u::m,
                  2.28f * u::m,
                  2.48f * u::m,
                  -0.06f * u::m,
                  2.52f * u::m,
                  2.68f * u::m,
                  dark_steel);
      }

      void add_garage_colliders (const GaragePlan& g,
                                 std::vector<mov::Trunk>& out) {
        const Mat4 frame = structure_frame (g.at, g.forward);
        const auto post =
          [&] (meters_t lx, meters_t lz, meters_t radius, meters_t height) {
            mov::Trunk t;
            t.root = position (frame.transform_point (
              Vec3 (meters_value (lx), -0.4f, meters_value (lz))));
            t.axis = world_up;
            t.height = height;
            t.radius = radius;
            out.push_back (t);
          };
        const meters_t hw = garage_half_width;
        const meters_t hd = garage_half_depth;
        const meters_t bhw = garage_bay_half_width;
        const meters_t r = 0.24f * u::m;
        for (meters_t z = -hd + 0.3f * u::m; z <= hd - 0.3f * u::m;
             z += 0.85f * u::m) {
          post (-hw + 0.15f * u::m, z, r, 4.2f * u::m);
          post (hw - 0.15f * u::m, z, r, 4.2f * u::m);
        }
        for (meters_t x = -hw + 0.6f * u::m; x <= hw - 0.6f * u::m;
             x += 0.85f * u::m)
          post (x, -hd + 0.15f * u::m, r, 4.2f * u::m);
        for (const int side : { -1, 1 }) {
          const scale_factor_t sgn =
            static_cast<float> (side) * scale_factor[one];
          post ((bhw + 0.45f * u::m) * sgn.numerical_value_in (one),
                hd - 0.15f * u::m,
                0.22f * u::m,
                4.2f * u::m);
          post ((bhw + 1.15f * u::m) * sgn.numerical_value_in (one),
                hd - 0.15f * u::m,
                0.22f * u::m,
                4.2f * u::m);
          post ((bhw + 0.55f * u::m) * sgn.numerical_value_in (one),
                hd + 0.85f * u::m,
                0.16f * u::m,
                1.1f * u::m);
        }
      }

      // Exact walkable house colliders matching places.cc's Building::house.
      void add_house_colliders (const Building& b,
                                std::vector<mov::Trunk>& out) {
        const Mat4 frame = building_frame (b);
        const auto lying = [&] (const displacement_t& a,
                                const displacement_t& c,
                                meters_t radius) {
          const position_t wa =
            position (frame.transform_point (displacement_value (a)));
          const position_t wc =
            position (frame.transform_point (displacement_value (c)));
          const displacement_t span =
            quantity_cast<isq::displacement> (wc - wa);
          const meters_t len = span.magnitude ();
          if (len < 1e-4f * u::m)
            return;
          mov::Trunk seg;
          seg.root = wa;
          seg.axis = direction_of (span);
          seg.height = len;
          seg.radius = radius;
          out.push_back (seg);
        };
        const auto local_pt = [] (meters_t x, meters_t y, meters_t z) {
          return displacement (
            Vec3 (meters_value (x), meters_value (y), meters_value (z)));
        };
        constexpr meters_t wall = 0.16f * u::m;
        for (const meters_t y : { 0.85f * u::m, 1.75f * u::m, 2.65f * u::m }) {
          lying (local_pt (-3.44f * u::m, y, -2.44f * u::m),
                 local_pt (3.44f * u::m, y, -2.44f * u::m),
                 wall);
          for (const meters_t x : { -3.44f * u::m, 3.44f * u::m })
            lying (local_pt (x, y, -2.44f * u::m),
                   local_pt (x, y, 2.44f * u::m),
                   wall);
          lying (local_pt (-3.44f * u::m, y, 2.44f * u::m),
                 local_pt (-1.35f * u::m - wall, y, 2.44f * u::m),
                 wall);
          lying (local_pt (-0.45f * u::m + wall, y, 2.44f * u::m),
                 local_pt (3.44f * u::m, y, 2.44f * u::m),
                 wall);
        }
        constexpr meters_t deck = 0.3f * u::m;
        for (meters_t z = -2.1f * u::m; z <= 2.15f * u::m; z += 0.4f * u::m)
          lying (local_pt (-3.1f * u::m, 0.64f * u::m - deck, z),
                 local_pt (3.1f * u::m, 0.64f * u::m - deck, z),
                 deck);
        lying (local_pt (-1.3f * u::m, 0.64f * u::m - deck, 2.6f * u::m),
               local_pt (-0.5f * u::m, 0.64f * u::m - deck, 2.6f * u::m),
               deck);
        lying (local_pt (-1.4f * u::m, 0.42f * u::m - deck, 3.0f * u::m),
               local_pt (-0.4f * u::m, 0.42f * u::m - deck, 3.0f * u::m),
               deck);
        lying (local_pt (-1.45f * u::m, 0.2f * u::m - deck, 3.45f * u::m),
               local_pt (-0.35f * u::m, 0.2f * u::m - deck, 3.45f * u::m),
               deck);
        lying (local_pt (0.6f * u::m, 0.6f * u::m, -0.3f * u::m),
               local_pt (0.6f * u::m, 3.0f * u::m, -0.3f * u::m),
               0.45f * u::m);
      }

      void add_helipad_colliders (const HelipadPlan& pad,
                                  std::vector<mov::Trunk>& out) {
        const Mat4 frame = structure_frame (pad.at, pad.forward);
        mov::Trunk mast;
        mast.root = position (frame.transform_point (
          Vec3 (meters_value (pad.radius + 0.45f * u::m), -0.3f, 0.8f)));
        mast.axis = world_up;
        mast.height = 4.6f * u::m;
        mast.radius = 0.16f * u::m;
        out.push_back (mast);
      }

      void emit_runway_strip (render::DrawList& dl,
                              meters_t x0,
                              meters_t x1,
                              meters_t z0,
                              meters_t z1,
                              meters_t y0,
                              meters_t y1,
                              DisplayColor color) {
        dl.color (color);
        paving_face (dl,
                     { displacement (x0, y0, z0),
                       displacement (x0, y1, z1),
                       displacement (x1, y1, z1),
                       displacement (x1, y0, z0) });
      }

      // Flush markings follow the runway profile from threshold to threshold.
      // Graded aggregate shoulders carry it down onto the surrounding land.
      void record_runway (render::DrawList& dl,
                          const RunwayPlan& rw,
                          const PlaceGround& ground,
                          const render::Texture* tar,
                          const render::Texture* gravel) {
        const meters_t base_y = position_value (rw.start)[1] * u::m;
        const meters_t hw = rw.half_width;
        const meters_t curb_w = 0.45f * u::m;
        constexpr std::size_t segs = RunwayPlan::stations - 1;
        const meters_t step = rw.length / static_cast<float> (segs);

        const DisplayColor asphalt (0.21f, 0.22f, 0.24f);
        const DisplayColor shoulder (0.56f, 0.57f, 0.55f);
        const DisplayColor paint_white (0.95f, 0.95f, 0.92f);
        const DisplayColor taxi_yellow (0.95f, 0.77f, 0.12f);
        const DisplayColor dark_steel (0.16f, 0.17f, 0.20f);
        const DisplayColor lamp_green (0.22f, 0.92f, 0.42f);
        const DisplayColor lamp_white (0.98f, 0.96f, 0.84f);
        const DisplayColor lamp_red (0.92f, 0.18f, 0.14f);

        const auto local_y = [&] (meters_t z) -> meters_t {
          return runway_elevation_at (rw, z) - base_y;
        };

        const auto frame = structure_frame (rw.start, rw.forward);
        const auto land = [&] (meters_t x, meters_t z) -> meters_t {
          const auto p = position (frame.transform_point (
            displacement_value (displacement (x, m0, z))));
          return quantity_cast<isq::height> (
                   ground.ground (plan (p)).delta_from_zero ()) -
                 base_y;
        };
        const auto shoulder_y = [&] (meters_t x, meters_t z) -> meters_t {
          const auto fall =
            std::clamp ((abs (x) - hw) / curb_w, 0.0f * one, 1.0f * one);
          return local_y (z) - .02f * u::m * fall.numerical_value_in (one);
        };
        gravel_edge (dl, hw + curb_w, m0, rw.length, shoulder_y, land, gravel);

        // Paint sits in the asphalt surface. Cutting the lines at profile
        // stations keeps even the short threshold keys flush with the crown.
        std::vector<meters_t> xs { -hw, hw, -0.18f * u::m, 0.18f * u::m };
        for (int sign : { -1, 1 }) {
          xs.push_back (sign * (hw - .56f * u::m));
          xs.push_back (sign * (hw - .34f * u::m));
        }
        std::array<meters_t, 6> keys;
        for (int k = 0; k < 6; ++k) {
          keys[k] = ((k - 3) * 1.25f + 0.25f) * u::m;
          xs.push_back (keys[k]);
          xs.push_back (keys[k] + .72f * u::m);
        }
        std::vector<meters_t> zs { 1.6f * u::m,
                                   5.4f * u::m,
                                   rw.length - 5.4f * u::m,
                                   rw.length - 1.6f * u::m };
        for (std::size_t i = 0; i <= segs; ++i)
          zs.push_back (step * static_cast<float> (i));
        std::vector<meters_t> dashes;
        for (meters_t z = 9 * u::m; z + 3.8f * u::m <= rw.length - 8.5f * u::m;
             z += 7 * u::m) {
          dashes.push_back (z);
          zs.push_back (z);
          zs.push_back (z + 3.8f * u::m);
        }
        std::sort (xs.begin (), xs.end ());
        std::sort (zs.begin (), zs.end ());
        zs.erase (std::unique (zs.begin (), zs.end ()), zs.end ());
        dl.material (0.0f, 0.83f, 0.0f);
        dl.set_texture (tar, true);
        for (std::size_t j = 1; j < zs.size (); ++j) {
          const auto z0 = zs[j - 1], z1 = zs[j], z = (z0 + z1) / 2;
          const auto end = std::min (z, rw.length - z);
          const bool threshold = end >= 1.6f * u::m && end <= 5.4f * u::m;
          const bool dash =
            std::any_of (dashes.begin (), dashes.end (), [&] (meters_t start) {
              return z >= start && z < start + 3.8f * u::m;
            });
          for (std::size_t i = 1; i < xs.size (); ++i) {
            const auto x0 = xs[i - 1], x1 = xs[i], x = (x0 + x1) / 2;
            const auto d = abs (x);
            const bool key =
              threshold &&
              std::any_of (keys.begin (), keys.end (), [&] (meters_t start) {
                return x > start && x < start + .72f * u::m;
              });
            const bool paint = key || (dash && d < .18f * u::m) ||
                               (d > hw - .56f * u::m && d < hw - .34f * u::m);
            // Rubber transfer fades toward the far end of each touchdown zone.
            const auto wear =
              (1 -
               std::min (1.0f, meters_value (abs (d - 1.6f * u::m)) / 0.7f)) *
              (1 -
               std::min (1.0f, meters_value (abs (end - 12 * u::m)) / 10.0f));
            const DisplayColor tone = paint
                                        ? paint_white
                                        : DisplayColor (.30f - .075f * wear,
                                                        .30f - .076f * wear,
                                                        .295f - .074f * wear);
            emit_runway_strip (
              dl, x0, x1, z0, z1, local_y (z0), local_y (z1), tone);
          }
          dl.color (shoulder);
          for (int sign : { -1, 1 }) {
            const auto inner = sign * hw, outer = sign * (hw + curb_w);
            paving_face (dl,
                         { displacement (inner, local_y (z0), z0),
                           displacement (inner, local_y (z1), z1),
                           displacement (outer, shoulder_y (outer, z1), z1),
                           displacement (outer, shoulder_y (outer, z0), z0) });
          }
        }

        // Extend the taxiway over its fill and taper into the grass. Follow
        // the runway grade through the junction instead of capping it level.
        for (const auto& range : { std::pair { 5.5f * u::m, 9.35f * u::m },
                                   std::pair { 9.35f * u::m, 9.65f * u::m },
                                   std::pair { 9.65f * u::m, 13.5f * u::m } }) {
          const auto inner = rw.taxiway_side * hw;
          const auto outer = rw.taxiway_side * (hw + 4.2f * u::m);
          const auto taxi = [&] (meters_t x, meters_t z) {
            const auto y =
              x == inner ? local_y (z) : land (x, z) + 0.055f * u::m;
            return displacement (x, y, z);
          };
          dl.color (range.first == 9.35f * u::m ? taxi_yellow : asphalt);
          paving_face (dl,
                       { taxi (inner, range.first),
                         taxi (inner, range.second),
                         taxi (outer, range.second),
                         taxi (outer, range.first) });
        }
        dl.set_texture (nullptr);
        // Runway edge light bollards along both sides: green threshold lights
        // at start, crisp white edge lights down the strip, red at the far end!
        dl.material (0.35f, 0.30f, 0.25f);
        constexpr int posts = 7;
        for (int i = 0; i < posts; ++i) {
          const meters_t z = 0.8f * u::m + (rw.length - 1.6f * u::m) *
                                             (static_cast<float> (i) /
                                              static_cast<float> (posts - 1));
          const meters_t y = local_y (z);
          const DisplayColor bulb = i == 0           ? lamp_green
                                    : i == posts - 1 ? lamp_red
                                                     : lamp_white;
          for (const int side : { -1, 1 }) {
            // Leave the garage taxiway opening clear of bollards.
            if (i == 1 && side == rw.taxiway_side)
              continue;
            const meters_t lx = static_cast<float> (side) * (hw + 0.65f * u::m);
            emit_prism (dl,
                        lx,
                        z,
                        y - 0.25f * u::m,
                        y + 0.28f * u::m,
                        0.10f * u::m,
                        8,
                        0.0f * u::rad,
                        dark_steel,
                        dark_steel);
            emit_prism (dl,
                        lx,
                        z,
                        y + 0.28f * u::m,
                        y + 0.44f * u::m,
                        0.085f * u::m,
                        8,
                        0.0f * u::rad,
                        bulb,
                        bulb);
          }
        }
      }
    }
  }

  position_t
  TrailheadBaseLandscape::near_copy (const position_t& at,
                                     const position_t& camera) const {
    return terrain::nearest_image (at, camera, m_plan.period);
  }

  void TrailheadBaseLandscape::rebuild (render::Renderer& renderer,
                                        const TrailheadBasePlan& plan,
                                        const PlaceGround& ground) {
    using namespace trailhead_render_parts;
    clear ();
    m_plan = plan;
    if (plan.garage.valid || plan.house.valid)
      m_materials.load (renderer, plan.garage.valid);

    if (plan.depot.valid)
      m_concrete = load_tiled_tga (renderer, "textures/apron-concrete.tga");
    if (plan.runway.valid || plan.helipad.valid)
      m_airstrip = load_tiled_tga (renderer, "textures/airstrip.tga");

    const auto record_lit = [] (render::DrawList& dl) {
      render::DrawState solid;
      solid.cull = false;
      dl.state (solid);
      dl.lit (true);
      dl.fogged (true);
    };

    if (m_plan.garage.valid) {
      render::DrawList dl;
      record_lit (dl);
      dl.push ();
      dl.mult (structure_frame (m_plan.garage.at, m_plan.garage.forward));
      record_garage (dl, m_plan.garage, m_materials);
      dl.pop ();
      dl.state (render::DrawState ());
      if (plan.depot.valid) {
        record_lit (dl);
        record_depot (
          dl, plan.depot, m_materials, m_concrete.get (), m_colliders, ground);
        dl.state (render::DrawState ());
      }
      dl.bake_ambient_occlusion (16.0f * u::m);
      dl.batch_static_materials ();
      m_garage_mesh = renderer.create_mesh (dl);
      add_garage_colliders (m_plan.garage, m_colliders);
    }

    if (m_plan.house.valid) {
      const Mat4 frame = building_frame (m_plan.house.building);
      for (int t = 0; t < 3; ++t) {
        render::DrawList dl;
        record_lit (dl);
        dl.push ();
        dl.mult (frame);
        const model_mesh::Mesh& base_m =
          t == 0 ? farm_model::house_base : farm_model::house_base_far;
        const model_mesh::Mesh& house_m = t == 0   ? farm_model::house
                                          : t == 1 ? farm_model::house_mid
                                                   : farm_model::house_far;
        m_materials.record_farm (dl, base_m);
        m_materials.record_farm (dl, house_m);
        dl.pop ();
        dl.state (render::DrawState ());
        dl.batch_static_materials ();
        m_house_tiers[static_cast<std::size_t> (t)] = renderer.create_mesh (dl);
      }
      render::DrawList yard;
      record_lit (yard);
      yard.push ();
      yard.mult (frame);
      record_house_yard (yard);
      yard.pop ();
      yard.state (render::DrawState ());
      m_house_yard_mesh = renderer.create_mesh (yard);
      add_house_colliders (m_plan.house.building, m_colliders);
    }

    if (m_plan.helipad.valid) {
      render::DrawList dl;
      record_lit (dl);
      dl.push ();
      dl.mult (structure_frame (m_plan.helipad.at, m_plan.helipad.forward));
      record_helipad (dl,
                      m_plan.helipad,
                      ground,
                      m_airstrip.get (),
                      m_materials.aggregate.get ());
      dl.pop ();
      dl.state (render::DrawState ());
      dl.bake_ambient_occlusion (1.0f * u::m);
      dl.batch_static_materials ();
      m_helipad_mesh = renderer.create_mesh (dl);
      add_helipad_colliders (m_plan.helipad, m_colliders);
    }

    if (m_plan.runway.valid) {
      render::DrawList dl;
      record_lit (dl);
      dl.push ();
      dl.mult (structure_frame (m_plan.runway.start, m_plan.runway.forward));
      record_runway (dl,
                     m_plan.runway,
                     ground,
                     m_airstrip.get (),
                     m_materials.aggregate.get ());
      dl.pop ();
      dl.state (render::DrawState ());
      dl.bake_ambient_occlusion (1.4f * u::m);
      dl.batch_static_materials ();
      m_runway_mesh = renderer.create_mesh (dl);
    }
  }

  void TrailheadBaseLandscape::draw (render::Renderer& renderer,
                                     const position_t& camera,
                                     std::uint64_t motion_base) const {
    using namespace trailhead_render_parts;
    constexpr meters_t reach = 2800.0f * u::m;

    if (m_garage_mesh && m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_garage_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.garage.at))),
          motion_base + 1);
      }
    }

    if (m_house_tiers[0] && m_plan.house.valid) {
      const position_t at = near_copy (m_plan.house.building.at, camera);
      const meters_t dist = flat_dist (at, camera);
      if (dist <= reach) {
        const scale_factor_t px = (renderer.scene_focal_pixels () > 0.0f
                                     ? (0.05f * renderer.scene_focal_pixels () /
                                        std::max (meters_value (dist), 0.5f))
                                     : 2.0f) *
                                  scale_factor[one];
        const std::size_t tier =
          px >= 1.0f * scale_factor[one]
            ? 0u
            : (2.0f * px >= 1.0f * scale_factor[one] ? 1u : 2u);
        const Mat4 shift_m = Mat4::translation (displacement_value (
          quantity_cast<isq::displacement> (at - m_plan.house.building.at)));
        renderer.draw_mesh (*m_house_tiers[tier], shift_m, motion_base + 2);
        if (m_house_yard_mesh && dist < 500.0f * u::m)
          renderer.draw_mesh (*m_house_yard_mesh, shift_m, motion_base + 3);
      }
    }

    if (m_helipad_mesh && m_plan.helipad.valid) {
      const position_t at = near_copy (m_plan.helipad.at, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_helipad_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.helipad.at))),
          motion_base + 4);
      }
    }

    if (m_runway_mesh && m_plan.runway.valid) {
      const position_t at = near_copy (m_plan.runway.start, camera);
      if (flat_dist (at, camera) <= reach) {
        renderer.draw_mesh (
          *m_runway_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.runway.start))),
          motion_base + 5);
      }
    }
  }

  void TrailheadBaseLandscape::draw_dynamic (render::DrawList& dl,
                                             const position_t& camera,
                                             proportion_t door_open,
                                             const direction_t& wind,
                                             seconds_t time) const {
    using namespace trailhead_render_parts;
    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);

    // 1. Animated sectional roll-up garage door (6 horizontal panels).
    if (m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      if (flat_dist (at, camera) < 420.0f * u::m) {
        const proportion_t open = std::clamp (door_open, p0, p1);
        const meters_t fl = m_plan.garage.floor_height;
        const meters_t bhw = garage_bay_half_width;
        const meters_t bh = garage_bay_height;
        const meters_t hd = garage_half_depth;
        const meters_t total_h = bh - fl;
        constexpr int panels = 6;
        const meters_t panel_h = total_h / static_cast<float> (panels);
        const meters_t lift = total_h * open.numerical_value_in (one);

        const DisplayColor panel_white (0.90f, 0.89f, 0.85f);
        const DisplayColor panel_red (0.70f, 0.15f, 0.12f);
        const DisplayColor rubber_seal (0.14f, 0.14f, 0.15f);
        const DisplayColor glass_tint (0.58f, 0.68f, 0.74f);

        dl.push ();
        dl.mult (structure_frame (at, m_plan.garage.forward));
        dl.material (0.25f, 0.36f, 0.22f);
        for (int i = 0; i < panels; ++i) {
          const meters_t base_y = fl + static_cast<float> (i) * panel_h + lift;
          const meters_t top_y = base_y + panel_h - 0.025f * u::m;
          if (base_y < bh - 0.04f * u::m) {
            const meters_t clipped_top = std::min (top_y, bh);
            const DisplayColor col = i == 0 ? panel_red : panel_white;
            emit_box (dl,
                      -bhw + 0.02f * u::m,
                      base_y,
                      hd - 0.20f * u::m,
                      bhw - 0.02f * u::m,
                      clipped_top,
                      hd - 0.09f * u::m,
                      col);
            if (i == 0)
              emit_box (dl,
                        -bhw + 0.02f * u::m,
                        base_y - 0.04f * u::m,
                        hd - 0.21f * u::m,
                        bhw - 0.02f * u::m,
                        base_y,
                        hd - 0.08f * u::m,
                        rubber_seal);
            if (i == 4 && clipped_top - base_y > 0.22f * u::m) {
              for (int w = 0; w < 4; ++w) {
                const meters_t wx =
                  -1.55f * u::m + static_cast<float> (w) * 1.03f * u::m;
                emit_box (
                  dl,
                  wx - 0.34f * u::m,
                  base_y + 0.10f * u::m,
                  hd - 0.085f * u::m,
                  wx + 0.34f * u::m,
                  std::min (clipped_top - 0.08f * u::m, base_y + 0.44f * u::m),
                  hd - 0.065f * u::m,
                  glass_tint);
              }
            }
          } else {
            const meters_t travel = base_y - (bh - 0.04f * u::m);
            const meters_t z_front = hd - 0.32f * u::m - travel;
            const meters_t z_back = z_front - (panel_h - 0.03f * u::m);
            if (z_back > -garage_half_depth + 0.4f * u::m) {
              emit_box (dl,
                        -bhw + 0.04f * u::m,
                        bh - 0.06f * u::m,
                        z_back,
                        bhw - 0.04f * u::m,
                        bh + 0.02f * u::m,
                        z_front,
                        i == 0 ? panel_red : panel_white);
            }
          }
        }
        dl.pop ();
      }
    }

    // 2. Fluttering orange-and-white striped windsock on the helipad mast!
    if (m_plan.helipad.valid) {
      const position_t mast = near_copy (m_plan.helipad.windsock_top, camera);
      if (flat_dist (mast, camera) < 300.0f * u::m) {
        const direction_t downwind = level_dir (direction_value (wind));
        const direction_t across = left_of (downwind);
        const DisplayColor sock_orange (0.94f, 0.34f, 0.08f);
        const DisplayColor sock_white (0.95f, 0.94f, 0.90f);
        constexpr int bands = 5;
        constexpr int sides = 8;
        constexpr meters_t sock_len = 2.05f * u::m;
        dl.plain ();
        for (int b = 0; b < bands; ++b) {
          const proportion_t u0 =
            (static_cast<float> (b) / bands) * proportion[one];
          const proportion_t u1 =
            (static_cast<float> (b + 1) / bands) * proportion[one];
          const meters_t r0 =
            0.27f * u::m * (1.0f - 0.56f * u0.numerical_value_in (one));
          const meters_t r1 =
            0.27f * u::m * (1.0f - 0.56f * u1.numerical_value_in (one));
          const auto centre_at = [&] (proportion_t u) -> position_t {
            const scale_factor_t uf =
              u.numerical_value_in (one) * scale_factor[one];
            const meters_t sway = 0.16f * u::m * uf.numerical_value_in (one) *
                                  uf.numerical_value_in (one) *
                                  std::sin (seconds_value (time) * 4.4f -
                                            uf.numerical_value_in (one) * 4.2f);
            const meters_t droop =
              -0.30f * u::m * uf.numerical_value_in (one) *
                uf.numerical_value_in (one) +
              0.05f * u::m * uf.numerical_value_in (one) *
                std::cos (seconds_value (time) * 5.7f -
                          uf.numerical_value_in (one) * 3.1f);
            return shift (
              mast,
              along (downwind,
                     0.15f * u::m + sock_len * uf.numerical_value_in (one)) +
                along (across, sway) + along (world_up, droop));
          };
          const position_t c0 = centre_at (u0);
          const position_t c1 = centre_at (u1);
          dl.color (b % 2 == 0 ? sock_orange : sock_white);
          dl.begin (render::Prim::Quads);
          for (int s = 0; s < sides; ++s) {
            const radians_t a0 = tau * (static_cast<float> (s) / sides);
            const radians_t a1 = tau * (static_cast<float> (s + 1) / sides);
            const direction_t n0 =
              unit_direction (direction_value (across) * libm::cos (a0) +
                              Vec3 (0.0f, libm::sin (a0), 0.0f));
            const direction_t n1 =
              unit_direction (direction_value (across) * libm::cos (a1) +
                              Vec3 (0.0f, libm::sin (a1), 0.0f));
            emit_normal (dl, n0);
            dl.vertex (position_value (shift (c0, along (n0, r0))));
            emit_normal (dl, n1);
            dl.vertex (position_value (shift (c0, along (n1, r0))));
            dl.vertex (position_value (shift (c1, along (n1, r1))));
            emit_normal (dl, n0);
            dl.vertex (position_value (shift (c1, along (n0, r1))));
          }
          dl.end ();
        }
      }
    }
    dl.plain ();
    dl.state (render::DrawState ());
  }

  void TrailheadBaseLandscape::draw_glows (render::Renderer& renderer,
                                           const position_t& camera,
                                           proportion_t daylight,
                                           seconds_t time,
                                           bool alarm_active) const {
    using namespace trailhead_render_parts;
    const render::Texture* disc = glow_disc (renderer);
    render::DrawList dl;
    render::DrawState glow;
    glow.blend = true;
    glow.additive = true;
    glow.depth_test = true;
    glow.depth_write = false;
    glow.cull = false;
    dl.state (glow);
    dl.lit (false);
    dl.fogged (true);
    dl.set_texture (disc);
    dl.begin (render::Prim::Quads);

    const proportion_t dusk =
      (1.0f - smoothstep (0.15f, 0.72f, daylight.numerical_value_in (one))) *
      proportion[one];

    // 1. Helipad's 4 green aviation perimeter lights.
    if (m_plan.helipad.valid) {
      const position_t at = near_copy (m_plan.helipad.at, camera);
      if (flat_dist (at, camera) < 600.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.helipad.forward);
        const meters_t r = m_plan.helipad.radius - 0.22f * u::m;
        const meters_t ly = m_plan.helipad.deck_height + 0.36f * u::m;
        const scale_factor_t pulse =
          (0.75f + 0.25f * std::sin (seconds_value (time) * 3.0f)) *
          scale_factor[one];
        const proportion_t alpha =
          (0.34f + 0.42f * dusk.numerical_value_in (one)) *
          pulse.numerical_value_in (one) * proportion[one];
        for (int i = 0; i < 4; ++i) {
          const radians_t a =
            (0.785398f + 1.5707963f * static_cast<float> (i)) * u::rad;
          const position_t p = position (
            frame.transform_point (Vec3 (meters_value (r * libm::cos (a)),
                                         meters_value (ly),
                                         meters_value (r * libm::sin (a)))));
          emit_halo (dl,
                     camera,
                     p,
                     (0.55f + 0.35f * dusk.numerical_value_in (one)) * u::m,
                     DisplayColor (0.28f, 1.0f, 0.50f),
                     alpha);
        }
      }
    }

    // 2. Garage bay overhead lamp + flashing red alarm beacon.
    if (m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      if (flat_dist (at, camera) < 500.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.garage.forward);
        const position_t bay_lamp = position (frame.transform_point (
          Vec3 (0.0f,
                meters_value (garage_bay_height + 0.04f * u::m),
                meters_value (garage_half_depth + 0.44f * u::m))));
        emit_halo (dl,
                   camera,
                   bay_lamp,
                   (0.75f + 0.55f * dusk.numerical_value_in (one)) * u::m,
                   DisplayColor (1.0f, 0.88f, 0.62f),
                   (0.28f + 0.50f * dusk.numerical_value_in (one)) *
                     proportion[one]);
        if (alarm_active) {
          const proportion_t strobe =
            std::pow (0.5f + 0.5f * std::sin (seconds_value (time) * 14.0f),
                      2.0f) *
            proportion[one];
          const position_t beacon = position (frame.transform_point (
            Vec3 (0.0f,
                  meters_value (garage_wall_height + 1.12f * u::m),
                  meters_value (garage_half_depth + 0.18f * u::m))));
          emit_halo (dl,
                     camera,
                     beacon,
                     (0.95f + 0.75f * strobe.numerical_value_in (one)) * u::m,
                     DisplayColor (1.0f, 0.16f, 0.08f),
                     (0.35f + 0.62f * strobe.numerical_value_in (one)) *
                       proportion[one]);
        }
      }
    }

    // 3. Little house warm amber porch lantern glow.
    if (m_plan.house.valid) {
      const position_t at = near_copy (m_plan.house.building.at, camera);
      if (flat_dist (at, camera) < 400.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.house.building.forward);
        const position_t porch =
          position (frame.transform_point (Vec3 (-0.12f, 2.34f, 2.66f)));
        emit_halo (dl,
                   camera,
                   porch,
                   (0.65f + 0.45f * dusk.numerical_value_in (one)) * u::m,
                   DisplayColor (1.0f, 0.78f, 0.40f),
                   (0.25f + 0.55f * dusk.numerical_value_in (one)) *
                     proportion[one]);
      }
    }

    // 4. Runway aviation edge lights (green threshold, warm white edges, red
    // far end).
    if (m_plan.runway.valid) {
      const position_t at = near_copy (m_plan.runway.start, camera);
      if (flat_dist (at, camera) < 700.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.runway.forward);
        const meters_t base_y = position_value (m_plan.runway.start)[1] * u::m;
        const meters_t hw = m_plan.runway.half_width + 0.65f * u::m;
        constexpr int posts = 7;
        for (int i = 0; i < posts; ++i) {
          const meters_t z =
            0.8f * u::m +
            (m_plan.runway.length - 1.6f * u::m) *
              (static_cast<float> (i) / static_cast<float> (posts - 1));
          const meters_t ly =
            runway_elevation_at (m_plan.runway, z) - base_y + 0.38f * u::m;
          const DisplayColor col = i == 0 ? DisplayColor (0.24f, 1.0f, 0.46f)
                                   : i == posts - 1
                                     ? DisplayColor (1.0f, 0.22f, 0.14f)
                                     : DisplayColor (1.0f, 0.94f, 0.72f);
          for (const int side : { -1, 1 }) {
            if (i == 1 && side == m_plan.runway.taxiway_side)
              continue;
            const meters_t lx = static_cast<float> (side) * hw;
            const position_t p = position (frame.transform_point (
              Vec3 (meters_value (lx), meters_value (ly), meters_value (z))));
            emit_halo (dl,
                       camera,
                       p,
                       (0.42f + 0.34f * dusk.numerical_value_in (one)) * u::m,
                       col,
                       (0.24f + 0.44f * dusk.numerical_value_in (one)) *
                         proportion[one]);
          }
        }
      }
    }

    // 5. NASA LC-39A gantry lightning mast & perimeter red warning beacons.
    if (m_plan.depot.valid) {
      const position_t at = near_copy (m_plan.depot.nasa_pad, camera);
      if (flat_dist (at, camera) < 1200.0f * u::m) {
        const Mat4 frame = structure_frame (at, m_plan.depot.forward);
        const float pulse =
          0.55f + 0.45f * std::sin (seconds_value (time) * 3.8f);
        const float dusk_f = dusk.numerical_value_in (one);
        emit_halo (
          dl,
          camera,
          position (frame.transform_point (Vec3 (8.90f, 21.75f, 0.30f))),
          (0.75f + 0.55f * dusk_f) * u::m,
          DisplayColor (1.0f, 0.18f, 0.10f),
          (0.38f + 0.54f * dusk_f) * pulse * proportion[one]);
        for (const float mx : { -10.3f, 10.3f })
          for (const float mz : { -10.3f, 10.3f })
            emit_halo (dl,
                       camera,
                       position (frame.transform_point (Vec3 (mx, 12.55f, mz))),
                       (0.50f + 0.38f * dusk_f) * u::m,
                       DisplayColor (1.0f, 0.20f, 0.12f),
                       (0.30f + 0.48f * dusk_f) * pulse * proportion[one]);
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void TrailheadBaseLandscape::cast_shadows (render::Renderer& renderer,
                                             const position_t& camera) const {
    using namespace trailhead_render_parts;
    constexpr meters_t shadow_reach = 180.0f * u::m;

    if (m_garage_mesh && m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      const auto near_station = [&] (const position_t& centre) {
        return flat_dist (near_copy (centre, camera), camera) <= shadow_reach;
      };
      if (flat_dist (at, camera) <= shadow_reach ||
          (m_plan.depot.valid && (near_station (m_plan.depot.centre) ||
                                  near_station (m_plan.depot.launch_pad) ||
                                  near_station (m_plan.depot.nasa_pad))))
        renderer.draw_mesh (
          *m_garage_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.garage.at))));
    }
    if (m_house_tiers[0] && m_plan.house.valid) {
      const position_t at = near_copy (m_plan.house.building.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
        renderer.draw_mesh (
          m_house_tiers[2] ? *m_house_tiers[2] : *m_house_tiers[0],
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.house.building.at))));
    }
    if (m_runway_mesh && m_plan.runway.valid) {
      const auto at = near_copy (m_plan.runway.start, camera);
      if (flat_dist (at, camera) <= shadow_reach + m_plan.runway.length)
        renderer.draw_mesh (
          *m_runway_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.runway.start))));
    }
    if (m_helipad_mesh && m_plan.helipad.valid) {
      const position_t at = near_copy (m_plan.helipad.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
        renderer.draw_mesh (
          *m_helipad_mesh,
          Mat4::translation (displacement_value (
            quantity_cast<isq::displacement> (at - m_plan.helipad.at))));
    }
  }
}
