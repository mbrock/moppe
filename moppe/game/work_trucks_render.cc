// Procedural PBR renderers for the Garbage Truck (sopbil) and Swedish
// Timber Truck (timmerbil).
#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace work_truck_parts {
      using namespace mesh_primitives;
      // ------------------------------------------------------------------
      // 1. GARBAGE TRUCK (Sopbil)
      // ------------------------------------------------------------------
      struct GarbageTruckMeshes {
        render::MeshPtr body;
        render::MeshPtr lifter;
        render::MeshPtr wheel;
      };

      GarbageTruckMeshes bake_garbage_truck (render::Renderer& r) {
        const DisplayColor cab_white (0.92f, 0.93f, 0.90f);
        const DisplayColor body_green (0.14f, 0.56f, 0.24f);
        const DisplayColor body_green_dark (0.09f, 0.40f, 0.17f);
        const DisplayColor safety_yellow (0.95f, 0.78f, 0.10f);
        const DisplayColor safety_orange (0.94f, 0.44f, 0.08f);
        const DisplayColor chassis_dark (0.15f, 0.16f, 0.18f);
        const DisplayColor glass_dark (0.14f, 0.22f, 0.28f);
        const DisplayColor chrome (0.82f, 0.85f, 0.88f);
        const DisplayColor lamp_white (0.98f, 0.96f, 0.85f);
        const DisplayColor lamp_red (0.84f, 0.12f, 0.10f);

        render::DrawList dl;
        render::DrawState solid;
        solid.cull = false;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        // Steel ladder chassis + heavy bumpers + mudguards
        dl.material (0.35f, 0.50f, 0.08f);
        emit_box (dl,
                  -1.04f * u::m,
                  0.22f * u::m,
                  -3.15f * u::m,
                  1.04f * u::m,
                  0.62f * u::m,
                  2.95f * u::m,
                  chassis_dark);
        emit_box (dl,
                  -1.16f * u::m,
                  0.20f * u::m,
                  2.86f * u::m,
                  1.16f * u::m,
                  0.56f * u::m,
                  3.12f * u::m,
                  chassis_dark);
        for (const int side : { -1, 1 }) {
          emit_box (dl,
                    side > 0 ? 0.92f * u::m : -1.18f * u::m,
                    0.56f * u::m,
                    -2.55f * u::m,
                    side > 0 ? 1.18f * u::m : -0.92f * u::m,
                    0.74f * u::m,
                    -1.10f * u::m,
                    chassis_dark);
        }

        // Forward-control white cab with green stripe & panoramic windshield
        dl.material (0.12f, 0.30f, 0.45f);
        emit_box (dl,
                  -1.10f * u::m,
                  0.62f * u::m,
                  0.98f * u::m,
                  1.10f * u::m,
                  2.48f * u::m,
                  2.98f * u::m,
                  cab_white);
        emit_box (dl,
                  -1.12f * u::m,
                  1.12f * u::m,
                  1.02f * u::m,
                  1.12f * u::m,
                  1.32f * u::m,
                  3.00f * u::m,
                  body_green);
        dl.material (0.40f, 0.35f, 0.15f);
        emit_box (dl,
                  -0.78f * u::m,
                  0.68f * u::m,
                  2.97f * u::m,
                  0.78f * u::m,
                  1.24f * u::m,
                  3.04f * u::m,
                  chassis_dark);
        for (int g = 0; g < 3; ++g) {
          const meters_t gy =
            0.78f * u::m + static_cast<float> (g) * 0.15f * u::m;
          emit_box (dl,
                    -0.72f * u::m,
                    gy,
                    3.02f * u::m,
                    0.72f * u::m,
                    gy + 0.05f * u::m,
                    3.06f * u::m,
                    chrome);
        }
        emit_box (dl,
                  0.78f * u::m,
                  0.66f * u::m,
                  2.98f * u::m,
                  1.04f * u::m,
                  0.86f * u::m,
                  3.05f * u::m,
                  lamp_white);
        emit_box (dl,
                  -1.04f * u::m,
                  0.66f * u::m,
                  2.98f * u::m,
                  -0.78f * u::m,
                  0.86f * u::m,
                  3.05f * u::m,
                  lamp_white);
        dl.material (0.10f, 0.12f, 0.70f);
        emit_box (dl,
                  -0.98f * u::m,
                  1.48f * u::m,
                  2.96f * u::m,
                  0.98f * u::m,
                  2.26f * u::m,
                  3.02f * u::m,
                  glass_dark);
        emit_box (dl,
                  1.07f * u::m,
                  1.48f * u::m,
                  1.40f * u::m,
                  1.13f * u::m,
                  2.22f * u::m,
                  2.66f * u::m,
                  glass_dark);
        emit_box (dl,
                  -1.13f * u::m,
                  1.48f * u::m,
                  1.40f * u::m,
                  -1.07f * u::m,
                  2.22f * u::m,
                  2.66f * u::m,
                  glass_dark);
        dl.material (0.20f, 0.30f, 0.35f);
        for (const int side : { -1, 1 }) {
          const meters_t sx = static_cast<float> (side) * 1.16f * u::m;
          emit_box (dl,
                    sx - 0.06f * u::m,
                    1.65f * u::m,
                    2.62f * u::m,
                    sx + 0.06f * u::m,
                    2.08f * u::m,
                    2.74f * u::m,
                    chassis_dark);
          emit_cyl_y (dl,
                      static_cast<float> (side) * 0.72f * u::m,
                      2.18f * u::m,
                      2.48f * u::m,
                      2.70f * u::m,
                      0.11f * u::m,
                      0.09f * u::m,
                      8,
                      safety_orange);
        }

        // Big emerald-green ribbed compactor body behind the cab!
        dl.material (0.14f, 0.34f, 0.38f);
        emit_box (dl,
                  -1.14f * u::m,
                  0.64f * u::m,
                  -2.25f * u::m,
                  1.14f * u::m,
                  2.66f * u::m,
                  0.88f * u::m,
                  body_green);
        for (meters_t rz = -1.95f * u::m; rz <= 0.65f * u::m;
             rz += 0.65f * u::m) {
          emit_box (dl,
                    -1.18f * u::m,
                    0.72f * u::m,
                    rz - 0.06f * u::m,
                    1.18f * u::m,
                    2.62f * u::m,
                    rz + 0.06f * u::m,
                    body_green_dark);
        }
        emit_box (dl,
                  -1.17f * u::m,
                  0.72f * u::m,
                  -2.22f * u::m,
                  1.17f * u::m,
                  0.90f * u::m,
                  0.86f * u::m,
                  safety_yellow);
        emit_box (dl,
                  -1.17f * u::m,
                  1.56f * u::m,
                  -1.65f * u::m,
                  1.17f * u::m,
                  1.98f * u::m,
                  0.45f * u::m,
                  cab_white);

        // A deep loading throat between two pressed-steel cheek plates.
        const auto cheek = [] (meters_t x) {
          return std::array { panel_point (x, 0.86f * u::m, -3.32f * u::m),
                              panel_point (x, 1.14f * u::m, -3.36f * u::m),
                              panel_point (x, 2.46f * u::m, -2.72f * u::m),
                              panel_point (x, 2.56f * u::m, -2.18f * u::m),
                              panel_point (x, 0.86f * u::m, -2.18f * u::m) };
        };
        section_mesh (
          dl, cheek (-1.12f * u::m), cheek (-0.97f * u::m), body_green_dark);
        section_mesh (
          dl, cheek (0.97f * u::m), cheek (1.12f * u::m), body_green_dark);
        const auto hopper_floor = [] (meters_t x) {
          return std::array { panel_point (x, 0.86f * u::m, -3.32f * u::m),
                              panel_point (x, 0.99f * u::m, -3.32f * u::m),
                              panel_point (x, 1.34f * u::m, -2.20f * u::m),
                              panel_point (x, 0.86f * u::m, -2.20f * u::m) };
        };
        section_mesh (dl,
                      hopper_floor (-0.98f * u::m),
                      hopper_floor (0.98f * u::m),
                      chassis_dark);
        emit_box (dl,
                  0.82f * u::m,
                  0.66f * u::m,
                  -3.26f * u::m,
                  1.06f * u::m,
                  0.84f * u::m,
                  -3.18f * u::m,
                  lamp_red);
        emit_box (dl,
                  -1.06f * u::m,
                  0.66f * u::m,
                  -3.26f * u::m,
                  -0.82f * u::m,
                  0.84f * u::m,
                  -3.18f * u::m,
                  lamp_red);
        emit_cyl_y (dl,
                    m0,
                    -2.55f * u::m,
                    2.46f * u::m,
                    2.68f * u::m,
                    0.11f * u::m,
                    0.09f * u::m,
                    8,
                    safety_orange);
        dl.state (render::DrawState ());

        // Animated rear hydraulic bin-lifter / compactor paddle mesh.
        render::DrawList lift;
        lift.state (solid);
        lift.lit (true);
        lift.fogged (true);
        lift.material (0.35f, 0.35f, 0.25f);
        emit_box (lift,
                  -0.82f * u::m,
                  -0.45f * u::m,
                  -0.18f * u::m,
                  0.82f * u::m,
                  0.10f * u::m,
                  0.06f * u::m,
                  safety_yellow);
        emit_box (lift,
                  -0.78f * u::m,
                  -0.58f * u::m,
                  -0.34f * u::m,
                  -0.58f * u::m,
                  0.14f * u::m,
                  -0.14f * u::m,
                  safety_orange);
        emit_box (lift,
                  0.58f * u::m,
                  -0.58f * u::m,
                  -0.34f * u::m,
                  0.78f * u::m,
                  0.14f * u::m,
                  -0.14f * u::m,
                  safety_orange);
        emit_box (lift,
                  -0.36f * u::m,
                  -0.62f * u::m,
                  -0.68f * u::m,
                  0.36f * u::m,
                  0.18f * u::m,
                  -0.22f * u::m,
                  body_green);
        emit_box (lift,
                  -0.39f * u::m,
                  0.16f * u::m,
                  -0.71f * u::m,
                  0.39f * u::m,
                  0.24f * u::m,
                  -0.19f * u::m,
                  chassis_dark);
        lift.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .lifter = r.create_mesh (lift),
          .wheel = model_mesh::bake_wheel (r, fire_truck_model::wheel, nullptr),
        };
      }

      // ------------------------------------------------------------------
      // 2. SWEDISH TIMBER TRUCK (Timmerbil)
      // ------------------------------------------------------------------
      struct TimberTruckMeshes {
        render::MeshPtr body;
        render::MeshPtr crane_boom;
        render::MeshPtr wheel;
      };

      TimberTruckMeshes bake_timber_truck (render::Renderer& r) {
        const DisplayColor cab_blue (0.12f, 0.28f, 0.56f);
        const DisplayColor cab_stripe (0.93f, 0.92f, 0.88f);
        const DisplayColor stake_red (0.78f, 0.14f, 0.12f);
        const DisplayColor chassis_dark (0.16f, 0.17f, 0.19f);
        const DisplayColor deck_steel (0.28f, 0.29f, 0.31f);
        const DisplayColor chrome (0.84f, 0.87f, 0.90f);
        const DisplayColor glass_dark (0.13f, 0.20f, 0.27f);
        const DisplayColor amber (0.96f, 0.56f, 0.08f);
        const DisplayColor lamp_white (0.98f, 0.96f, 0.85f);
        const DisplayColor lamp_red (0.84f, 0.12f, 0.10f);

        render::DrawList dl;
        render::DrawState solid;
        solid.cull = false;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);

        dl.material (0.38f, 0.48f, 0.10f);
        emit_box (dl,
                  -1.04f * u::m,
                  0.24f * u::m,
                  -3.55f * u::m,
                  1.04f * u::m,
                  0.68f * u::m,
                  3.00f * u::m,
                  chassis_dark);
        emit_box (dl,
                  -1.16f * u::m,
                  0.22f * u::m,
                  2.90f * u::m,
                  1.16f * u::m,
                  0.56f * u::m,
                  3.16f * u::m,
                  chassis_dark);
        emit_box (dl,
                  -1.14f * u::m,
                  0.66f * u::m,
                  -3.45f * u::m,
                  1.14f * u::m,
                  0.82f * u::m,
                  0.88f * u::m,
                  deck_steel);

        dl.material (0.18f, 0.26f, 0.50f);
        emit_box (dl,
                  -1.10f * u::m,
                  0.68f * u::m,
                  1.08f * u::m,
                  1.10f * u::m,
                  2.66f * u::m,
                  3.00f * u::m,
                  cab_blue);
        emit_box (dl,
                  -1.12f * u::m,
                  1.24f * u::m,
                  1.10f * u::m,
                  1.12f * u::m,
                  1.42f * u::m,
                  3.02f * u::m,
                  cab_stripe);
        dl.material (0.35f, 0.42f, 0.12f);
        emit_box (dl,
                  -1.12f * u::m,
                  0.82f * u::m,
                  0.84f * u::m,
                  1.12f * u::m,
                  2.78f * u::m,
                  0.98f * u::m,
                  chassis_dark);
        dl.material (0.82f, 0.18f, 0.40f);
        for (const int side : { -1, 1 })
          emit_cyl_y (dl,
                      static_cast<float> (side) * 1.04f * u::m,
                      0.96f * u::m,
                      0.78f * u::m,
                      3.18f * u::m,
                      0.07f * u::m,
                      0.07f * u::m,
                      8,
                      chrome);

        dl.material (0.45f, 0.30f, 0.20f);
        emit_box (dl,
                  -0.82f * u::m,
                  0.72f * u::m,
                  2.99f * u::m,
                  0.82f * u::m,
                  1.32f * u::m,
                  3.05f * u::m,
                  chassis_dark);
        for (int g = 0; g < 4; ++g) {
          const meters_t gy =
            0.78f * u::m + static_cast<float> (g) * 0.14f * u::m;
          emit_box (dl,
                    -0.76f * u::m,
                    gy,
                    3.04f * u::m,
                    0.76f * u::m,
                    gy + 0.045f * u::m,
                    3.08f * u::m,
                    chrome);
        }
        emit_box (dl,
                  0.78f * u::m,
                  0.68f * u::m,
                  3.00f * u::m,
                  1.05f * u::m,
                  0.88f * u::m,
                  3.07f * u::m,
                  lamp_white);
        emit_box (dl,
                  -1.05f * u::m,
                  0.68f * u::m,
                  3.00f * u::m,
                  -0.78f * u::m,
                  0.88f * u::m,
                  3.07f * u::m,
                  lamp_white);
        dl.material (0.10f, 0.12f, 0.70f);
        emit_box (dl,
                  -0.98f * u::m,
                  1.56f * u::m,
                  2.98f * u::m,
                  0.98f * u::m,
                  2.40f * u::m,
                  3.04f * u::m,
                  glass_dark);
        emit_box (dl,
                  1.07f * u::m,
                  1.56f * u::m,
                  1.48f * u::m,
                  1.13f * u::m,
                  2.34f * u::m,
                  2.68f * u::m,
                  glass_dark);
        emit_box (dl,
                  -1.13f * u::m,
                  1.56f * u::m,
                  1.48f * u::m,
                  -1.07f * u::m,
                  2.34f * u::m,
                  2.68f * u::m,
                  glass_dark);
        dl.material (0.20f, 0.28f, 0.35f);
        emit_box (dl,
                  -1.08f * u::m,
                  2.42f * u::m,
                  2.98f * u::m,
                  1.08f * u::m,
                  2.58f * u::m,
                  3.16f * u::m,
                  cab_blue);
        for (const int side : { -1, 1 })
          emit_cyl_y (dl,
                      static_cast<float> (side) * 0.76f * u::m,
                      2.24f * u::m,
                      2.66f * u::m,
                      2.90f * u::m,
                      0.11f * u::m,
                      0.09f * u::m,
                      8,
                      amber);

        // 4 pairs of tall safety-red steel timber stanchion stakes (bankar)!
        dl.material (0.30f, 0.32f, 0.30f);
        for (const meters_t bz :
             { 0.32f * u::m, -0.68f * u::m, -1.68f * u::m, -2.68f * u::m }) {
          emit_box (dl,
                    -1.16f * u::m,
                    0.82f * u::m,
                    bz - 0.10f * u::m,
                    1.16f * u::m,
                    0.98f * u::m,
                    bz + 0.10f * u::m,
                    stake_red);
          for (const int side : { -1, 1 }) {
            const meters_t sx = static_cast<float> (side) * 1.08f * u::m;
            // The stake sockets transfer the load into the crossmember.
            emit_box (dl,
                      sx - 0.115f * u::m,
                      0.88f * u::m,
                      bz - 0.11f * u::m,
                      sx + 0.115f * u::m,
                      1.24f * u::m,
                      bz + 0.11f * u::m,
                      chassis_dark);
            emit_box (dl,
                      sx - 0.072f * u::m,
                      2.53f * u::m,
                      bz - 0.072f * u::m,
                      sx + 0.072f * u::m,
                      2.61f * u::m,
                      bz + 0.072f * u::m,
                      cab_stripe);
            emit_box (dl,
                      sx - 0.065f * u::m,
                      0.88f * u::m,
                      bz - 0.065f * u::m,
                      sx + 0.065f * u::m,
                      2.76f * u::m,
                      bz + 0.065f * u::m,
                      stake_red);
          }
        }
        emit_cyl_y (dl,
                    m0,
                    -3.18f * u::m,
                    0.82f * u::m,
                    1.72f * u::m,
                    0.22f * u::m,
                    0.19f * u::m,
                    8,
                    stake_red);
        emit_box (dl,
                  0.78f * u::m,
                  0.56f * u::m,
                  -3.58f * u::m,
                  1.04f * u::m,
                  0.74f * u::m,
                  -3.50f * u::m,
                  lamp_red);
        emit_box (dl,
                  -1.04f * u::m,
                  0.56f * u::m,
                  -3.58f * u::m,
                  -0.78f * u::m,
                  0.74f * u::m,
                  -3.50f * u::m,
                  lamp_red);
        dl.state (render::DrawState ());

        // Folding rear hydraulic timber crane arm.
        render::DrawList crane;
        crane.state (solid);
        crane.lit (true);
        crane.fogged (true);
        crane.material (0.32f, 0.30f, 0.32f);
        emit_box (crane,
                  -0.14f * u::m,
                  m0,
                  -0.14f * u::m,
                  0.14f * u::m,
                  1.38f * u::m,
                  0.14f * u::m,
                  stake_red);
        emit_box (crane,
                  -0.11f * u::m,
                  1.22f * u::m,
                  -1.65f * u::m,
                  0.11f * u::m,
                  1.44f * u::m,
                  0.12f * u::m,
                  stake_red);
        emit_box (crane,
                  -0.09f * u::m,
                  0.45f * u::m,
                  -1.72f * u::m,
                  0.09f * u::m,
                  1.34f * u::m,
                  -1.52f * u::m,
                  chassis_dark);
        emit_box (crane,
                  -0.34f * u::m,
                  0.14f * u::m,
                  -1.82f * u::m,
                  -0.18f * u::m,
                  0.54f * u::m,
                  -1.44f * u::m,
                  amber);
        emit_box (crane,
                  0.18f * u::m,
                  0.14f * u::m,
                  -1.82f * u::m,
                  0.34f * u::m,
                  0.54f * u::m,
                  -1.44f * u::m,
                  amber);
        crane.state (render::DrawState ());

        return {
          .body = r.create_mesh (dl),
          .crane_boom = r.create_mesh (crane),
          .wheel = model_mesh::bake_wheel (r, fire_truck_model::wheel, nullptr),
        };
      }

    }
  }

  void render_garbage_truck (const FleetScene& scene,
                             const CarPose& pose,
                             const Riders&,
                             const GarbageTruckEquip& equip,
                             std::uint64_t base) {
    using namespace work_truck_parts;
    static const render::Renderer* cached_r = nullptr;
    static GarbageTruckMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_garbage_truck (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);
    draw_heavy_wheels (scene.r, frame, pose, *meshes.wheel, base);

    const radians_t lift_ang =
      (-1.65f * std::sin (equip.compactor_phase.numerical_value_in (one) *
                          3.14159265f)) *
      u::rad;
    const Mat4 lift_xf = frame *
                         Mat4::translation (Vec3 (0.0f, 1.38f, -3.22f)) *
                         Mat4::rotation (lift_ang, Vec3 (1.0f, 0.0f, 0.0f));
    scene.r.draw_mesh (*meshes.lifter, lift_xf, base + 2);
  }

  void render_garbage_truck_beacons (render::Renderer& renderer,
                                     const CarPose& pose,
                                     const GarbageTruckEquip& equip,
                                     const position_t& camera,
                                     seconds_t time) {
    using namespace work_truck_parts;
    if (!equip.lights_on)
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

    const std::array<displacement_t, 3> pts {
      displacement (Vec3 (0.72f, 2.66f, 2.18f)),
      displacement (Vec3 (-0.72f, 2.66f, 2.18f)),
      displacement (Vec3 (0.0f, 2.64f, -2.55f)),
    };
    for (std::size_t i = 0; i < pts.size (); ++i) {
      const radians_t phase =
        (seconds_value (time) * 9.5f + static_cast<float> (i) * 2.1f) * u::rad;
      const proportion_t flash =
        std::pow (0.5f + 0.5f * libm::sin (phase), 2.5f) * proportion[one];
      const position_t p =
        position (frame.transform_point (displacement_value (pts[i])));
      emit_halo (dl,
                 camera,
                 p,
                 (0.45f + 0.55f * flash.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.56f, 0.08f),
                 (0.28f + 0.65f * flash.numerical_value_in (one)) *
                   proportion[one]);
    }
    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

  void render_timber_truck (const FleetScene& scene,
                            const CarPose& pose,
                            const Riders&,
                            const TimberTruckEquip& equip,
                            std::uint64_t base) {
    using namespace work_truck_parts;
    static const render::Renderer* cached_r = nullptr;
    static TimberTruckMeshes meshes;
    if (cached_r != &scene.r || !meshes.body) {
      meshes = bake_timber_truck (scene.r);
      cached_r = &scene.r;
    }
    const Mat4 frame = body_frame_for (pose);
    scene.r.draw_mesh (*meshes.body, frame, base + 1);
    draw_heavy_wheels (scene.r, frame, pose, *meshes.wheel, base);

    const Mat4 crane_xf =
      frame * Mat4::translation (Vec3 (0.0f, 1.70f, -3.18f)) *
      Mat4::rotation (equip.crane_yaw, Vec3 (0.0f, 1.0f, 0.0f)) *
      Mat4::rotation (equip.boom_pitch, Vec3 (1.0f, 0.0f, 0.0f));
    scene.r.draw_mesh (*meshes.crane_boom, crane_xf, base + 2);

    static constexpr std::array<std::pair<meters_t, meters_t>, 10> slots { {
      { -0.68f * u::m, 1.18f * u::m },
      { -0.22f * u::m, 1.18f * u::m },
      { 0.24f * u::m, 1.18f * u::m },
      { 0.68f * u::m, 1.18f * u::m },
      { -0.46f * u::m, 1.56f * u::m },
      { 0.00f * u::m, 1.56f * u::m },
      { 0.46f * u::m, 1.56f * u::m },
      { -0.24f * u::m, 1.94f * u::m },
      { 0.24f * u::m, 1.94f * u::m },
      { 0.00f * u::m, 2.30f * u::m },
    } };
    static const std::array<DisplayColor, 3> barks {
      DisplayColor (0.48f, 0.28f, 0.16f),
      DisplayColor (0.76f, 0.74f, 0.68f),
      DisplayColor (0.29f, 0.21f, 0.15f),
    };
    const DisplayColor cut_wood (0.91f, 0.80f, 0.58f);
    const std::size_t n = std::min (equip.log_count, slots.size ());
    if (n > 0) {
      scene.dl.push ();
      scene.dl.mult (frame);
      scene.dl.lit (true);
      scene.dl.fogged (true);
      for (std::size_t i = 0; i < n; ++i) {
        const auto [lx, ly] = slots[i];
        const meters_t r = (0.20f - 0.01f * static_cast<float> (i % 3)) * u::m;
        emit_cyl_z (scene.dl,
                    lx,
                    ly,
                    -2.95f * u::m,
                    0.76f * u::m,
                    r,
                    r * 0.92f,
                    8,
                    barks[i % barks.size ()],
                    cut_wood);
      }
      scene.dl.pop ();
    }
  }

  void render_timber_truck_beacons (render::Renderer& renderer,
                                    const CarPose& pose,
                                    const TimberTruckEquip& equip,
                                    const position_t& camera,
                                    seconds_t time) {
    using namespace work_truck_parts;
    if (!equip.lights_on)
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

    for (int side = 0; side < 2; ++side) {
      const meters_t sx = (side == 0 ? 0.76f : -0.76f) * u::m;
      const radians_t phase =
        (seconds_value (time) * 10.0f + static_cast<float> (side) * 3.14159f) *
        u::rad;
      const proportion_t flash =
        std::pow (0.5f + 0.5f * libm::sin (phase), 2.5f) * proportion[one];
      const position_t p = position (
        frame.transform_point (Vec3 (meters_value (sx), 2.86f, 2.24f)));
      emit_halo (dl,
                 camera,
                 p,
                 (0.45f + 0.55f * flash.numerical_value_in (one)) * u::m,
                 DisplayColor (1.0f, 0.58f, 0.08f),
                 (0.28f + 0.65f * flash.numerical_value_in (one)) *
                   proportion[one]);
    }
    dl.end ();
    if (!dl.empty ())
      renderer.draw_list (dl);
  }

}
