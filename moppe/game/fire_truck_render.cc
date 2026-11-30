#include <moppe/game/fire_truck_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/mov/car.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace fire_truck_parts {
      constexpr meters_t cannon_base_y = 2.38f * u::m;
      constexpr meters_t cannon_base_z = -0.32f * u::m;
      constexpr meters_t barrel_pivot_rise = 0.24f * u::m;
      constexpr meters_t barrel_length = 0.92f * u::m;

      displacement_t local (meters_t x, meters_t y, meters_t z) {
        return displacement (
          Vec3 (meters_value (x), meters_value (y), meters_value (z)));
      }

      // Adds an axis-aligned box spanning [cx-hx, cx+hx] x [cy-hy, cy+hy] x
      // [cz-hz, cz+hz] into `dl` (already inside Prim::Triangles).
      void add_box (render::DrawList& dl,
                    meters_t cx,
                    meters_t cy,
                    meters_t cz,
                    meters_t hx,
                    meters_t hy,
                    meters_t hz) {
        const meters_t x0 = cx - hx;
        const meters_t x1 = cx + hx;
        const meters_t y0 = cy - hy;
        const meters_t y1 = cy + hy;
        const meters_t z0 = cz - hz;
        const meters_t z1 = cz + hz;
        const auto pt = [] (meters_t x, meters_t y, meters_t z) {
          return local (x, y, z);
        };
        const auto quad = [&] (const direction_t& n,
                               const displacement_t& a,
                               const displacement_t& b,
                               const displacement_t& c,
                               const displacement_t& d) {
          dl.normal (n);
          dl.vertex (a);
          dl.vertex (b);
          dl.vertex (c);
          dl.vertex (a);
          dl.vertex (c);
          dl.vertex (d);
        };
        quad (unit_direction (Vec3 (0, 0, 1)), pt (x0, y0, z1), pt (x1, y0, z1),
              pt (x1, y1, z1), pt (x0, y1, z1));
        quad (unit_direction (Vec3 (0, 0, -1)), pt (x1, y0, z0),
              pt (x0, y0, z0), pt (x0, y1, z0), pt (x1, y1, z0));
        quad (unit_direction (Vec3 (1, 0, 0)), pt (x1, y0, z1), pt (x1, y0, z0),
              pt (x1, y1, z0), pt (x1, y1, z1));
        quad (unit_direction (Vec3 (-1, 0, 0)), pt (x0, y0, z0),
              pt (x0, y0, z1), pt (x0, y1, z1), pt (x0, y1, z0));
        quad (unit_direction (Vec3 (0, 1, 0)), pt (x0, y1, z1), pt (x1, y1, z1),
              pt (x1, y1, z0), pt (x0, y1, z0));
        quad (unit_direction (Vec3 (0, -1, 0)), pt (x0, y0, z0),
              pt (x1, y0, z0), pt (x1, y0, z1), pt (x0, y0, z1));
      }

      // Adds a closed cylinder from `a` to `b` of radius `r`.
      void add_cylinder (render::DrawList& dl,
                         const displacement_t& a,
                         const displacement_t& b,
                         meters_t r,
                         int sides) {
        const displacement_t axis = b - a;
        if (axis.magnitude () < 1e-5f * u::m)
          return;
        const direction_t dir = direction_of (axis);
        const Vec3 raw = direction_value (dir);
        Vec3 raw_u = cross (raw, Vec3 (0.0f, 1.0f, 0.0f));
        if (length2 (raw_u) < 1e-5f)
          raw_u = cross (raw, Vec3 (1.0f, 0.0f, 0.0f));
        const direction_t u = unit_direction (normalized (raw_u));
        const direction_t v = unit_direction (cross (raw, direction_value (u)));
        const radians_t step = (PI2 / static_cast<float> (sides)) * u::rad;
        for (int s = 0; s < sides; ++s) {
          const radians_t t0 = step * static_cast<float> (s);
          const radians_t t1 = step * static_cast<float> (s + 1);
          const direction_t n0 =
            unit_direction (direction_value (u) * libm::cos (t0) +
                            direction_value (v) * libm::sin (t0));
          const direction_t n1 =
            unit_direction (direction_value (u) * libm::cos (t1) +
                            direction_value (v) * libm::sin (t1));
          const displacement_t a0 = a + along (n0, r);
          const displacement_t a1 = a + along (n1, r);
          const displacement_t b0 = b + along (n0, r);
          const displacement_t b1 = b + along (n1, r);
          dl.normal (n0);
          dl.vertex (a0);
          dl.vertex (b0);
          dl.normal (n1);
          dl.vertex (b1);
          dl.normal (n0);
          dl.vertex (a0);
          dl.normal (n1);
          dl.vertex (b1);
          dl.vertex (a1);
          dl.normal (-dir);
          dl.vertex (a);
          dl.vertex (a1);
          dl.vertex (a0);
          dl.normal (dir);
          dl.vertex (b);
          dl.vertex (b0);
          dl.vertex (b1);
        }
      }

      // Adds a tapered frustum from `a` (radius `r0`) to `b` (radius `r1`).
      void add_taper (render::DrawList& dl,
                      const displacement_t& a,
                      const displacement_t& b,
                      meters_t r0,
                      meters_t r1,
                      int sides) {
        const displacement_t axis = b - a;
        if (axis.magnitude () < 1e-5f * u::m)
          return;
        const direction_t dir = direction_of (axis);
        const Vec3 raw = direction_value (dir);
        Vec3 raw_u = cross (raw, Vec3 (0.0f, 1.0f, 0.0f));
        if (length2 (raw_u) < 1e-5f)
          raw_u = cross (raw, Vec3 (1.0f, 0.0f, 0.0f));
        const direction_t u = unit_direction (normalized (raw_u));
        const direction_t v = unit_direction (cross (raw, direction_value (u)));
        const radians_t step = (PI2 / static_cast<float> (sides)) * u::rad;
        for (int s = 0; s < sides; ++s) {
          const radians_t t0 = step * static_cast<float> (s);
          const radians_t t1 = step * static_cast<float> (s + 1);
          const direction_t n0 =
            unit_direction (direction_value (u) * libm::cos (t0) +
                            direction_value (v) * libm::sin (t0));
          const direction_t n1 =
            unit_direction (direction_value (u) * libm::cos (t1) +
                            direction_value (v) * libm::sin (t1));
          const displacement_t a0 = a + along (n0, r0);
          const displacement_t a1 = a + along (n1, r0);
          const displacement_t b0 = b + along (n0, r1);
          const displacement_t b1 = b + along (n1, r1);
          dl.normal (n0);
          dl.vertex (a0);
          dl.vertex (b0);
          dl.normal (n1);
          dl.vertex (b1);
          dl.normal (n0);
          dl.vertex (a0);
          dl.normal (n1);
          dl.vertex (b1);
          dl.vertex (a1);
          dl.normal (-dir);
          dl.vertex (a);
          dl.vertex (a1);
          dl.vertex (a0);
          dl.normal (dir);
          dl.vertex (b);
          dl.vertex (b0);
          dl.vertex (b1);
        }
      }

      void set_red_paint (render::DrawList& dl) {
        dl.color (DisplayColor (0.76f, 0.08f, 0.07f));
        dl.material (0.04f, 0.22f, 0.85f);
      }

      void set_white_stripe (render::DrawList& dl) {
        dl.color (DisplayColor (0.94f, 0.94f, 0.92f));
        dl.material (0.02f, 0.24f, 0.65f);
      }

      void set_high_vis (render::DrawList& dl) {
        dl.color (DisplayColor (0.95f, 0.80f, 0.08f));
        dl.material (0.05f, 0.28f, 0.55f);
      }

      void set_chrome (render::DrawList& dl) {
        dl.color (DisplayColor (0.82f, 0.84f, 0.86f));
        dl.material (0.92f, 0.18f, 0.15f);
      }

      void set_aluminum (render::DrawList& dl) {
        dl.color (DisplayColor (0.64f, 0.67f, 0.70f));
        dl.material (0.72f, 0.36f, 0.12f);
      }

      void set_dark_steel (render::DrawList& dl) {
        dl.color (DisplayColor (0.14f, 0.15f, 0.17f));
        dl.material (0.45f, 0.58f, 0.05f);
      }

      void set_brass (render::DrawList& dl) {
        dl.color (DisplayColor (0.82f, 0.64f, 0.24f));
        dl.material (0.88f, 0.24f, 0.15f);
      }

      render::MeshPtr bake_body (render::Renderer& r) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.begin (render::Prim::Triangles);

        // Heavy ladder-frame chassis rails and axles housing.
        set_dark_steel (dl);
        for (const meters_t sx : { -0.48f * u::m, 0.48f * u::m })
          add_box (dl, sx, 0.24f * u::m, -0.05f * u::m, 0.11f * u::m,
                   0.16f * u::m, 2.95f * u::m);
        // Wheel-well mudguards and chassis skirts.
        add_box (dl, 0.0f * u::m, 0.36f * u::m, 0.0f * u::m, 1.06f * u::m,
                 0.16f * u::m, 1.12f * u::m);
        // Heavy galvanized front steel bumper + bullbar.
        set_aluminum (dl);
        add_box (dl, 0.0f * u::m, 0.28f * u::m, 2.96f * u::m, 1.18f * u::m,
                 0.18f * u::m, 0.14f * u::m);
        add_box (dl, 0.0f * u::m, 0.26f * u::m, -3.12f * u::m, 1.16f * u::m,
                 0.16f * u::m, 0.10f * u::m);
        set_chrome (dl);
        add_cylinder (dl, local (-0.95f * u::m, 0.62f * u::m, 3.06f * u::m),
                      local (0.95f * u::m, 0.62f * u::m, 3.06f * u::m),
                      0.032f * u::m, 8);
        for (const meters_t sx : { -0.68f * u::m, 0.68f * u::m })
          add_cylinder (dl, local (sx, 0.38f * u::m, 3.06f * u::m),
                        local (sx, 0.72f * u::m, 3.04f * u::m), 0.032f * u::m,
                        8);

        // Forward-control cab lower body (nose, doors, wheel arches).
        set_red_paint (dl);
        add_box (dl, 0.0f * u::m, 0.92f * u::m, 1.84f * u::m, 1.13f * u::m,
                 0.48f * u::m, 1.06f * u::m);
        // Cab A/B/C pillars and roof cap (leaving open windshield & side glass
        // apertures so the driver & passenger are clearly visible inside!).
        add_box (dl, 0.0f * u::m, 2.22f * u::m, 1.76f * u::m, 1.11f * u::m,
                 0.10f * u::m, 1.04f * u::m);
        // Cab rear bulkhead wall.
        add_box (dl, 0.0f * u::m, 1.56f * u::m, 0.80f * u::m, 1.12f * u::m,
                 0.64f * u::m, 0.08f * u::m);
        // Front A-pillars and rear B-pillars.
        for (const meters_t sx : { -1.04f * u::m, 1.04f * u::m }) {
          add_box (dl, sx, 1.76f * u::m, 2.74f * u::m, 0.07f * u::m,
                   0.42f * u::m, 0.08f * u::m);
          add_box (dl, sx, 1.76f * u::m, 1.24f * u::m, 0.07f * u::m,
                   0.42f * u::m, 0.11f * u::m);
        }

        // Recessed front radiator grille and chrome slats.
        set_dark_steel (dl);
        add_box (dl, 0.0f * u::m, 0.96f * u::m, 2.91f * u::m, 0.76f * u::m,
                 0.30f * u::m, 0.04f * u::m);
        set_chrome (dl);
        for (int i = 0; i < 3; ++i)
          add_box (dl, 0.0f * u::m, (0.80f + 0.15f * i) * u::m, 2.94f * u::m,
                   0.72f * u::m, 0.024f * u::m, 0.025f * u::m);
        // Headlights and amber turn indicators.
        dl.color (DisplayColor (0.98f, 0.96f, 0.84f));
        dl.material (0.10f, 0.10f, 0.90f);
        for (const meters_t sx : { -0.92f * u::m, 0.92f * u::m })
          add_box (dl, sx, 0.74f * u::m, 2.91f * u::m, 0.14f * u::m,
                   0.09f * u::m, 0.04f * u::m);
        dl.color (DisplayColor (0.95f, 0.52f, 0.06f));
        for (const meters_t sx : { -1.04f * u::m, 1.04f * u::m })
          add_box (dl, sx, 0.74f * u::m, 2.90f * u::m, 0.05f * u::m,
                   0.09f * u::m, 0.045f * u::m);

        // Cab interior: dashboard, steering column, and twin seats.
        set_dark_steel (dl);
        add_box (dl, 0.0f * u::m, 1.06f * u::m, 2.52f * u::m, 0.98f * u::m,
                 0.22f * u::m, 0.24f * u::m);
        for (const meters_t sx : { 0.52f * u::m, -0.52f * u::m }) {
          add_box (dl, sx, 0.88f * u::m, 1.85f * u::m, 0.26f * u::m,
                   0.08f * u::m, 0.26f * u::m);
          add_box (dl, sx, 1.24f * u::m, 1.62f * u::m, 0.25f * u::m,
                   0.32f * u::m, 0.07f * u::m);
        }
        add_cylinder (dl, local (0.52f * u::m, 1.06f * u::m, 2.46f * u::m),
                      local (0.52f * u::m, 1.32f * u::m, 2.22f * u::m),
                      0.032f * u::m, 8);
        // Side wing mirrors.
        for (const meters_t sx : { -1.24f * u::m, 1.24f * u::m }) {
          add_box (dl, sx, 1.72f * u::m, 2.58f * u::m, 0.04f * u::m,
                   0.19f * u::m, 0.06f * u::m);
          add_cylinder (dl, local (sx * 0.88f, 1.88f * u::m, 2.66f * u::m),
                        local (sx, 1.88f * u::m, 2.58f * u::m), 0.015f * u::m,
                        6);
          add_cylinder (dl, local (sx * 0.88f, 1.56f * u::m, 2.66f * u::m),
                        local (sx, 1.56f * u::m, 2.58f * u::m), 0.015f * u::m,
                        6);
        }

        // Rear water tank & equipment superstructure (red shell + roof deck).
        set_red_paint (dl);
        add_box (dl, 0.0f * u::m, 1.48f * u::m, -1.16f * u::m, 1.15f * u::m,
                 0.88f * u::m, 1.92f * u::m);
        // Rear fender flares around rear wheels.
        add_box (dl, 0.0f * u::m, 0.50f * u::m, -0.35f * u::m, 1.15f * u::m,
                 0.22f * u::m, 0.90f * u::m);
        add_box (dl, 0.0f * u::m, 0.50f * u::m, -2.75f * u::m, 1.15f * u::m,
                 0.22f * u::m, 0.34f * u::m);

        // Crisp reflective white Nordic safety band along cab and flanks.
        set_white_stripe (dl);
        add_box (dl, 0.0f * u::m, 1.18f * u::m, 1.86f * u::m, 1.145f * u::m,
                 0.075f * u::m, 1.07f * u::m);
        add_box (dl, 0.0f * u::m, 1.18f * u::m, -1.16f * u::m, 1.162f * u::m,
                 0.075f * u::m, 1.93f * u::m);
        // High-visibility yellow safety chevrons on the rear tailgate & bumper.
        set_high_vis (dl);
        add_box (dl, 0.0f * u::m, 0.82f * u::m, -3.095f * u::m, 1.06f * u::m,
                 0.12f * u::m, 0.02f * u::m);
        add_box (dl, 0.0f * u::m, 2.18f * u::m, -3.095f * u::m, 1.06f * u::m,
                 0.09f * u::m, 0.02f * u::m);

        // Brushed aluminum roll-up equipment locker doors on both flanks.
        set_aluminum (dl);
        for (const meters_t sx : { -1.165f * u::m, 1.165f * u::m }) {
          for (const meters_t lz : { -0.25f * u::m, -2.55f * u::m }) {
            add_box (dl, sx, 1.44f * u::m, lz, 0.02f * u::m, 0.62f * u::m,
                     0.42f * u::m);
          }
          add_box (dl, sx, 1.66f * u::m, -1.42f * u::m, 0.02f * u::m,
                   0.40f * u::m, 0.56f * u::m);
        }
        // Shutter rib details and chrome handles.
        set_dark_steel (dl);
        for (const meters_t sx : { -1.186f * u::m, 1.186f * u::m }) {
          for (int rib = 0; rib < 6; ++rib) {
            const meters_t ry = (0.94f + rib * 0.19f) * u::m;
            add_box (dl, sx, ry, -0.25f * u::m, 0.008f * u::m, 0.012f * u::m,
                     0.40f * u::m);
            add_box (dl, sx, ry, -2.55f * u::m, 0.008f * u::m, 0.012f * u::m,
                     0.40f * u::m);
          }
        }

        // Rear pump panel with brass hose couplings and red hose reel.
        set_aluminum (dl);
        add_box (dl, 0.0f * u::m, 1.48f * u::m, -3.095f * u::m, 0.86f * u::m,
                 0.48f * u::m, 0.025f * u::m);
        set_brass (dl);
        for (const meters_t sx : { -0.45f * u::m, 0.0f * u::m, 0.45f * u::m })
          add_cylinder (dl, local (sx, 1.24f * u::m, -3.09f * u::m),
                        local (sx, 1.24f * u::m, -3.22f * u::m), 0.075f * u::m,
                        10);
        // Taillights.
        dl.color (DisplayColor (0.92f, 0.08f, 0.06f));
        dl.material (0.08f, 0.12f, 0.90f);
        for (const meters_t sx : { -0.96f * u::m, 0.96f * u::m })
          add_box (dl, sx, 0.62f * u::m, -3.10f * u::m, 0.14f * u::m,
                   0.07f * u::m, 0.03f * u::m);

        // Roof deck aluminum walkway and side grab rails.
        set_aluminum (dl);
        add_box (dl, 0.0f * u::m, 2.38f * u::m, -1.16f * u::m, 1.06f * u::m,
                 0.03f * u::m, 1.88f * u::m);
        // Extension ladder along right roof rack (-X side).
        for (const meters_t lx : { -0.96f * u::m, -0.54f * u::m })
          add_box (dl, lx, 2.48f * u::m, -1.20f * u::m, 0.028f * u::m,
                   0.048f * u::m, 1.76f * u::m);
        for (int rung = 0; rung < 11; ++rung) {
          const meters_t rz = (-2.80f + rung * 0.32f) * u::m;
          add_cylinder (dl, local (-0.96f * u::m, 2.48f * u::m, rz),
                        local (-0.54f * u::m, 2.48f * u::m, rz), 0.016f * u::m,
                        6);
        }
        // Hard suction hoses strapped along left roof rack (+X side).
        set_dark_steel (dl);
        for (const meters_t hx : { 0.72f * u::m, 0.94f * u::m })
          add_cylinder (dl, local (hx, 2.48f * u::m, -2.85f * u::m),
                        local (hx, 2.48f * u::m, 0.45f * u::m), 0.075f * u::m,
                        10);
        // Chrome vertical exhaust stack behind cab.
        set_chrome (dl);
        add_cylinder (dl, local (-1.04f * u::m, 0.75f * u::m, 0.72f * u::m),
                      local (-1.04f * u::m, 2.62f * u::m, 0.72f * u::m),
                      0.055f * u::m, 10);

        // Roof emergency lightbar bridge + twin blue domes.
        set_aluminum (dl);
        add_box (dl, 0.0f * u::m, 2.35f * u::m, 1.92f * u::m, 0.90f * u::m,
                 0.035f * u::m, 0.14f * u::m);
        dl.color (DisplayColor (0.06f, 0.28f, 0.95f));
        dl.material (0.04f, 0.10f, 0.95f);
        for (const meters_t sx : { -0.68f * u::m, 0.68f * u::m })
          add_box (dl, sx, 2.44f * u::m, 1.92f * u::m, 0.22f * u::m,
                   0.075f * u::m, 0.13f * u::m);

        // Roof water cannon pedestal mount.
        set_red_paint (dl);
        add_cylinder (dl, local (0.0f * u::m, 2.38f * u::m, cannon_base_z),
                      local (0.0f * u::m, 2.54f * u::m, cannon_base_z),
                      0.14f * u::m, 12);

        dl.end ();
        return r.create_mesh (dl);
      }

      render::MeshPtr bake_glass (render::Renderer& r) {
        render::DrawList dl;
        render::DrawState glass;
        glass.blend = true;
        glass.depth_write = false;
        glass.cull = false;
        dl.state (glass);
        dl.lit (true);
        dl.fogged (true);
        dl.color (DisplayColor (0.64f, 0.78f, 0.86f), 0.34f * proportion[one]);
        dl.material (0.05f, 0.06f, 0.95f);
        dl.begin (render::Prim::Triangles);
        // Wide panoramic cab windshield.
        add_box (dl, 0.0f * u::m, 1.76f * u::m, 2.78f * u::m, 0.98f * u::m,
                 0.38f * u::m, 0.015f * u::m);
        // Side cab windows.
        for (const meters_t sx : { -1.07f * u::m, 1.07f * u::m })
          add_box (dl, sx, 1.76f * u::m, 1.98f * u::m, 0.015f * u::m,
                   0.38f * u::m, 0.66f * u::m);
        dl.end ();
        return r.create_mesh (dl);
      }

      render::MeshPtr bake_steering_wheel (render::Renderer& r) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.begin (render::Prim::Triangles);
        set_dark_steel (dl);
        constexpr int segs = 16;
        constexpr meters_t rim_r = 0.23f * u::m;
        constexpr meters_t tube_r = 0.022f * u::m;
        const radians_t step = (PI2 / segs) * u::rad;
        for (int i = 0; i < segs; ++i) {
          const radians_t a0 = step * static_cast<float> (i);
          const radians_t a1 = step * static_cast<float> (i + 1);
          add_cylinder (
            dl,
            local (rim_r * libm::cos (a0), rim_r * libm::sin (a0), 0.0f * u::m),
            local (rim_r * libm::cos (a1), rim_r * libm::sin (a1), 0.0f * u::m),
            tube_r,
            6);
        }
        // Hub and three spokes.
        add_cylinder (dl, local (0.0f * u::m, 0.0f * u::m, -0.04f * u::m),
                      local (0.0f * u::m, 0.0f * u::m, 0.04f * u::m),
                      0.055f * u::m, 10);
        for (const float deg : { 0.0f, 120.0f, 240.0f }) {
          const radians_t a = deg * u::deg;
          add_cylinder (
            dl,
            local (0.0f * u::m, 0.0f * u::m, 0.0f * u::m),
            local (rim_r * libm::cos (a), rim_r * libm::sin (a), 0.0f * u::m),
            0.018f * u::m,
            6);
        }
        dl.end ();
        return r.create_mesh (dl);
      }

      // Heavy off-road forestry tyre with tread lugs and red steel dish rim.
      render::MeshPtr bake_wheel (render::Renderer& r) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.begin (render::Prim::Triangles);
        const meters_t radius = mov::fire_truck_rig.wheel_radius;
        constexpr meters_t half_w = 0.18f * u::m;
        // Rubber tyre carcass.
        dl.color (DisplayColor (0.10f, 0.105f, 0.11f));
        dl.material (0.02f, 0.88f, 0.0f);
        add_cylinder (dl, local (-half_w, 0.0f * u::m, 0.0f * u::m),
                      local (half_w, 0.0f * u::m, 0.0f * u::m),
                      radius - 0.02f * u::m, 20);
        // Sculpted off-road tread lugs around the tyre circumference.
        constexpr int lugs = 16;
        for (int i = 0; i < lugs; ++i) {
          const radians_t a = (PI2 * i / lugs) * u::rad;
          const meters_t cy = (radius - 0.025f * u::m) * libm::sin (a);
          const meters_t cz = (radius - 0.025f * u::m) * libm::cos (a);
          add_cylinder (dl, local (-half_w * 0.92f, cy, cz),
                        local (half_w * 0.92f, cy, cz), 0.032f * u::m, 6);
        }
        // Fire-engine red steel wheel rim.
        set_red_paint (dl);
        add_cylinder (dl, local (-half_w - 0.01f * u::m, 0.0f * u::m, 0.0f * u::m),
                      local (half_w + 0.01f * u::m, 0.0f * u::m, 0.0f * u::m),
                      0.27f * u::m, 16);
        // Chrome hub cap & lug ring.
        set_chrome (dl);
        add_cylinder (dl, local (-half_w - 0.025f * u::m, 0.0f * u::m, 0.0f * u::m),
                      local (half_w + 0.025f * u::m, 0.0f * u::m, 0.0f * u::m),
                      0.12f * u::m, 12);
        dl.end ();
        return r.create_mesh (dl);
      }

      render::MeshPtr bake_cannon_turret (render::Renderer& r) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.begin (render::Prim::Triangles);
        set_red_paint (dl);
        add_cylinder (dl, local (0.0f * u::m, 0.0f * u::m, 0.0f * u::m),
                      local (0.0f * u::m, 0.16f * u::m, 0.0f * u::m),
                      0.11f * u::m, 12);
        // Twin swivel fork cheeks holding the barrel trunnions.
        for (const meters_t sx : { -0.10f * u::m, 0.10f * u::m })
          add_box (dl, sx, 0.20f * u::m, 0.0f * u::m, 0.03f * u::m,
                   0.11f * u::m, 0.08f * u::m);
        set_brass (dl);
        add_cylinder (
          dl,
          local (-0.15f * u::m, barrel_pivot_rise, 0.0f * u::m),
          local (0.15f * u::m, barrel_pivot_rise, 0.0f * u::m),
          0.045f * u::m,
          10);
        dl.end ();
        return r.create_mesh (dl);
      }

      render::MeshPtr bake_cannon_barrel (render::Renderer& r) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.begin (render::Prim::Triangles);
        // Red main manifold breech.
        set_red_paint (dl);
        add_cylinder (dl, local (0.0f * u::m, 0.0f * u::m, -0.18f * u::m),
                      local (0.0f * u::m, 0.0f * u::m, 0.36f * u::m),
                      0.078f * u::m, 12);
        // Tapered chrome/brass flow barrel.
        set_chrome (dl);
        add_taper (dl, local (0.0f * u::m, 0.0f * u::m, 0.36f * u::m),
                   local (0.0f * u::m, 0.0f * u::m, barrel_length - 0.12f * u::m),
                   0.068f * u::m, 0.044f * u::m, 12);
        // Brass ribbed nozzle head.
        set_brass (dl);
        add_cylinder (
          dl,
          local (0.0f * u::m, 0.0f * u::m, barrel_length - 0.12f * u::m),
          local (0.0f * u::m, 0.0f * u::m, barrel_length),
          0.056f * u::m,
          12);
        dl.end ();
        return r.create_mesh (dl);
      }

      Mat4 truck_frame (const CarPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
               Mat4::scaling (Vec3 (1, 1, 1) *
                              pose.scale.numerical_value_in (one));
      }

      Mat4 cannon_barrel_frame (const CarPose& pose,
                                const FireTruckEquip& equip) {
        return truck_frame (pose) *
               Mat4::translation (Vec3 (0.0f,
                                        meters_value (cannon_base_y),
                                        meters_value (cannon_base_z))) *
               Mat4::rotation (-equip.cannon_yaw, Vec3 (0, 1, 0)) *
               Mat4::translation (
                 Vec3 (0.0f, meters_value (barrel_pivot_rise), 0.0f)) *
               Mat4::rotation (
                 -radians_t (equip.cannon_pitch.numerical_value_in (u::rad) *
                             u::rad),
                 Vec3 (1, 0, 0));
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
        if (dist < 0.01f * u::m)
          return;
        const Vec3 look =
          displacement_value (to_cam) * (1.0f / meters_value (dist));
        Vec3 right = cross (Vec3 (0, 1, 0), look);
        if (length2 (right) < 1e-4f)
          right = Vec3 (1, 0, 0);
        else
          right = normalized (right);
        const Vec3 up = cross (look, right);
        const Vec3 r_vec = right * meters_value (radius);
        const Vec3 u_vec = up * meters_value (radius);
        const Vec3 c = position_value (center);
        dl.color (color, alpha);
        dl.uv (0.0f, 0.0f);
        dl.vertex (c - r_vec - u_vec);
        dl.uv (1.0f, 0.0f);
        dl.vertex (c + r_vec - u_vec);
        dl.uv (1.0f, 1.0f);
        dl.vertex (c + r_vec + u_vec);
        dl.uv (0.0f, 1.0f);
        dl.vertex (c - r_vec + u_vec);
      }
    }
  }

  NozzlePose fire_truck_nozzle_pose (const CarPose& pose,
                                     const FireTruckEquip& equip) {
    using namespace fire_truck_parts;
    const Mat4 barrel = cannon_barrel_frame (pose, equip);
    const Vec3 tip =
      barrel.transform_point (Vec3 (0.0f, 0.0f, meters_value (barrel_length)));
    const Vec3 dir = normalized (barrel.transform_vector (Vec3 (0.0f, 0.0f, 1.0f)));
    return {
      .origin = position (tip),
      .direction = unit_direction (dir),
    };
  }

  void render_fire_truck (const FleetScene& scene,
                          const CarPose& pose,
                          const Riders& who,
                          const FireTruckEquip& equip,
                          std::uint64_t base) {
    using namespace fire_truck_parts;
    auto& r = scene.r;
    const meters_t tx = mov::fire_truck_rig.front_track;
    const meters_t ax = mov::fire_truck_rig.axle;
    static const CarModel model {
      .steering_ratio = 3.8f * scale_factor[one],
      .steering_hub = local (0.52f * u::m, 1.32f * u::m, 2.22f * u::m),
      .steering_column = local (0.52f * u::m, 1.06f * u::m, 2.46f * u::m),
      .grip_left = local (0.74f * u::m, 1.36f * u::m, 2.18f * u::m),
      .grip_right = local (0.30f * u::m, 1.36f * u::m, 2.18f * u::m),
      .seat_driver = local (0.52f * u::m, 0.92f * u::m, 1.85f * u::m),
      .seat_passenger = local (-0.52f * u::m, 0.92f * u::m, 1.85f * u::m),
      .pedal_left = local (0.64f * u::m, 0.64f * u::m, 2.38f * u::m),
      .pedal_right = local (0.40f * u::m, 0.64f * u::m, 2.38f * u::m),
      .footrest_left = local (-0.40f * u::m, 0.64f * u::m, 2.36f * u::m),
      .footrest_right = local (-0.64f * u::m, 0.64f * u::m, 2.36f * u::m),
      .wheels = { local (tx, 0.0f * u::m, ax),
                  local (-tx, 0.0f * u::m, ax),
                  local (tx, 0.0f * u::m, -ax),
                  local (-tx, 0.0f * u::m, -ax) },
      .lean = -0.06f * u::rad,
      .sole_tilt = 0.42f * grade[one],
      .knee_ahead = 0.58f * scale_factor[one],
      .knee_out = 0.14f * scale_factor[one],
    };
    static const CarMeshes meshes {
      .body = { { bake_body (r) } },
      .steering_wheel = bake_steering_wheel (r),
      .wheel = bake_wheel (r),
      .glass = { { bake_glass (r) } },
    };
    static const render::MeshPtr turret = bake_cannon_turret (r);
    static const render::MeshPtr barrel = bake_cannon_barrel (r);

    const JeepRiders riders {
      .driver = who.driver.has_value (),
      .passenger = who.passenger.has_value (),
      .driver_outfit = who.driver.value_or (Outfit::blue_jacket),
      .passenger_outfit = who.passenger.value_or (Outfit::blue_jacket),
    };
    render_car (r, scene.dl, pose, riders, base, model, meshes);

    const Mat4 turret_xform =
      truck_frame (pose) *
      Mat4::translation (Vec3 (0.0f,
                               meters_value (cannon_base_y),
                               meters_value (cannon_base_z))) *
      Mat4::rotation (-equip.cannon_yaw, Vec3 (0, 1, 0));
    const Mat4 barrel_xform = cannon_barrel_frame (pose, equip);
    r.draw_mesh (*turret, turret_xform, base + 20);
    r.draw_mesh (*barrel, barrel_xform, base + 21);
  }

  void render_fire_truck_beacons (render::Renderer& renderer,
                                  const CarPose& pose,
                                  const FireTruckEquip& equip,
                                  const position_t& camera,
                                  seconds_t time) {
    using namespace fire_truck_parts;
    if (!equip.lights_on)
      return;
    // Swedish double-flash alternating LED strobe pattern (left then right).
    const auto strobe = [] (proportion_t phase) {
      const proportion_t p =
        (phase.numerical_value_in (one) -
         std::floor (phase.numerical_value_in (one))) *
        proportion[one];
      const bool hit = (p < 0.08f * proportion[one]) ||
                       (p > 0.14f * proportion[one] &&
                        p < 0.22f * proportion[one]);
      return (hit ? 1.0f : 0.12f) * proportion[one];
    };
    const proportion_t left_k =
      strobe ((seconds_value (time) * 1.45f) * proportion[one]);
    const proportion_t right_k =
      strobe ((seconds_value (time) * 1.45f + 0.5f) * proportion[one]);

    static const render::TexturePtr disc = make_soft_disc_texture (renderer);
    static render::DrawList dl;
    dl.clear ();
    render::DrawState glow;
    glow.blend = true;
    glow.additive = true;
    glow.depth_write = false;
    glow.cull = false;
    dl.state (glow);
    dl.lit (false);
    dl.fogged (true);
    dl.set_texture (disc.get ());
    dl.begin (render::Prim::Quads);

    const Mat4 frame = truck_frame (pose);
    const position_t left_lamp =
      position (frame.transform_point (Vec3 (0.68f, 2.48f, 1.92f)));
    const position_t right_lamp =
      position (frame.transform_point (Vec3 (-0.68f, 2.48f, 1.92f)));

    const auto draw_strobe = [&] (const position_t& at, proportion_t k) {
      emit_halo (dl, camera, at,
                 (0.34f + 0.28f * k.numerical_value_in (one)) * u::m,
                 DisplayColor (0.65f, 0.88f, 1.0f), 0.85f * k);
      emit_halo (dl, camera, at,
                 (1.25f + 1.15f * k.numerical_value_in (one)) * u::m,
                 DisplayColor (0.10f, 0.42f, 1.0f), 0.42f * k);
    };
    draw_strobe (left_lamp, left_k);
    draw_strobe (right_lamp, right_k);

    // Warm subtle headlight glints on the front corners.
    for (const meters_t sx : { -0.92f * u::m, 0.92f * u::m }) {
      const position_t head = position (
        frame.transform_point (Vec3 (meters_value (sx), 0.74f, 2.97f)));
      emit_halo (dl, camera, head, 0.45f * u::m,
                 DisplayColor (1.0f, 0.95f, 0.78f), 0.28f * proportion[one]);
    }

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3100);
  }
}
