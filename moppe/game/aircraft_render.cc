// Procedural PBR renderers for the brick-built LEGO X-Wing Starfighter,
// bush propeller plane, and Flying Saucer UFO.
#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace aircraft_parts {
      using namespace mesh_primitives;
      // Emits a glossy LEGO brick box plus a regular grid of raised circular
      // LEGO studs on its top face!
      void emit_lego_brick (render::DrawList& dl,
                            meters_t x0,
                            meters_t y0,
                            meters_t z0,
                            meters_t x1,
                            meters_t y1,
                            meters_t z1,
                            DisplayColor color,
                            meters_t stud_pitch = 0.24f * u::m,
                            bool studs = true) {
        emit_box (dl, x0, y0, z0, x1, y1, z1, color);
        if (!studs)
          return;
        const meters_t stud_r = stud_pitch * 0.30f;
        const meters_t stud_h = stud_pitch * 0.22f;
        const meters_t wx = x1 - x0;
        const meters_t wz = z1 - z0;
        const int nx =
          std::max (1,
                    static_cast<int> (std::floor (meters_value (wx) /
                                                  meters_value (stud_pitch))));
        const int nz =
          std::max (1,
                    static_cast<int> (std::floor (meters_value (wz) /
                                                  meters_value (stud_pitch))));
        const meters_t sx0 = 0.5f * (x0 + x1) - 0.5f * (nx - 1) * stud_pitch;
        const meters_t sz0 = 0.5f * (z0 + z1) - 0.5f * (nz - 1) * stud_pitch;
        for (int ix = 0; ix < nx; ++ix)
          for (int iz = 0; iz < nz; ++iz)
            emit_cyl_y (dl,
                        sx0 + static_cast<float> (ix) * stud_pitch,
                        sz0 + static_cast<float> (iz) * stud_pitch,
                        y1,
                        y1 + stud_h,
                        stud_r,
                        stud_r,
                        6,
                        color);
      }

      // ------------------------------------------------------------------
      // 3. BRICK-BUILT LEGO X-WING STARFIGHTER
      // ------------------------------------------------------------------
      struct XWingMeshes {
        render::MeshPtr hull;
        render::MeshPtr wing_left;
        render::MeshPtr wing_right;
      };

      XWingMeshes bake_x_wing (render::Renderer& r) {
        const DisplayColor lego_white (0.94f, 0.94f, 0.92f);
        const DisplayColor lego_red (0.80f, 0.11f, 0.10f);
        const DisplayColor lego_lgrey (0.66f, 0.68f, 0.70f);
        const DisplayColor lego_dgrey (0.30f, 0.32f, 0.35f);
        const DisplayColor lego_yellow (0.95f, 0.77f, 0.10f);
        const DisplayColor lego_blue (0.10f, 0.34f, 0.78f);
        const DisplayColor lego_black (0.12f, 0.12f, 0.14f);
        const DisplayColor canopy_glass (0.16f, 0.24f, 0.30f);

        render::DrawState solid;
        solid.cull = false;

        render::DrawList hull;
        hull.state (solid);
        hull.lit (true);
        hull.fogged (true);
        hull.material (0.04f, 0.20f, 0.58f);

        // Rear fuselage brick core
        emit_lego_brick (hull,
                         -0.78f * u::m,
                         0.68f * u::m,
                         -2.55f * u::m,
                         0.78f * u::m,
                         1.56f * u::m,
                         0.45f * u::m,
                         lego_white,
                         0.26f * u::m);
        emit_lego_brick (hull,
                         -0.82f * u::m,
                         0.92f * u::m,
                         -2.40f * u::m,
                         0.82f * u::m,
                         1.24f * u::m,
                         0.20f * u::m,
                         lego_red,
                         0.26f * u::m,
                         false);
        emit_lego_brick (hull,
                         -0.62f * u::m,
                         1.56f * u::m,
                         -2.35f * u::m,
                         0.62f * u::m,
                         1.80f * u::m,
                         -1.25f * u::m,
                         lego_lgrey,
                         0.26f * u::m);
        emit_lego_brick (hull,
                         -0.68f * u::m,
                         0.74f * u::m,
                         -2.72f * u::m,
                         0.68f * u::m,
                         1.50f * u::m,
                         -2.52f * u::m,
                         lego_dgrey,
                         0.26f * u::m,
                         false);

        // Stepped tapering LEGO brick nose cone (+Z forward!)
        emit_lego_brick (hull,
                         -0.66f * u::m,
                         0.74f * u::m,
                         0.45f * u::m,
                         0.66f * u::m,
                         1.48f * u::m,
                         1.75f * u::m,
                         lego_white,
                         0.26f * u::m);
        emit_lego_brick (hull,
                         -0.52f * u::m,
                         0.78f * u::m,
                         1.75f * u::m,
                         0.52f * u::m,
                         1.40f * u::m,
                         3.05f * u::m,
                         lego_white,
                         0.26f * u::m);
        emit_lego_brick (hull,
                         -0.36f * u::m,
                         0.82f * u::m,
                         3.05f * u::m,
                         0.36f * u::m,
                         1.32f * u::m,
                         4.15f * u::m,
                         lego_white,
                         0.24f * u::m);
        emit_lego_brick (hull,
                         -0.24f * u::m,
                         0.86f * u::m,
                         4.15f * u::m,
                         0.24f * u::m,
                         1.24f * u::m,
                         4.78f * u::m,
                         lego_lgrey,
                         0.24f * u::m);
        emit_lego_brick (hull,
                         -0.56f * u::m,
                         1.00f * u::m,
                         1.85f * u::m,
                         0.56f * u::m,
                         1.18f * u::m,
                         2.95f * u::m,
                         lego_red,
                         0.26f * u::m,
                         false);
        emit_lego_brick (hull,
                         -0.40f * u::m,
                         0.98f * u::m,
                         3.15f * u::m,
                         0.40f * u::m,
                         1.14f * u::m,
                         3.90f * u::m,
                         lego_red,
                         0.24f * u::m,
                         false);
        emit_lego_brick (hull,
                         -0.70f * u::m,
                         0.86f * u::m,
                         0.85f * u::m,
                         -0.62f * u::m,
                         1.08f * u::m,
                         1.42f * u::m,
                         lego_yellow,
                         0.24f * u::m,
                         false);
        emit_lego_brick (hull,
                         0.62f * u::m,
                         0.86f * u::m,
                         0.85f * u::m,
                         0.70f * u::m,
                         1.08f * u::m,
                         1.42f * u::m,
                         lego_yellow,
                         0.24f * u::m,
                         false);

        // Dark-smoke LEGO cockpit canopy + frame bars + pilot helmet
        hull.material (0.08f, 0.10f, 0.80f);
        emit_box (hull,
                  -0.52f * u::m,
                  1.46f * u::m,
                  -0.48f * u::m,
                  0.52f * u::m,
                  2.02f * u::m,
                  0.92f * u::m,
                  canopy_glass);
        emit_box (hull,
                  -0.42f * u::m,
                  1.44f * u::m,
                  0.92f * u::m,
                  0.42f * u::m,
                  1.82f * u::m,
                  1.62f * u::m,
                  canopy_glass);
        hull.material (0.04f, 0.20f, 0.58f);
        emit_box (hull,
                  -0.54f * u::m,
                  1.98f * u::m,
                  -0.46f * u::m,
                  0.54f * u::m,
                  2.08f * u::m,
                  0.88f * u::m,
                  lego_lgrey);
        emit_box (hull,
                  -0.54f * u::m,
                  1.46f * u::m,
                  0.82f * u::m,
                  0.54f * u::m,
                  2.04f * u::m,
                  0.94f * u::m,
                  lego_lgrey);
        emit_cyl_y (hull,
                    m0,
                    0.25f * u::m,
                    1.54f * u::m,
                    1.90f * u::m,
                    0.22f * u::m,
                    0.20f * u::m,
                    8,
                    DisplayColor (0.94f, 0.42f, 0.08f));

        // Brick-built R2 Astromech Droid behind the canopy!
        emit_cyl_y (hull,
                    m0,
                    -0.88f * u::m,
                    1.50f * u::m,
                    1.92f * u::m,
                    0.30f * u::m,
                    0.30f * u::m,
                    10,
                    lego_white);
        emit_cyl_y (hull,
                    m0,
                    -0.88f * u::m,
                    1.92f * u::m,
                    2.16f * u::m,
                    0.30f * u::m,
                    0.22f * u::m,
                    10,
                    lego_lgrey);
        emit_box (hull,
                  -0.14f * u::m,
                  1.96f * u::m,
                  -0.66f * u::m,
                  0.14f * u::m,
                  2.12f * u::m,
                  -0.56f * u::m,
                  lego_blue);
        emit_box (hull,
                  -0.05f * u::m,
                  2.00f * u::m,
                  -0.61f * u::m,
                  0.05f * u::m,
                  2.08f * u::m,
                  -0.54f * u::m,
                  lego_black);
        emit_box (hull,
                  -0.26f * u::m,
                  1.96f * u::m,
                  -1.04f * u::m,
                  0.26f * u::m,
                  2.08f * u::m,
                  -0.72f * u::m,
                  lego_blue);

        // Chunky LEGO landing skids underneath so it sits cleanly at y = 0!
        emit_lego_brick (hull,
                         -0.34f * u::m,
                         m0,
                         1.75f * u::m,
                         0.34f * u::m,
                         0.14f * u::m,
                         2.65f * u::m,
                         lego_dgrey,
                         0.24f * u::m,
                         false);
        emit_box (hull,
                  -0.12f * u::m,
                  0.14f * u::m,
                  2.05f * u::m,
                  0.12f * u::m,
                  0.78f * u::m,
                  2.35f * u::m,
                  lego_lgrey);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 0.78f * u::m;
          const meters_t st = static_cast<float> (side) * 0.74f * u::m;
          emit_lego_brick (hull,
                           sx - 0.22f * u::m,
                           m0,
                           -1.95f * u::m,
                           sx + 0.22f * u::m,
                           0.14f * u::m,
                           -0.95f * u::m,
                           lego_dgrey,
                           0.24f * u::m,
                           false);
          emit_box (hull,
                    st - 0.10f * u::m,
                    0.14f * u::m,
                    -1.62f * u::m,
                    st + 0.10f * u::m,
                    0.72f * u::m,
                    -1.32f * u::m,
                    lego_lgrey);
        }
        hull.state (render::DrawState ());

        const auto bake_wing = [&] (int side) {
          render::DrawList w;
          w.state (solid);
          w.lit (true);
          w.fogged (true);
          w.material (0.04f, 0.20f, 0.58f);

          const meters_t x_a = side > 0 ? m0 : -3.45f * u::m;
          const meters_t x_b = side > 0 ? 3.45f * u::m : m0;
          emit_lego_brick (w,
                           x_a,
                           -0.09f * u::m,
                           -1.25f * u::m,
                           x_b,
                           0.09f * u::m,
                           0.35f * u::m,
                           lego_white,
                           0.28f * u::m);
          const meters_t rx_a = side > 0 ? m0 : -2.65f * u::m;
          const meters_t rx_b = side > 0 ? 2.65f * u::m : m0;
          emit_lego_brick (w,
                           rx_a,
                           -0.08f * u::m,
                           -1.65f * u::m,
                           rx_b,
                           0.08f * u::m,
                           -1.25f * u::m,
                           lego_lgrey,
                           0.28f * u::m);
          const meters_t sx_a = side > 0 ? 1.55f * u::m : -2.35f * u::m;
          const meters_t sx_b = side > 0 ? 2.35f * u::m : -1.55f * u::m;
          emit_lego_brick (w,
                           sx_a,
                           -0.095f * u::m,
                           -1.18f * u::m,
                           sx_b,
                           0.105f * u::m,
                           0.28f * u::m,
                           lego_red,
                           0.26f * u::m);

          const meters_t ex = static_cast<float> (side) * 0.52f * u::m;
          w.material (0.28f, 0.28f, 0.40f);
          emit_cyl_z (w,
                      ex,
                      0.06f * u::m,
                      -1.88f * u::m,
                      0.55f * u::m,
                      0.29f * u::m,
                      0.31f * u::m,
                      10,
                      lego_lgrey,
                      lego_dgrey);
          emit_cyl_z (w,
                      ex,
                      0.06f * u::m,
                      0.48f * u::m,
                      0.64f * u::m,
                      0.25f * u::m,
                      0.25f * u::m,
                      10,
                      lego_dgrey,
                      lego_black);
          emit_cyl_z (w,
                      ex,
                      0.06f * u::m,
                      -2.18f * u::m,
                      -1.85f * u::m,
                      0.22f * u::m,
                      0.26f * u::m,
                      10,
                      lego_dgrey,
                      lego_red);

          // Fluted engine jacket and crossed intake splitter, built
          // into the moving foil in the same frame as the nacelle.
          for (int rib = 0; rib < 4; ++rib) {
            const meters_t z = (-1.70f + 0.19f * rib) * u::m;
            emit_cyl_z (w,
                        ex,
                        0.06f * u::m,
                        z,
                        z + 0.07f * u::m,
                        0.32f * u::m,
                        0.32f * u::m,
                        12,
                        lego_dgrey,
                        lego_dgrey);
          }
          for (int bar = 0; bar < 2; ++bar) {
            w.push ();
            w.translate (meters_value (ex), 0.06f, 0.65f);
            w.rotate ((bar ? 0.78f : -0.78f) * u::rad, axis_z);
            w.scale (0.49f, 0.045f, 0.045f);
            w.color (lego_lgrey);
            w.cube (1.0f);
            w.pop ();
          }

          const meters_t cx = static_cast<float> (side) * 3.48f * u::m;
          emit_lego_brick (w,
                           cx - 0.14f * u::m,
                           -0.14f * u::m,
                           -0.95f * u::m,
                           cx + 0.14f * u::m,
                           0.14f * u::m,
                           0.45f * u::m,
                           lego_lgrey,
                           0.24f * u::m,
                           false);
          emit_cyl_z (w,
                      cx,
                      m0,
                      0.42f * u::m,
                      2.35f * u::m,
                      0.065f * u::m,
                      0.055f * u::m,
                      8,
                      lego_lgrey,
                      lego_dgrey);
          emit_cyl_z (w,
                      cx,
                      m0,
                      2.25f * u::m,
                      2.68f * u::m,
                      0.095f * u::m,
                      0.045f * u::m,
                      6,
                      lego_dgrey,
                      lego_red);
          w.state (render::DrawState ());
          return r.create_mesh (w);
        };

        return {
          .hull = r.create_mesh (hull),
          .wing_left = bake_wing (1),
          .wing_right = bake_wing (-1),
        };
      }

      // ------------------------------------------------------------------
      // 4. SCANDINAVIAN PROPELLER BUSH PLANE (Flygplan)
      // ------------------------------------------------------------------
      struct PlaneMeshes {
        render::MeshPtr body;
        render::MeshPtr propeller;
      };

      PlaneMeshes bake_plane (render::Renderer& r) {
        const DisplayColor body_white (0.95f, 0.94f, 0.91f);
        const DisplayColor nordic_red (0.82f, 0.14f, 0.12f);
        const DisplayColor sunny_yellow (0.96f, 0.78f, 0.12f);
        const DisplayColor cowling_dark (0.17f, 0.18f, 0.21f);
        const DisplayColor glass_tint (0.14f, 0.24f, 0.32f);
        const DisplayColor tire_black (0.11f, 0.11f, 0.12f);
        const DisplayColor rim_silver (0.80f, 0.82f, 0.85f);
        const DisplayColor nav_red (0.95f, 0.16f, 0.12f);
        const DisplayColor nav_green (0.18f, 0.90f, 0.36f);
        const DisplayColor lamp_warm (0.99f, 0.95f, 0.80f);
        const DisplayColor pilot_orange (0.94f, 0.44f, 0.08f);

        render::DrawState solid;
        solid.cull = false;

        render::DrawList dl;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.14f, 0.28f, 0.48f);

        // Sleek cabin fuselage (+Z forward, sitting cleanly on tundra wheels
        // touching y = 0).
        emit_box (dl,
                  -0.66f * u::m,
                  0.82f * u::m,
                  -0.75f * u::m,
                  0.66f * u::m,
                  1.88f * u::m,
                  1.42f * u::m,
                  body_white);
        // Red lower belly + crisp racing cheatline along fuselage sides!
        emit_box (dl,
                  -0.68f * u::m,
                  0.76f * u::m,
                  -0.78f * u::m,
                  0.68f * u::m,
                  1.16f * u::m,
                  1.44f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.69f * u::m,
                  1.16f * u::m,
                  -0.76f * u::m,
                  0.69f * u::m,
                  1.24f * u::m,
                  1.44f * u::m,
                  sunny_yellow);

        // Tapered forward engine nose cowling (+Z) with dark intake grille
        // and landing headlight!
        emit_box (dl,
                  -0.54f * u::m,
                  0.84f * u::m,
                  1.42f * u::m,
                  0.54f * u::m,
                  1.62f * u::m,
                  2.45f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.46f * u::m,
                  0.92f * u::m,
                  2.45f * u::m,
                  0.46f * u::m,
                  1.54f * u::m,
                  2.92f * u::m,
                  sunny_yellow);
        emit_box (dl,
                  -0.36f * u::m,
                  0.96f * u::m,
                  2.90f * u::m,
                  0.36f * u::m,
                  1.22f * u::m,
                  2.98f * u::m,
                  cowling_dark);
        // Bright warm landing lamp under the nose cowling
        emit_cyl_z (dl,
                    m0,
                    0.88f * u::m,
                    2.46f * u::m,
                    2.68f * u::m,
                    0.11f * u::m,
                    0.11f * u::m,
                    8,
                    cowling_dark,
                    lamp_warm);

        // Tapered rear tailcone fuselage (-Z)
        emit_box (dl,
                  -0.52f * u::m,
                  0.86f * u::m,
                  -2.15f * u::m,
                  0.52f * u::m,
                  1.66f * u::m,
                  -0.75f * u::m,
                  body_white);
        emit_box (dl,
                  -0.54f * u::m,
                  0.86f * u::m,
                  -2.15f * u::m,
                  0.54f * u::m,
                  1.16f * u::m,
                  -0.75f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.34f * u::m,
                  0.94f * u::m,
                  -3.55f * u::m,
                  0.34f * u::m,
                  1.46f * u::m,
                  -2.15f * u::m,
                  body_white);
        emit_box (dl,
                  -0.36f * u::m,
                  0.94f * u::m,
                  -3.55f * u::m,
                  0.36f * u::m,
                  1.14f * u::m,
                  -2.15f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.18f * u::m,
                  1.02f * u::m,
                  -4.25f * u::m,
                  0.18f * u::m,
                  1.34f * u::m,
                  -3.55f * u::m,
                  nordic_red);

        // Panoramic tinted cockpit windshield + side windows + pilot inside!
        dl.material (0.08f, 0.12f, 0.78f);
        emit_box (dl,
                  -0.58f * u::m,
                  1.34f * u::m,
                  1.38f * u::m,
                  0.58f * u::m,
                  1.82f * u::m,
                  1.52f * u::m,
                  glass_tint);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 0.65f * u::m;
          emit_box (dl,
                    sx - 0.03f * u::m,
                    1.34f * u::m,
                    -0.35f * u::m,
                    sx + 0.03f * u::m,
                    1.80f * u::m,
                    1.20f * u::m,
                    glass_tint);
        }
        // Pilot helmet visible inside the front cabin!
        dl.material (0.14f, 0.28f, 0.48f);
        emit_cyl_y (dl,
                    m0,
                    0.55f * u::m,
                    1.42f * u::m,
                    1.74f * u::m,
                    0.18f * u::m,
                    0.17f * u::m,
                    8,
                    pilot_orange);

        // The wing thickens behind the leading edge and tapers to a
        // narrow trailing edge. The painted bands share section vertices.
        const auto airfoil = [] (meters_t x) {
          const scale_factor_t tip =
            quantity_cast<scale_factor> (abs (x) / (4.92f * u::m));
          const meters_t y =
            (1.94f + 0.035f * tip.numerical_value_in (one)) * u::m;
          const meters_t chord =
            (1.0f - 0.21f * tip.numerical_value_in (one)) * u::m;
          return std::array {
            panel_point (x, y, 0.50f * u::m + 0.86f * chord),
            panel_point (x, y - 0.055f * chord, 0.50f * u::m + 0.68f * chord),
            panel_point (x, y - 0.085f * chord, 0.50f * u::m + 0.25f * chord),
            panel_point (x, y - 0.045f * chord, 0.50f * u::m - 0.90f * chord),
            panel_point (x, y + 0.045f * chord, 0.50f * u::m - 0.50f * chord),
            panel_point (x, y + 0.12f * chord, 0.50f * u::m + 0.27f * chord),
            panel_point (x, y + 0.07f * chord, 0.50f * u::m + 0.72f * chord)
          };
        };
        section_mesh (
          dl, airfoil (-3.30f * u::m), airfoil (3.30f * u::m), body_white);
        for (const int side : { -1, 1 }) {
          const auto band = [&] (meters_t a, meters_t b, DisplayColor paint) {
            section_mesh (dl,
                          airfoil (std::min (side * a, side * b)),
                          airfoil (std::max (side * a, side * b)),
                          paint);
          };
          band (3.30f * u::m, 3.70f * u::m, sunny_yellow);
          band (3.70f * u::m, 4.92f * u::m, nordic_red);
          // Wingtip navigation light pod (+X port = red, -X starboard = green)
          const meters_t tx = static_cast<float> (side) * 4.96f * u::m;
          emit_box (dl,
                    tx - 0.08f * u::m,
                    1.88f * u::m,
                    0.55f * u::m,
                    tx + 0.08f * u::m,
                    2.02f * u::m,
                    0.95f * u::m,
                    side > 0 ? nav_red : nav_green);

          // Angled wing V-strut bracing each high wing down to the lower
          // fuselage!
          dl.material (0.35f, 0.36f, 0.25f);
          dl.color (cowling_dark);
          dl.begin (render::Prim::Quads);
          const meters_t s_top = static_cast<float> (side) * 2.45f * u::m;
          const meters_t s_bot = static_cast<float> (side) * 0.64f * u::m;
          emit_normal (dl, axis_z);
          emit_vertex (dl, s_bot, 0.84f * u::m, 0.38f * u::m);
          emit_vertex (dl, s_top, 1.84f * u::m, 0.38f * u::m);
          emit_vertex (dl, s_top, 1.84f * u::m, 0.52f * u::m);
          emit_vertex (dl, s_bot, 0.84f * u::m, 0.52f * u::m);
          dl.end ();
          dl.material (0.14f, 0.28f, 0.48f);
        }

        // Classic swept vertical tailfin + horizontal stabilizer + rudder!
        emit_box (dl,
                  -1.78f * u::m,
                  1.22f * u::m,
                  -4.22f * u::m,
                  1.78f * u::m,
                  1.34f * u::m,
                  -3.36f * u::m,
                  body_white);
        emit_box (dl,
                  -1.80f * u::m,
                  1.21f * u::m,
                  -4.24f * u::m,
                  -1.30f * u::m,
                  1.35f * u::m,
                  -3.36f * u::m,
                  nordic_red);
        emit_box (dl,
                  1.30f * u::m,
                  1.21f * u::m,
                  -4.24f * u::m,
                  1.80f * u::m,
                  1.35f * u::m,
                  -3.36f * u::m,
                  nordic_red);
        // Vertical fin
        emit_box (dl,
                  -0.08f * u::m,
                  1.34f * u::m,
                  -4.28f * u::m,
                  0.08f * u::m,
                  2.68f * u::m,
                  -3.32f * u::m,
                  nordic_red);
        emit_box (dl,
                  -0.09f * u::m,
                  2.12f * u::m,
                  -4.29f * u::m,
                  0.09f * u::m,
                  2.32f * u::m,
                  -3.34f * u::m,
                  sunny_yellow);
        emit_box (dl,
                  -0.09f * u::m,
                  1.86f * u::m,
                  -4.29f * u::m,
                  0.09f * u::m,
                  2.12f * u::m,
                  -3.34f * u::m,
                  body_white);

        // Chunky bush-plane landing gear: two wide-stance struts + big black
        // tundra tires (touching y = 0) + steerable tailwheel!
        dl.material (0.30f, 0.65f, 0.08f);
        for (const int side : { -1, 1 }) {
          const meters_t wx = static_cast<float> (side) * 1.18f * u::m;
          const meters_t sx_in = static_cast<float> (side) * 0.56f * u::m;
          // Gear leg strut
          emit_box (dl,
                    std::min (sx_in, wx) - 0.05f * u::m,
                    0.34f * u::m,
                    0.72f * u::m,
                    std::max (sx_in, wx) + 0.05f * u::m,
                    0.46f * u::m,
                    0.88f * u::m,
                    cowling_dark);
          emit_box (dl,
                    sx_in - 0.06f * u::m,
                    0.38f * u::m,
                    0.72f * u::m,
                    sx_in + 0.06f * u::m,
                    0.86f * u::m,
                    0.88f * u::m,
                    cowling_dark);
          // Big round black bush tundra tire centered at y = 0.36 m, r = 0.36 m
          const int sides = 12;
          const meters_t cy = 0.36f * u::m;
          const meters_t cz = 0.80f * u::m;
          const meters_t tr = 0.36f * u::m;
          const meters_t tw = 0.16f * u::m;
          dl.color (tire_black);
          dl.begin (render::Prim::Quads);
          for (int k = 0; k < sides; ++k) {
            const radians_t a0 = tau * (static_cast<float> (k) / sides);
            const radians_t a1 = tau * (static_cast<float> (k + 1) / sides);
            const direction_t n0 =
              unit_direction (Vec3 (0.0f, libm::cos (a0), libm::sin (a0)));
            emit_normal (dl, n0);
            emit_vertex (
              dl, wx - tw, cy + tr * libm::cos (a0), cz + tr * libm::sin (a0));
            emit_vertex (
              dl, wx + tw, cy + tr * libm::cos (a0), cz + tr * libm::sin (a0));
            emit_vertex (
              dl, wx + tw, cy + tr * libm::cos (a1), cz + tr * libm::sin (a1));
            emit_vertex (
              dl, wx - tw, cy + tr * libm::cos (a1), cz + tr * libm::sin (a1));
          }
          dl.end ();
          // Side tire sidewalls + silver wheel hubs
          for (const int face : { -1, 1 }) {
            const meters_t fx = wx + static_cast<float> (face) * tw;
            dl.color (tire_black);
            dl.begin (render::Prim::Triangles);
            emit_normal (dl, face > 0 ? axis_x : -axis_x);
            for (int k = 0; k < sides; ++k) {
              const radians_t a0 = tau * (static_cast<float> (k) / sides);
              const radians_t a1 = tau * (static_cast<float> (k + 1) / sides);
              emit_vertex (dl, fx, cy, cz);
              emit_vertex (
                dl, fx, cy + tr * libm::cos (a0), cz + tr * libm::sin (a0));
              emit_vertex (
                dl, fx, cy + tr * libm::cos (a1), cz + tr * libm::sin (a1));
            }
            dl.end ();
            const meters_t hx =
              wx + static_cast<float> (face) * (tw + 0.01f * u::m);
            dl.color (rim_silver);
            dl.begin (render::Prim::Triangles);
            emit_normal (dl, face > 0 ? axis_x : -axis_x);
            for (int k = 0; k < sides; ++k) {
              const radians_t a0 = tau * (static_cast<float> (k) / sides);
              const radians_t a1 = tau * (static_cast<float> (k + 1) / sides);
              emit_vertex (dl, hx, cy, cz);
              emit_vertex (dl,
                           hx,
                           cy + 0.17f * u::m * libm::cos (a0),
                           cz + 0.17f * u::m * libm::sin (a0));
              emit_vertex (dl,
                           hx,
                           cy + 0.17f * u::m * libm::cos (a1),
                           cz + 0.17f * u::m * libm::sin (a1));
            }
            dl.end ();
          }
        }
        // Tailwheel strut + small tailwheel at the back (-Z)
        emit_box (dl,
                  -0.05f * u::m,
                  0.16f * u::m,
                  -3.75f * u::m,
                  0.05f * u::m,
                  1.04f * u::m,
                  -3.62f * u::m,
                  cowling_dark);
        emit_box (dl,
                  -0.09f * u::m,
                  m0,
                  -3.84f * u::m,
                  0.09f * u::m,
                  0.24f * u::m,
                  -3.56f * u::m,
                  tire_black);
        dl.state (render::DrawState ());

        // Spinning 2-blade propeller + yellow nose spinner cone (pivoted at
        // `(0, 1.24, 2.94)`).
        render::DrawList prop;
        prop.state (solid);
        prop.lit (true);
        prop.fogged (true);
        prop.material (0.28f, 0.25f, 0.45f);
        emit_cyl_z (prop,
                    m0,
                    m0,
                    m0,
                    0.34f * u::m,
                    0.22f * u::m,
                    0.04f * u::m,
                    10,
                    sunny_yellow,
                    sunny_yellow);
        // Two long carbon-dark blades with bright yellow safety tips!
        emit_box (prop,
                  -0.11f * u::m,
                  -1.08f * u::m,
                  0.06f * u::m,
                  0.11f * u::m,
                  1.08f * u::m,
                  0.13f * u::m,
                  cowling_dark);
        emit_box (prop,
                  -0.115f * u::m,
                  0.86f * u::m,
                  0.055f * u::m,
                  0.115f * u::m,
                  1.10f * u::m,
                  0.135f * u::m,
                  sunny_yellow);
        emit_box (prop,
                  -0.115f * u::m,
                  -1.10f * u::m,
                  0.055f * u::m,
                  0.115f * u::m,
                  -0.86f * u::m,
                  0.135f * u::m,
                  sunny_yellow);
        prop.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .propeller = r.create_mesh (prop),
        };
      }

      // ------------------------------------------------------------------
      // 7. FLYING SAUCER UFO (with Cute Green Alien & Tractor Beam!)
      // ------------------------------------------------------------------
      struct UfoMeshes {
        render::MeshPtr hull;
        render::MeshPtr rim;
      };

      UfoMeshes bake_ufo (render::Renderer& r) {
        const DisplayColor silver_bright (0.78f, 0.82f, 0.88f);
        const DisplayColor silver_mid (0.52f, 0.56f, 0.64f);
        const DisplayColor hull_dark (0.20f, 0.23f, 0.30f);
        const DisplayColor dome_emerald (0.16f, 0.72f, 0.66f);
        const DisplayColor alien_green (0.28f, 0.92f, 0.22f);
        const DisplayColor alien_eye (0.04f, 0.05f, 0.07f);
        const DisplayColor neon_cyan (0.12f, 0.94f, 0.98f);
        const DisplayColor neon_magenta (0.96f, 0.20f, 0.88f);
        const DisplayColor neon_lime (0.48f, 0.98f, 0.16f);

        render::DrawState solid;
        solid.cull = false;
        render::DrawList hull;
        hull.state (solid);
        hull.lit (true);
        hull.fogged (true);

        // Three subtle landing pads touching y = 0 so it sits cleanly on land
        hull.material (0.45f, 0.40f, 0.25f);
        for (int leg = 0; leg < 3; ++leg) {
          const radians_t a = tau * (static_cast<float> (leg) / 3.0f);
          const meters_t lx = 1.85f * u::m * libm::cos (a);
          const meters_t lz = 1.85f * u::m * libm::sin (a);
          emit_cyl_y (hull,
                      lx,
                      lz,
                      m0,
                      0.14f * u::m,
                      0.32f * u::m,
                      0.26f * u::m,
                      8,
                      hull_dark);
          emit_cyl_y (hull,
                      lx,
                      lz,
                      0.14f * u::m,
                      0.68f * u::m,
                      0.11f * u::m,
                      0.14f * u::m,
                      8,
                      silver_mid);
        }

        // Underside glowing tractor-beam emitter ring!
        hull.material (0.72f, 0.20f, 0.55f);
        emit_cyl_y (hull,
                    m0,
                    m0,
                    0.50f * u::m,
                    0.66f * u::m,
                    0.95f * u::m,
                    1.25f * u::m,
                    16,
                    neon_cyan);
        // Shallow formed shell around a recessed equatorial belt.
        const auto deck = [&] (meters_t y0,
                               meters_t y1,
                               meters_t r0,
                               meters_t r1,
                               DisplayColor finish) {
          emit_cyl_y (hull, m0, m0, y0, y1, r0, r1, 48, finish);
        };
        deck (
          0.62f * u::m, 0.75f * u::m, 1.45f * u::m, 2.34f * u::m, silver_mid);
        deck (
          0.75f * u::m, 0.96f * u::m, 2.34f * u::m, 3.20f * u::m, silver_mid);
        deck (0.96f * u::m,
              1.02f * u::m,
              3.20f * u::m,
              3.34f * u::m,
              silver_bright);
        deck (
          1.02f * u::m, 1.15f * u::m, 3.26f * u::m, 3.26f * u::m, hull_dark);
        deck (1.15f * u::m,
              1.20f * u::m,
              3.34f * u::m,
              3.27f * u::m,
              silver_bright);
        deck (1.20f * u::m,
              1.44f * u::m,
              3.27f * u::m,
              2.62f * u::m,
              silver_bright);
        deck (1.44f * u::m,
              1.62f * u::m,
              2.62f * u::m,
              1.62f * u::m,
              silver_bright);

        // Cute bright-green alien pilot sitting in the cockpit + dome collar!
        hull.material (0.15f, 0.30f, 0.45f);
        emit_cyl_y (hull,
                    m0,
                    m0,
                    1.60f * u::m,
                    1.74f * u::m,
                    1.54f * u::m,
                    1.48f * u::m,
                    16,
                    hull_dark);
        // Alien torso, big green head, two glossy black eyes, and twin antennas
        emit_cyl_y (hull,
                    m0,
                    0.10f * u::m,
                    1.68f * u::m,
                    2.05f * u::m,
                    0.28f * u::m,
                    0.22f * u::m,
                    10,
                    alien_green);
        emit_cyl_y (hull,
                    m0,
                    0.12f * u::m,
                    2.02f * u::m,
                    2.46f * u::m,
                    0.24f * u::m,
                    0.34f * u::m,
                    10,
                    alien_green);
        for (const int side : { -1, 1 }) {
          const meters_t ex = static_cast<float> (side) * 0.14f * u::m;
          emit_box (hull,
                    ex - 0.065f * u::m,
                    2.18f * u::m,
                    0.36f * u::m,
                    ex + 0.065f * u::m,
                    2.34f * u::m,
                    0.46f * u::m,
                    alien_eye);
          emit_cyl_y (hull,
                      ex,
                      0.12f * u::m,
                      2.44f * u::m,
                      2.66f * u::m,
                      0.025f * u::m,
                      0.025f * u::m,
                      6,
                      alien_green);
          emit_cyl_y (hull,
                      ex,
                      0.12f * u::m,
                      2.64f * u::m,
                      2.74f * u::m,
                      0.055f * u::m,
                      0.055f * u::m,
                      6,
                      neon_lime);
        }
        // Sleek swept rear glass visor arch framing the cockpit so the alien is
        // super visible from the front!
        hull.material (0.12f, 0.10f, 0.85f);
        emit_cyl_y (hull,
                    m0,
                    -0.25f * u::m,
                    1.72f * u::m,
                    2.15f * u::m,
                    1.12f * u::m,
                    0.82f * u::m,
                    12,
                    dome_emerald);
        hull.state (render::DrawState ());

        // Rotating equatorial ring of 12 colorful neon saucer lights!
        render::DrawList rim;
        rim.state (solid);
        rim.lit (true);
        rim.fogged (true);
        rim.material (0.20f, 0.25f, 0.55f);
        for (int i = 0; i < 12; ++i) {
          const radians_t a = tau * (static_cast<float> (i) / 12.0f);
          const meters_t rx = 3.30f * u::m * libm::cos (a);
          const meters_t rz = 3.30f * u::m * libm::sin (a);
          const DisplayColor col = i % 3 == 0   ? neon_cyan
                                   : i % 3 == 1 ? neon_magenta
                                                : neon_lime;
          emit_cyl_y (rim,
                      rx,
                      rz,
                      0.98f * u::m,
                      1.22f * u::m,
                      0.18f * u::m,
                      0.18f * u::m,
                      8,
                      col);
        }
        rim.state (render::DrawState ());

        return {
          .hull = r.create_mesh (hull),
          .rim = r.create_mesh (rim),
        };
      }
    }
  }

  void render_x_wing (const FleetScene& scene,
                      const HelicopterPose& pose,
                      const Riders&,
                      const XWingEquip& equip,
                      std::uint64_t base) {
    using namespace aircraft_parts;
    static const render::Renderer* cached_r = nullptr;
    static XWingMeshes meshes;
    if (cached_r != &scene.r || !meshes.hull) {
      meshes = bake_x_wing (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.hull, frame, base + 1);

    const proportion_t open = std::clamp (equip.wings_open, p0, p1);
    const radians_t spread = (0.32f * open.numerical_value_in (one)) * u::rad;
    const displacement_t pivot_l = displacement (Vec3 (0.76f, 1.12f, -1.05f));
    const displacement_t pivot_r = displacement (Vec3 (-0.76f, 1.12f, -1.05f));
    const displacement_t dy = along (world_up, 0.14f * u::m);

    scene.r.draw_mesh (*meshes.wing_left,
                       frame *
                         Mat4::translation (displacement_value (pivot_l + dy)) *
                         Mat4::rotation (spread, Vec3 (0.0f, 0.0f, 1.0f)),
                       base + 2);
    scene.r.draw_mesh (*meshes.wing_left,
                       frame *
                         Mat4::translation (displacement_value (pivot_l - dy)) *
                         Mat4::rotation (-spread, Vec3 (0.0f, 0.0f, 1.0f)),
                       base + 3);
    scene.r.draw_mesh (*meshes.wing_right,
                       frame *
                         Mat4::translation (displacement_value (pivot_r + dy)) *
                         Mat4::rotation (-spread, Vec3 (0.0f, 0.0f, 1.0f)),
                       base + 4);
    scene.r.draw_mesh (*meshes.wing_right,
                       frame *
                         Mat4::translation (displacement_value (pivot_r - dy)) *
                         Mat4::rotation (spread, Vec3 (0.0f, 0.0f, 1.0f)),
                       base + 5);
  }

  void render_x_wing_glows (render::Renderer& renderer,
                            const HelicopterPose& pose,
                            const XWingEquip& equip,
                            const position_t& camera,
                            seconds_t time) {
    using namespace aircraft_parts;
    const proportion_t power =
      std::clamp (equip.wings_open, 0.15f * proportion[one], p1);
    if (power < 0.05f * proportion[one] && equip.bolts.empty ())
      return;

    const Mat4 frame = body_frame_for (pose);
    const proportion_t open = std::clamp (equip.wings_open, p0, p1);
    const radians_t spread = (0.32f * open.numerical_value_in (one)) * u::rad;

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
    dl.set_texture (glow_disc (renderer));
    dl.begin (render::Prim::Quads);

    if (power >= 0.05f * proportion[one]) {
      const scale_factor_t flicker =
        (0.88f + 0.12f * std::sin (seconds_value (time) * 28.0f)) *
        scale_factor[one];
      struct Nacelle {
        displacement_t pivot;
        radians_t angle;
        meters_t ex;
      };
      const std::array<Nacelle, 4> nacelles = { {
        { displacement (Vec3 (0.76f, 1.26f, -1.05f)), spread, 0.52f * u::m },
        { displacement (Vec3 (0.76f, 0.98f, -1.05f)), -spread, 0.52f * u::m },
        { displacement (Vec3 (-0.76f, 1.26f, -1.05f)), -spread, -0.52f * u::m },
        { displacement (Vec3 (-0.76f, 0.98f, -1.05f)), spread, -0.52f * u::m },
      } };
      for (const Nacelle& n : nacelles) {
        const Mat4 wf = frame *
                        Mat4::translation (displacement_value (n.pivot)) *
                        Mat4::rotation (n.angle, Vec3 (0.0f, 0.0f, 1.0f));
        const position_t nozzle = position (
          wf.transform_point (Vec3 (meters_value (n.ex), 0.06f, -2.26f)));
        const position_t tail = position (wf.transform_point (
          Vec3 (meters_value (n.ex),
                0.06f,
                -2.75f - 0.6f * power.numerical_value_in (one))));
        emit_halo (dl,
                   camera,
                   nozzle,
                   (0.42f + 0.36f * power.numerical_value_in (one)) *
                     flicker.numerical_value_in (one) * u::m,
                   DisplayColor (1.0f, 0.34f, 0.48f),
                   (0.45f + 0.48f * power.numerical_value_in (one)) *
                     proportion[one]);
        emit_halo (dl,
                   camera,
                   tail,
                   (0.28f + 0.25f * power.numerical_value_in (one)) *
                     flicker.numerical_value_in (one) * u::m,
                   DisplayColor (1.0f, 0.65f, 0.24f),
                   (0.32f + 0.42f * power.numerical_value_in (one)) *
                     proportion[one]);
      }
    }

    // Vivid glowing red laser bolts fired from the wingtip cannons!
    for (const LaserBolt& b : equip.bolts) {
      const direction_t dir =
        b.velocity.magnitude () > 1e-3f * (u::m / u::s)
          ? unit_direction (normalized (velocity_value (b.velocity)))
          : axis_z;
      for (int k = 0; k < 4; ++k) {
        const position_t pt =
          b.position - quantity_cast<isq::position_vector> (
                         along (dir, static_cast<float> (k) * 0.48f * u::m));
        emit_halo (dl,
                   camera,
                   pt,
                   (0.34f - 0.04f * static_cast<float> (k)) * u::m,
                   DisplayColor (1.0f, 0.14f, 0.10f),
                   0.92f * proportion[one]);
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_plane (const FleetScene& scene,
                     const HelicopterPose& pose,
                     const Riders&,
                     const PlaneEquip& equip,
                     std::uint64_t base) {
    using namespace aircraft_parts;
    static const render::Renderer* cached_r = nullptr;
    static PlaneMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_plane (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);

    // Spinning front nose propeller!
    const Mat4 prop_xf =
      frame * Mat4::translation (Vec3 (0.0f, 1.24f, 2.94f)) *
      Mat4::rotation (equip.prop_angle, Vec3 (0.0f, 0.0f, 1.0f));
    scene.r.draw_mesh (*meshes.propeller, prop_xf, base + 2);
  }

  void render_plane_glows (render::Renderer& renderer,
                           const HelicopterPose& pose,
                           const PlaneEquip& equip,
                           const position_t& camera,
                           seconds_t time) {
    using namespace aircraft_parts;
    if (!equip.lights_on && equip.smoke.empty () &&
        equip.prop_blur < 0.05f * proportion[one])
      return;

    const Mat4 frame = body_frame_for (pose);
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
    dl.set_texture (glow_disc (renderer));
    dl.begin (render::Prim::Quads);

    if (equip.lights_on) {
      const proportion_t strobe =
        std::pow (0.5f + 0.5f * std::sin (seconds_value (time) * 8.0f), 4.0f) *
        proportion[one];
      // Port (+X) red & starboard (-X) green wingtip aviation lights + warm
      // nose landing lamp + tailfin anti-collision beacon!
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (4.98f, 1.95f, 0.78f))),
                 (0.45f + 0.35f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.16f, 0.12f),
                 (0.42f + 0.48f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (-4.98f, 1.95f, 0.78f))),
                 (0.45f + 0.35f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (0.18f, 1.0f, 0.42f),
                 (0.42f + 0.48f * strobe.numerical_value_in (one)) *
                   proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 0.88f, 2.74f))),
                 0.72f * u::m,
                 DisplayColor (1.0f, 0.94f, 0.76f),
                 0.62f * proportion[one]);
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 2.72f, -3.78f))),
                 (0.38f + 0.36f * strobe.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.24f, 0.14f),
                 (0.30f + 0.55f * strobe.numerical_value_in (one)) *
                   proportion[one]);
    }

    // Soft spinning propeller disc sheen when the engine is revved up.
    if (equip.prop_blur >= 0.05f * proportion[one]) {
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 1.24f, 3.04f))),
                 1.12f * u::m,
                 DisplayColor (0.88f, 0.88f, 0.85f),
                 (0.18f * equip.prop_blur.numerical_value_in (one)) *
                   proportion[one]);
    }

    // Billowing bright white skywriting smoke puffs trailing behind the plane!
    for (const PlaneSmokePuff& p : equip.smoke) {
      const proportion_t life =
        std::clamp (proportion_t (p.age / p.lifetime), p0, p1);
      const meters_t rad =
        (0.55f + 1.65f * life.numerical_value_in (one)) * u::m;
      const proportion_t alpha =
        (0.52f * (1.0f - life.numerical_value_in (one))) * proportion[one];
      emit_halo (
        dl, camera, p.position, rad, DisplayColor (0.96f, 0.97f, 1.0f), alpha);
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_ufo (const FleetScene& scene,
                   const HelicopterPose& pose,
                   const Riders&,
                   const UfoEquip& equip,
                   std::uint64_t base) {
    using namespace aircraft_parts;
    static const render::Renderer* cached_r = nullptr;
    static UfoMeshes meshes;
    if (cached_r != &scene.r || !meshes.hull) {
      meshes = bake_ufo (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.hull, frame, base + 1);
    const Mat4 rim_xf =
      frame * Mat4::rotation (equip.rim_angle, Vec3 (0.0f, 1.0f, 0.0f));
    scene.r.draw_mesh (*meshes.rim, rim_xf, base + 2);
  }

  void render_ufo_glows (render::Renderer& renderer,
                         const HelicopterPose& pose,
                         const UfoEquip& equip,
                         const position_t& camera,
                         seconds_t time) {
    using namespace aircraft_parts;
    if (!equip.lights_on && equip.beam_power < 0.04f * proportion[one])
      return;
    const Mat4 frame = body_frame_for (pose);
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
    dl.set_texture (glow_disc (renderer));
    dl.begin (render::Prim::Quads);

    static const std::array<DisplayColor, 3> neon {
      DisplayColor (0.14f, 0.96f, 1.0f),
      DisplayColor (1.0f, 0.22f, 0.90f),
      DisplayColor (0.45f, 1.0f, 0.22f),
    };

    if (equip.lights_on) {
      // Rotating colorful neon saucer rim lights + emerald cockpit glow!
      for (int i = 0; i < 12; ++i) {
        const radians_t a =
          equip.rim_angle + tau * (static_cast<float> (i) / 12.0f);
        const meters_t rx = 3.38f * u::m * libm::cos (a);
        const meters_t rz = 3.38f * u::m * libm::sin (a);
        const proportion_t pulse =
          (0.65f + 0.35f * std::sin (seconds_value (time) * 9.0f +
                                     static_cast<float> (i) * 1.1f)) *
          proportion[one];
        emit_halo (dl,
                   camera,
                   position (frame.transform_point (
                     Vec3 (meters_value (rx), 1.10f, meters_value (rz)))),
                   0.48f * u::m,
                   neon[static_cast<std::size_t> (i) % neon.size ()],
                   (0.68f * pulse.numerical_value_in (one)) * proportion[one]);
      }
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 2.05f, 0.0f))),
                 1.45f * u::m,
                 DisplayColor (0.20f, 1.0f, 0.65f),
                 0.28f * proportion[one]);
    }

    // Shimmering translucent cyan-emerald TRACTOR BEAM extending straight down!
    if (equip.beam_power >= 0.04f * proportion[one]) {
      const proportion_t bp = equip.beam_power;
      for (int k = 0; k < 10; ++k) {
        const proportion_t frac =
          (static_cast<float> (k) / 9.0f) * proportion[one];
        const meters_t drop =
          0.35f * u::m + 12.5f * u::m * frac.numerical_value_in (one);
        const position_t pt = position (position_value (pose.position) -
                                        Vec3 (0.0f, meters_value (drop), 0.0f));
        const meters_t rad =
          (1.15f + 2.45f * frac.numerical_value_in (one)) * u::m;
        const proportion_t alpha =
          (0.46f * bp.numerical_value_in (one) *
           (1.0f - 0.55f * frac.numerical_value_in (one))) *
          proportion[one];
        emit_halo (
          dl, camera, pt, rad, DisplayColor (0.18f, 1.0f, 0.78f), alpha);
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }
}
