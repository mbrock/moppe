// Procedural PBR renderers for the Monster Truck and Ice Cream Truck.
#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace fun_truck_parts {
      using namespace mesh_primitives;
      // ------------------------------------------------------------------
      // 5. MONSTER TRUCK (Lifted Neon-Purple Stunt Truck)
      // ------------------------------------------------------------------
      struct MonsterTruckMeshes {
        render::MeshPtr body;
        render::MeshPtr wheel;
      };

      MonsterTruckMeshes bake_monster_truck (render::Renderer& r) {
        const DisplayColor body_purple (0.34f, 0.10f, 0.58f);
        const DisplayColor hot_pink (0.94f, 0.16f, 0.56f);
        const DisplayColor flame_orange (0.98f, 0.52f, 0.08f);
        const DisplayColor flame_yellow (0.98f, 0.86f, 0.14f);
        const DisplayColor neon_cyan (0.10f, 0.88f, 0.94f);
        const DisplayColor chrome (0.84f, 0.87f, 0.90f);
        const DisplayColor chassis_dark (0.14f, 0.15f, 0.18f);
        const DisplayColor glass_dark (0.12f, 0.18f, 0.26f);
        const DisplayColor lamp_warm (0.99f, 0.96f, 0.82f);

        render::DrawState solid;
        solid.cull = false;
        render::DrawList dl;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        // Tall lifted tubular suspension frame & neon-cyan shock struts!
        dl.material (0.38f, 0.34f, 0.25f);
        for (const int side : { -1, 1 }) {
          const meters_t x = 0.72f * side * u::m;
          for (const meters_t y : { 0.80f * u::m, 1.22f * u::m }) {
            dl.push ();
            dl.translate (panel_point (x, y, m0));
            dl.scale (0.12f, 0.12f, 4.52f);
            dl.color (chassis_dark);
            dl.cube (1.0f);
            dl.pop ();
          }
          for (int bay = 0; bay < 6; ++bay) {
            dl.push ();
            dl.translate (
              panel_point (x, 1.01f * u::m, (-1.875f + 0.75f * bay) * u::m));
            dl.rotate ((bay % 2 ? 0.51f : -0.51f) * u::rad, axis_x);
            dl.scale (0.085f, 0.085f, 0.86f);
            dl.cube (1.0f);
            dl.pop ();
          }
        }
        // Heavy axle beams & bright cyan monster coilover shocks
        for (const meters_t az : { -1.65f * u::m, 1.65f * u::m }) {
          emit_box (dl,
                    -1.22f * u::m,
                    0.54f * u::m,
                    az - 0.14f * u::m,
                    1.22f * u::m,
                    0.72f * u::m,
                    az + 0.14f * u::m,
                    chassis_dark);
          for (const int side : { -1, 1 }) {
            const meters_t sx = static_cast<float> (side) * 0.82f * u::m;
            emit_cyl_y (dl,
                        sx,
                        az,
                        0.66f * u::m,
                        1.30f * u::m,
                        0.046f * u::m,
                        0.046f * u::m,
                        10,
                        chrome);
            emit_cyl_y (dl,
                        sx,
                        az,
                        0.92f * u::m,
                        1.32f * u::m,
                        0.084f * u::m,
                        0.084f * u::m,
                        12,
                        neon_cyan);
          }
        }

        // Lifted metallic-purple pickup body sitting way up high!
        dl.material (0.28f, 0.22f, 0.62f);
        emit_box (dl,
                  -1.14f * u::m,
                  1.22f * u::m,
                  -2.55f * u::m,
                  1.14f * u::m,
                  1.96f * u::m,
                  2.60f * u::m,
                  body_purple);
        // Pickup cab greenhouse on top
        emit_box (dl,
                  -1.06f * u::m,
                  1.96f * u::m,
                  -0.45f * u::m,
                  1.06f * u::m,
                  2.74f * u::m,
                  1.15f * u::m,
                  body_purple);
        // Hollow truck bed liner behind the cab
        emit_box (dl,
                  -0.96f * u::m,
                  1.82f * u::m,
                  -2.42f * u::m,
                  0.96f * u::m,
                  1.99f * u::m,
                  -0.54f * u::m,
                  chassis_dark);
        // Hot-pink, orange & yellow side racing flame stripes!
        emit_box (dl,
                  -1.17f * u::m,
                  1.40f * u::m,
                  -2.45f * u::m,
                  1.17f * u::m,
                  1.56f * u::m,
                  2.50f * u::m,
                  hot_pink);
        emit_box (dl,
                  -1.18f * u::m,
                  1.56f * u::m,
                  -1.65f * u::m,
                  1.18f * u::m,
                  1.72f * u::m,
                  2.52f * u::m,
                  flame_orange);
        emit_box (dl,
                  -1.19f * u::m,
                  1.66f * u::m,
                  0.25f * u::m,
                  1.19f * u::m,
                  1.78f * u::m,
                  2.54f * u::m,
                  flame_yellow);

        // Exposed chrome V8 supercharger blower sticking out of the hood!
        dl.material (0.85f, 0.16f, 0.45f);
        emit_box (dl,
                  -0.34f * u::m,
                  1.96f * u::m,
                  1.38f * u::m,
                  0.34f * u::m,
                  2.42f * u::m,
                  2.16f * u::m,
                  chrome);
        emit_box (dl,
                  -0.38f * u::m,
                  2.38f * u::m,
                  1.42f * u::m,
                  0.38f * u::m,
                  2.54f * u::m,
                  2.22f * u::m,
                  hot_pink);
        // Front chrome bull-bar bumper + grille + headlights
        emit_box (dl,
                  -1.22f * u::m,
                  1.16f * u::m,
                  2.58f * u::m,
                  1.22f * u::m,
                  1.48f * u::m,
                  2.82f * u::m,
                  chrome);
        emit_box (dl,
                  -0.84f * u::m,
                  1.50f * u::m,
                  2.58f * u::m,
                  0.84f * u::m,
                  1.88f * u::m,
                  2.66f * u::m,
                  chassis_dark);
        emit_box (dl,
                  0.86f * u::m,
                  1.54f * u::m,
                  2.59f * u::m,
                  1.10f * u::m,
                  1.78f * u::m,
                  2.67f * u::m,
                  lamp_warm);
        emit_box (dl,
                  -1.10f * u::m,
                  1.54f * u::m,
                  2.59f * u::m,
                  -0.86f * u::m,
                  1.78f * u::m,
                  2.67f * u::m,
                  lamp_warm);

        // Dark tinted windows
        dl.material (0.10f, 0.12f, 0.72f);
        emit_box (dl,
                  -0.94f * u::m,
                  2.04f * u::m,
                  1.12f * u::m,
                  0.94f * u::m,
                  2.62f * u::m,
                  1.19f * u::m,
                  glass_dark);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 1.07f * u::m;
          emit_box (dl,
                    sx - 0.03f * u::m,
                    2.04f * u::m,
                    -0.30f * u::m,
                    sx + 0.03f * u::m,
                    2.60f * u::m,
                    0.96f * u::m,
                    glass_dark);
        }

        // Tall chrome bed roll bar + 4 roof floodlight pods + twin nitro
        // exhaust stacks!
        dl.material (0.85f, 0.16f, 0.45f);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 0.94f * u::m;
          emit_cyl_y (dl,
                      sx,
                      -0.65f * u::m,
                      1.96f * u::m,
                      3.04f * u::m,
                      0.07f * u::m,
                      0.07f * u::m,
                      8,
                      chrome);
          // Twin tall chrome exhaust stacks angled up behind the cab
          const meters_t ex = static_cast<float> (side) * 1.08f * u::m;
          emit_cyl_y (dl,
                      ex,
                      -0.52f * u::m,
                      1.35f * u::m,
                      3.28f * u::m,
                      0.095f * u::m,
                      0.11f * u::m,
                      8,
                      chrome);
        }
        emit_box (dl,
                  -0.96f * u::m,
                  2.98f * u::m,
                  -0.72f * u::m,
                  0.96f * u::m,
                  3.10f * u::m,
                  -0.58f * u::m,
                  chrome);
        for (const meters_t lx :
             { -0.66f * u::m, -0.22f * u::m, 0.22f * u::m, 0.66f * u::m }) {
          emit_cyl_z (dl,
                      lx,
                      3.22f * u::m,
                      -0.72f * u::m,
                      -0.50f * u::m,
                      0.13f * u::m,
                      0.13f * u::m,
                      8,
                      chassis_dark,
                      lamp_warm);
        }
        dl.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .wheel = model_mesh::bake_wheel (r, fire_truck_model::wheel, nullptr),
        };
      }

      // ------------------------------------------------------------------
      // 6. ICE CREAM TRUCK (Glassbil with Giant Roof Cone!)
      // ------------------------------------------------------------------
      struct IceCreamTruckMeshes {
        render::MeshPtr body;
        render::MeshPtr roof_cone;
        render::MeshPtr wheel;
      };

      IceCreamTruckMeshes bake_ice_cream_truck (render::Renderer& r) {
        const DisplayColor pastel_mint (0.56f, 0.90f, 0.80f);
        const DisplayColor vanilla_cream (0.98f, 0.96f, 0.88f);
        const DisplayColor strawberry_pink (0.96f, 0.44f, 0.64f);
        const DisplayColor hot_pink (0.94f, 0.22f, 0.52f);
        const DisplayColor waffle_gold (0.82f, 0.58f, 0.28f);
        const DisplayColor cherry_red (0.90f, 0.10f, 0.14f);
        const DisplayColor lemon_yellow (0.98f, 0.86f, 0.22f);
        const DisplayColor sky_blue (0.34f, 0.72f, 0.96f);
        const DisplayColor chassis_dark (0.18f, 0.19f, 0.22f);
        const DisplayColor chrome (0.86f, 0.88f, 0.90f);
        const DisplayColor glass_dark (0.14f, 0.24f, 0.30f);
        const DisplayColor lamp_warm (0.99f, 0.95f, 0.80f);

        render::DrawState solid;
        solid.cull = false;
        render::DrawList dl;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        // Undercarriage & chrome bumpers
        dl.material (0.35f, 0.45f, 0.12f);
        emit_box (dl,
                  -1.00f * u::m,
                  0.28f * u::m,
                  -2.65f * u::m,
                  1.00f * u::m,
                  0.62f * u::m,
                  2.55f * u::m,
                  chassis_dark);
        dl.material (0.80f, 0.20f, 0.42f);
        emit_box (dl,
                  -1.12f * u::m,
                  0.32f * u::m,
                  2.52f * u::m,
                  1.12f * u::m,
                  0.56f * u::m,
                  2.74f * u::m,
                  chrome);
        emit_box (dl,
                  -1.12f * u::m,
                  0.32f * u::m,
                  -2.82f * u::m,
                  1.12f * u::m,
                  0.56f * u::m,
                  -2.60f * u::m,
                  chrome);

        // Classic boxy two-tone van body: pastel mint lower half, vanilla cream
        // upper half, and a bright pink decorative ribbon stripe!
        dl.material (0.10f, 0.26f, 0.52f);
        emit_box (dl,
                  -1.08f * u::m,
                  0.56f * u::m,
                  -2.68f * u::m,
                  1.08f * u::m,
                  1.48f * u::m,
                  2.58f * u::m,
                  pastel_mint);
        emit_box (dl,
                  -1.06f * u::m,
                  1.48f * u::m,
                  -2.66f * u::m,
                  1.06f * u::m,
                  2.56f * u::m,
                  2.52f * u::m,
                  vanilla_cream);
        emit_box (dl,
                  -1.10f * u::m,
                  1.38f * u::m,
                  -2.70f * u::m,
                  1.10f * u::m,
                  1.54f * u::m,
                  2.60f * u::m,
                  strawberry_pink);
        // Cute rounded roof crown trim
        emit_box (dl,
                  -1.02f * u::m,
                  2.56f * u::m,
                  -2.58f * u::m,
                  1.02f * u::m,
                  2.68f * u::m,
                  2.44f * u::m,
                  strawberry_pink);

        // Serving counter window + pink-and-white striped awning on both sides!
        dl.material (0.10f, 0.12f, 0.72f);
        emit_box (dl,
                  -0.94f * u::m,
                  1.62f * u::m,
                  2.50f * u::m,
                  0.94f * u::m,
                  2.34f * u::m,
                  2.58f * u::m,
                  glass_dark);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 1.07f * u::m;
          emit_box (dl,
                    sx - 0.03f * u::m,
                    1.62f * u::m,
                    -1.75f * u::m,
                    sx + 0.03f * u::m,
                    2.30f * u::m,
                    0.55f * u::m,
                    glass_dark);
          // Front cab door window
          emit_box (dl,
                    sx - 0.03f * u::m,
                    1.62f * u::m,
                    1.05f * u::m,
                    sx + 0.03f * u::m,
                    2.30f * u::m,
                    2.22f * u::m,
                    glass_dark);
          // Pink & white striped serving awning over the serving counter!
          dl.material (0.05f, 0.55f, 0.15f);
          const meters_t ax0 = side > 0 ? 1.06f * u::m : -1.52f * u::m;
          const meters_t ax1 = side > 0 ? 1.52f * u::m : -1.06f * u::m;
          dl.push ();
          dl.translate (meters_value (sx), 2.40f, 0);
          dl.rotate (-0.23f * side * u::rad, axis_z);
          const meters_t edge = (side > 0 ? ax1 : ax0) - sx;
          for (int k = 0; k < 6; ++k) {
            const meters_t z = (-1.80f + 0.40f * k) * u::m;
            const auto cloth = k % 2 == 0 ? hot_pink : vanilla_cream;
            emit_box (dl,
                      ax0 - sx,
                      -0.035f * u::m,
                      z,
                      ax1 - sx,
                      m0,
                      z + 0.40f * u::m,
                      cloth);
            emit_box (dl,
                      edge - 0.012f * u::m,
                      -0.14f * u::m,
                      z,
                      edge + 0.012f * u::m,
                      m0,
                      z + 0.40f * u::m,
                      cloth);
          }
          dl.pop ();
          // Sliding sash rails and the meeting stile above the shelf.
          dl.material (0.65f, 0.32f, 0.15f);
          for (const meters_t y : { 1.65f * u::m, 2.26f * u::m })
            emit_box (dl,
                      sx - 0.05f * u::m,
                      y,
                      -1.75f * u::m,
                      sx + 0.05f * u::m,
                      y + 0.035f * u::m,
                      0.55f * u::m,
                      chrome);
          emit_box (dl,
                    sx - 0.05f * u::m,
                    1.66f * u::m,
                    -0.61f * u::m,
                    sx + 0.05f * u::m,
                    2.28f * u::m,
                    -0.56f * u::m,
                    chrome);
          // Serving counter shelf
          emit_box (dl,
                    side > 0 ? 1.06f * u::m : -1.28f * u::m,
                    1.52f * u::m,
                    -1.78f * u::m,
                    side > 0 ? 1.28f * u::m : -1.06f * u::m,
                    1.62f * u::m,
                    0.58f * u::m,
                    lemon_yellow);
          // Colorful ice-cream flavor menu tiles below the serving window
          const std::array<DisplayColor, 4> flavors {
            strawberry_pink,
            lemon_yellow,
            sky_blue,
            vanilla_cream,
          };
          for (int f = 0; f < 4; ++f) {
            const meters_t fz =
              -1.50f * u::m + static_cast<float> (f) * 0.52f * u::m;
            emit_box (dl,
                      sx - 0.04f * u::m,
                      0.82f * u::m,
                      fz,
                      sx + 0.04f * u::m,
                      1.22f * u::m,
                      fz + 0.36f * u::m,
                      flavors[static_cast<std::size_t> (f)]);
          }
          dl.material (0.10f, 0.12f, 0.72f);
        }

        // Cute round headlights, chrome grille, and cherry-red taillights
        dl.material (0.20f, 0.25f, 0.45f);
        emit_box (dl,
                  -0.68f * u::m,
                  0.78f * u::m,
                  2.56f * u::m,
                  0.68f * u::m,
                  1.22f * u::m,
                  2.64f * u::m,
                  chrome);
        for (const int side : { -1, 1 }) {
          const meters_t lx = static_cast<float> (side) * 0.86f * u::m;
          emit_cyl_z (dl,
                      lx,
                      0.98f * u::m,
                      2.54f * u::m,
                      2.66f * u::m,
                      0.14f * u::m,
                      0.14f * u::m,
                      8,
                      chrome,
                      lamp_warm);
          emit_cyl_z (dl,
                      lx,
                      0.88f * u::m,
                      -2.74f * u::m,
                      -2.64f * u::m,
                      0.13f * u::m,
                      0.13f * u::m,
                      8,
                      chrome,
                      cherry_red);
        }
        dl.state (render::DrawState ());

        // GIANT SPINNING SOFT-SERVE ICE CREAM CONE mounted on the roof!
        render::DrawList cone;
        cone.state (solid);
        cone.lit (true);
        cone.fogged (true);
        cone.material (0.06f, 0.42f, 0.32f);
        // Pedestal disc
        emit_cyl_y (cone,
                    m0,
                    m0,
                    m0,
                    0.12f * u::m,
                    0.54f * u::m,
                    0.46f * u::m,
                    12,
                    lemon_yellow);
        // Golden waffle cone tapering upward from pedestal
        emit_cyl_y (cone,
                    m0,
                    m0,
                    0.12f * u::m,
                    0.96f * u::m,
                    0.16f * u::m,
                    0.48f * u::m,
                    12,
                    waffle_gold);
        // Three stacked fluffy ice-cream swirl tiers (strawberry + vanilla +
        // mint) + glossy red cherry on top!
        emit_cyl_y (cone,
                    m0,
                    m0,
                    0.92f * u::m,
                    1.28f * u::m,
                    0.54f * u::m,
                    0.48f * u::m,
                    12,
                    strawberry_pink);
        emit_cyl_y (cone,
                    m0,
                    m0,
                    1.24f * u::m,
                    1.56f * u::m,
                    0.44f * u::m,
                    0.34f * u::m,
                    12,
                    vanilla_cream);
        emit_cyl_y (cone,
                    m0,
                    m0,
                    1.52f * u::m,
                    1.80f * u::m,
                    0.30f * u::m,
                    0.12f * u::m,
                    12,
                    pastel_mint);
        emit_cyl_y (cone,
                    m0,
                    m0,
                    1.76f * u::m,
                    1.98f * u::m,
                    0.13f * u::m,
                    0.11f * u::m,
                    10,
                    cherry_red);
        // Colorful candy sprinkles around the swirl!
        for (int s = 0; s < 8; ++s) {
          const radians_t a = tau * (static_cast<float> (s) / 8.0f);
          const meters_t sx = 0.46f * u::m * libm::cos (a);
          const meters_t sz = 0.46f * u::m * libm::sin (a);
          const DisplayColor sp = s % 3 == 0   ? lemon_yellow
                                  : s % 3 == 1 ? sky_blue
                                               : hot_pink;
          emit_box (cone,
                    sx - 0.045f * u::m,
                    1.05f * u::m + static_cast<float> (s % 2) * 0.24f * u::m,
                    sz - 0.045f * u::m,
                    sx + 0.045f * u::m,
                    1.14f * u::m + static_cast<float> (s % 2) * 0.24f * u::m,
                    sz + 0.045f * u::m,
                    sp);
        }
        cone.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .roof_cone = r.create_mesh (cone),
          .wheel = model_mesh::bake_wheel (r, fire_truck_model::wheel, nullptr),
        };
      }

    }
  }

  void render_monster_truck (const FleetScene& scene,
                             const CarPose& pose,
                             const Riders&,
                             const MonsterTruckEquip&,
                             std::uint64_t base) {
    using namespace fun_truck_parts;
    static const render::Renderer* cached_r = nullptr;
    static MonsterTruckMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_monster_truck (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);

    // Massive oversized 1.42x monster truck wheels pushed out to a wide stance!
    static const std::array<displacement_t, 4> pivots {
      displacement (Vec3 (1.28f, 0.72f, 1.65f)),
      displacement (Vec3 (-1.28f, 0.72f, 1.65f)),
      displacement (Vec3 (1.28f, 0.72f, -1.65f)),
      displacement (Vec3 (-1.28f, 0.72f, -1.65f)),
    };
    const radians_t flip = 3.14159265f * u::rad;
    for (int i = 0; i < 4; ++i) {
      const bool left = (i % 2) == 0;
      const displacement_t p =
        pivots[static_cast<std::size_t> (i)] -
        along (world_up, pose.wheel_drop[static_cast<std::size_t> (i)]);
      const radians_t steer = i < 2 ? -pose.steer : 0.0f * u::rad;
      const radians_t spin = left ? -pose.wheel_spin : pose.wheel_spin;
      const Mat4 mirror = left ? Mat4::rotation (flip, Vec3 (0.0f, 1.0f, 0.0f))
                               : Mat4::identity ();
      const Mat4 xf = frame * Mat4::translation (displacement_value (p)) *
                      Mat4::rotation (steer, Vec3 (0.0f, 1.0f, 0.0f)) * mirror *
                      Mat4::rotation (spin, Vec3 (1.0f, 0.0f, 0.0f)) *
                      Mat4::scaling (Vec3 (1.55f, 1.42f, 1.42f));
      scene.r.draw_mesh (
        *meshes.wheel, xf, base + 10 + static_cast<std::uint64_t> (i));
    }
  }

  void render_monster_truck_glows (render::Renderer& renderer,
                                   const CarPose& pose,
                                   const MonsterTruckEquip& equip,
                                   const position_t& camera,
                                   seconds_t time) {
    using namespace fun_truck_parts;
    if (!equip.lights_on && !equip.nitro)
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
      for (const meters_t lx :
           { -0.66f * u::m, -0.22f * u::m, 0.22f * u::m, 0.66f * u::m }) {
        emit_halo (dl,
                   camera,
                   position (frame.transform_point (
                     Vec3 (meters_value (lx), 3.22f, -0.46f))),
                   0.55f * u::m,
                   DisplayColor (1.0f, 0.94f, 0.72f),
                   0.55f * proportion[one]);
      }
      // Neon-cyan underbody show glow!
      emit_halo (dl,
                 camera,
                 position (frame.transform_point (Vec3 (0.0f, 0.72f, 0.0f))),
                 1.65f * u::m,
                 DisplayColor (0.12f, 0.92f, 1.0f),
                 0.35f * proportion[one]);
    }

    // Roaring twin exhaust NITRO FLAME PLUMES when boosting!
    if (equip.nitro) {
      const scale_factor_t flicker =
        (0.84f + 0.16f * std::sin (seconds_value (time) * 34.0f)) *
        scale_factor[one];
      for (const int side : { -1, 1 }) {
        const meters_t ex = static_cast<float> (side) * 1.08f * u::m;
        for (int k = 0; k < 3; ++k) {
          const meters_t fy =
            3.38f * u::m + static_cast<float> (k) * 0.42f * u::m;
          const DisplayColor fc = k == 0   ? DisplayColor (0.35f, 0.72f, 1.0f)
                                  : k == 1 ? DisplayColor (1.0f, 0.56f, 0.10f)
                                           : DisplayColor (1.0f, 0.88f, 0.24f);
          emit_halo (dl,
                     camera,
                     position (frame.transform_point (
                       Vec3 (meters_value (ex), meters_value (fy), -0.52f))),
                     (0.56f - 0.10f * static_cast<float> (k)) *
                       flicker.numerical_value_in (one) * u::m,
                     fc,
                     0.85f * proportion[one]);
        }
      }
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_ice_cream_truck (const FleetScene& scene,
                               const CarPose& pose,
                               const Riders&,
                               const IceCreamTruckEquip& equip,
                               std::uint64_t base) {
    using namespace fun_truck_parts;
    static const render::Renderer* cached_r = nullptr;
    static IceCreamTruckMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_ice_cream_truck (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);
    draw_heavy_wheels (scene.r, frame, pose, *meshes.wheel, base);

    // Gently spinning giant roof ice-cream cone!
    const Mat4 cone_xf =
      frame * Mat4::translation (Vec3 (0.0f, 2.66f, -0.35f)) *
      Mat4::rotation (equip.cone_spin, Vec3 (0.0f, 1.0f, 0.0f));
    scene.r.draw_mesh (*meshes.roof_cone, cone_xf, base + 2);
  }

  void render_ice_cream_truck_glows (render::Renderer& renderer,
                                     const CarPose& pose,
                                     const IceCreamTruckEquip& equip,
                                     const position_t& camera,
                                     seconds_t time) {
    using namespace fun_truck_parts;
    if (!equip.lights_on && equip.sparks.empty ())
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

    static const std::array<DisplayColor, 5> pastel {
      DisplayColor (1.0f, 0.42f, 0.72f), DisplayColor (0.35f, 0.96f, 0.80f),
      DisplayColor (1.0f, 0.90f, 0.25f), DisplayColor (0.45f, 0.78f, 1.0f),
      DisplayColor (1.0f, 0.56f, 0.24f),
    };

    if (equip.lights_on) {
      for (int i = 0; i < 6; ++i) {
        const meters_t lz =
          -2.15f * u::m + static_cast<float> (i) * 0.86f * u::m;
        const proportion_t twinkle =
          (0.60f + 0.40f * std::sin (seconds_value (time) * 6.5f +
                                     static_cast<float> (i) * 1.4f)) *
          proportion[one];
        for (const int side : { -1, 1 }) {
          emit_halo (
            dl,
            camera,
            position (frame.transform_point (Vec3 (
              static_cast<float> (side) * 1.06f, 2.62f, meters_value (lz)))),
            0.34f * u::m,
            pastel[static_cast<std::size_t> (i) % pastel.size ()],
            (0.55f * twinkle.numerical_value_in (one)) * proportion[one]);
        }
      }
    }

    // Sparkling rainbow party confetti popping from the roof ice cream cone!
    for (const ConfettiSpark& sp : equip.sparks) {
      const proportion_t life =
        std::clamp (proportion_t (sp.age / sp.lifetime), p0, p1);
      emit_halo (dl,
                 camera,
                 sp.position,
                 (0.32f + 0.22f * life.numerical_value_in (one)) * u::m,
                 pastel[sp.color_index % pastel.size ()],
                 (0.92f * (1.0f - life.numerical_value_in (one))) *
                   proportion[one]);
    }

    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

}
