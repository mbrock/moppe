#include <moppe/game/work_equipment.hh>

#include <moppe/game/crane_truck.hh>
#include <moppe/game/crane_truck_model.hh>
#include <moppe/game/fire_truck.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/garbage_truck_model.hh>
#include <moppe/game/harvester_model.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/ice_cream_truck_model.hh>
#include <moppe/game/machine.hh>
#include <moppe/game/timber_truck_model.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>

namespace moppe::game {
  std::array<Outrigger, 4> outriggers (const Mat4& frame,
                                       const CraneTruckEquip& equip) {
    namespace m = crane_truck_model;
    // The beams slide out before the jacks go down.
    const meters_t slid (
      0.95f * u::m *
      band (0.0f * proportion[one], 0.2f * proportion[one], equip.raised));
    const meters_t down (
      0.60f * u::m *
      band (0.18f * proportion[one], 0.38f * proportion[one], equip.raised));
    std::array<Outrigger, 4> legs;
    int i = 0;
    for (const auto& at : { m::outrigger_front_left,
                            m::outrigger_front_right,
                            m::outrigger_rear_left,
                            m::outrigger_rear_right }) {
      const radians_t outward = (at[0] > 0 ? 0.0f : PI) * u::rad;
      const Mat4 beam = frame * Mat4::translation (at) *
                        Mat4::rotation (outward, Vec3 (0, 1, 0)) *
                        Mat4::translation (Vec3 (meters_value (slid), 0, 0));
      legs[i++] = {
        beam, beam * Mat4::translation (Vec3 (0, -meters_value (down), 0))
      };
    }
    return legs;
  }

  Mat4 bin_lifter (const Mat4& frame, const GarbageTruckEquip& equip) {
    const radians_t tip =
      2.1f *
      libm::sin (PI * equip.compactor_phase.numerical_value_in (one) * u::rad) *
      u::rad;
    return frame * Mat4::translation (garbage_truck_model::lifter_pivot) *
           Mat4::rotation (tip, Vec3 (1, 0, 0));
  }

  TimberArm timber_arm (const Mat4& frame, const TimberTruckEquip& equip) {
    namespace m = timber_truck_model;
    const Mat4 column = frame * Mat4::translation (m::crane_base) *
                        Mat4::rotation (equip.crane_yaw, Vec3 (0, 1, 0));
    const Mat4 boom = column *
                      Mat4::translation (m::crane_hinge - m::crane_base) *
                      Mat4::rotation (equip.boom_pitch, Vec3 (1, 0, 0));
    const Mat4 grapple = boom *
                         Mat4::translation (m::crane_tip - m::crane_hinge) *
                         Mat4::rotation (-equip.boom_pitch, Vec3 (1, 0, 0));
    return { column, boom, grapple };
  }

  HarvesterArm harvester_arm (const Mat4& frame, const HarvesterEquip& equip) {
    namespace m = harvester_model;
    const Mat4 boom = frame * Mat4::translation (m::crane_base) *
                      Mat4::rotation (-equip.crane_yaw, Vec3 (0, 1, 0)) *
                      Mat4::rotation (-equip.boom_pitch, Vec3 (1, 0, 0));
    const Mat4 stick = boom *
                       Mat4::translation (m::crane_elbow - m::crane_base) *
                       Mat4::rotation (-equip.stick_pitch, Vec3 (1, 0, 0));
    // The gimbal cancels both pitches before the head spins.
    const Mat4 head =
      stick * Mat4::translation (m::crane_tip - m::crane_elbow) *
      Mat4::rotation (equip.boom_pitch + equip.stick_pitch, Vec3 (1, 0, 0)) *
      Mat4::rotation (equip.head_spin, Vec3 (0, 1, 0));
    return { boom, stick, head };
  }

  HeldStem held_stem (const Mat4& head, const CarriedTree& tree) {
    const meters_t len = std::clamp (tree.length, 3.0f * u::m, 6.2f * u::m);
    return { position (head.transform_point (
               Vec3 (-meters_value (len) * 0.28f, -0.68f, 0.24f))),
             position (head.transform_point (
               Vec3 (meters_value (len) * 0.72f, -0.44f, 0.24f))),
             std::clamp (tree.radius, 0.14f * u::m, 0.30f * u::m) };
  }

  void GameSession::sync_part (WorkPart& part,
                               seconds_t dt,
                               const Mat4& frame,
                               b3Vec3 centre,
                               b3Vec3 h,
                               bool present,
                               int group) {
    auto& body = part.body;
    if (B3_IS_NON_NULL (body) && (!present || h.x != part.half.x ||
                                  h.y != part.half.y || h.z != part.half.z)) {
      b3DestroyBody (body);
      body = b3_nullBodyId;
    }
    if (!present)
      return;
    const auto p =
      b3ToPos (mov::to_b3 (frame.transform_point (mov::from_b3 (centre))));
    const auto axis = [&] (int column) {
      return b3Normalize (
        { frame.at (column, 0), frame.at (column, 1), frame.at (column, 2) });
    };
    const b3Matrix3 axes { axis (0), axis (1), axis (2) };
    const auto q = b3MakeQuatFromMatrix (&axes);
    if (B3_IS_NULL (body)) {
      auto def = b3DefaultBodyDef ();
      def.type = b3_kinematicBody;
      def.position = p;
      def.rotation = q;
      body = b3CreateBody (m_physics.id (), &def);
      auto shape = b3DefaultShapeDef ();
      shape.filter.categoryBits = 8;
      shape.filter.maskBits = 4 | 8 | mov::loose_bit;
      shape.filter.groupIndex = group;
      const auto hull = b3MakeBoxHull (h.x, h.y, h.z);
      b3CreateHullShape (body, &shape, &hull.base);
      part.half = h;
      return;
    }
    // Drive the solver over all the fleet's substeps. A wrap or a
    // teleport must not plough through everything between the two poses.
    constexpr speed_t max_sweep = 90.f * u::m / u::s;
    const auto travel =
      b3Length (b3SubPos (p, b3Body_GetPosition (body))) * u::m;
    if (dt > seconds_t {} && travel <= max_sweep * dt)
      b3Body_SetTargetTransform (body, { p, q }, seconds_value (dt), true);
    else {
      b3Body_SetTransform (body, p, q);
      b3Body_SetLinearVelocity (body, {});
      b3Body_SetAngularVelocity (body, {});
    }
  }

  void GameSession::sync_work_equipment (seconds_t dt) {
    // Each call site owns a stable slot, even with its load absent. Never
    // sweep one accessory from a different accessory's last position.
    std::size_t next = 0;
    const auto box = [&] (Machine owner,
                          const Mat4& frame,
                          b3Vec3 centre,
                          b3Vec3 half,
                          bool present = true) {
      if (next == m_work_parts.size ())
        m_work_parts.emplace_back ();
      const auto size =
        owner == Machine::helicopter
          ? 1.f * scale_factor[one]
          : m_logic.m_customization.avatar.vehicle_scale (owner);
      sync_part (m_work_parts[next++],
                 dt,
                 frame,
                 centre,
                 b3MulSV (size.numerical_value_in (one), half),
                 present,
                 -1 - static_cast<int> (owner));
    };
    const auto frame = [&] (Machine owner, const mov::Car& truck) {
      const auto size = m_logic.m_customization.avatar.vehicle_scale (owner);
      return model_mesh::body_frame (
               truck.position (), truck.forward (), truck.up ()) *
             Mat4::scaling (Vec3 (1, 1, 1) * size.numerical_value_in (one));
    };
    const auto& equip = m_logic.m_equip;
    constexpr auto fire = Machine::fire_truck;
    const auto& engine = fire_truck ();
    const auto cannon = cannon_frames (
      { .position = engine.position (),
        .forward = engine.forward (),
        .up = engine.up (),
        .scale = m_logic.m_customization.avatar.vehicle_scale (fire) },
      equip.fire_truck);
    box (fire, cannon.turret, { 0, .15f, 0 }, { .22f, .15f, .18f });
    box (fire, cannon.barrel, { 0, 0, .4f }, { .09f, .09f, .56f });

    // The cone is round. Keep its collision still as the stripes spin.
    constexpr auto ice = Machine::ice_cream_truck;
    const auto cone = frame (ice, ice_cream_truck ()) *
                      Mat4::translation (ice_cream_truck_model::cone_base);
    box (ice, cone, { 0, .31f, 0 }, { .22f, .31f, .22f });
    box (ice, cone, { 0, 1.f, 0 }, { .37f, .38f, .37f });
    box (ice, cone, { 0, 1.6f, 0 }, { .19f, .22f, .19f });

    constexpr auto crane = Machine::crane_truck;
    const auto truck = frame (crane, crane_truck ());
    const auto rig = crane_pose (equip.crane_truck);
    box (
      crane, truck * rig.turntable, { 0, .95f, -.32f }, { .73f, .83f, .82f });
    const auto boom = truck * rig.boom;
    box (crane, boom, { 0, -.06f, 2.6f }, { .23f, .25f, 2.95f });
    box (crane,
         boom,
         { 0, -.06f, 2.88f + .5f * meters_value (rig.extension) },
         { .185f, .205f, 2.78f });
    box (crane,
         boom,
         { 0, -.06f, 3.1f + meters_value (rig.extension) },
         { .14f, .16f, 2.9f });
    const auto load = equip.crane_truck.load;
    const auto hook = load
                        ? machine_body (*load).point (machine_kind (*load).ring)
                        : crane_hook (*this);
    box (crane,
         Mat4::translation (position_value (hook)),
         { 0, .23f, 0 },
         { .14f, .26f, .13f });
    for (const auto& leg : outriggers (truck, equip.crane_truck)) {
      box (crane, leg.beam, { -.55f, 0, 0 }, { .6f, .095f, .11f });
      box (crane, leg.beam, { .05f, .02f, 0 }, { .085f, .24f, .1f });
      box (crane, leg.jack, { .05f, -.08f, 0 }, { .08f, .28f, .08f });
      box (crane, leg.jack, { .05f, -.34f, 0 }, { .17f, .025f, .17f });
    }
    constexpr auto timber = Machine::timber_truck;
    const auto arm =
      timber_arm (frame (timber, timber_truck ()), equip.timber_truck);
    box (timber, arm.column, { 0, 1.16f, 0 }, { .17f, 1.16f, .17f });
    box (timber, arm.boom, { 0, 0, 1.3f }, { .13f, .15f, 1.3f });
    box (timber, arm.grapple, { 0, -.38f, 0 }, { .36f, .38f, .18f });

    constexpr auto forest = Machine::harvester;
    const auto saw =
      harvester_arm (frame (forest, harvester ()), equip.harvester);
    const auto link = [&] (const Mat4& joint, displacement_t end) {
      const auto pitch = -libm::atan2 (y_of (end), z_of (end));
      const auto span = meters_value (end.magnitude () * .5f);
      box (forest,
           joint * Mat4::rotation (pitch, Vec3 (1, 0, 0)),
           { 0, 0, span },
           { .16f, .16f, span });
    };
    namespace m = harvester_model;
    link (saw.boom, displacement (m::crane_elbow - m::crane_base));
    link (saw.stick, displacement (m::crane_tip - m::crane_elbow));
    box (forest, saw.head, { 0, -.57f, .18f }, { .42f, .57f, .38f });
    const auto& tree = equip.harvester.held_tree;
    const auto stem =
      held_stem (Mat4::identity (), tree.value_or (CarriedTree {}));
    const displacement_t delta =
      quantity_cast<isq::displacement> (stem.crown - stem.butt);
    const auto angle = libm::atan2 (y_of (delta), x_of (delta));
    const auto radius = meters_value (stem.radius);
    box (
      forest,
      saw.head *
        Mat4::translation (position_value (stem.butt + as_move (delta * .5f))) *
        Mat4::rotation (angle, Vec3 (0, 0, 1)),
      {},
      { meters_value (delta.magnitude () * .5f), radius, radius },
      tree.has_value ());

    constexpr auto garbage = Machine::garbage_truck;
    const auto& packer = equip.garbage_truck;
    const auto lift = bin_lifter (frame (garbage, garbage_truck ()), packer);
    box (garbage, lift, { 0, -.18f, -.06f }, { .43f, .22f, .08f });
    box (garbage,
         lift,
         { 0, -.65f, -.46f },
         { .29f, .48f, .36f },
         packer.compacting || packer.compactor_phase > proportion_t {});

    // The pickup always draws the trailer. Only the cargo comes and goes.
    constexpr auto tow = Machine::pickup;
    const auto bed = frame (tow, pickup ());
    box (tow, bed, { 0, .45f, -3.05f }, { .05f, .05f, .55f });
    box (tow, bed, { 0, .49f, -5.1f }, { .86f, .09f, 1.48f });
    for (int side : { -1, 1 })
      box (tow, bed, { side * .95f, .34f, -5.1f }, { .1f, .34f, .33f });
    box (tow,
         bed,
         { 0, 1.f, -5.1f },
         { .47f, .43f, 1.18f },
         equip.water_cargo.ski);
    box (tow,
         bed,
         { 0, 1.12f, -1.52f },
         { .45f, .32f, 1.f },
         equip.water_cargo.boat);
    box (tow,
         bed,
         { 0, .98f, -1.52f },
         { .47f, .43f, .96f },
         m_logic.m_jeep_in_pickup);

    // Slung machines keep their dynamic rigs. Only the water bucket needs
    // its own contact, driven by the pendulum rather than the helicopter.
    const auto r = meters_value (HeliBucket::bucket_height * .5f);
    box (Machine::helicopter,
         Mat4::translation (position_value (m_logic.m_heli_bucket_pos)),
         {},
         { r, r, r },
         m_logic.m_heli_bucket);
  }
}
