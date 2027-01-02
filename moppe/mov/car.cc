#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/car.hh>
#include <moppe/mov/ground_patch.hh>
#include <moppe/mov/rig_world.hh>

#include <algorithm>
#include <cmath>

#include <box3d/box3d.h>

namespace moppe::mov {
  namespace {
    // Kept in a namespace of its own: the engine is a unity build.
    namespace car_rig {
      // Box3D mixes two shapes' friction as a geometric mean, so the tyre
      // carries the square of the wanted coefficient against unit ground
      // friction.
      constexpr friction_coefficient_t ground_friction =
        1.0f * isq::static_friction_coefficient[one];
      constexpr proportion_t traction_share = 0.9f * proportion[one];

      // The ground patch, as the bike's: samples at half the terrain
      // lattice spacing, recentred long before a wheel nears its edge.
      constexpr int patch_samples = 97;
      constexpr meters_t patch_recentre_distance = 24.0f * u::m;
      constexpr meters_t trunk_reach = 72.0f * u::m;

      constexpr std::uint64_t ground_bit = 1;
      constexpr std::uint64_t trunk_bit = 2;
      constexpr std::uint64_t wheel_bit = 4;
      constexpr std::uint64_t chassis_bit = 8;

      Vec3 axle_of (const CarRig& rig, int wheel) {
        const meters_t track = wheel < 2 ? rig.front_track : rig.rear_track;
        const meters_t across = wheel % 2 == 0 ? track : -track;
        const meters_t along = wheel < 2 ? rig.axle : -rig.axle;
        return Vec3 (meters_value (across), 0.0f, meters_value (along));
      }
    }
  }

  struct Car::Impl {
    const CarRig stock;
    CarRig rig;
    scale_factor_t size = 1.f * scale_factor[one];
    GroundPatch patch;
    frequency_t hertz {};
    damping_ratio_t damping {};

    const TrunkField* trunks = nullptr;
    RigWorld world;
    b3BodyId chassis = b3_nullBodyId;
    std::array<b3BodyId, wheel_count> wheels {};
    std::array<b3JointId, wheel_count> joints {};

    // What is not in the bodies: the controls and the last step's
    // readings.
    State kept;

    Impl (const auto& surface, const CarRig& rig)
        : stock (rig), rig (rig),
          patch (surface,
                 { .ground_friction = car_rig::ground_friction,
                   .obstacle_friction = 0.3f,
                   .obstacle_restitution = 0.15f,
                   .ground_bit = car_rig::ground_bit,
                   .ground_mask = car_rig::wheel_bit | car_rig::chassis_bit,
                   .obstacle_bit = car_rig::trunk_bit,
                   .obstacle_mask = car_rig::chassis_bit,
                   .samples = car_rig::patch_samples,
                   .recentre_distance = car_rig::patch_recentre_distance,
                   .trunk_reach = car_rig::trunk_reach }) {
      wheels.fill (b3_nullBodyId);
      joints.fill (b3_nullJointId);
      tune ();
    }

    void tune () {
      // The joint springs are soft constraints tuned in hertz against
      // the joint's effective mass, which the light wheel dominates.
      // Convert the rate and damping wanted for the sprung chassis into
      // those terms.
      const kilograms_t effective =
        1.0f / (1.0f / rig.wheel_mass + 1.0f / rig.chassis_mass +
                rig.axle * rig.axle / rig.inertia[0] +
                rig.front_track * rig.front_track / rig.inertia[2]);
      const kilograms_t sprung = 0.25f * rig.chassis_mass;
      spring_tuning (sprung * standard_gravity / rig.sag,
                     sprung,
                     effective,
                     rig.sprung_damping_ratio,
                     hertz,
                     damping);
    }

    ~Impl () {
      world.clear (patch);
    }

    b3BodyId create_body (const RigidBodyState& s, bool spins = false) {
      b3BodyDef def = b3DefaultBodyDef ();
      def.type = b3_dynamicBody;
      def.position = to_b3 (s.position);
      def.rotation = quat_of (s.rotation);
      def.linearVelocity = to_b3 (s.linear_velocity);
      def.angularVelocity = to_b3 (s.angular_velocity);
      def.allowFastRotation = spins;
      return world.create (def);
    }

    b3BodyId create_wheel (const RigidBodyState& s, int index) {
      const b3BodyId wheel = create_body (s, rig.fast_wheels);
      b3ShapeDef shape = b3DefaultShapeDef ();
      shape.updateBodyMass = false;
      shape.baseMaterial.friction =
        (rig.tyre_friction * rig.tyre_friction / car_rig::ground_friction)
          .numerical_value_in (one);
      shape.baseMaterial.rollingResistance =
        rig.rolling_resistance.numerical_value_in (one);
      shape.filter.categoryBits = car_rig::wheel_bit;
      shape.filter.maskBits = car_rig::ground_bit;
      world.filter (shape);
      if (index < 2 && rig.ski_half_length > meters_t {}) {
        // A runner slides lengthwise and can rock over a crest on its
        // spindle. Rounded ends don't catch where terrain triangles meet.
        const meters_t keel = 0.065f * u::m * size.numerical_value_in (one);
        const auto y = meters_value (keel - rig.wheel_radius);
        const auto z = meters_value (rig.ski_half_length);
        const b3Capsule ski { { 0, y, -z }, { 0, y, z }, meters_value (keel) };
        shape.baseMaterial.friction = 0.015f;
        b3CreateCapsuleShape (wheel, &shape, &ski);
      } else {
        const b3Sphere sphere { { 0.0f, 0.0f, 0.0f },
                                meters_value (rig.wheel_radius) };
        b3CreateSphereShape (wheel, &shape, &sphere);
      }
      b3Body_SetMassData (
        wheel,
        body_mass (
          rig.wheel_mass,
          Vec3 (),
          { rig.wheel_inertia, rig.wheel_inertia, rig.wheel_inertia }));
      return wheel;
    }

    void create_chassis (const RigidBodyState& s) {
      chassis = create_body (s);
      b3ShapeDef shape = b3DefaultShapeDef ();
      shape.updateBodyMass = false;
      shape.baseMaterial.friction = 0.45f;
      shape.filter.categoryBits = car_rig::chassis_bit;
      shape.filter.maskBits = car_rig::ground_bit | car_rig::trunk_bit;
      world.filter (shape);
      const int boxes =
        std::clamp (rig.box_count, 0, static_cast<int> (rig.boxes.size ()));
      for (int i = 0; i < boxes; ++i) {
        const CarRig::Box& box = rig.boxes[i];
        const b3BoxHull hull = box_hull (box.half, box.centre);
        b3CreateHullShape (chassis, &shape, &hull.base);
      }
      b3Body_SetMassData (
        chassis,
        body_mass (rig.chassis_mass,
                   rig.mass_centre,
                   { rig.inertia[0], rig.inertia[1], rig.inertia[2] }));
      // Restore centre-of-mass velocity after shifting localCenter.
      b3Body_SetLinearVelocity (chassis, to_b3 (s.linear_velocity));
    }

    b3JointId create_suspension (int wheel) {
      const b3Quat frame = suspension_rotation ();
      b3WheelJointDef def = b3DefaultWheelJointDef ();
      def.base.bodyIdA = chassis;
      def.base.bodyIdB = wheels[wheel];
      // Spring zero is top-out, a sag below the standing axle.
      def.base.localFrameA = { to_b3 (
                                 car_rig::axle_of (rig, wheel) -
                                 Vec3 (0.0f, meters_value (rig.sag), 0.0f)),
                               frame };
      def.base.localFrameB = { { 0.0f, 0.0f, 0.0f }, frame };
      def.base.collideConnected = false;
      def.enableSuspensionSpring = true;
      def.suspensionHertz = hertz.numerical_value_in (si::hertz);
      def.suspensionDampingRatio = damping.numerical_value_in (one);
      def.enableSuspensionLimit = true;
      def.lowerSuspensionLimit = -meters_value (rig.sag + rig.bump);
      def.upperSuspensionLimit = 0.0f;
      def.enableSpinMotor = true;
      def.maxSpinTorque = 0.0f;
      def.spinSpeed = 0.0f;
      if (wheel < 2) {
        def.enableSteering = true;
        def.steeringHertz = 6.0f;
        def.steeringDampingRatio = 1.0f;
        def.maxSteeringTorque = 6000.0f * size.numerical_value_in (one);
        def.enableSteeringLimit = true;
        def.lowerSteeringLimit = -(radians_value (rig.full_lock) + 0.1f);
        def.upperSteeringLimit = radians_value (rig.full_lock) + 0.1f;
      }
      return b3CreateWheelJoint (world, &def);
    }

    void build (const State& s) {
      world.clear (patch);
      patch.build (world, trunks, s.ground_column, s.ground_row);
      create_chassis (s.chassis);
      for (int wheel = 0; wheel < wheel_count; ++wheel)
        wheels[wheel] = create_wheel (s.wheels[wheel], wheel);
      for (int wheel = 0; wheel < wheel_count; ++wheel)
        joints[wheel] = create_suspension (wheel);
      kept = s;
      if (s.asleep)
        b3Body_SetAwake (chassis, false);
    }

    State snapshot () const {
      State s = kept;
      s.asleep = !b3Body_IsAwake (chassis);
      s.chassis = read_body (chassis);
      for (int wheel = 0; wheel < wheel_count; ++wheel)
        s.wheels[wheel] = read_body (wheels[wheel]);
      s.ground_column = patch.column ();
      s.ground_row = patch.row ();
      return s;
    }

    void recentre_ground () {
      patch.recentre (world, trunks, from_b3 (b3Body_GetPosition (chassis)));
    }

    Vec3 axis (const Vec3& local) const {
      return from_b3 (
        b3RotateVector (b3Body_GetRotation (chassis), to_b3 (local)));
    }

    Vec3 point (const Vec3& local) const {
      return from_b3 (b3Body_GetWorldPoint (chassis, to_b3 (local)));
    }

    // The standing pose at `at`, level with the highest ground under any
    // wheel so that none starts inside it; the springs settle the rest.
    State standing (const Vec3& at, const Vec3& heading) const {
      const std::array<float, 4> rotation = array_of (level_rotation (heading));
      Vec3 centre = at;
      meters_t highest = -1e30f * u::m;
      for (int wheel = 0; wheel < wheel_count; ++wheel) {
        const Vec3 under =
          at + rotated (rotation, car_rig::axle_of (rig, wheel));
        highest =
          std::max (highest, patch.height (plan_position (plan (under))));
      }
      centre[1] = meters_value (highest + rig.wheel_radius + 0.04f * u::m);
      State s = kept;
      s.chassis = { centre, rotation, Vec3 (), Vec3 () };
      for (int wheel = 0; wheel < wheel_count; ++wheel)
        s.wheels[wheel] = { s.chassis.position +
                              rotated (rotation, car_rig::axle_of (rig, wheel)),
                            rotation,
                            {},
                            {} };
      patch.origin_for (centre, s.ground_column, s.ground_row);
      s.touching.fill (false);
      s.load.fill (newtons_t {});
      s.overturned = seconds_t {};
      s.asleep = false;
      return s;
    }

    void place (const Vec3& at, const Vec3& heading) {
      const State s = standing (at, heading);
      // A car already standing in a world is moved in it; only a patch
      // left far behind costs a rebuild.
      if (B3_IS_NULL (chassis)) {
        build (s);
        return;
      }
      const auto move = [] (b3BodyId body, const RigidBodyState& b) {
        b3Body_SetTransform (body, to_b3 (b.position), quat_of (b.rotation));
        b3Body_SetLinearVelocity (body, to_b3 (b.linear_velocity));
        b3Body_SetAngularVelocity (body, to_b3 (b.angular_velocity));
      };
      b3Body_SetAwake (chassis, true);
      move (chassis, s.chassis);
      for (int wheel = 0; wheel < wheel_count; ++wheel)
        move (wheels[wheel], s.wheels[wheel]);
      kept = s;
      recentre_ground ();
    }

    void prepare (meters_t water_level, proportion_t snow) {
      recentre_ground ();
      const Vec3 forward = axis (Vec3 (0, 0, 1));
      const Vec3 v = from_b3 (b3Body_GetLinearVelocity (chassis));
      const speed_t vf = dot (v, forward) * u::m / u::s;
      const speed_t speed = length (v) * u::m / u::s;
      const meters_t radius = rig.wheel_radius;

      // The wheel is turned less far the faster it goes. The joint steers
      // about its axis down the chassis, so a positive angle turns to the
      // right.
      const magnitude_t fade = speed / rig.lock_fade_speed;
      const radians_t lock = rig.full_lock / (1.0f * one + fade * fade);
      radians_t steer (clamp_control (kept.turn) * lock);
      // Skis need slip to generate bite, unlike rolling tyres.
      const bool skis = rig.ski_half_length > meters_t {};
      if (!skis && !kept.parked && !kept.slung) {
        const meters_t height = radius + y_of (rig.mass_centre);
        const meters_t track = std::min (rig.front_track, rig.rear_track);
        const magnitude_t bank = axis (Vec3 (1, 0, 0))[1] * one;
        const meters_t wheelbase = 2.f * rig.axle;
        steer = road_steer (
          steer, vf, wheelbase, track, height, bank, rig.tyre_friction);
      }
      b3WheelJoint_SetTargetSteeringAngle (joints[0], radians_value (steer));
      b3WheelJoint_SetTargetSteeringAngle (joints[1], radians_value (steer));

      // Engine and brakes through the wheel joints' spin motors: the
      // driven wheels pull, each within what its load lets it put down,
      // and the rest only roll, and brake.
      const control_signal_t drive =
        kept.parked ? control_signal_t {} : clamp_control (kept.drive);
      const newtons_t pull = std::min (
        rig.engine_force,
        newtons_t (rig.engine_power / std::max (abs (vf), 2.0f * u::m / u::s)));
      kept.throttle = abs (drive);
      const int driven = rig.front_drive || skis ? 2 : 4;
      for (int wheel = 0; wheel < wheel_count; ++wheel) {
        const bool front = wheel < 2;
        const bool drives = front ? !skis : !rig.front_drive;
        radians_per_second_t spin {};
        newton_metres_t torque =
          drives ? rig.engine_brake_torque : newton_metres_t {};
        const newton_metres_t grip (car_rig::traction_share *
                                    rig.tyre_friction * kept.load[wheel] *
                                    radius);
        const proportion_t brake_share =
          front ? rig.front_brake_share
                : 1.0f * proportion[one] - rig.front_brake_share;
        if (kept.parked) {
          torque = rig.parking_torque;
        } else if (kept.brake ||
                   (drive * vf < speed_t {} && abs (vf) > 1.5f * u::m / u::s)) {
          // Asking for the other way while still rolling is braking.
          const control_signal_t effort =
            kept.brake ? 1.0f * control_signal[one] : abs (drive);
          torque = newton_metres_t (effort * rig.brake_force * brake_share *
                                    radius / 2.0f);
        } else if (abs (drive) > 0.02f * control_signal[one] && drives) {
          const bool ahead = drive > control_signal_t {};
          const proportion_t share =
            ahead ? 1.0f * proportion[one] : rig.reverse_share;
          const newton_metres_t wanted (abs (drive) * share * pull * radius /
                                        driven);
          if (kept.touching[wheel]) {
            spin = (ahead ? (std::max (vf, speed_t {}) + 20.0f * u::m / u::s) /
                              radius
                          : -rig.reverse_speed / radius) *
                   u::rad;
            torque = std::min (wanted, grip);
          } else {
            // In the air a wheel only revs up to road speed.
            spin =
              (vf + (ahead ? 1.0f : -1.0f) * u::m / u::s) / radius * u::rad;
            torque = rig.free_rev_torque;
          }
        }
        if (skis && front) {
          // The keel bites across the runner, not along it. Limit its
          // reaction by the load on this ski; it cannot steer in the air.
          torque = 55.0f * u::N * u::m * size.numerical_value_in (one);
          const b3BodyId runner = wheels[wheel];
          const auto side =
            from_b3 (b3Body_GetWorldVector (runner, { 1, 0, 0 }));
          const auto motion = from_b3 (b3Body_GetLinearVelocity (runner));
          const speed_t slip = dot (side, motion) * u::m / u::s;
          const newtons_t bite =
            kept.load[wheel] *
            std::clamp (speed_value (slip) / 1.4f, -1.25f, 1.25f);
          const newtons_t scrape =
            kept.load[wheel] *
            (0.03f + 0.52f * (1.0f - snow.numerical_value_in (one))) *
            std::clamp (speed_value (vf), -1.0f, 1.0f);
          b3Body_ApplyForceToCenter (
            runner,
            to_b3 (-side * bite.numerical_value_in (u::N) -
                   forward * scrape.numerical_value_in (u::N)),
            true);
        }
        b3WheelJoint_SetSpinMotorSpeed (
          joints[wheel], spin.numerical_value_in (u::rad / u::s));
        b3WheelJoint_SetMaxSpinTorque (joints[wheel],
                                       newton_metres_value (torque));
      }

      // The air's drag, and water's up to the sills, on the whole mass.
      const auto k = size.numerical_value_in (one);
      const proportion_t wet = std::clamp ((meters_value (water_level) -
                                            point (Vec3 (0, -0.3f * k, 0))[1]) /
                                             (0.8f * k),
                                           0.0f,
                                           1.0f) *
                               proportion[one];
      apply_drag (chassis,
                  v,
                  (rig.air_drag * speed + damping_t (rig.water_drag * wet)) *
                    rig.total_mass ());

      // Hung from the helicopter's line and off the ground, the air on
      // its flanks steadies its swinging and turns its nose the way it
      // is carried.
      const bool aloft = std::none_of (kept.touching.begin (),
                                       kept.touching.end (),
                                       [] (bool touching) { return touching; });
      if (kept.slung && aloft && rig.slung_damping > per_second_t {}) {
        const Vec3 w = from_b3 (b3Body_GetAngularVelocity (chassis));
        Vec3 wanted = w * -per_second_value (rig.slung_damping);
        Vec3 level = v;
        level[1] = 0.0f;
        const speed_t carried = length (level) * u::m / u::s;
        Vec3 nose = forward;
        nose[1] = 0.0f;
        if (carried > 2.0f * u::m / u::s && length2 (nose) > 1e-4f) {
          level = level * (1.0f / speed_value (carried));
          nose = normalized (nose);
          const radians_t off =
            libm::atan2 (cross (nose, level)[1], dot (nose, level));
          wanted[1] += (off * rig.slung_vane *
                        std::min (1.0f * one, carried / (10.0f * u::m / u::s)))
                         .numerical_value_in (u::rad / pow<2> (u::s));
        }
        b3Body_ApplyTorque (
          chassis,
          torque_for (b3Body_GetRotation (chassis), wanted, rig.inertia),
          true);
      }
    }

    void finish (seconds_t dt) {
      // An impact during the step may have woken a parked car.
      if (b3Body_IsAwake (chassis)) {
        const bool supported =
          std::ranges::any_of (kept.touching, std::identity {});
        for (int wheel = 0; wheel < wheel_count; ++wheel)
          kept.touching[wheel] =
            wheel_touches_ground (wheels[wheel], dt, kept.load[wheel]);
        if (!kept.parked && !kept.slung)
          steady_chassis (chassis, kept.touching, supported);
        kept.wheel_spin = rolled (kept.wheel_spin, joints[2], dt);
      }

      // Left on its side or back, it is set on its wheels again.
      if (kept.slung)
        kept.overturned = {};
      else if (needs_righting (chassis, kept.overturned, dt))
        place (point (Vec3 ()), axis (Vec3 (0, 0, 1)));
    }
  };

  Car::Car (const map::SurfaceGeometry& surface, const CarRig& rig)
      : m_impl (std::make_unique<Impl> (surface, rig)) {
    m_impl->place (Vec3 (), Vec3 (0, 0, 1));
  }

  Car::Car (const SampledGround& ground,
            const CarRig& rig,
            const TrunkField& trunks,
            position_t at,
            direction_t heading)
      : m_impl (std::make_unique<Impl> (ground, rig)) {
    m_impl->trunks = &trunks;
    place (at, heading);
  }

  Car::~Car () = default;

  const CarRig& Car::rig () const {
    return m_impl->rig;
  }

  Car::State Car::state () const {
    return m_impl->snapshot ();
  }

  void Car::restore (const State& state) {
    m_impl->build (state);
  }

  void Car::place (position_t at, direction_t heading) {
    m_impl->place (position_value (at), direction_value (heading));
  }

  void Car::shift (plan_displacement_t delta) {
    Impl& m = *m_impl;
    State s = m.snapshot ();
    const Vec3 by = lift (plan_value (delta));
    s.chassis.position = s.chassis.position + by;
    for (RigidBodyState& wheel : s.wheels)
      wheel.position = wheel.position + by;
    m.patch.origin_for (
      s.chassis.position.rounded (), s.ground_column, s.ground_row);
    m.build (s);
  }

  b3WorldId Car::collision_world () const {
    return m_impl->world;
  }

  void Car::join (b3WorldId id, int slot) {
    Impl& m = *m_impl;
    const State s = m.snapshot ();
    m.world.join (id, slot, m.patch);
    m.build (s);
  }

  void Car::set_enabled (bool enabled) {
    m_impl->world.set_enabled (enabled);
  }

  void Car::set_scale (scale_factor_t size) {
    auto& m = *m_impl;
    if (size == m.size)
      return;
    const auto old_radius = m.rig.wheel_radius;
    m.size = size;
    const auto k = size.numerical_value_in (one);
    const auto pace = std::sqrt (k);
    // Keep the driver's mass and available acceleration. Lever arms
    // grow linearly, inertia quadratically and road speed as sqrt(k).
    auto& r = m.rig;
    r = m.stock;
    r.wheel_radius *= k;
    r.axle *= k;
    r.front_track *= k;
    r.rear_track *= k;
    r.mass_centre *= k;
    for (auto& i : r.inertia)
      i *= k * k;
    r.wheel_inertia *= k * k;
    for (auto& box : r.boxes) {
      box.half *= k;
      box.centre *= k;
    }
    r.ski_half_length *= k;
    r.sag *= k;
    r.bump *= k;
    r.engine_power *= pace;
    r.engine_brake_torque *= k;
    r.parking_torque *= k;
    r.free_rev_torque *= k;
    r.lock_fade_speed *= pace;
    r.reverse_speed *= pace;
    r.air_drag /= k;
    m.tune ();
    meters_t reach = r.axle + std::max (r.front_track, r.rear_track) +
                     r.wheel_radius + r.ski_half_length;
    for (int i = 0; i < std::min (r.box_count, int (r.boxes.size ())); ++i) {
      const auto& box = r.boxes[i];
      reach = std::max (
        reach, meters_t (box.centre.magnitude () + box.half.magnitude ()));
    }
    m.patch.cover (reach);
    auto s = m.snapshot ();
    // Keep the ground contact and rebuild every joint together.
    s.chassis.position.metres[1] += meters_value (r.wheel_radius - old_radius);
    for (int i = 0; i < wheel_count; ++i) {
      s.wheels[i] = s.chassis;
      s.wheels[i].position =
        s.chassis.position +
        rotated (s.chassis.rotation, car_rig::axle_of (r, i));
    }
    s.asleep = false;
    m.build (s);
  }

  void Car::set_trunks (const TrunkField* trunks) {
    Impl& m = *m_impl;
    if (trunks == m.trunks)
      return;
    const State s = m.snapshot ();
    m.trunks = trunks;
    m.build (s);
  }

  void Car::set_drive (control_signal_t drive) {
    if (!m_impl->kept.parked && drive != control_signal_t {})
      b3Body_SetAwake (m_impl->chassis, true);
    m_impl->kept.drive = drive;
  }

  void Car::set_turn (control_signal_t turn) {
    m_impl->kept.turn = turn;
  }

  void Car::set_brake (bool brake) {
    m_impl->kept.brake = brake;
  }

  void Car::set_slung (bool slung) {
    State& kept = m_impl->kept;
    if (slung)
      b3Body_SetAwake (m_impl->chassis, true);
    kept.slung = slung;
  }

  void Car::set_parked (bool parked) {
    State& kept = m_impl->kept;
    if (kept.parked && !parked)
      b3Body_SetAwake (m_impl->chassis, true);
    kept.parked = parked;
    if (parked)
      kept.throttle = {};
  }

  void Car::update (seconds_t dt, meters_t water_level, proportion_t snow) {
    in_substeps (dt, [&] (seconds_t h) {
      prepare (h, water_level, snow);
      m_impl->world.step (h);
      finish (h);
    });
  }

  void Car::prepare (seconds_t, meters_t water_level, proportion_t snow) {
    if (asleep ()) {
      if (m_impl->kept.parked && !m_impl->kept.slung)
        return;
      b3Body_SetAwake (m_impl->chassis, true);
    }
    m_impl->prepare (water_level, snow);
  }

  void Car::finish (seconds_t h) {
    m_impl->finish (h);
  }

  position_t Car::position () const {
    return moppe::position (m_impl->point (Vec3 ()));
  }

  direction_t Car::forward () const {
    return unit_direction (m_impl->axis (Vec3 (0, 0, 1)));
  }

  direction_t Car::up () const {
    return unit_direction (m_impl->axis (Vec3 (0, 1, 0)));
  }

  direction_t Car::left () const {
    return unit_direction (m_impl->axis (Vec3 (1, 0, 0)));
  }

  velocity_t Car::velocity () const {
    return moppe::velocity (
      from_b3 (b3Body_GetLinearVelocity (m_impl->chassis)));
  }

  bool Car::grounded () const {
    const auto& touching = m_impl->kept.touching;
    return std::any_of (
      touching.begin (), touching.end (), [] (bool wheel) { return wheel; });
  }

  bool Car::asleep () const {
    return !b3Body_IsAwake (m_impl->chassis);
  }

  kilograms_t Car::mass () const {
    return m_impl->rig.total_mass ();
  }

  void Car::push (position_t at, const impulse_t& impulse) {
    Impl& m = *m_impl;
    b3Body_ApplyLinearImpulse (
      m.chassis, to_b3 (impulse_value (impulse)), world_point (at), true);
  }

  position_t Car::point (const displacement_t& local) const {
    return moppe::position (m_impl->point (
      displacement_value (local) * m_impl->size.numerical_value_in (one)));
  }

  position_t Car::driver_seat () const {
    return point (m_impl->rig.seat);
  }

  position_t Car::passenger_seat () const {
    return point (m_impl->rig.passenger_seat ());
  }

  meters_t Car::wheel_drop (int wheel) const {
    if (wheel < 0 || wheel >= wheel_count)
      return 0.0f * u::m;
    const Impl& m = *m_impl;
    const auto at =
      b3Body_GetLocalPoint (m.chassis, b3Body_GetPosition (m.wheels[wheel]));
    return (car_rig::axle_of (m.rig, wheel)[1] - at.y) * u::m /
           m.size.numerical_value_in (one);
  }

  radians_t Car::steer () const {
    return b3WheelJoint_GetSteeringAngle (m_impl->joints[0]) * u::rad;
  }

  radians_t Car::wheel_spin () const {
    return m_impl->kept.wheel_spin;
  }

  control_signal_t Car::throttle () const {
    return m_impl->kept.throttle;
  }
}
