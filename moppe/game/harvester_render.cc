#include <moppe/game/harvester_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/harvester_model.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/render/forest_kinds.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace harvester_parts {
      struct HarvesterMeshes {
        CarMeshes car;
        render::MeshPtr bogie_wheel;
        render::MeshPtr bogie_track;
        render::MeshPtr crane_boom;
        render::MeshPtr crane_stick;
        render::MeshPtr harvester_head;
      };

      constexpr meters_t bogie_drop = -0.14f * u::m;
      constexpr meters_t bogie_half_span = 0.56f * u::m;
      constexpr scale_factor_t bogie_spin_ratio =
        (0.62f / 0.45f) * scale_factor[one];

      Mat4 machine_frame (const CarPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
               Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                              pose.scale.numerical_value_in (one));
      }

      Mat4 crane_boom_frame (const CarPose& pose, const HarvesterEquip& equip) {
        namespace m = harvester_model;
        return machine_frame (pose) * Mat4::translation (m::crane_base) *
               Mat4::rotation (-equip.crane_yaw, Vec3 (0.0f, 1.0f, 0.0f)) *
               Mat4::rotation (-equip.boom_pitch, Vec3 (1.0f, 0.0f, 0.0f));
      }

      Mat4 crane_stick_frame (const CarPose& pose,
                              const HarvesterEquip& equip) {
        namespace m = harvester_model;
        return crane_boom_frame (pose, equip) *
               Mat4::translation (m::crane_elbow - m::crane_base) *
               Mat4::rotation (-equip.stick_pitch, Vec3 (1.0f, 0.0f, 0.0f));
      }

      Mat4 harvester_head_frame (const CarPose& pose,
                                 const HarvesterEquip& equip) {
        namespace m = harvester_model;
        // The harvester head hangs on a free gimbal clevis below the stick
        // tip, so counter-rotate boom + stick pitch to keep it vertical.
        const radians_t plumb_pitch = equip.boom_pitch + equip.stick_pitch;
        return crane_stick_frame (pose, equip) *
               Mat4::translation (m::crane_tip - m::crane_elbow) *
               Mat4::rotation (plumb_pitch, Vec3 (1.0f, 0.0f, 0.0f)) *
               Mat4::rotation (equip.head_spin, Vec3 (0.0f, 1.0f, 0.0f));
      }

      DisplayColor bark_color_for (std::uint8_t species) noexcept {
        switch (species) {
        case std::uint8_t (render::ForestSpecies::Apple):
          return DisplayColor (0.38f, 0.30f, 0.24f);
        case 1: // Broadleaf (Nordic silver birch)
        case 3: // FellBirch
          return DisplayColor (0.76f, 0.74f, 0.68f);
        case 2: // Scots pine (warm reddish-ochre bark)
          return DisplayColor (0.48f, 0.28f, 0.16f);
        case 4: // Snag (weathered silver-grey wood)
          return DisplayColor (0.46f, 0.44f, 0.40f);
        case 5: // Oak
          return DisplayColor (0.36f, 0.32f, 0.25f);
        default: // Conifer (dark Norway spruce bark)
          return DisplayColor (0.28f, 0.20f, 0.14f);
        }
      }

      DisplayColor foliage_color_for (std::uint8_t species) noexcept {
        switch (species) {
        case std::uint8_t (render::ForestSpecies::Apple):
          return DisplayColor (0.41f, 0.53f, 0.16f);
        case 1:
        case 3:
          return DisplayColor (0.88f, 0.66f, 0.16f); // Golden autumn birch
        case 2:
          return DisplayColor (0.16f, 0.34f, 0.17f); // Scots pine needles
        case 5:
          return DisplayColor (0.40f, 0.46f, 0.15f); // Oak
        default:
          return DisplayColor (0.11f, 0.26f, 0.13f); // Deep spruce needles
        }
      }

      // Appends an 8-sided tapered timber cylinder with pale heartwood cut
      // end-caps into `dl`.
      void emit_log_cylinder (render::DrawList& dl,
                              const position_t& p0,
                              const position_t& p1,
                              meters_t r0,
                              meters_t r1,
                              DisplayColor bark,
                              DisplayColor cut_wood) {
        const displacement_t span = quantity_cast<isq::displacement> (p1 - p0);
        if (span.magnitude () < 0.05f * u::m)
          return;
        const direction_t axis = direction_of (span);
        const direction_t ref =
          std::fabs (static_cast<float> (direction_value (axis)[1])) < 0.9f
            ? unit_direction (Vec3 (0.0f, 1.0f, 0.0f))
            : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
        const direction_t u_dir = unit_direction (
          normalized (cross (direction_value (axis), direction_value (ref))));
        const direction_t v_dir = unit_direction (
          cross (direction_value (axis), direction_value (u_dir)));

        constexpr int sides = 8;
        std::array<position_t, sides> ring0 {};
        std::array<position_t, sides> ring1 {};
        std::array<direction_t, sides> norms {};
        for (int i = 0; i < sides; ++i) {
          const radians_t ang =
            (static_cast<float> (i) * (6.2831853f / sides)) * u::rad;
          const direction_t radial = unit_direction (
            direction_value (u_dir) * std::cos (radians_value (ang)) +
            direction_value (v_dir) * std::sin (radians_value (ang)));
          norms[i] = radial;
          ring0[i] =
            p0 + quantity_cast<isq::position_vector> (along (radial, r0));
          ring1[i] =
            p1 + quantity_cast<isq::position_vector> (along (radial, r1));
        }

        dl.begin (render::Prim::Triangles);
        dl.color (bark);
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          dl.normal (direction_value (norms[i]));
          dl.vertex (position_value (ring0[i]));
          dl.normal (direction_value (norms[j]));
          dl.vertex (position_value (ring0[j]));
          dl.normal (direction_value (norms[j]));
          dl.vertex (position_value (ring1[j]));

          dl.normal (direction_value (norms[i]));
          dl.vertex (position_value (ring0[i]));
          dl.normal (direction_value (norms[j]));
          dl.vertex (position_value (ring1[j]));
          dl.normal (direction_value (norms[i]));
          dl.vertex (position_value (ring1[i]));
        }

        // Pale fresh-cut heartwood end-grain discs at both ends.
        dl.color (cut_wood);
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          dl.normal (-direction_value (axis));
          dl.vertex (position_value (p0));
          dl.vertex (position_value (ring0[j]));
          dl.vertex (position_value (ring0[i]));

          dl.normal (direction_value (axis));
          dl.vertex (position_value (p1));
          dl.vertex (position_value (ring1[i]));
          dl.vertex (position_value (ring1[j]));
        }
        dl.end ();
      }

      // Appends a simple faceted foliage crown cluster at the top of a freshly
      // felled tree still held in the harvester's grapple claws.
      void emit_crown_tuft (render::DrawList& dl,
                            const position_t& tip,
                            const direction_t& axis,
                            meters_t radius,
                            DisplayColor foliage) {
        const direction_t ref =
          std::fabs (static_cast<float> (direction_value (axis)[1])) < 0.9f
            ? unit_direction (Vec3 (0.0f, 1.0f, 0.0f))
            : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
        const direction_t u_dir = unit_direction (
          normalized (cross (direction_value (axis), direction_value (ref))));
        const direction_t v_dir = unit_direction (
          cross (direction_value (axis), direction_value (u_dir)));
        const position_t base = tip - quantity_cast<isq::position_vector> (
                                        along (axis, radius * 0.6f));
        const position_t apex = tip + quantity_cast<isq::position_vector> (
                                        along (axis, radius * 1.45f));
        constexpr int sides = 6;
        std::array<position_t, sides> rim {};
        for (int i = 0; i < sides; ++i) {
          const radians_t ang =
            (static_cast<float> (i) * (6.2831853f / sides)) * u::rad;
          const direction_t radial = unit_direction (
            direction_value (u_dir) * std::cos (radians_value (ang)) +
            direction_value (v_dir) * std::sin (radians_value (ang)));
          rim[i] =
            base + quantity_cast<isq::position_vector> (along (radial, radius));
        }
        dl.begin (render::Prim::Triangles);
        dl.color (foliage);
        for (int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          const direction_t n = unit_direction (normalized (
            cross (position_value (rim[j]) - position_value (apex),
                   position_value (rim[i]) - position_value (apex))));
          dl.normal (direction_value (n));
          dl.vertex (position_value (apex));
          dl.vertex (position_value (rim[i]));
          dl.vertex (position_value (rim[j]));
          dl.normal (-direction_value (axis));
          dl.vertex (position_value (base));
          dl.vertex (position_value (rim[j]));
          dl.vertex (position_value (rim[i]));
        }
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
        const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const direction_t raw_right = unit_direction (
          cross (direction_value (world_up), direction_value (view)));
        const direction_t right =
          length2 (direction_value (raw_right)) < 1e-5f
            ? unit_direction (Vec3 (1.0f, 0.0f, 0.0f))
            : unit_direction (normalized (direction_value (raw_right)));
        const direction_t up = unit_direction (
          cross (direction_value (view), direction_value (right)));
        const displacement_t r_vec = along (right, radius);
        const displacement_t u_vec = along (up, radius);
        const auto shift = [] (const position_t& p, const displacement_t& d) {
          return position_value (p + quantity_cast<isq::position_vector> (d));
        };
        dl.color (color, alpha);
        dl.uv (0.0f, 0.0f);
        dl.vertex (shift (center, -r_vec - u_vec));
        dl.uv (1.0f, 0.0f);
        dl.vertex (shift (center, r_vec - u_vec));
        dl.uv (1.0f, 1.0f);
        dl.vertex (shift (center, r_vec + u_vec));
        dl.uv (0.0f, 1.0f);
        dl.vertex (shift (center, -r_vec + u_vec));
      }
    }
  }

  position_t harvester_head_position (const CarPose& pose,
                                      const HarvesterEquip& equip) {
    using namespace harvester_parts;
    const Mat4 head = harvester_head_frame (pose, equip);
    return position (head.transform_point (Vec3 (0.0f, -0.82f, 0.28f)));
  }

  void render_harvester (const FleetScene& scene,
                         const CarPose& pose,
                         const Riders& who,
                         const HarvesterEquip& equip,
                         std::uint64_t base) {
    using namespace harvester_parts;
    namespace m = harvester_model;
    render::Renderer& r = scene.r;
    static const CarModel model {
      .steering_ratio = 4.2f * scale_factor[one],
      .steering_hub = displacement (m::steering_hub),
      .steering_column = displacement (m::steering_column),
      .grip_left = displacement (m::grip_left),
      .grip_right = displacement (m::grip_right),
      .seat_driver = displacement (m::seat_driver),
      .seat_passenger = displacement (m::seat_passenger),
      .pedal_left = displacement (m::pedal_left),
      .pedal_right = displacement (m::pedal_right),
      .footrest_left = displacement (m::footrest_left),
      .footrest_right = displacement (m::footrest_right),
      .wheels = { displacement (m::wheel_fl),
                  displacement (m::wheel_fr),
                  displacement (m::wheel_rl),
                  displacement (m::wheel_rr) },
      .lean = -0.05f * u::rad,
      .sole_tilt = 0.40f * grade[one],
      .knee_ahead = 0.56f * scale_factor[one],
      .knee_out = 0.35f * scale_factor[one],
    };

    const HarvesterMeshes& meshes = model_mesh::styled_cache<HarvesterMeshes> (
      r, model_mesh::active_vehicle_style (), [&r] (const VehiclePaint* style) {
        return HarvesterMeshes {
          .car =
            CarMeshes {
              .body = { { model_mesh::bake_body (r, m::body, style) },
                        { model_mesh::bake (r, m::seats) },
                        { model_mesh::bake (r, m::column) } },
              .steering_wheel = model_mesh::bake (r, m::steering_wheel),
              .wheel = model_mesh::bake_wheel (r, m::wheel, style),
              .draw_rear_wheels = false,
              .glass = { { model_mesh::bake (r, m::glass) } },
            },
          .bogie_wheel = model_mesh::bake_wheel (r, m::bogie_wheel, style),
          .bogie_track = model_mesh::bake (r, m::bogie_track),
          .crane_boom = model_mesh::bake_body (r, m::crane_boom, style),
          .crane_stick = model_mesh::bake_body (r, m::crane_stick, style),
          .harvester_head = model_mesh::bake (r, m::harvester_head),
        };
      });

    // Single-operator forestry cab.
    const JeepRiders riders {
      .driver = who.driver.has_value (),
      .passenger = false,
      .driver_outfit = who.driver.value_or (Outfit::blue_jacket),
      .passenger_outfit = Outfit::blue_jacket,
    };
    render_car (r, scene.dl, pose, riders, base, model, meshes.car);

    // 4-wheel tandem rear bogie with forged steel forestry bogie tracks!
    const Mat4 frame = machine_frame (pose);
    const radians_t about = 3.14159265f * u::rad;
    const radians_t bogie_spin =
      pose.wheel_spin * bogie_spin_ratio.numerical_value_in (one);
    std::uint64_t bogie_id = base + 30;
    for (int side = 0; side < 2; ++side) {
      const bool left = side == 0;
      const int idx = left ? 2 : 3;
      const Vec3 pivot = displacement_value (model.wheels[idx]) -
                         Vec3 (0.0f, meters_value (pose.wheel_drop[idx]), 0.0f);
      const Mat4 mirror = left ? Mat4::rotation (about, Vec3 (0.0f, 1.0f, 0.0f))
                               : Mat4::identity ();
      const Mat4 bogie_frame = frame * Mat4::translation (pivot) * mirror;
      r.draw_mesh (*meshes.bogie_track, bogie_frame, ++bogie_id);
      const radians_t roll = left ? -bogie_spin : bogie_spin;
      for (const meters_t z_off : { bogie_half_span, -bogie_half_span }) {
        const Mat4 w_frame =
          bogie_frame *
          Mat4::translation (
            Vec3 (0.0f, meters_value (bogie_drop), meters_value (z_off))) *
          Mat4::rotation (roll, Vec3 (1.0f, 0.0f, 0.0f));
        r.draw_mesh (*meshes.bogie_wheel, w_frame, ++bogie_id);
      }
    }

    // Articulated 3-piece forestry crane & harvester head.
    const Mat4 boom_xf = crane_boom_frame (pose, equip);
    const Mat4 stick_xf = crane_stick_frame (pose, equip);
    const Mat4 head_xf = harvester_head_frame (pose, equip);
    r.draw_mesh (*meshes.crane_boom, boom_xf, base + 20);
    r.draw_mesh (*meshes.crane_stick, stick_xf, base + 21);
    r.draw_mesh (*meshes.harvester_head, head_xf, base + 22);

    // Draw grabbed tree trunk clamped right inside the harvester head claws!
    const DisplayColor cut_wood (0.91f, 0.80f, 0.58f);
    if (equip.held_tree) {
      const CarriedTree& tree = *equip.held_tree;
      const meters_t len = std::clamp (tree.length, 3.0f * u::m, 6.2f * u::m);
      const meters_t rad = std::clamp (tree.radius, 0.14f * u::m, 0.30f * u::m);
      // Gripped crosswise through the delimbing claws & feed rollers, tilted
      // slightly upward toward the crown tip like a real felled stem!
      const position_t butt = position (head_xf.transform_point (
        Vec3 (-meters_value (len) * 0.28f, -0.68f, 0.24f)));
      const position_t crown = position (head_xf.transform_point (
        Vec3 (meters_value (len) * 0.72f, -0.44f, 0.24f)));
      emit_log_cylinder (scene.dl,
                         butt,
                         crown,
                         rad,
                         rad * 0.62f,
                         bark_color_for (tree.species),
                         cut_wood);
      if (tree.species != 4) {
        const direction_t stem_dir =
          direction_of (quantity_cast<isq::displacement> (crown - butt));
        emit_crown_tuft (scene.dl,
                         crown,
                         stem_dir,
                         rad * 3.4f,
                         foliage_color_for (tree.species));
      }
    }

    // Draw stacked freshly-cut logs cradled on the rear timber bunk!
    if (!equip.bunk_logs.empty ()) {
      // Pyramid slots inside the orange steel stanchion stakes over log_bunk:
      // bottom 3, middle 2, top 1.
      static constexpr std::array<std::pair<float, float>, 6> slots { {
        { -0.42f, 0.14f },
        { 0.00f, 0.14f },
        { 0.42f, 0.14f },
        { -0.22f, 0.46f },
        { 0.22f, 0.46f },
        { 0.00f, 0.76f },
      } };
      const std::size_t count =
        std::min (equip.bunk_logs.size (), slots.size ());
      for (std::size_t i = 0; i < count; ++i) {
        const CarriedTree& log = equip.bunk_logs[i];
        const meters_t r_log =
          std::clamp (log.radius, 0.14f * u::m, 0.20f * u::m);
        const auto [sx, sy] = slots[i];
        const Vec3 base_c = m::log_bunk + Vec3 (sx, sy, 0.0f);
        const position_t front_end =
          position (frame.transform_point (base_c + Vec3 (0.0f, 0.0f, 0.92f)));
        const position_t back_end =
          position (frame.transform_point (base_c + Vec3 (0.0f, 0.0f, -1.25f)));
        emit_log_cylinder (scene.dl,
                           back_end,
                           front_end,
                           r_log,
                           r_log * 0.92f,
                           bark_color_for (log.species),
                           cut_wood);
      }
    }
  }

  void render_harvester_timber (render::DrawList& dl,
                                const HarvesterEquip& equip) {
    using namespace harvester_parts;
    const DisplayColor cut_wood (0.91f, 0.80f, 0.58f);
    for (const CutStump& stump : equip.stumps) {
      const meters_t rad =
        std::clamp (stump.radius, 0.16f * u::m, 0.42f * u::m);
      const position_t p0 =
        position (position_value (stump.root) - Vec3 (0.0f, 0.12f, 0.0f));
      const position_t p1 =
        position (position_value (stump.root) + Vec3 (0.0f, 0.42f, 0.0f));
      emit_log_cylinder (
        dl, p0, p1, rad * 1.24f, rad, bark_color_for (stump.species), cut_wood);
    }
    for (const GroundLog& log : equip.ground_logs) {
      const meters_t half = log.length * 0.5f;
      const position_t p0 = log.centre - quantity_cast<isq::position_vector> (
                                           along (log.axis, half));
      const position_t p1 = log.centre + quantity_cast<isq::position_vector> (
                                           along (log.axis, half));
      emit_log_cylinder (dl,
                         p0,
                         p1,
                         log.radius,
                         log.radius * 0.86f,
                         bark_color_for (log.species),
                         cut_wood);
    }
    // Whole falling or freshly fallen forest trees with lush layered crowns!
    for (const FallenTree& tree : equip.fallen_trees) {
      if (tree.picked_up)
        continue;
      const float c = libm::cos (tree.tilt);
      const float s = libm::sin (tree.tilt);
      const direction_t stem = unit_direction (normalized (
        Vec3 (0.0f, c, 0.0f) + direction_value (tree.fall_dir) * s));
      const position_t butt =
        position (position_value (tree.root) + Vec3 (0.0f, 0.36f, 0.0f));
      const position_t tip =
        butt + quantity_cast<isq::position_vector> (along (stem, tree.length));
      emit_log_cylinder (dl,
                         butt,
                         tip,
                         tree.radius,
                         tree.radius * 0.22f,
                         bark_color_for (tree.species),
                         cut_wood);
      if (tree.species != 4) {
        const DisplayColor foliage = foliage_color_for (tree.species);
        for (int tier = 0; tier < 4; ++tier) {
          const float frac = 0.44f + static_cast<float> (tier) * 0.17f;
          const meters_t crown_r =
            (1.65f - static_cast<float> (tier) * 0.28f) * u::m;
          const position_t pt = butt + quantity_cast<isq::position_vector> (
                                         along (stem, tree.length * frac));
          emit_crown_tuft (dl, pt, stem, crown_r, foliage);
        }
      }
    }
  }

  void render_harvester_beacons (render::Renderer& renderer,
                                 const CarPose& pose,
                                 const HarvesterEquip& equip,
                                 const position_t& camera,
                                 seconds_t time) {
    using namespace harvester_parts;
    namespace m = harvester_model;
    if (!equip.lights_on)
      return;

    // Twin alternating rotating amber forestry warning beacons.
    const radians_t phase = time * (1.65f * PI2 * u::rad / u::s);
    const auto amber = [] (radians_t angle) {
      const magnitude_t sweep = (0.5f + 0.5f * libm::sin (angle)) * one;
      return (0.22f + 0.78f * scalar_value (sweep * sweep)) * proportion[one];
    };

    const render::Texture* disc = soft_disc_texture (renderer);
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
    dl.set_texture (disc);
    dl.begin (render::Prim::Quads);

    const Mat4 frame = machine_frame (pose);
    const auto draw_amber = [&] (displacement_t local_pt, proportion_t k) {
      const position_t at =
        position (frame.transform_point (displacement_value (local_pt)));
      const meters_t core_r =
        (0.22f + 0.20f * k.numerical_value_in (one)) * u::m;
      const meters_t bloom_r =
        (0.65f + 0.78f * k.numerical_value_in (one)) * u::m;
      emit_halo (
        dl, camera, at, core_r, DisplayColor (1.0f, 0.86f, 0.34f), 0.82f * k);
      emit_halo (
        dl, camera, at, bloom_r, DisplayColor (1.0f, 0.48f, 0.04f), 0.32f * k);
    };
    draw_amber (displacement (m::beacon), amber (phase));
    draw_amber (displacement (m::beacon_r), amber (phase + PI * u::rad));

    // Bright LED forestry roof work floodlights illuminating the crane work
    // area.
    for (const position_t& lamp :
         { position (frame.transform_point (m::work_light_l)),
           position (frame.transform_point (m::work_light_r)) }) {
      emit_halo (dl,
                 camera,
                 lamp,
                 0.48f * u::m,
                 DisplayColor (1.0f, 0.97f, 0.86f),
                 0.44f * proportion[one]);
      emit_halo (dl,
                 camera,
                 lamp,
                 1.05f * u::m,
                 DisplayColor (1.0f, 0.92f, 0.72f),
                 0.16f * proportion[one]);
    }

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3110);
  }
}
