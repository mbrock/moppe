#include <moppe/game/trailhead_base.hh>

#include <moppe/game/farm_model.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace moppe::game {
  namespace {
    // Unity-build safe local namespace.
    namespace trailhead_parts {
      constexpr radians_t tau = 6.2831853f * u::rad;
      constexpr proportion_t p0 = 0.0f * proportion[one];
      constexpr proportion_t p1 = 1.0f * proportion[one];
      constexpr meters_t m0 = 0.0f * u::m;
      const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t axis_x = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      const direction_t axis_z = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

      direction_t level_dir (const Vec3& v) {
        return unit_direction (
          length2 (Vec3 (v[0], 0.0f, v[2])) > 1e-8f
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

      position_t
      ahead (const position_t& at, const direction_t& dir, meters_t d) {
        return shift (at, along (dir, d));
      }

      meters_t flat_dist (const position_t& a, const position_t& b) {
        const plan_displacement_t d = plan (a) - plan (b);
        return hypot (x_of (d), z_of (d));
      }

      meters_t point_to_segment_dist (const position_t& p,
                                      const position_t& a,
                                      const position_t& b) {
        const plan_displacement_t ab = plan (b) - plan (a);
        const plan_displacement_t ap = plan (p) - plan (a);
        const square_meters_t ab2 = dot (ab, ab);
        if (ab2 < 1e-6f * u::m * u::m)
          return flat_dist (p, a);
        const proportion_t t = std::clamp (
          proportion_t (dot (ap, ab) / ab2), p0, p1);
        const plan_displacement_t proj = ap - ab * t.numerical_value_in (one);
        return length (proj);
      }

      void emit_vertex (render::DrawList& dl,
                        meters_t x,
                        meters_t y,
                        meters_t z) {
        dl.vertex (meters_value (x), meters_value (y), meters_value (z));
      }

      void emit_normal (render::DrawList& dl, const direction_t& n) {
        dl.normal (direction_value (n));
      }

      bool dry_footprint (const PlaceGround& g,
                          const position_t& centre,
                          meters_t radius,
                          meters_t margin) {
        const auto dry_at = [&] (const position_t& p) {
          const plan_position_t pp = plan (p);
          return g.water (pp) - g.ground (pp) < -margin;
        };
        if (!dry_at (centre))
          return false;
        for (int i = 0; i < 8; ++i) {
          const radians_t a = tau * (static_cast<float> (i) / 8.0f);
          const direction_t dir = unit_direction (
            Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          if (!dry_at (ahead (centre, dir, radius)))
            return false;
        }
        return true;
      }

      meters_t footprint_relief (const PlaceGround& g,
                                 const position_t& centre,
                                 meters_t radius) {
        terrain::SurfaceElevation lo = g.ground (plan (centre));
        terrain::SurfaceElevation hi = lo;
        for (int ring = 1; ring <= 2; ++ring) {
          const meters_t r = radius * (static_cast<float> (ring) * 0.5f);
          for (int i = 0; i < 8; ++i) {
            const radians_t a = tau * (static_cast<float> (i) / 8.0f);
            const direction_t dir = unit_direction (
              Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            const terrain::SurfaceElevation h =
              g.ground (plan (ahead (centre, dir, r)));
            lo = std::min (lo, h);
            hi = std::max (hi, h);
          }
        }
        return quantity_cast<isq::height> (hi - lo);
      }

      // Evaluates a 55 m straight approach corridor out of the garage. Lower
      // score is better; returns a huge score if the corridor hits water or
      // cliffs.
      meters_t corridor_cost (const PlaceGround& g,
                              const position_t& origin,
                              const direction_t& dir) {
        meters_t cost = m0;
        terrain::SurfaceElevation prev = g.ground (plan (origin));
        const direction_t side = left_of (dir);
        for (int s = 1; s <= 11; ++s) {
          const meters_t dist = static_cast<float> (s) * 5.0f * u::m;
          const position_t p = ahead (origin, dir, dist);
          if (!dry_footprint (g, p, 3.2f * u::m, 0.8f * u::m))
            return 1e6f * u::m;
          const terrain::SurfaceElevation h = g.ground (plan (p));
          const meters_t step_dy = abs (quantity_cast<isq::height> (h - prev));
          if (step_dy > 1.35f * u::m)
            cost += (step_dy - 1.35f * u::m) * 40.0f;
          cost += step_dy * 1.4f;
          const terrain::SurfaceElevation hl =
            g.ground (plan (ahead (p, side, 3.0f * u::m)));
          const terrain::SurfaceElevation hr =
            g.ground (plan (ahead (p, -side, 3.0f * u::m)));
          cost += abs (quantity_cast<isq::height> (hl - hr)) * 1.2f;
          prev = h;
        }
        // Mildly prefer corridors reaching woodland at 45..60 m so the wildfire
        // ignites in real forest trees!
        if (g.forest) {
          const position_t woods = ahead (origin, dir, 52.0f * u::m);
          const proportion_t cover = g.forest (plan (woods));
          cost -= cover.numerical_value_in (one) * 3.5f * u::m;
        }
        return cost;
      }

      // Appends an axis-aligned solid box in the current draw-list frame from
      // `(x0, y0, z0)` to `(x1, y1, z1)` with crisp outward face normals.
      void emit_box (render::DrawList& dl,
                     meters_t x0,
                     meters_t y0,
                     meters_t z0,
                     meters_t x1,
                     meters_t y1,
                     meters_t z1,
                     DisplayColor color) {
        dl.color (color);
        dl.begin (render::Prim::Quads);
        // +Y top
        emit_normal (dl, world_up);
        emit_vertex (dl, x0, y1, z1);
        emit_vertex (dl, x1, y1, z1);
        emit_vertex (dl, x1, y1, z0);
        emit_vertex (dl, x0, y1, z0);
        // -Y bottom
        emit_normal (dl, -world_up);
        emit_vertex (dl, x0, y0, z0);
        emit_vertex (dl, x1, y0, z0);
        emit_vertex (dl, x1, y0, z1);
        emit_vertex (dl, x0, y0, z1);
        // +Z front
        emit_normal (dl, axis_z);
        emit_vertex (dl, x0, y0, z1);
        emit_vertex (dl, x1, y0, z1);
        emit_vertex (dl, x1, y1, z1);
        emit_vertex (dl, x0, y1, z1);
        // -Z back
        emit_normal (dl, -axis_z);
        emit_vertex (dl, x1, y0, z0);
        emit_vertex (dl, x0, y0, z0);
        emit_vertex (dl, x0, y1, z0);
        emit_vertex (dl, x1, y1, z0);
        // +X left
        emit_normal (dl, axis_x);
        emit_vertex (dl, x1, y0, z1);
        emit_vertex (dl, x1, y0, z0);
        emit_vertex (dl, x1, y1, z0);
        emit_vertex (dl, x1, y1, z1);
        // -X right
        emit_normal (dl, -axis_x);
        emit_vertex (dl, x0, y0, z0);
        emit_vertex (dl, x0, y0, z1);
        emit_vertex (dl, x0, y1, z1);
        emit_vertex (dl, x0, y1, z0);
        dl.end ();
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
          ring[static_cast<std::size_t> (i)] = plan_position (
            cx + r * libm::cos (a), cz + r * libm::sin (a));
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
          emit_normal (dl,
                       unit_direction (Vec3 (meters_value (mx) / meters_value (mlen),
                                             0.0f,
                                             meters_value (mz) / meters_value (mlen))));
          emit_vertex (dl, x_of (q0), y0, z_of (q0));
          emit_vertex (dl, x_of (q1), y0, z_of (q1));
          emit_vertex (dl, x_of (q1), y1, z_of (q1));
          emit_vertex (dl, x_of (q0), y1, z_of (q0));
        }
        dl.end ();

        dl.color (top_color);
        dl.begin (render::Prim::Triangles);
        emit_normal (dl, world_up);
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          const plan_position_t& q0 = ring[static_cast<std::size_t> (i)];
          const plan_position_t& q1 = ring[static_cast<std::size_t> (j)];
          emit_vertex (dl, cx, y1, cz);
          emit_vertex (dl, x_of (q1), y1, z_of (q1));
          emit_vertex (dl, x_of (q0), y1, z_of (q0));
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

      // Appends a pitched gable roof slope (two thick planes meeting at ridge
      // `ridge_y` over eaves at `±half_w`, `eave_y`, spanning `z0..z1`).
      void emit_gable_roof (render::DrawList& dl,
                            meters_t half_w,
                            meters_t z0,
                            meters_t z1,
                            meters_t eave_y,
                            meters_t ridge_y,
                            meters_t thickness,
                            DisplayColor roof_color,
                            DisplayColor trim_color) {
        const meters_t rise = ridge_y - eave_y;
        const meters_t slope_len = hypot (half_w, rise);

        for (const int side : { 1, -1 }) {
          const scale_factor_t sgn =
            static_cast<float> (side) * scale_factor[one];
          const meters_t x_eave = half_w * sgn.numerical_value_in (one);
          const direction_t n_top = unit_direction (
            Vec3 (sgn.numerical_value_in (one) *
                    (meters_value (rise) / meters_value (slope_len)),
                  meters_value (half_w) / meters_value (slope_len),
                  0.0f));
          const displacement_t off = along (n_top, thickness);
          const meters_t ox = displacement_value (off)[0] * u::m;
          const meters_t oy = displacement_value (off)[1] * u::m;
          dl.color (roof_color);
          dl.begin (render::Prim::Quads);
          emit_normal (dl, n_top);
          if (side > 0) {
            emit_vertex (dl, ox, ridge_y + oy, z0);
            emit_vertex (dl, ox, ridge_y + oy, z1);
            emit_vertex (dl, x_eave + ox, eave_y + oy, z1);
            emit_vertex (dl, x_eave + ox, eave_y + oy, z0);
          } else {
            emit_vertex (dl, x_eave + ox, eave_y + oy, z0);
            emit_vertex (dl, x_eave + ox, eave_y + oy, z1);
            emit_vertex (dl, ox, ridge_y + oy, z1);
            emit_vertex (dl, ox, ridge_y + oy, z0);
          }
          emit_normal (dl, -n_top);
          if (side > 0) {
            emit_vertex (dl, x_eave, eave_y, z0);
            emit_vertex (dl, x_eave, eave_y, z1);
            emit_vertex (dl, m0, ridge_y, z1);
            emit_vertex (dl, m0, ridge_y, z0);
          } else {
            emit_vertex (dl, m0, ridge_y, z0);
            emit_vertex (dl, m0, ridge_y, z1);
            emit_vertex (dl, x_eave, eave_y, z1);
            emit_vertex (dl, x_eave, eave_y, z0);
          }
          dl.color (trim_color);
          emit_normal (dl, side > 0 ? axis_x : -axis_x);
          emit_vertex (dl, x_eave, eave_y, z0);
          emit_vertex (dl, x_eave, eave_y, z1);
          emit_vertex (dl, x_eave + ox, eave_y + oy, z1);
          emit_vertex (dl, x_eave + ox, eave_y + oy, z0);
          emit_normal (dl, axis_z);
          emit_vertex (dl, m0, ridge_y, z1);
          emit_vertex (dl, x_eave, eave_y, z1);
          emit_vertex (dl, x_eave + ox, eave_y + oy, z1);
          emit_vertex (dl, ox, ridge_y + oy, z1);
          emit_normal (dl, -axis_z);
          emit_vertex (dl, x_eave, eave_y, z0);
          emit_vertex (dl, m0, ridge_y, z0);
          emit_vertex (dl, ox, ridge_y + oy, z0);
          emit_vertex (dl, x_eave + ox, eave_y + oy, z0);
          dl.end ();

          // Standing-seam metal ribs along the roof slope.
          dl.color (DisplayColor (0.14f, 0.16f, 0.19f));
          const displacement_t rib = along (n_top, thickness + 0.05f * u::m);
          const meters_t rx = displacement_value (rib)[0] * u::m;
          const meters_t ry = displacement_value (rib)[1] * u::m;
          for (meters_t z = z0 + 0.45f * u::m; z < z1 - 0.35f * u::m;
               z += 0.85f * u::m) {
            dl.begin (render::Prim::Quads);
            emit_normal (dl, n_top);
            emit_vertex (dl, rx, ridge_y + ry, z - 0.03f * u::m);
            emit_vertex (dl, rx, ridge_y + ry, z + 0.03f * u::m);
            emit_vertex (dl, x_eave + rx, eave_y + ry, z + 0.03f * u::m);
            emit_vertex (dl, x_eave + rx, eave_y + ry, z - 0.03f * u::m);
            dl.end ();
          }
        }

        // Ridge cap bar.
        emit_box (dl,
                  -0.14f * u::m,
                  ridge_y + 0.08f * u::m,
                  z0 - 0.04f * u::m,
                  0.14f * u::m,
                  ridge_y + 0.24f * u::m,
                  z1 + 0.04f * u::m,
                  DisplayColor (0.15f, 0.17f, 0.20f));
      }

      // Appends a solid triangular gable wall at `z0..z1` spanning `-half_w` to
      // `+half_w` from `base_y` up to `ridge_y`.
      void emit_gable_end (render::DrawList& dl,
                           meters_t half_w,
                           meters_t base_y,
                           meters_t ridge_y,
                           meters_t z0,
                           meters_t z1,
                           DisplayColor color) {
        dl.color (color);
        dl.begin (render::Prim::Triangles);
        emit_normal (dl, axis_z);
        emit_vertex (dl, -half_w, base_y, z1);
        emit_vertex (dl, half_w, base_y, z1);
        emit_vertex (dl, m0, ridge_y, z1);
        emit_normal (dl, -axis_z);
        emit_vertex (dl, half_w, base_y, z0);
        emit_vertex (dl, -half_w, base_y, z0);
        emit_vertex (dl, m0, ridge_y, z0);
        dl.end ();
      }

      void emit_halo (render::DrawList& dl,
                      const position_t& camera,
                      const position_t& center,
                      meters_t radius,
                      DisplayColor color,
                      proportion_t alpha) {
        const displacement_t to_cam =
          quantity_cast<isq::displacement> (camera - center);
        const meters_t dist = to_cam.magnitude ();
        if (dist < 0.01f * u::m || alpha <= 0.004f * proportion[one])
          return;
        const direction_t view = direction_of (to_cam);
        const direction_t right = [&] {
          const auto raw =
            cross (direction_value (world_up), direction_value (view));
          return length2 (raw) < 1e-5f ? axis_x
                                       : unit_direction (normalized (raw));
        }();
        const direction_t up = unit_direction (
          cross (direction_value (view), direction_value (right)));
        const displacement_t r_vec = along (right, radius);
        const displacement_t u_vec = along (up, radius);
        dl.color (color, alpha);
        dl.uv (0.0f, 0.0f);
        dl.vertex (position_value (shift (center, -r_vec - u_vec)));
        dl.uv (1.0f, 0.0f);
        dl.vertex (position_value (shift (center, r_vec - u_vec)));
        dl.uv (1.0f, 1.0f);
        dl.vertex (position_value (shift (center, r_vec + u_vec)));
        dl.uv (0.0f, 1.0f);
        dl.vertex (position_value (shift (center, -r_vec + u_vec)));
      }

      constexpr meters_t depot_half_width = 43.5f * u::m;
      constexpr meters_t depot_half_depth = 12.5f * u::m;

      meters_t depot_bay_x (std::size_t col) {
        // Eight six-metre bays, followed by three thirteen-metre bays.
        return -depot_half_width +
               (col < 8 ? 3.0f + 6.0f * col : 54.5f + 13.0f * (col - 8)) * u::m;
      }

      void record_depot (render::DrawList& dl,
                         const FleetDepot& depot,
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
          if (static_cast<Machine> (i) != Machine::spaceship)
            high = std::max (high, ground.ground (plan (depot.parking[i])));
        const meters_t roof =
          6.6f * u::m + quantity_cast<isq::height> (
                          high - ground.ground (plan (depot.centre)));
        dl.push ();
        dl.mult (frame);
        dl.material (0.38f, 0.56f, 0.12f);
        // A ground-following concrete apron keeps the wheels on the
        // physical terrain, even when the station stands on a gentle slope.
        const auto vertex_on_slab =
          [&] (meters_t x, meters_t z, meters_t lift) {
            const auto at = position (frame.transform_point (
              Vec3 (meters_value (x), 0, meters_value (z))));
            const meters_t y = quantity_cast<isq::height> (
              ground.ground (plan (at)) - ground.ground (plan (depot.centre)));
            emit_vertex (dl, x, y + lift, z);
          };
        emit_normal (dl, world_up);
        dl.begin (render::Prim::Quads);
        for (meters_t x = -44.0f * u::m; x < 44.0f * u::m; x += 2.0f * u::m)
          for (meters_t z = -16.0f * u::m; z < 16.0f * u::m; z += 2.0f * u::m) {
            dl.color (DisplayColor (0.50f, 0.50f, 0.48f));
            vertex_on_slab (x, z, 0.05f * u::m);
            vertex_on_slab (x, z + 2.0f * u::m, 0.05f * u::m);
            vertex_on_slab (x + 2.0f * u::m, z + 2.0f * u::m, 0.05f * u::m);
            vertex_on_slab (x + 2.0f * u::m, z, 0.05f * u::m);
          }
        for (int bay = 1; bay < 11; ++bay) {
          const meters_t x =
            (-43.5f + (bay <= 8 ? 6.0f * bay : 48.0f + 13.0f * (bay - 8))) *
            u::m;
          dl.color (cream);
          for (meters_t z = -14.0f * u::m; z < 14.0f * u::m; z += 1.0f * u::m) {
            vertex_on_slab (x, z, 0.065f * u::m);
            vertex_on_slab (x, z + 1.0f * u::m, 0.065f * u::m);
            vertex_on_slab (x + 0.12f * u::m, z + 1.0f * u::m, 0.065f * u::m);
            vertex_on_slab (x + 0.12f * u::m, z, 0.065f * u::m);
          }
        }
        dl.end ();
        // A continuous clerestory admits daylight along the central aisle.
        for (int sign : { -1, 1 }) {
          const int side = sign;
          dl.push ();
          dl.translate (0, meters_value (roof), side * 6.9f);
          dl.rotate (side * 0.082f * u::rad, Vec3 (1, 0, 0));
          emit_box (dl,
                    -depot_half_width,
                    0.0f * u::m,
                    -5.95f * u::m,
                    depot_half_width,
                    0.16f * u::m,
                    5.95f * u::m,
                    slate);
          dl.pop ();
          const auto z = side * depot_half_depth;
          emit_box (dl,
                    -depot_half_width,
                    roof - 0.84f * u::m,
                    z - 0.10f * u::m,
                    depot_half_width,
                    roof - 0.42f * u::m,
                    z + 0.10f * u::m,
                    red);
        }
        emit_box (dl,
                  -depot_half_width,
                  roof + 0.98f * u::m,
                  -1.6f * u::m,
                  depot_half_width,
                  roof + 1.12f * u::m,
                  1.6f * u::m,
                  cream);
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
            emit_box (dl,
                      x - 0.12f * u::m,
                      bottom - 0.20f * u::m,
                      z - 0.12f * u::m,
                      x + 0.12f * u::m,
                      roof,
                      z + 0.12f * u::m,
                      steel);
            mov::Trunk post;
            post.root = terrain::at_elevation (plan (at), h);
            post.axis = world_up;
            post.height = roof - bottom;
            post.radius = 0.18f * u::m;
            colliders.push_back (post);
          }
          emit_box (dl,
                    x - 0.10f * u::m,
                    roof - 0.70f * u::m,
                    -depot_half_depth,
                    x + 0.10f * u::m,
                    roof - 0.44f * u::m,
                    depot_half_depth,
                    red);
          for (int sign : { -1, 1 }) {
            const auto z = static_cast<float> (sign) * 1.12f * u::m;
            emit_box (dl,
                      x - 0.08f * u::m,
                      roof - 0.48f * u::m,
                      z - 0.08f * u::m,
                      x + 0.08f * u::m,
                      roof + 1.0f * u::m,
                      z + 0.08f * u::m,
                      steel);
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
            emit_box (dl,
                      x - 0.075f * u::m,
                      foot - 0.3f * u::m,
                      z,
                      x + 0.075f * u::m,
                      roof - 2.4f * u::m,
                      z + 0.99f * u::m,
                      red);
            if (panel % 4 == 0)
              emit_box (dl,
                        x - 0.10f * u::m,
                        roof - 2.4f * u::m,
                        z,
                        x + 0.10f * u::m,
                        roof - 0.4f * u::m,
                        z + 0.10f * u::m,
                        cream);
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
        // Follow the ground under the skids and at the edge of the pad.
        emit_normal (dl, world_up);
        dl.begin (render::Prim::Quads);
        for (int x = -8; x < 8; ++x)
          for (int z = -8; z < 8; ++z) {
            const auto edge =
              std::max (std::abs (x + 0.5f), std::abs (z + 0.5f));
            dl.color (edge == 6.5f ? cream : slate);
            for (const auto& [dx, dz] :
                 { std::pair { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } })
              emit_vertex (dl,
                           (x + dx) * u::m,
                           surface_y ((x + dx) * u::m, (z + dz) * u::m) +
                             0.045f * u::m,
                           (z + dz) * u::m);
          }
        dl.end ();
        for (meters_t x : { 6.2f * u::m, 7.8f * u::m })
          for (meters_t z : { -3.2f * u::m, -1.3f * u::m }) {
            const auto base = surface_y (x, z);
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
        for (const meters_t y : { 3.0f * u::m, 6.4f * u::m, 9.8f * u::m })
          emit_box (dl,
                    5.1f * u::m,
                    y,
                    -3.6f * u::m,
                    8.2f * u::m,
                    y + 0.3f * u::m,
                    -0.9f * u::m,
                    red);
        dl.pop ();
      }

      void record_garage (render::DrawList& dl, const GaragePlan& g) {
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
        const DisplayColor warm_glass (0.78f, 0.84f, 0.88f);

        // Deep stone/concrete foundation plinth reaching down so sloped terrain
        // never reveals a gap beneath the slab.
        dl.material (0.0f, 0.88f, 0.0f);
        emit_box (dl,
                  -hw - 0.25f * u::m,
                  -2.4f * u::m,
                  -hd - 0.25f * u::m,
                  hw + 0.25f * u::m,
                  fl,
                  hd + 0.35f * u::m,
                  plinth_stone);
        // Smooth poured concrete interior floor slab.
        emit_box (dl,
                  -hw,
                  fl - 0.04f * u::m,
                  -hd,
                  hw,
                  fl + 0.02f * u::m,
                  hd,
                  concrete);

        // Concrete driveway apron out front (+Z) with a gentle wedge down into
        // the ground.
        emit_box (dl,
                  -3.1f * u::m,
                  -1.6f * u::m,
                  hd,
                  3.1f * u::m,
                  fl + 0.01f * u::m,
                  hd + 3.6f * u::m,
                  concrete_dark);
        dl.color (concrete_dark);
        dl.begin (render::Prim::Quads);
        emit_normal (dl, unit_direction (Vec3 (0.0f, 0.98f, 0.18f)));
        emit_vertex (dl, -3.1f * u::m, fl + 0.01f * u::m, hd + 3.6f * u::m);
        emit_vertex (dl, 3.1f * u::m, fl + 0.01f * u::m, hd + 3.6f * u::m);
        emit_vertex (dl, 3.1f * u::m, -0.35f * u::m, hd + 6.2f * u::m);
        emit_vertex (dl, -3.1f * u::m, -0.35f * u::m, hd + 6.2f * u::m);
        dl.end ();

        // Yellow painted parking bay guide stripes on the concrete floor.
        for (const meters_t sx : { -1.65f * u::m, 1.65f * u::m })
          emit_box (dl,
                    sx - 0.08f * u::m,
                    fl + 0.022f * u::m,
                    -hd + 1.0f * u::m,
                    sx + 0.08f * u::m,
                    fl + 0.032f * u::m,
                    hd + 2.8f * u::m,
                    hazard_yellow);

        // Exterior Falu-red walls + light interior lining.
        dl.material (0.0f, 0.78f, 0.0f);
        emit_box (dl, -hw, fl, -hd, hw, wh, -hd + wt, falu_red);
        emit_box (dl,
                  -hw + wt,
                  fl,
                  -hd + wt,
                  hw - wt,
                  wh - 0.1f * u::m,
                  -hd + wt + 0.04f * u::m,
                  inner_wall);
        for (const int side : { 1, -1 }) {
          const meters_t x0 = side > 0 ? hw - wt : -hw;
          const meters_t x1 = side > 0 ? hw : -hw + wt;
          emit_box (dl, x0, fl, -hd, x1, wh, hd, falu_red);
          const meters_t ix0 =
            side > 0 ? hw - wt - 0.04f * u::m : -hw + wt;
          const meters_t ix1 =
            side > 0 ? hw - wt : -hw + wt + 0.04f * u::m;
          emit_box (
            dl, ix0, fl, -hd + wt, ix1, wh - 0.1f * u::m, hd - wt, inner_wall);

          // Two white-mullioned side windows per side wall.
          for (const meters_t wz : { -2.2f * u::m, 1.8f * u::m }) {
            const meters_t wx_out =
              side > 0 ? hw + 0.02f * u::m : -hw - 0.08f * u::m;
            emit_box (dl,
                      wx_out,
                      fl + 1.55f * u::m,
                      wz - 0.75f * u::m,
                      wx_out + 0.06f * u::m,
                      fl + 2.75f * u::m,
                      wz + 0.75f * u::m,
                      trim_white);
            dl.material (0.05f, 0.18f, 0.45f);
            const meters_t gx =
              side > 0 ? hw + 0.05f * u::m : -hw - 0.09f * u::m;
            emit_box (dl,
                      gx,
                      fl + 1.66f * u::m,
                      wz - 0.64f * u::m,
                      gx + 0.04f * u::m,
                      fl + 2.64f * u::m,
                      wz + 0.64f * u::m,
                      warm_glass);
            dl.material (0.0f, 0.78f, 0.0f);
            emit_box (dl,
                      gx - 0.01f * u::m,
                      fl + 2.12f * u::m,
                      wz - 0.66f * u::m,
                      gx + 0.05f * u::m,
                      fl + 2.18f * u::m,
                      wz + 0.66f * u::m,
                      trim_white);
            emit_box (dl,
                      gx - 0.01f * u::m,
                      fl + 1.64f * u::m,
                      wz - 0.03f * u::m,
                      gx + 0.05f * u::m,
                      fl + 2.66f * u::m,
                      wz + 0.03f * u::m,
                      trim_white);
          }
        }

        // Front wall (+Z) piers flanking the wide roll-up bay door, plus header
        // lintel above the bay opening.
        emit_box (dl, -hw, fl, hd - wt, -bhw, wh, hd, falu_red);
        emit_box (dl, bhw, fl, hd - wt, hw, wh, hd, falu_red);
        emit_box (dl, -bhw, bh, hd - wt, bhw, wh, hd, falu_red);

        // White vertical corner boards & crisp bay doorway surround trim.
        for (const meters_t cx : { -hw - 0.04f * u::m, hw - 0.18f * u::m })
          for (const meters_t cz : { -hd - 0.04f * u::m, hd - 0.18f * u::m })
            emit_box (dl,
                      cx,
                      fl,
                      cz,
                      cx + 0.22f * u::m,
                      wh + 0.05f * u::m,
                      cz + 0.22f * u::m,
                      trim_white);
        emit_box (dl,
                  -bhw - 0.14f * u::m,
                  fl,
                  hd - 0.30f * u::m,
                  -bhw,
                  bh + 0.12f * u::m,
                  hd + 0.06f * u::m,
                  trim_white);
        emit_box (dl,
                  bhw,
                  fl,
                  hd - 0.30f * u::m,
                  bhw + 0.14f * u::m,
                  bh + 0.12f * u::m,
                  hd + 0.06f * u::m,
                  trim_white);
        emit_box (dl,
                  -bhw - 0.14f * u::m,
                  bh,
                  hd - 0.30f * u::m,
                  bhw + 0.14f * u::m,
                  bh + 0.14f * u::m,
                  hd + 0.08f * u::m,
                  trim_white);

        // Safety bollards outside the doorway.
        for (const int side : { -1, 1 }) {
          const meters_t bx =
            static_cast<float> (side) * (bhw + 0.55f * u::m);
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
        emit_gable_end (dl, hw, wh, ridge_y, hd - wt, hd, falu_red);
        emit_gable_end (dl, hw, wh, ridge_y, -hd, -hd + wt, falu_red);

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
        emit_box (dl,
                  -0.36f * u::m,
                  wh + 0.52f * u::m,
                  hd + 0.11f * u::m,
                  0.36f * u::m,
                  wh + 0.68f * u::m,
                  hd + 0.14f * u::m,
                  trim_white);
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
                         trim_white);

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
      void record_helipad (render::DrawList& dl, const HelipadPlan& pad) {
        const meters_t r = pad.radius;
        const meters_t dy = pad.deck_height;

        const DisplayColor skirt_concrete (0.38f, 0.39f, 0.40f);
        const DisplayColor asphalt (0.24f, 0.25f, 0.27f);
        const DisplayColor curb_light (0.64f, 0.65f, 0.63f);
        const DisplayColor safety_yellow (0.94f, 0.76f, 0.14f);
        const DisplayColor crisp_white (0.94f, 0.94f, 0.91f);
        const DisplayColor dark_steel (0.17f, 0.19f, 0.22f);
        const DisplayColor lamp_green (0.24f, 0.88f, 0.44f);

        dl.material (0.0f, 0.86f, 0.0f);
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

        // Gentle concrete entry ramp on the -X side.
        dl.color (curb_light);
        dl.begin (render::Prim::Quads);
        emit_normal (dl, unit_direction (Vec3 (-0.18f, 0.98f, 0.0f)));
        emit_vertex (dl, -r + 0.05f * u::m, dy, -1.2f * u::m);
        emit_vertex (dl, -r + 0.05f * u::m, dy, 1.2f * u::m);
        emit_vertex (dl, -r - 1.65f * u::m, -0.35f * u::m, 1.2f * u::m);
        emit_vertex (dl, -r - 1.65f * u::m, -0.35f * u::m, -1.2f * u::m);
        dl.end ();

        // Crisp yellow aiming circle + white outer accent ring.
        const meters_t py = dy + 0.014f * u::m;
        emit_ring (dl, py, r - 1.45f * u::m, r - 1.05f * u::m, 32, safety_yellow);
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
          const int posts = std::max (
            2,
            static_cast<int> (
              std::round (meters_value (abs (x1 - x0)) / 1.4f)) +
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
        const auto post = [&] (meters_t lx,
                               meters_t lz,
                               meters_t radius,
                               meters_t height) {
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
          const displacement_t span = quantity_cast<isq::displacement> (wc - wa);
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
        for (const meters_t y :
             { 0.85f * u::m, 1.75f * u::m, 2.65f * u::m }) {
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

      meters_t runway_elevation_at (const RunwayPlan& rw, meters_t z) {
        constexpr std::size_t n = RunwayPlan::stations - 1;
        const proportion_t u = std::clamp (
          proportion_t (z / rw.length), p0, p1);
        const scale_factor_t scaled =
          (u.numerical_value_in (one) * static_cast<float> (n)) *
          scale_factor[one];
        const std::size_t idx = std::min<std::size_t> (
          n - 1, static_cast<std::size_t> (scaled.numerical_value_in (one)));
        const proportion_t frac =
          (scaled.numerical_value_in (one) - static_cast<float> (idx)) *
          proportion[one];
        return rw.profile[idx] +
               (rw.profile[idx + 1] - rw.profile[idx]) *
                 frac.numerical_value_in (one);
      }

      // Emits a sloped quad strip on the runway deck between stations `z0..z1`.
      void emit_runway_strip (render::DrawList& dl,
                              meters_t x0,
                              meters_t x1,
                              meters_t z0,
                              meters_t z1,
                              meters_t y0,
                              meters_t y1,
                              DisplayColor color) {
        dl.color (color);
        dl.begin (render::Prim::Quads);
        emit_normal (dl, world_up);
        emit_vertex (dl, x0, y0, z0);
        emit_vertex (dl, x1, y0, z0);
        emit_vertex (dl, x1, y1, z1);
        emit_vertex (dl, x0, y1, z1);
        dl.end ();
      }

      // Builds the baked asphalt airstrip runway beside the garage: smoothed
      // terrain-hugging deck, deep stone curb skirt, white threshold piano
      // keys at both ends, edge stripes, dashed centerline, yellow taxiway
      // lead-in toward the garage, and runway edge/threshold light posts!
      void record_runway (render::DrawList& dl, const RunwayPlan& rw) {
        const meters_t base_y = position_value (rw.start)[1] * u::m;
        const meters_t hw = rw.half_width;
        const meters_t curb_w = 0.45f * u::m;
        constexpr std::size_t segs = RunwayPlan::stations - 1;
        const meters_t step = rw.length / static_cast<float> (segs);

        const DisplayColor asphalt (0.21f, 0.22f, 0.24f);
        const DisplayColor curb_stone (0.42f, 0.43f, 0.44f);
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

        dl.material (0.0f, 0.86f, 0.0f);
        for (std::size_t i = 0; i < segs; ++i) {
          const meters_t z0 = static_cast<float> (i) * step;
          const meters_t z1 = static_cast<float> (i + 1) * step;
          const meters_t y0 = rw.profile[i] - base_y;
          const meters_t y1 = rw.profile[i + 1] - base_y;
          const meters_t bot0 = y0 - 2.4f * u::m;
          const meters_t bot1 = y1 - 2.4f * u::m;

          // Main dark asphalt top deck + concrete shoulder strips.
          emit_runway_strip (dl, -hw, hw, z0, z1, y0, y1, asphalt);
          emit_runway_strip (
            dl, hw, hw + curb_w, z0, z1, y0 - 0.02f * u::m, y1 - 0.02f * u::m, shoulder);
          emit_runway_strip (dl,
                             -hw - curb_w,
                             -hw,
                             z0,
                             z1,
                             y0 - 0.02f * u::m,
                             y1 - 0.02f * u::m,
                             shoulder);

          // Deep concrete side foundation skirts so slopes never undercut.
          dl.color (curb_stone);
          dl.begin (render::Prim::Quads);
          emit_normal (dl, axis_x);
          emit_vertex (dl, hw + curb_w, bot0, z0);
          emit_vertex (dl, hw + curb_w, bot1, z1);
          emit_vertex (dl, hw + curb_w, y1 - 0.02f * u::m, z1);
          emit_vertex (dl, hw + curb_w, y0 - 0.02f * u::m, z0);
          emit_normal (dl, -axis_x);
          emit_vertex (dl, -hw - curb_w, bot1, z1);
          emit_vertex (dl, -hw - curb_w, bot0, z0);
          emit_vertex (dl, -hw - curb_w, y0 - 0.02f * u::m, z0);
          emit_vertex (dl, -hw - curb_w, y1 - 0.02f * u::m, z1);
          dl.end ();

          // Crisp white side edge lines along the full runway length.
          const meters_t py0 = y0 + 0.015f * u::m;
          const meters_t py1 = y1 + 0.015f * u::m;
          emit_runway_strip (
            dl, hw - 0.56f * u::m, hw - 0.34f * u::m, z0, z1, py0, py1, paint_white);
          emit_runway_strip (
            dl, -hw + 0.34f * u::m, -hw + 0.56f * u::m, z0, z1, py0, py1, paint_white);
        }

        // Front and rear end skirts closing the runway slab cleanly.
        {
          const meters_t y_start = rw.profile.front () - base_y;
          const meters_t y_end = rw.profile.back () - base_y;
          dl.color (curb_stone);
          dl.begin (render::Prim::Quads);
          emit_normal (dl, -axis_z);
          emit_vertex (dl, -hw - curb_w, y_start - 2.4f * u::m, m0);
          emit_vertex (dl, hw + curb_w, y_start - 2.4f * u::m, m0);
          emit_vertex (dl, hw + curb_w, y_start, m0);
          emit_vertex (dl, -hw - curb_w, y_start, m0);
          emit_normal (dl, axis_z);
          emit_vertex (dl, hw + curb_w, y_end - 2.4f * u::m, rw.length);
          emit_vertex (dl, -hw - curb_w, y_end - 2.4f * u::m, rw.length);
          emit_vertex (dl, -hw - curb_w, y_end, rw.length);
          emit_vertex (dl, hw + curb_w, y_end, rw.length);
          dl.end ();
        }

        // Bold white threshold "piano key" stripes at both ends of the runway!
        const auto emit_threshold = [&] (meters_t z_a, meters_t z_b) {
          const meters_t ya = local_y (z_a) + 0.018f * u::m;
          const meters_t yb = local_y (z_b) + 0.018f * u::m;
          for (int k = -3; k <= 2; ++k) {
            const meters_t x0 =
              (static_cast<float> (k) * 1.25f + 0.25f) * u::m;
            emit_runway_strip (
              dl, x0, x0 + 0.72f * u::m, z_a, z_b, ya, yb, paint_white);
          }
        };
        emit_threshold (1.6f * u::m, 5.4f * u::m);
        emit_threshold (rw.length - 5.4f * u::m, rw.length - 1.6f * u::m);

        // Crisp dashed white centerline running straight down the airstrip!
        for (meters_t z = 9.0f * u::m; z + 3.8f * u::m <= rw.length - 8.5f * u::m;
             z += 7.0f * u::m) {
          const meters_t z1 = z + 3.8f * u::m;
          emit_runway_strip (dl,
                             -0.18f * u::m,
                             0.18f * u::m,
                             z,
                             z1,
                             local_y (z) + 0.018f * u::m,
                             local_y (z1) + 0.018f * u::m,
                             paint_white);
        }

        // Short asphalt + yellow-stripe taxiway connector apron on the garage
        // side of the runway (`z = 5..14 m`) linking right toward the garage!
        {
          const meters_t tz0 = 5.5f * u::m;
          const meters_t tz1 = 13.5f * u::m;
          const meters_t ty0 = local_y (tz0);
          const meters_t ty1 = local_y (tz1);
          const meters_t tx_in =
            rw.taxiway_side > 0 ? hw : -hw - 4.2f * u::m;
          const meters_t tx_out =
            rw.taxiway_side > 0 ? hw + 4.2f * u::m : -hw;
          emit_box (dl,
                    tx_in,
                    std::min (ty0, ty1) - 1.8f * u::m,
                    tz0,
                    tx_out,
                    0.5f * (ty0 + ty1) - 0.01f * u::m,
                    tz1,
                    asphalt);
          emit_box (dl,
                    tx_in,
                    0.5f * (ty0 + ty1) + 0.008f * u::m,
                    9.35f * u::m,
                    tx_out,
                    0.5f * (ty0 + ty1) + 0.022f * u::m,
                    9.65f * u::m,
                    taxi_yellow);
        }

        // Runway edge light bollards along both sides: green threshold lights
        // at start, crisp white edge lights down the strip, red at the far end!
        dl.material (0.35f, 0.30f, 0.25f);
        constexpr int posts = 7;
        for (int i = 0; i < posts; ++i) {
          const meters_t z =
            0.8f * u::m +
            (rw.length - 1.6f * u::m) *
              (static_cast<float> (i) / static_cast<float> (posts - 1));
          const meters_t y = local_y (z);
          const DisplayColor bulb = i == 0         ? lamp_green
                                    : i == posts - 1 ? lamp_red
                                                     : lamp_white;
          for (const int side : { -1, 1 }) {
            // Leave the garage taxiway opening clear of bollards.
            if (i == 1 && side == rw.taxiway_side)
              continue;
            const meters_t lx =
              static_cast<float> (side) * (hw + 0.65f * u::m);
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

      // Finds an open, gentle, dry pad near the compound avoiding every
      // existing landmark, drive corridor, runway, and claimed staging pad.
      std::pair<position_t, direction_t>
      pick_open_pad (const PlaceGround& ground,
                     const position_t& spawn,
                     const position_t& anchor,
                     const position_t& drive_start,
                     const position_t& drive_end,
                     const position_t& runway_start,
                     const position_t& runway_end,
                     const std::vector<std::pair<position_t, meters_t>>& avoid,
                     meters_t foot_radius,
                     meters_t min_from_spawn,
                     meters_t max_from_spawn) {
        meters_t best_score = 1e9f * u::m;
        position_t best_at = terrain::at_elevation (
          plan (anchor), ground.ground (plan (anchor)));
        for (int ring = 0; ring <= 6; ++ring) {
          const meters_t r = static_cast<float> (ring) * 5.0f * u::m;
          const int steps = ring == 0 ? 1 : 16;
          for (int k = 0; k < steps; ++k) {
            const radians_t a = tau * (static_cast<float> (k) / steps);
            const direction_t off = unit_direction (
              Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            const position_t cand_raw = ahead (anchor, off, r);
            const meters_t from_spawn = flat_dist (cand_raw, spawn);
            if (from_spawn < min_from_spawn || from_spawn > max_from_spawn)
              continue;
            if (point_to_segment_dist (cand_raw, drive_start, drive_end) <
                13.5f * u::m)
              continue;
            if (point_to_segment_dist (cand_raw, runway_start, runway_end) <
                13.5f * u::m)
              continue;
            bool ok = true;
            for (const auto& [pt, clearance] : avoid) {
              if (flat_dist (cand_raw, pt) < clearance) {
                ok = false;
                break;
              }
            }
            if (!ok)
              continue;
            const position_t cand = terrain::at_elevation (
              plan (cand_raw), ground.ground (plan (cand_raw)));
            if (!dry_footprint (ground, cand, foot_radius, 0.9f * u::m))
              continue;
            const meters_t rel = footprint_relief (ground, cand, foot_radius);
            const meters_t score = rel * 8.0f + from_spawn * 0.12f;
            if (score < best_score) {
              best_score = score;
              best_at = cand;
            }
          }
        }
        const direction_t to_spawn = level_dir (
          position_value (spawn) - position_value (best_at));
        return { best_at, left_of (to_spawn) };
      }
    }
  }

  Mat4 structure_frame (const position_t& at, const direction_t& forward) {
    return model_mesh::body_frame (
      at,
      trailhead_parts::level_dir (direction_value (forward)),
      trailhead_parts::world_up);
  }

  bool clear_of_trailhead_base (const TrailheadBasePlan& base,
                                const position_t& at,
                                meters_t margin) {
    using namespace trailhead_parts;
    if (base.depot.valid &&
        (flat_dist (at, base.depot.centre) < 48.0f * u::m + margin ||
         flat_dist (at, base.depot.launch_pad) < 12.0f * u::m + margin))
      return false;
    if (base.garage.valid) {
      if (flat_dist (at, base.garage.at) < 9.5f * u::m + margin)
        return false;
      const position_t drive_end =
        ahead (base.garage.at, base.garage.forward, 48.0f * u::m);
      if (point_to_segment_dist (at, base.garage.at, drive_end) <
          5.2f * u::m + margin)
        return false;
    }
    if (base.house.valid &&
        flat_dist (at, base.house.building.at) < 7.5f * u::m + margin)
      return false;
    if (base.helipad.valid &&
        flat_dist (at, base.helipad.at) < base.helipad.radius + 3.0f * u::m + margin)
      return false;
    if (base.runway.valid) {
      const position_t rw_end =
        ahead (base.runway.start, base.runway.forward, base.runway.length);
      if (point_to_segment_dist (at, base.runway.start, rw_end) <
          base.runway.half_width + 3.5f * u::m + margin)
        return false;
    }
    if (base.has_harvester_spot &&
        flat_dist (at, base.harvester_spot) < 5.0f * u::m + margin)
      return false;
    if (base.has_garbage_spot &&
        flat_dist (at, base.garbage_spot) < 5.0f * u::m + margin)
      return false;
    if (base.has_timber_spot &&
        flat_dist (at, base.timber_spot) < 5.0f * u::m + margin)
      return false;
    if (base.has_x_wing_spot &&
        flat_dist (at, base.x_wing_spot) < 6.0f * u::m + margin)
      return false;
    if (base.has_monster_spot &&
        flat_dist (at, base.monster_spot) < 5.5f * u::m + margin)
      return false;
    if (base.has_ice_cream_spot &&
        flat_dist (at, base.ice_cream_spot) < 5.0f * u::m + margin)
      return false;
    if (base.has_ufo_spot &&
        flat_dist (at, base.ufo_spot) < 6.0f * u::m + margin)
      return false;
    return true;
  }

  TrailheadBasePlan
  plan_trailhead_base (const PlaceGround& ground,
                       const position_t& spawn,
                       const direction_t& trail_heading,
                       const terrain::ElevationField& water_sheet) {
    using namespace trailhead_parts;
    TrailheadBasePlan plan;
    plan.period = ground.period;

    const direction_t fwd = level_dir (direction_value (trail_heading));
    const direction_t left = left_of (fwd);

    // 1. Place the Garage near the trailhead with the flattest footprint and
    // cleanest 55 m straight drive corridor toward dry woodland.
    {
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        ahead (ahead (spawn, left, 18.0f * u::m), fwd, 12.0f * u::m);
      direction_t best_dir = fwd;
      bool found = false;

      const position_t anchor =
        ahead (ahead (spawn, left, 18.0f * u::m), fwd, 12.0f * u::m);
      for (int ring = 0; ring <= 4; ++ring) {
        const meters_t r = static_cast<float> (ring) * 5.0f * u::m;
        const int steps = ring == 0 ? 1 : 12;
        for (int k = 0; k < steps; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / steps);
          const direction_t off = unit_direction (
            Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          const position_t cand_raw = ahead (anchor, off, r);
          const meters_t from_spawn = flat_dist (cand_raw, spawn);
          if (from_spawn < 13.0f * u::m || from_spawn > 44.0f * u::m)
            continue;
          const position_t cand = terrain::at_elevation (
            moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
          if (!dry_footprint (ground, cand, 5.5f * u::m, 1.2f * u::m))
            continue;
          const meters_t rel = footprint_relief (ground, cand, 5.0f * u::m);
          if (rel > 2.2f * u::m)
            continue;

          for (int b = 0; b < 12; ++b) {
            const radians_t ba = tau * (static_cast<float> (b) / 12.0f);
            const direction_t dir = unit_direction (
              Vec3 (libm::cos (ba), 0.0f, libm::sin (ba)));
            const position_t drive_end = ahead (cand, dir, 50.0f * u::m);
            if (point_to_segment_dist (spawn, cand, drive_end) < 8.5f * u::m)
              continue;
            const meters_t cc = corridor_cost (ground, cand, dir);
            if (cc > 5e5f * u::m)
              continue;
            const meters_t score =
              rel * 6.0f + cc * 0.45f + from_spawn * 0.15f;
            if (score < best_score) {
              best_score = score;
              best_at = cand;
              best_dir = dir;
              found = true;
            }
          }
        }
      }

      if (!found) {
        best_at = terrain::at_elevation (
          moppe::plan (best_at), ground.ground (moppe::plan (best_at)));
      }
      plan.garage.at = best_at;
      plan.garage.forward = best_dir;
      plan.garage.floor_height = 0.08f * u::m;
      const Mat4 gf = structure_frame (plan.garage.at, plan.garage.forward);
      plan.garage.bay_spot = position (gf.transform_point (
        Vec3 (0.0f, meters_value (plan.garage.floor_height), -0.45f)));
      plan.garage.alarm_box = position (gf.transform_point (
        Vec3 (meters_value (garage_bay_half_width) + 0.64f,
              meters_value (plan.garage.floor_height) + 1.33f,
              meters_value (garage_half_depth) + 0.25f)));
      plan.garage.valid = true;
    }

    const position_t drive_start = plan.garage.at;
    const position_t drive_end =
      ahead (plan.garage.at, plan.garage.forward, 56.0f * u::m);

    // 1b. Place a 68 m Asphalt Runway right beside the Garage (with the
    // propeller plane parked right by the garage end facing down the strip!).
    {
      const direction_t g_fwd = plan.garage.forward;
      const direction_t g_left = left_of (g_fwd);
      constexpr meters_t rw_len = 68.0f * u::m;
      constexpr meters_t rw_hw = 4.8f * u::m;

      meters_t best_score = 1e9f * u::m;
      position_t best_start = ahead (
        ahead (plan.garage.at, g_left, 15.5f * u::m), -g_fwd, 4.0f * u::m);
      direction_t best_dir = -g_fwd;
      bool found = false;

      for (const int side : { 1, -1 }) {
        for (const meters_t lat : { 14.5f * u::m, 17.5f * u::m }) {
          for (const meters_t shift_z :
               { -6.0f * u::m, 0.0f * u::m, 4.0f * u::m }) {
            const position_t cand_start_raw = ahead (
              ahead (plan.garage.at, g_left, static_cast<float> (side) * lat),
              g_fwd,
              shift_z);
            if (flat_dist (cand_start_raw, spawn) < 9.5f * u::m)
              continue;
            for (int b = 0; b < 12; ++b) {
              const radians_t ba = tau * (static_cast<float> (b) / 12.0f);
              const direction_t dir = unit_direction (
                Vec3 (libm::cos (ba), 0.0f, libm::sin (ba)));
              const position_t cand_end = ahead (cand_start_raw, dir, rw_len);
              // Runway must stay well clear of the garage and its forward
              // fire-truck drive corridor along its whole length!
              if (point_to_segment_dist (plan.garage.at, cand_start_raw, cand_end) <
                  11.5f * u::m)
                continue;
              if (point_to_segment_dist (spawn, cand_start_raw, cand_end) <
                  9.0f * u::m)
                continue;
              bool clear_drive = true;
              for (int s = 0; s <= 12; ++s) {
                const position_t p = ahead (
                  cand_start_raw, dir, rw_len * (static_cast<float> (s) / 12.0f));
                if (point_to_segment_dist (p, drive_start, drive_end) <
                    11.5f * u::m) {
                  clear_drive = false;
                  break;
                }
              }
              if (!clear_drive)
                continue;

              // Evaluate dryness, longitudinal smoothness, and cross-slope.
              const direction_t r_left = left_of (dir);
              meters_t cost = m0;
              bool dry = true;
              terrain::SurfaceElevation prev =
                ground.ground (moppe::plan (cand_start_raw));
              for (int s = 0; s <= 12; ++s) {
                const position_t p = ahead (
                  cand_start_raw, dir, rw_len * (static_cast<float> (s) / 12.0f));
                if (!dry_footprint (ground, p, rw_hw, 0.8f * u::m)) {
                  dry = false;
                  break;
                }
                const terrain::SurfaceElevation hc =
                  ground.ground (moppe::plan (p));
                const terrain::SurfaceElevation hl =
                  ground.ground (moppe::plan (ahead (p, r_left, rw_hw)));
                const terrain::SurfaceElevation hr =
                  ground.ground (moppe::plan (ahead (p, -r_left, rw_hw)));
                const meters_t cross =
                  abs (quantity_cast<isq::height> (hl - hr));
                cost += cross * 3.5f;
                if (s > 0) {
                  const meters_t dy =
                    abs (quantity_cast<isq::height> (hc - prev));
                  if (dy > 1.2f * u::m)
                    cost += (dy - 1.2f * u::m) * 28.0f;
                  cost += dy * 1.5f;
                }
                prev = hc;
              }
              if (!dry)
                continue;
              // Gently favor putting the start close to the garage.
              cost += flat_dist (cand_start_raw, plan.garage.at) * 0.25f;
              if (cost < best_score) {
                best_score = cost;
                best_start = cand_start_raw;
                best_dir = dir;
                found = true;
              }
            }
          }
        }
      }

      plan.runway.start = terrain::at_elevation (
        moppe::plan (best_start), ground.ground (moppe::plan (best_start)));
      plan.runway.forward = best_dir;
      plan.runway.length = rw_len;
      plan.runway.half_width = rw_hw;
      plan.runway.deck_height = 0.14f * u::m;

      // Determine which side of the runway faces the garage for the taxiway.
      const direction_t rw_left = left_of (best_dir);
      const displacement_t to_gar = quantity_cast<isq::displacement> (
        plan.garage.at - plan.runway.start);
      const meters_t lat_gar =
        (displacement_value (to_gar)[0] * direction_value (rw_left)[0] +
         displacement_value (to_gar)[2] * direction_value (rw_left)[2]) *
        u::m;
      plan.runway.taxiway_side = lat_gar >= m0 ? 1 : -1;

      // Sample and smooth the 25 runway deck elevations so the asphalt conforms
      // cleanly to gentle hills without floating or burying under terrain!
      constexpr std::size_t N = RunwayPlan::stations;
      std::array<meters_t, N> floor_min {};
      for (std::size_t i = 0; i < N; ++i) {
        const meters_t z =
          rw_len * (static_cast<float> (i) / static_cast<float> (N - 1));
        const position_t p = ahead (plan.runway.start, best_dir, z);
        const terrain::SurfaceElevation hc = ground.ground (moppe::plan (p));
        const terrain::SurfaceElevation hl =
          ground.ground (moppe::plan (ahead (p, rw_left, rw_hw)));
        const terrain::SurfaceElevation hr =
          ground.ground (moppe::plan (ahead (p, -rw_left, rw_hw)));
        const terrain::SurfaceElevation top = std::max ({ hc, hl, hr });
        const meters_t y = terrain::surface_elevation_value (top) * u::m;
        floor_min[i] = y + 0.08f * u::m;
        plan.runway.profile[i] = y + plan.runway.deck_height;
      }
      for (int pass = 0; pass < 4; ++pass) {
        std::array<meters_t, N> next = plan.runway.profile;
        for (std::size_t i = 1; i + 1 < N; ++i) {
          const meters_t avg =
            0.25f * plan.runway.profile[i - 1] +
            0.50f * plan.runway.profile[i] +
            0.25f * plan.runway.profile[i + 1];
          next[i] = std::max (avg, floor_min[i]);
        }
        plan.runway.profile = next;
      }

      const meters_t spot_z = 9.0f * u::m;
      const position_t spot_xz = ahead (plan.runway.start, best_dir, spot_z);
      plan.runway.plane_spot = at_height (
        moppe::plan (spot_xz), runway_elevation_at (plan.runway, spot_z));
      plan.runway.valid = true;
      (void)found;
    }

    const position_t runway_start = plan.runway.start;
    const position_t runway_end =
      ahead (plan.runway.start, plan.runway.forward, plan.runway.length);

    // 2. Place the Little House across the trailhead yard from the garage,
    // facing inward toward the yard & garage.
    {
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        ahead (ahead (spawn, -left, 16.0f * u::m), fwd, 10.0f * u::m);
      bool found = false;

      const position_t anchor =
        ahead (ahead (spawn, -left, 16.0f * u::m), fwd, 10.0f * u::m);
      for (int ring = 0; ring <= 5; ++ring) {
        const meters_t r = static_cast<float> (ring) * 5.0f * u::m;
        const int steps = ring == 0 ? 1 : 12;
        for (int k = 0; k < steps; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / steps);
          const direction_t off = unit_direction (
            Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          const position_t cand_raw = ahead (anchor, off, r);
          const meters_t from_spawn = flat_dist (cand_raw, spawn);
          if (from_spawn < 12.0f * u::m || from_spawn > 48.0f * u::m)
            continue;
          if (flat_dist (cand_raw, plan.garage.at) < 18.0f * u::m)
            continue;
          if (point_to_segment_dist (cand_raw, drive_start, drive_end) <
              13.5f * u::m)
            continue;
          if (point_to_segment_dist (cand_raw, runway_start, runway_end) <
              13.5f * u::m)
            continue;
          const position_t cand = terrain::at_elevation (
            moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
          if (!dry_footprint (ground, cand, 4.5f * u::m, 1.0f * u::m))
            continue;
          const meters_t rel = footprint_relief (ground, cand, 4.0f * u::m);
          const meters_t score =
            rel * 8.0f + abs (from_spawn - 20.0f * u::m) * 0.25f;
          if (score < best_score) {
            best_score = score;
            best_at = cand;
            found = true;
          }
        }
      }
      if (!found) {
        best_at = terrain::at_elevation (
          moppe::plan (best_at), ground.ground (moppe::plan (best_at)));
      }
      plan.house.building.kind = Building::Kind::house;
      plan.house.building.at = best_at;
      plan.house.building.forward = level_dir (
        position_value (spawn) * 0.5f + position_value (plan.garage.at) * 0.5f -
        position_value (best_at));
      const Mat4 hf = building_frame (plan.house.building);
      plan.house.chimney_top =
        position (hf.transform_point (Vec3 (0.6f, 5.15f, -0.3f)));
      plan.house.valid = true;
    }

    // 3. Place the Helipad on the levellest dry open ground near the compound
    // (26..72 m from spawn), well clear of the garage, house, and drive lane.
    {
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        ahead (ahead (spawn, -left, 30.0f * u::m), -fwd, 14.0f * u::m);
      bool found = false;

      for (meters_t r = 26.0f * u::m; r <= 72.0f * u::m; r += 6.0f * u::m) {
        const int around = std::max (
          12, static_cast<int> (6.2831853f * meters_value (r) / 8.0f));
        for (int k = 0; k < around; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / around);
          const direction_t off = unit_direction (
            Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          const position_t cand_raw = ahead (spawn, off, r);
          if (flat_dist (cand_raw, plan.garage.at) < 22.0f * u::m)
            continue;
          if (flat_dist (cand_raw, plan.house.building.at) < 20.0f * u::m)
            continue;
          if (point_to_segment_dist (cand_raw, drive_start, drive_end) <
              16.5f * u::m)
            continue;
          if (point_to_segment_dist (cand_raw, runway_start, runway_end) <
              15.5f * u::m)
            continue;
          const position_t cand = terrain::at_elevation (
            moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
          if (!dry_footprint (ground, cand, 6.2f * u::m, 1.2f * u::m))
            continue;
          const meters_t rel = footprint_relief (ground, cand, 5.6f * u::m);
          const meters_t score =
            rel * 10.0f + abs (r - 38.0f * u::m) * 0.14f;
          if (score < best_score) {
            best_score = score;
            best_at = cand;
            found = true;
          }
        }
      }
      if (!found) {
        best_at = terrain::at_elevation (
          moppe::plan (best_at), ground.ground (moppe::plan (best_at)));
      }
      plan.helipad.at = best_at;
      const direction_t from_spawn_dir =
        level_dir (position_value (best_at) - position_value (spawn));
      plan.helipad.forward = left_of (from_spawn_dir);
      plan.helipad.radius = 5.6f * u::m;
      plan.helipad.deck_height = 0.14f * u::m;
      const Mat4 pf = structure_frame (plan.helipad.at, plan.helipad.forward);
      plan.helipad.windsock_top = position (pf.transform_point (
        Vec3 (meters_value (plan.helipad.radius) + 0.45f,
              meters_value (plan.helipad.deck_height) + 4.20f,
              0.8f)));
      plan.helipad.valid = true;
    }

    // 4. Stage the Forest Machine (harvester) beside the garage's driveway
    // (preferring the -left side so it drives directly to the fallen trunk).
    {
      const direction_t g_fwd = plan.garage.forward;
      const direction_t g_left = left_of (g_fwd);
      position_t best_at = ahead (
        ahead (plan.garage.at, -g_left, 13.5f * u::m), g_fwd, 13.0f * u::m);
      meters_t best_score = 1e9f * u::m;
      for (const int side : { -1, 1 }) {
        for (const meters_t lat : { 12.5f * u::m, 15.5f * u::m }) {
          for (const meters_t along_d : { 11.0f * u::m, 15.0f * u::m }) {
            const position_t cand_raw = ahead (
              ahead (plan.garage.at,
                     g_left,
                     static_cast<float> (side) * lat),
              g_fwd,
              along_d);
            if (flat_dist (cand_raw, plan.house.building.at) < 12.0f * u::m ||
                flat_dist (cand_raw, plan.helipad.at) < 14.0f * u::m ||
                flat_dist (cand_raw, spawn) < 9.0f * u::m ||
                point_to_segment_dist (cand_raw, runway_start, runway_end) <
                  12.5f * u::m)
              continue;
            const position_t cand = terrain::at_elevation (
              moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
            if (!dry_footprint (ground, cand, 4.0f * u::m, 0.8f * u::m))
              continue;
            const meters_t side_bias = side < 0 ? m0 : 0.8f * u::m;
            const meters_t rel =
              footprint_relief (ground, cand, 3.8f * u::m) + side_bias;
            if (rel < best_score) {
              best_score = rel;
              best_at = cand;
            }
          }
        }
      }
      best_at = terrain::at_elevation (
        moppe::plan (best_at), ground.ground (moppe::plan (best_at)));
      const position_t corridor_mid =
        ahead (plan.garage.at, g_fwd, 28.0f * u::m);
      plan.harvester_spot = best_at;
      plan.harvester_forward =
        level_dir (position_value (corridor_mid) - position_value (best_at));
      plan.has_harvester_spot = true;
    }

    // 5. Dedicated open cleared pads for the Garbage Truck, Timber Truck, and
    // LEGO X-Wing so none of them ever park inside spruce/birch trees!
    std::vector<std::pair<position_t, meters_t>> avoid {
      { plan.garage.at, 16.0f * u::m },
      { plan.house.building.at, 14.0f * u::m },
      { plan.helipad.at, 16.5f * u::m },
      { plan.harvester_spot, 13.5f * u::m },
    };

    {
      const position_t anchor =
        ahead (ahead (spawn, -left, 20.0f * u::m), -fwd, 12.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            4.5f * u::m,
                                            13.0f * u::m,
                                            48.0f * u::m);
      plan.garbage_spot = at;
      plan.garbage_forward = dir;
      plan.has_garbage_spot = true;
      avoid.push_back ({ at, 13.5f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, left, 24.0f * u::m), -fwd, 14.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            4.5f * u::m,
                                            15.0f * u::m,
                                            54.0f * u::m);
      plan.timber_spot = at;
      plan.timber_forward = dir;
      plan.has_timber_spot = true;
      avoid.push_back ({ at, 14.5f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, -left, 10.0f * u::m), -fwd, 26.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            5.6f * u::m,
                                            18.0f * u::m,
                                            60.0f * u::m);
      plan.x_wing_spot = at;
      plan.x_wing_forward = dir;
      plan.has_x_wing_spot = true;
      avoid.push_back ({ at, 14.5f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, left, 22.0f * u::m), fwd, 26.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            4.8f * u::m,
                                            16.0f * u::m,
                                            62.0f * u::m);
      plan.monster_spot = at;
      plan.monster_forward = dir;
      plan.has_monster_spot = true;
      avoid.push_back ({ at, 14.0f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, -left, 24.0f * u::m), fwd, 24.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            4.4f * u::m,
                                            15.0f * u::m,
                                            62.0f * u::m);
      plan.ice_cream_spot = at;
      plan.ice_cream_forward = dir;
      plan.has_ice_cream_spot = true;
      avoid.push_back ({ at, 14.0f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, left, 10.0f * u::m), -fwd, 32.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            5.5f * u::m,
                                            20.0f * u::m,
                                            68.0f * u::m);
      plan.ufo_spot = at;
      plan.ufo_forward = dir;
      plan.has_ufo_spot = true;
    }

    // Two rows open onto opposite aprons. Aircraft share the broad end
    // bays, with clearance for the rotor and the bush plane's wingtips.
    constexpr std::array front { Machine::bike,          Machine::mountain_bike,
                                 Machine::long_john,     Machine::caddy,
                                 Machine::rally_car,     Machine::pickup,
                                 Machine::monster_truck, Machine::garbage_truck,
                                 Machine::harvester,     Machine::x_wing,
                                 Machine::helicopter };
    constexpr std::array rear { Machine::jet_ski,    Machine::boat,
                                Machine::jeep,       Machine::snowmobile,
                                Machine::tractor,    Machine::ice_cream_truck,
                                Machine::fire_truck, Machine::timber_truck,
                                Machine::ufo,        Machine::plane };
    auto& depot = plan.depot;
    depot.forward = fwd;
    // Search outside the existing station and runway for the shortest
    // dry, level walk to a footprint large enough for both rows.
    const auto site = [&] (meters_t radius,
                           const position_t& avoid_site,
                           meters_t separation) {
      meters_t best = 1e9f * u::m;
      position_t chosen = spawn;
      for (int ring = 1; ring <= 9; ++ring) {
        for (int i = 0; i < 24; ++i) {
          const auto angle = tau * (static_cast<float> (i) / 24);
          const auto dir =
            unit_direction (Vec3 (libm::cos (angle), 0, libm::sin (angle)));
          const meters_t dist = radius + (16.0f * ring) * u::m;
          const auto p = ahead (spawn, dir, dist);
          if (flat_dist (p, avoid_site) < separation)
            continue;
          meters_t cost = dist * 0.06f + footprint_relief (ground, p, radius);
          // Check both aprons and the aisle, including the interior of
          // the footprint, where a shallow stream could cross the bays.
          for (int col = -8; col <= 8; ++col)
            for (int row = -2; row <= 2; ++row) {
              const auto sample = ahead (ahead (p, left, radius * col * 0.115f),
                                         fwd,
                                         radius * row * 0.16f);
              const auto pt = moppe::plan (sample);
              const auto field = ground.ground (pt);
              const auto wet = ground.water (pt) - field;
              // At coarse resolutions the refined ground can dip below
              // a sheet sample that was dry on the source heightfield.
              if (wet > -0.5f * u::m ||
                  (water_sheet && water_sheet (pt) > field + 0.01f * u::m))
                cost += 50.0f * u::m;
              if (ground.roads && ground.roads->ground (pt, field) != field)
                cost += 30.0f * u::m;
            }
          if (!dry_footprint (ground, p, radius, 0.5f * u::m))
            cost += 100.0f * u::m;
          if (!clear_of_trailhead_base (plan, p, radius))
            cost += 1000.0f * u::m;
          if (cost < best) {
            best = cost;
            chosen = terrain::at_elevation (moppe::plan (p),
                                            ground.ground (moppe::plan (p)));
          }
        }
      }
      return chosen;
    };
    depot.centre = site (48.0f * u::m, spawn, 50.0f * u::m);
    depot.launch_pad = site (12.0f * u::m, depot.centre, 70.0f * u::m);
    for (std::size_t col = 0; col < front.size (); ++col) {
      const auto x = depot_bay_x (col);
      for (int row = 0; row < 2; ++row) {
        if (row && col >= rear.size ())
          continue;
        const auto i = static_cast<std::size_t> (row ? rear[col] : front[col]);
        const auto dir = row ? -fwd : fwd;
        const auto p = ahead (ahead (depot.centre, left, x), dir, 5.5f * u::m);
        const auto h = ground.ground (moppe::plan (p));
        depot.parking[i] = terrain::at_elevation (moppe::plan (p), h);
        depot.heading[i] = dir;
      }
    }
    depot.valid = true;

    std::cerr << "moppe: base: garage at "
              << std::lround (position_value (plan.garage.at)[0]) << ", "
              << std::lround (position_value (plan.garage.at)[2])
              << "; runway at "
              << std::lround (position_value (plan.runway.start)[0]) << ", "
              << std::lround (position_value (plan.runway.start)[2])
              << "; little house at "
              << std::lround (position_value (plan.house.building.at)[0])
              << ", "
              << std::lround (position_value (plan.house.building.at)[2])
              << "; helipad at "
              << std::lround (position_value (plan.helipad.at)[0]) << ", "
              << std::lround (position_value (plan.helipad.at)[2]) << '\n';
    return plan;
  }

  void append_base_clearings (const TrailheadBasePlan& base,
                              PlacesPlan& places) {
    using namespace trailhead_parts;
    if (base.depot.valid) {
      for (int i = 0; i < machine_count; ++i)
        if (static_cast<Machine> (i) != Machine::spaceship)
          places.clearings.push_back ({ base.depot.parking[i], 15.0f * u::m });
      places.clearings.push_back ({ base.depot.launch_pad, 15.0f * u::m });
    }
    if (base.garage.valid) {
      places.clearings.push_back ({ base.garage.at, 13.5f * u::m });
      places.clearings.push_back (
        { ahead (base.garage.at, base.garage.forward, 9.0f * u::m),
          8.5f * u::m });
      // Wide straight drive corridor out from the garage toward the woods
      // while leaving tall burning forest trees standing around 49 m!
      for (const meters_t d : { 16.0f * u::m,
                                22.0f * u::m,
                                28.0f * u::m,
                                34.0f * u::m,
                                40.0f * u::m }) {
        places.clearings.push_back (
          { ahead (base.garage.at, base.garage.forward, d), 6.0f * u::m });
      }
      places.clearings.push_back (
        { ahead (base.garage.at, base.garage.forward, 44.0f * u::m),
          4.8f * u::m });
    }
    if (base.house.valid)
      places.clearings.push_back ({ base.house.building.at, 10.5f * u::m });
    if (base.helipad.valid)
      places.clearings.push_back ({ base.helipad.at, 14.5f * u::m });
    if (base.runway.valid) {
      // Clear trees and boulders along the entire runway plus approach and
      // takeoff climb-out corridors at both ends!
      for (meters_t d = -8.0f * u::m; d <= base.runway.length + 22.0f * u::m;
           d += 8.0f * u::m) {
        places.clearings.push_back (
          { ahead (base.runway.start, base.runway.forward, d), 9.5f * u::m });
      }
    }
    if (base.has_harvester_spot) {
      places.clearings.push_back ({ base.harvester_spot, 8.0f * u::m });
      if (base.garage.valid) {
        const position_t meet =
          ahead (base.garage.at, base.garage.forward, 24.0f * u::m);
        const position_t mid = position (
          position_value (base.harvester_spot) * 0.5f +
          position_value (meet) * 0.5f);
        places.clearings.push_back ({ mid, 6.5f * u::m });
      }
    }
    if (base.has_garbage_spot)
      places.clearings.push_back ({ base.garbage_spot, 9.0f * u::m });
    if (base.has_timber_spot)
      places.clearings.push_back ({ base.timber_spot, 9.0f * u::m });
    if (base.has_x_wing_spot)
      places.clearings.push_back ({ base.x_wing_spot, 10.5f * u::m });
    if (base.has_monster_spot)
      places.clearings.push_back ({ base.monster_spot, 9.0f * u::m });
    if (base.has_ice_cream_spot)
      places.clearings.push_back ({ base.ice_cream_spot, 9.0f * u::m });
    if (base.has_ufo_spot)
      places.clearings.push_back ({ base.ufo_spot, 10.5f * u::m });
  }

  std::optional<terrain::SurfaceElevation>
  base_floor_at (const TrailheadBasePlan& base, const plan_position_t& at) {
    using namespace trailhead_parts;
    std::optional<terrain::SurfaceElevation> out;
    const auto raise = [&] (terrain::SurfaceElevation h) {
      if (!out || h > *out)
        out = h;
    };
    const auto local_of = [&] (const position_t& origin,
                               const direction_t& forward) {
      const plan_displacement_t d =
        terrain::torus_offset (plan (origin), at, base.period);
      const direction_t f = level_dir (direction_value (forward));
      const direction_t l = left_of (f);
      const meters_t lx =
        (meters_value (x_of (d)) * direction_value (l)[0] +
         meters_value (z_of (d)) * direction_value (l)[2]) *
        u::m;
      const meters_t lz =
        (meters_value (x_of (d)) * direction_value (f)[0] +
         meters_value (z_of (d)) * direction_value (f)[2]) *
        u::m;
      return std::pair { lx, lz };
    };

    if (base.garage.valid) {
      const auto [lx, lz] = local_of (base.garage.at, base.garage.forward);
      if (abs (lx) <= garage_half_width && lz >= -garage_half_depth &&
          lz <= garage_half_depth + 3.6f * u::m) {
        raise (terrain::surface_elevation_point (
          position_value (base.garage.at)[1] * u::m + base.garage.floor_height));
      }
    }
    if (base.house.valid) {
      const auto [lx, lz] =
        local_of (base.house.building.at, base.house.building.forward);
      if (abs (lx) <= 3.45f * u::m && abs (lz) <= 2.45f * u::m) {
        raise (terrain::surface_elevation_point (
          position_value (base.house.building.at)[1] * u::m + 0.64f * u::m));
      }
    }
    if (base.helipad.valid) {
      const plan_displacement_t d =
        terrain::torus_offset (at, plan (base.helipad.at), base.period);
      if (dot (d, d) <= base.helipad.radius * base.helipad.radius) {
        raise (terrain::surface_elevation_point (
          position_value (base.helipad.at)[1] * u::m +
          base.helipad.deck_height));
      }
    }
    if (base.runway.valid) {
      const auto [lx, lz] = local_of (base.runway.start, base.runway.forward);
      if (abs (lx) <= base.runway.half_width + 0.45f * u::m && lz >= m0 &&
          lz <= base.runway.length) {
        raise (terrain::surface_elevation_point (
          runway_elevation_at (base.runway, lz)));
      }
    }
    return out;
  }

  std::vector<ChaseCamera::Room> base_rooms (const TrailheadBasePlan& base) {
    using namespace trailhead_parts;
    std::vector<ChaseCamera::Room> rooms;
    if (base.garage.valid) {
      const direction_t f = level_dir (direction_value (base.garage.forward));
      rooms.push_back ({
        .centre = base.garage.at,
        .x = left_of (f),
        .half_x = garage_half_width - 0.35f * u::m,
        .half_z = garage_half_depth - 0.35f * u::m,
        .floor = base.garage.floor_height,
        .ceiling = garage_wall_height - 0.15f * u::m,
      });
    }
    if (base.house.valid) {
      const direction_t f =
        level_dir (direction_value (base.house.building.forward));
      rooms.push_back ({
        .centre = base.house.building.at,
        .x = left_of (f),
        .half_x = 3.38f * u::m,
        .half_z = 2.38f * u::m,
        .floor = 0.6f * u::m,
        .ceiling = 2.96f * u::m,
      });
    }
    return rooms;
  }

  position_t TrailheadBaseLandscape::near_copy (const position_t& at,
                                                const position_t& camera) const {
    return terrain::nearest_image (at, camera, m_plan.period);
  }

  void TrailheadBaseLandscape::rebuild (render::Renderer& renderer,
                                        const TrailheadBasePlan& plan,
                                        const PlaceGround& ground) {
    using namespace trailhead_parts;
    clear ();
    m_plan = plan;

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
      record_garage (dl, m_plan.garage);
      dl.pop ();
      dl.state (render::DrawState ());
      if (plan.depot.valid) {
        record_lit (dl);
        record_depot (dl, plan.depot, m_colliders, ground);
        dl.state (render::DrawState ());
      }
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
        const model_mesh::Mesh& house_m =
          t == 0   ? farm_model::house
          : t == 1 ? farm_model::house_mid
                   : farm_model::house_far;
        model_mesh::record (dl, base_m);
        model_mesh::record (dl, house_m);
        dl.pop ();
        dl.state (render::DrawState ());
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
      record_helipad (dl, m_plan.helipad);
      dl.pop ();
      dl.state (render::DrawState ());
      m_helipad_mesh = renderer.create_mesh (dl);
      add_helipad_colliders (m_plan.helipad, m_colliders);
    }

    if (m_plan.runway.valid) {
      render::DrawList dl;
      record_lit (dl);
      dl.push ();
      dl.mult (structure_frame (m_plan.runway.start, m_plan.runway.forward));
      record_runway (dl, m_plan.runway);
      dl.pop ();
      dl.state (render::DrawState ());
      m_runway_mesh = renderer.create_mesh (dl);
    }
  }

  void TrailheadBaseLandscape::draw (render::Renderer& renderer,
                                     const position_t& camera,
                                     std::uint64_t motion_base) const {
    using namespace trailhead_parts;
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
        const scale_factor_t px =
          (renderer.scene_focal_pixels () > 0.0f
             ? (0.05f * renderer.scene_focal_pixels () /
                std::max (meters_value (dist), 0.5f))
             : 2.0f) *
          scale_factor[one];
        const std::size_t tier = px >= 1.0f * scale_factor[one]
                                   ? 0u
                                   : (2.0f * px >= 1.0f * scale_factor[one] ? 1u
                                                                            : 2u);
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
    using namespace trailhead_parts;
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
                emit_box (dl,
                          wx - 0.34f * u::m,
                          base_y + 0.10f * u::m,
                          hd - 0.085f * u::m,
                          wx + 0.34f * u::m,
                          std::min (clipped_top - 0.08f * u::m,
                                    base_y + 0.44f * u::m),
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
            const scale_factor_t uf = u.numerical_value_in (one) * scale_factor[one];
            const meters_t sway =
              0.16f * u::m * uf.numerical_value_in (one) *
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
            const direction_t n0 = unit_direction (
              direction_value (across) * libm::cos (a0) +
              Vec3 (0.0f, libm::sin (a0), 0.0f));
            const direction_t n1 = unit_direction (
              direction_value (across) * libm::cos (a1) +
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
    using namespace trailhead_parts;
    static const render::Renderer* cached_r = nullptr;
    static render::TexturePtr disc;
    if (cached_r != &renderer || !disc) {
      disc = make_soft_disc_texture (renderer);
      cached_r = &renderer;
    }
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
    dl.set_texture (disc.get ());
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
          const position_t p = position (frame.transform_point (
            Vec3 (meters_value (r * libm::cos (a)),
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
        const Mat4 frame =
          structure_frame (at, m_plan.house.building.forward);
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
          const DisplayColor col =
            i == 0           ? DisplayColor (0.24f, 1.0f, 0.46f)
            : i == posts - 1 ? DisplayColor (1.0f, 0.22f, 0.14f)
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

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void TrailheadBaseLandscape::cast_shadows (render::Renderer& renderer,
                                             const position_t& camera) const {
    using namespace trailhead_parts;
    constexpr meters_t shadow_reach = 180.0f * u::m;

    if (m_garage_mesh && m_plan.garage.valid) {
      const position_t at = near_copy (m_plan.garage.at, camera);
      if (flat_dist (at, camera) <= shadow_reach)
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
