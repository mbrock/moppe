// Fleet stepping: watercraft buoyancy and spray, helicopter downwash,
// wheeled-vehicle exhaust and slide dust, machine strain/bumping, and
// parked-vehicle torus wrapping.

#include <moppe/game/game_session_internal.hh>
#include <moppe/profile.hh>
#include <moppe/shared/water_column.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <vector>

namespace moppe::game {
  namespace {
    // A puff of the ground thrown up where a machine heaves or two
    // machines knock together.
    void puff (GameSession& session,
               const position_t& at,
               const velocity_t& moving,
               scale_factor_t strength,
               const GroundCover& ground) {
      Dust::Style burst;
      burst.size = 0.35f * u::m;
      burst.lifetime = 0.9f * u::s;
      burst.downward_acceleration =
        3.0f * isq::acceleration[u::m / pow<2> (u::s)];
      burst.spread = 1.4f * one;
      session.dust ().emit (
        at,
        velocity (velocity_value (moving) * 0.2f + Vec3 (0, 1.5f, 0)),
        std::max (2,
                  static_cast<int> (std::round (
                    (strength * ground.dust).numerical_value_in (one)))),
        ground.dust_color,
        burst);
    }

    // Notes how each machine is getting on, and heaves the one being
    // driven if it is stuck.
    void strain_machines (GameSession& session,
                          seconds_t dt,
                          const GroundCover& ground) {
      GameLogicState& logic = session.logic ();
      const std::optional<Machine> driven = driven_machine (logic.m_doing);
      for_each_machine (
        session.fleet (), [&]<class Body> (Machine machine, Body& body) {
          if (logic.m_equip.water_cargo.carries (machine) ||
              (logic.m_jeep_in_pickup && machine == Machine::jeep))
            return;
          Trouble& trouble = session_detail::trouble_of (logic, machine);
          // On its outriggers the throttle works the crane.
          if (machine == Machine::crane_truck &&
              logic.m_equip.crane_truck.working ()) {
            trouble = { .anchor = body.position () };
            return;
          }
          constexpr bool hull =
            std::same_as<Body, mov::Boat> || std::same_as<Body, mov::JetSki>;
          if constexpr (hull) {
            // Holding station against the current isn't being stuck. The
            // kill cord and the righting timer also take priority over a shove.
            if ((body.afloat () && !body.grounded ()) ||
                direction_value (body.up ())[1] * proportion[one] <
                  mov::capsize_up) {
              trouble = { .anchor = body.position () };
              return;
            }
          }
          // Flying machines lift out of any hole on their own.
          const control_signal_t throttle =
            driven == machine && machine_kind (machine).medium != Medium::air
              ? logic.m_controls.go
              : 0.0f * control_signal[one];
          if (!strain (trouble, body.position (), throttle, dt))
            return;
          velocity_t kick;
          bool dry = true;
          if constexpr (hull) {
            if (!body.grounded ())
              return;
            dry = !body.afloat ();
            // Let the helm choose which side of a rock to slip past.
            // In water, stop at the second shove. A fully beached boat
            // can still work up to the full heave on dry ground.
            const direction_t bow = body.forward ();
            const control_signal_t turn =
              std::clamp (logic.m_controls.turn,
                          -1.f * control_signal[one],
                          1.f * control_signal[one]);
            const direction_t course = unit_direction (
              normalized (direction_value (bow) +
                          cross (direction_value (bow), Vec3 (0, 1, 0)) *
                            turn.numerical_value_in (one)));
            Trouble effort = trouble;
            if (!dry)
              effort.heaves = std::min (effort.heaves, 1);
            kick = heave (effort, course, throttle);
            body.push_off (quantity_cast<isq::impulse> (kick * body.mass ()));
          } else {
            kick = heave (trouble, body.forward (), throttle);
            body.push (body.point (machine_kind (machine).centre),
                       quantity_cast<isq::impulse> (kick * body.mass ()));
          }
          ++trouble.heaves;
          if (dry)
            puff (session,
                  moppe::position (position_value (body.position ()) -
                                   direction_value (body.up ()) * 0.3f),
                  kick,
                  10.0f * scale_factor[one],
                  ground);
          logic.m_shake = std::max (logic.m_shake, 0.05f * u::deg);
          logic.m_shake_time = 0.0f * u::s;
        });
    }

    // Box3D has already exchanged momentum. Take one effect per impact,
    // even when several wheels and hulls met in the same step.
    void impact_effects (GameSession& session, const GroundCover& ground) {
      GameLogicState& logic = session.logic ();
      const auto driven = driven_machine (logic.m_doing);
      const auto events = b3World_GetContactEvents (session.physics ().id ());
      std::array<unsigned, machine_count + 1> seen {};
      for (int i = 0; i < events.hitCount; ++i) {
        const auto& hit = events.hitEvents[i];
        if (hit.approachSpeed < 2.5f)
          continue;
        const auto a = b3Shape_GetFilter (hit.shapeIdA);
        const auto b = b3Shape_GetFilter (hit.shapeIdB);
        if (!(a.categoryBits & 12) || !(b.categoryBits & 12))
          continue;
        const int first = -std::max (a.groupIndex, b.groupIndex);
        const int last = -std::min (a.groupIndex, b.groupIndex);
        if (seen[first] & (1u << last))
          continue;
        seen[first] |= 1u << last;
        puff (session,
              position (mov::from_b3 (hit.point)),
              velocity ((mov::from_b3 (hit.linearVelocityA) +
                         mov::from_b3 (hit.linearVelocityB)) *
                        .5f),
              std::min (8.0f, hit.approachSpeed) * scale_factor[one],
              ground);
        if (driven && (first == 1 + static_cast<int> (*driven) ||
                       last == 1 + static_cast<int> (*driven))) {
          logic.m_shake = std::max (
            logic.m_shake, std::min (0.2f, 0.02f * hit.approachSpeed) * u::deg);
          logic.m_shake_time = 0.0f * u::s;
        }
      }
    }

    // The bow spray moves aft and outboard as the hull rises.
    proportion_t planing_fraction (speed_t speed, speed_t onset, speed_t full) {
      const magnitude_t rise = (speed - onset) / (full - onset);
      return quantity_cast<proportion> (
        std::clamp (rise, 0.f * one, 1.f * one));
    }

    // The boat floats on whatever water lies under it and is carried by
    // its current; driven, its long-tail smokes, throws its rooster tail
    // of spray up behind, and the bow throws water aside at speed.
    void boat_effects (const map::SurfaceGeometry& surface,
                       GameSession& session,
                       seconds_t elapsed) {
      GameLogicState& logic = session.logic ();
      mov::Boat& boat = session.boat ();
      if (logic.m_doing != Doing::driving (Machine::boat))
        return;
      logic.m_odometer += length (velocity_value (boat.velocity ())) *
                          seconds_value (elapsed) * u::m;

      std::uniform_real_distribution<float> chance (0.0f, 1.0f);
      const DisplayColor spray_color (0.86f, 0.92f, 0.97f);
      // Blue-grey smoke off the muffler, more under load and most with
      // the governor tied back.
      const position_t exhaust = boat.point (mov::Boat::tail_point (
        mov::Boat::pivot + displacement (Vec3 (-0.26f, 0.27f, 0.0f)),
        boat.swing (),
        boat.tilt ()));
      if (direction_value (boat.up ())[1] * proportion[one] >=
            mov::capsize_up &&
          chance (logic.m_fx_rng) <
            0.04f + 0.13f * boat.rpm ().numerical_value_in (one)) {
        const proportion_t shade =
          (0.55f + 0.2f * chance (logic.m_fx_rng)) * proportion[one];
        const scale_factor_t s =
          shade.numerical_value_in (one) * scale_factor[one];
        Dust::Style smoke;
        smoke.size = 0.13f * u::m;
        smoke.lifetime = 0.62f * u::s;
        smoke.downward_acceleration =
          -1.2f * isq::acceleration[u::m / pow<2> (u::s)];
        smoke.spread = 0.22f * one;
        session.dust ().emit (
          exhaust,
          velocity (velocity_value (boat.velocity ()) * 0.5f +
                    Vec3 (0, 0.5f, 0)),
          1,
          scale_display (DisplayColor (0.95f, 1.0f, 1.06f), s),
          smoke);
      }

      // The rooster tail: the propeller, running at the surface, throws a
      // plume of water up and back along the shaft.
      const position_t prop = boat.propeller ();
      const meters_t bite = boat.propeller_depth ();
      if (boat.thrust () > 30.0f * u::N && bite > -0.05f * u::m &&
          bite < 0.35f * u::m) {
        const direction_t aft = unit_direction (
          normalized (position_value (prop) -
                      position_value (boat.point (mov::Boat::pivot))));
        const Vec3& aft_v = direction_value (aft);
        const displacement_t flat_back =
          displacement (Vec3 (aft_v[0], 0.0f, aft_v[2]));
        const direction_t back =
          length2 (displacement_value (flat_back)) > 1e-6f
            ? unit_direction (normalized (displacement_value (flat_back)))
            : -boat.forward ();
        const scale_factor_t power =
          quantity_cast<scale_factor> (boat.thrust () / (520.0f * u::N));
        const magnitude_t power_m = power.numerical_value_in (one) * one;
        Dust::Style plume;
        plume.size = 0.12f * u::m;
        plume.lifetime = 1.0f * u::s;
        plume.downward_acceleration =
          9.0f * isq::acceleration[u::m / pow<2> (u::s)];
        plume.spread = 0.35f * one;
        plume.flake = true;
        const int drops =
          static_cast<int> (std::round (4.0f * scalar_value (power_m) + 0.5f));
        session.dust ().emit (
          moppe::position (position_value (prop) + Vec3 (0, 0.05f, 0)),
          velocity (velocity_value (boat.velocity ()) * 0.6f +
                    direction_value (back) *
                      (3.0f + 4.0f * scalar_value (power_m)) +
                    Vec3 (0, 2.5f + 3.5f * scalar_value (power_m), 0)),
          drops,
          spray_color,
          plume);
        if (chance (logic.m_fx_rng) < 0.25f * scalar_value (power_m)) {
          Dust::Style mist;
          mist.size = 0.25f * u::m;
          mist.lifetime = 0.64f * u::s;
          mist.downward_acceleration =
            1.0f * isq::acceleration[u::m / pow<2> (u::s)];
          mist.spread = 0.9f * one;
          session.dust ().emit (
            moppe::position (position_value (prop) +
                             direction_value (back) * 0.8f +
                             Vec3 (0, 0.32f, 0)),
            velocity (velocity_value (boat.velocity ()) * 0.5f +
                      Vec3 (0, 0.8f, 0)),
            1,
            spray_color,
            mist);
        }
      }

      // The bow throws the water aside, a sheet either side of the stem
      // that runs aft as the boat lifts onto the plane.
      const speed_t speed = boat.speed_through_water ();
      if (boat.afloat () && speed > 2.5f * (u::m / u::s)) {
        const proportion_t planing =
          planing_fraction (speed, 4.f * (u::m / u::s), 9.f * (u::m / u::s));
        Dust::Style sheet;
        sheet.size = 0.10f * u::m;
        sheet.lifetime = 0.7f * u::s;
        sheet.downward_acceleration =
          9.0f * isq::acceleration[u::m / pow<2> (u::s)];
        sheet.spread = 0.3f * one;
        sheet.flake = true;
        const int drops = static_cast<int> (
          std::round (std::min (3.0f, speed_value (speed) * 0.25f)));
        for (const int sign : { 1, -1 }) {
          const scale_factor_t side =
            static_cast<float> (sign) * scale_factor[one];
          const position_t at = boat.point (displacement (
            Vec3 (side.numerical_value_in (one) *
                    (0.45f + 0.25f * planing.numerical_value_in (one)),
                  0.10f,
                  2.4f - 1.6f * planing.numerical_value_in (one))));
          session.dust ().emit (
            at,
            velocity (velocity_value (boat.velocity ()) * 0.75f +
                      direction_value (boat.left ()) *
                        (side.numerical_value_in (one) *
                         (1.0f + 0.15f * speed_value (speed))) +
                      Vec3 (0, 1.2f + 0.1f * speed_value (speed), 0)),
            drops,
            spray_color,
            sheet);
        }
      }
      // Run up on the shore, the hull grinds over what is there.
      if (boat.grounded () && !boat.afloat () &&
          boat.velocity ().magnitude () > 1.0f * (u::m / u::s) &&
          chance (logic.m_fx_rng) < 0.3f) {
        position_t under = boat.point (displacement (Vec3 (0, 0, 1.5f)));
        position_value (under)[1] =
          meters_value (mov::ground_under (surface, under)) + 0.1f;
        session.dust ().emit (
          under,
          velocity (velocity_value (boat.velocity ()) * 0.2f),
          1,
          DisplayColor (0.60f, 0.52f, 0.40f));
      }
    }

    // The jet ski floats as the boat does. Ridden, its jet throws a
    // plume of water up and back from the transom, and its bow sheets
    // of spray aside, further aft the higher it planes.
    void jet_ski_effects (const map::SurfaceGeometry& surface,
                          GameSession& session,
                          seconds_t elapsed) {
      GameLogicState& logic = session.logic ();
      mov::JetSki& ski = session.jet_ski ();
      if (logic.m_doing != Doing::driving (Machine::jet_ski))
        return;
      logic.m_odometer += length (velocity_value (ski.velocity ())) *
                          seconds_value (elapsed) * u::m;

      std::uniform_real_distribution<float> chance (0.0f, 1.0f);
      const DisplayColor spray_color (0.86f, 0.92f, 0.97f);
      const scale_factor_t power = quantity_cast<scale_factor> (
        ski.thrust () / mov::JetSki::static_thrust ());
      const magnitude_t power_m = power.numerical_value_in (one) * one;
      if (power > 0.08f * scale_factor[one]) {
        const Vec3& jet_v = direction_value (ski.jet_direction ());
        const displacement_t flat_back =
          displacement (Vec3 (jet_v[0], 0.0f, jet_v[2]));
        const direction_t back =
          length2 (displacement_value (flat_back)) > 1e-6f
            ? unit_direction (normalized (displacement_value (flat_back)))
            : -ski.forward ();
        Dust::Style plume;
        plume.size = 0.11f * u::m;
        plume.lifetime = 0.9f * u::s;
        plume.downward_acceleration =
          9.0f * isq::acceleration[u::m / pow<2> (u::s)];
        plume.spread = 0.3f * one;
        plume.flake = true;
        session.dust ().emit (
          moppe::position (position_value (ski.jet ()) + Vec3 (0, 0.1f, 0)),
          velocity (velocity_value (ski.velocity ()) * 0.6f +
                    direction_value (back) *
                      (2.5f + 5.0f * scalar_value (power_m)) +
                    Vec3 (0, 2.0f + 4.5f * scalar_value (power_m), 0)),
          static_cast<int> (std::round (5.0f * scalar_value (power_m) + 0.5f)),
          spray_color,
          plume);
        if (chance (logic.m_fx_rng) < 0.30f * scalar_value (power_m)) {
          Dust::Style mist;
          mist.size = 0.25f * u::m;
          mist.lifetime = 0.64f * u::s;
          mist.downward_acceleration =
            1.0f * isq::acceleration[u::m / pow<2> (u::s)];
          mist.spread = 0.9f * one;
          session.dust ().emit (
            moppe::position (position_value (ski.jet ()) +
                             direction_value (back) * 0.9f +
                             Vec3 (0, 0.32f, 0)),
            velocity (velocity_value (ski.velocity ()) * 0.5f +
                      Vec3 (0, 0.8f, 0)),
            1,
            spray_color,
            mist);
        }
      }

      const speed_t speed = ski.speed_through_water ();
      if (ski.afloat () && speed > 3.0f * (u::m / u::s)) {
        const proportion_t planing =
          planing_fraction (speed, 5.f * (u::m / u::s), 12.f * (u::m / u::s));
        Dust::Style sheet;
        sheet.size = 0.10f * u::m;
        sheet.lifetime = 0.6f * u::s;
        sheet.downward_acceleration =
          9.0f * isq::acceleration[u::m / pow<2> (u::s)];
        sheet.spread = 0.3f * one;
        sheet.flake = true;
        const int drops = static_cast<int> (
          std::round (std::min (3.0f, speed_value (speed) * 0.2f)));
        for (const int sign : { 1, -1 }) {
          const scale_factor_t side =
            static_cast<float> (sign) * scale_factor[one];
          const position_t at = ski.point (displacement (
            Vec3 (side.numerical_value_in (one) *
                    (0.3f + 0.2f * planing.numerical_value_in (one)),
                  0.12f,
                  1.2f - 1.3f * planing.numerical_value_in (one))));
          session.dust ().emit (
            at,
            velocity (velocity_value (ski.velocity ()) * 0.7f +
                      direction_value (ski.left ()) *
                        (side.numerical_value_in (one) *
                         (1.2f + 0.2f * speed_value (speed))) +
                      Vec3 (0, 1.0f + 0.12f * speed_value (speed), 0)),
            drops,
            spray_color,
            sheet);
        }
      }
      // Run up on the shore, the hull grinds over what is there.
      if (ski.grounded () && !ski.afloat () &&
          ski.velocity ().magnitude () > 1.0f * (u::m / u::s) &&
          chance (logic.m_fx_rng) < 0.3f) {
        position_t under = ski.point (displacement (Vec3 (0, 0, 0.6f)));
        position_value (under)[1] =
          meters_value (mov::ground_under (surface, under)) + 0.1f;
        session.dust ().emit (
          under,
          velocity (velocity_value (ski.velocity ()) * 0.2f),
          1,
          DisplayColor (0.60f, 0.52f, 0.40f));
      }
    }

    // The world tiles every period: a parked machine left behind in
    // another copy is moved into the copy nearest the subject once it
    // falls well past half a world away, so crossing a seam -- by bus,
    // on foot, or in another machine -- still finds it where the map
    // says it stands. The margin past half a period keeps one near the
    // far side from hopping back and forth.
    void recenter_fleet (GameSession& session,
                         const map::SurfaceGeometry& surface) {
      MOPPE_PROFILE_ZONE ("fleet.wrap");
      const meters_t period_x = surface.domain ().period_x ();
      const meters_t period_z = surface.domain ().period_z ();
      if (!(period_x > 0.0f * u::m) && !(period_z > 0.0f * u::m))
        return;
      const GameLogicState& logic = session.logic ();
      const std::optional<Machine> driven = driven_machine (logic.m_doing);
      const plan_position_t subject = plan (session.subject_position ());
      for_each_machine (session.fleet (), [&] (Machine m, Drivable auto& b) {
        if (driven == m)
          return;
        if (logic.m_haul.active && logic.m_haul.machine == m)
          return;
        if (logic.slung (m))
          return;
        if (logic.m_equip.water_cargo.carries (m) ||
            (logic.m_jeep_in_pickup && m == Machine::jeep))
          return;
        const plan_displacement_t delta = subject - plan (b.position ());
        const meters_t dx = x_of (delta);
        const meters_t dz = z_of (delta);
        // Moving a machine also rebuilds its ground patch. Spread the
        // garage across the outer half of the hysteresis band so a
        // fast flyby doesn't rebuild every parked chassis together.
        // A teleport beyond the band still moves the fleet in one step.
        const auto limit =
          (0.525f + 0.025f * static_cast<int> (m) / (machine_count - 1)) *
          scale_factor[one];
        const meters_t sx =
          period_x > 0.0f * u::m && abs (dx) > limit * period_x
            ? terrain::whole_periods (meters_value (dx),
                                      meters_value (period_x)) *
                u::m
            : 0.0f * u::m;
        const meters_t sz =
          period_z > 0.0f * u::m && abs (dz) > limit * period_z
            ? terrain::whole_periods (meters_value (dz),
                                      meters_value (period_z)) *
                u::m
            : 0.0f * u::m;
        if (sx != 0.0f * u::m || sz != 0.0f * u::m)
          b.shift (plan_displacement (sx, sz));
      });
    }
  }

  // A peer or bus supplies its trajectory. Its bumpers belong in the
  // same solver as the wheels and the walker, but only the owner can
  // change its course. Reuse proxies across packets, including stops.
  void GameSession::sync_traffic (std::span<const MachineBody> traffic) {
    std::size_t used = 0;
    for (const MachineBody& visitor : traffic) {
      const auto speed = mov::to_b3 (velocity_value (visitor.velocity));
      if (!b3IsValidVec3 (speed))
        continue;
      const auto add = [&] (position_t at,
                            direction_t up,
                            direction_t forward,
                            std::span<const Bumper> bumpers) {
        const auto origin = mov::world_point (at);
        const auto y = mov::to_b3 (up);
        const auto z = mov::to_b3 (forward);
        const auto x = b3Cross (y, z);
        if (!b3IsValidPosition (origin) || !b3IsValidVec3 (x) ||
            b3LengthSquared (x) < 1e-6f)
          return;
        const b3Matrix3 frame { b3Normalize (x), y, z };
        for (const auto& bumper : bumpers) {
          const auto centre =
            b3OffsetPos (origin, b3MulMV (frame, mov::to_b3 (bumper.centre)));
          const auto radius = meters_value (bumper.radius);
          if (!b3IsValidPosition (centre) || !std::isfinite (radius) ||
              radius <= 0)
            continue;
          if (used == m_traffic.size ())
            m_traffic.push_back (b3_nullBodyId);
          auto& body = m_traffic[used++];
          if (B3_IS_NON_NULL (body)) {
            b3ShapeId shape;
            b3Body_GetShapes (body, &shape, 1);
            if (b3Shape_GetSphere (shape).radius == radius) {
              b3Body_SetTransform (body, centre, b3Quat_identity);
              b3Body_SetLinearVelocity (body, speed);
              continue;
            }
            b3DestroyBody (body);
          }
          auto def = b3DefaultBodyDef ();
          def.type = b3_kinematicBody;
          def.position = centre;
          def.linearVelocity = speed;
          body = b3CreateBody (m_physics.id (), &def);
          auto shape = b3DefaultShapeDef ();
          shape.filter.categoryBits = 8;
          shape.filter.maskBits = 4 | 8 | mov::loose_bit;
          const b3Sphere sphere { {}, radius };
          b3CreateSphereShape (body, &shape, &sphere);
        }
      };
      const auto& kind = machine_kind (visitor.machine);
      add (visitor.position,
           visitor.up,
           visitor.forward,
           visitor.bumpers.empty () ? kind.bumpers : visitor.bumpers);
      if (visitor.towing)
        add (visitor.towed_position,
             visitor.towed_up,
             visitor.towed_forward,
             kind.towed_bumpers);
    }
    while (m_traffic.size () > used) {
      b3DestroyBody (m_traffic.back ());
      m_traffic.pop_back ();
    }
  }

  namespace session_detail {
    // Where one would step out of the boat, or off the jet ski: over
    // whichever side, or the bow, has the shallowest water.
    void update_boat_landing (const WorldParams& world,
                              const map::SurfaceGeometry& surface,
                              GameSession& session,
                              terrain::WaterView water) {
      const GameLogicState& logic = session.logic ();
      if (logic.m_doing != Doing::driving (Machine::boat) &&
          logic.m_doing != Doing::driving (Machine::jet_ski))
        return;
      const bool skiff = logic.m_doing == Doing::driving (Machine::boat);
      const meters_t beside = (skiff ? 1.1f : 1.0f) * u::m;
      const meters_t amidships = (skiff ? 0.4f : 0.0f) * u::m;
      const meters_t bow =
        (skiff ? mov::Boat::stem : mov::JetSki::stem) + 0.7f * u::m;
      position_t best = moppe::position (Vec3 ());
      meters_t shallowest = 1e30f * u::m;
      for (const displacement_t& side :
           { displacement (beside, 0.3f * u::m, amidships),
             displacement (-beside, 0.3f * u::m, amidships),
             displacement (0.0f * u::m, 0.3f * u::m, bow) }) {
        position_t at = skiff ? session.boat ().point (side)
                              : session.jet_ski ().point (side);
        const meters_t ground = mov::ground_under (surface, at);
        const meters_t depth =
          water_at (world, surface, water, logic, at) - ground;
        if (depth < shallowest) {
          shallowest = depth;
          position_value (at)[1] = meters_value (ground) + 0.1f;
          best = at;
        }
      }
      session.set_boat_landing (best);
    }

    void solve_fleet (const WorldParams& world,
                      const map::SurfaceGeometry& surface,
                      GameSession& session,
                      const mov::TrunkField* trunks,
                      seconds_t dt,
                      const GroundCover& ground,
                      terrain::WaterView water) {
      session.sync_work_equipment (dt);
      const auto& logic = session.logic ();
      // Every panel gets level and current from one wave inversion.
      const play_time_t when = logic.m_total_time;
      const meters_t sea = world.water_level;
      // All of both hulls' panels see the same version of the riverbed.
      const auto* cache = mov::attached_refinement (surface);
      const auto fine = cache ? cache->snapshot () : nullptr;
      const auto floating = [&] (position_t at) {
        const WaterColumn column (surface,
                                  water,
                                  at,
                                  fine ? fine->sample_height (plan (at))
                                       : std::nullopt);
        const auto waves = column.waves (when);
        const meters_t level = column.still (sea) + waves.height;
        const velocity_t current = column.current (sea, waves);
        return mov::HullSample { level, current };
      };

      // Read the bed at the start of the step. The wheel joint
      // supplies a fresh normal load at each substep. The trace
      // samples again at the exit, including a landing or departure.
      const auto patch = rear_tyre (world, surface, session, ground, water);
      const auto soil =
        patch ? patch->load.resistance () : rolling_resistance_t {};

      // Every force sees the same instant. Solve all suspension, tow and
      // contact constraints together before reading back any machine.
      mov::in_substeps (dt, [&] (seconds_t h) {
        for_each_machine (
          session.fleet (), [&]<class Body> (Machine m, Body& body) {
            if (logic.m_equip.water_cargo.carries (m) ||
                (m == Machine::jeep && logic.m_jeep_in_pickup))
              return;
            if constexpr (std::same_as<Body, mov::Vehicle>)
              body.prepare (
                h, m == logic.m_doing.machine ? soil : rolling_resistance_t {});
            else if constexpr (std::same_as<Body, mov::Boat> ||
                               std::same_as<Body, mov::JetSki>)
              body.prepare (h, floating);
            else {
              const auto level =
                water_at (world, surface, water, logic, body.position ());
              if constexpr (std::same_as<Body, mov::Car>)
                body.prepare (h,
                              level,
                              m == Machine::snowmobile ? ground.snow
                                                       : proportion_t {});
              else
                body.prepare (h, level);
            }
          });
        for (auto& item : session.gear)
          item.prepare (trunks, session.walker (), session.carry);
        session.physics ().step (h);
        impact_effects (session, ground);
        for_each_machine (session.fleet (), [&] (Machine m, auto& body) {
          if (!logic.m_equip.water_cargo.carries (m) &&
              (m != Machine::jeep || !logic.m_jeep_in_pickup))
            body.finish (h);
        });
      });
    }

    void advance_fleet (const WorldParams& world,
                        const map::SurfaceGeometry& surface,
                        GameSession& session,
                        seconds_t dt,
                        const mov::TrunkField* trunks,
                        const GroundCover& ground,
                        terrain::WaterView water,
                        std::span<const MachineBody> strangers) {
      GameLogicState& logic = session.logic ();
      const auto driven = driven_machine (logic.m_doing);
      const auto level_at = [&] (const position_t& at) {
        return water_at (world, surface, water, logic, at);
      };
      const auto emit_slide_dust = [&] (Machine machine, const auto& body) {
        const auto& dust = machine_kind (machine).slide;
        if (!dust)
          return;
        const SlideDust& spec = *dust;
        const speed_t slide = std::fabs (dot (velocity_value (body.velocity ()),
                                              direction_value (body.left ()))) *
                              (u::m / u::s);
        if (body.grounded () && slide > spec.threshold)
          session.dust ().emit (
            body.point (spec.offset),
            velocity (velocity_value (body.velocity ()) * 0.15f),
            static_cast<int> (
              std::round (std::min (spec.max_count.numerical_value_in (one),
                                    speed_value (slide) *
                                      spec.rate.numerical_value_in (one)) *
                          ground.dust.numerical_value_in (one))),
            ground.dust_color);
      };

      recenter_fleet (session, surface);
      std::vector<MachineBody> visitors;
      session.animals ().append_bodies (
        visitors,
        session.subject_position (),
        plan_extent (surface.domain ().period_x (),
                     surface.domain ().period_z ()));
      // Keep traffic in its usual slots when a herd comes into range.
      if (!visitors.empty ()) {
        visitors.insert (
          visitors.begin (), strangers.begin (), strangers.end ());
        strangers = visitors;
      }
      session.sync_traffic (strangers);
      for_each_body<mov::Car> (session.fleet (), [&] (Machine m, auto& car) {
        if (m == Machine::jeep && logic.m_jeep_in_pickup)
          return;
        car.set_trunks (trunks);
        // The crane truck stands on its outriggers while the crane is up.
        car.set_parked (
          (driven != m && !is_hauled (session, m)) ||
          (m == Machine::crane_truck && logic.m_equip.crane_truck.working ()));
        car.set_slung (logic.slung (m));
        // Cars sample the incoming slide, before the tyres grip.
        if (driven == m) {
          logic.m_odometer += car.velocity ().magnitude () * dt;
          emit_slide_dust (m, car);
        }
      });

      for_each_body<mov::Helicopter> (
        session.fleet (), [&] (Machine m, auto& craft) {
          craft.set_trunks (trunks);
          craft.set_parked (driven != m);
          if (driven != m && m == Machine::nasa_shuttle)
            craft.set_boost (0.0f * proportion[one]);
        });

      auto& tractor = session.tractor ();
      tractor.set_trunks (trunks);
      tractor.set_parked (driven != Machine::tractor &&
                          !is_hauled (session, Machine::tractor));
      session.boat ().set_trunks (trunks);
      session.boat ().set_parked (driven != Machine::boat);
      session.jet_ski ().set_trunks (trunks);
      session.jet_ski ().set_parked (driven != Machine::jet_ski);
      solve_fleet (world, surface, session, trunks, dt, ground, water);
      for_each_body<mov::Helicopter> (
        session.fleet (), [&] (Machine m, auto& craft) {
          if (driven == m)
            logic.m_odometer += craft.velocity ().magnitude () * dt;
        });

      if (driven == Machine::helicopter) {
        const auto& heli = session.helicopter ();
        // Low over the ground, the downwash blows up what lies there.
        const meters_t height = heli.altitude ();
        if (heli.rotor () > 0.6f * one && height < 9.0f * u::m) {
          std::uniform_real_distribution<float> chance (0.0f, 1.0f);
          const proportion_t strength = heli.rotor ().numerical_value_in (one) *
                                        (1.0f - meters_value (height) / 9.0f) *
                                        proportion[one];
          if (chance (logic.m_fx_rng) <
              strength.numerical_value_in (one) * 0.8f) {
            const radians_t around =
              6.2831853f * chance (logic.m_fx_rng) * u::rad;
            const direction_t out =
              unit_direction (Vec3 (std::cos (radians_value (around)),
                                    0,
                                    std::sin (radians_value (around))));
            position_t under = moppe::position (
              position_value (heli.position ()) +
              direction_value (out) * (2.0f + 2.0f * chance (logic.m_fx_rng)));
            position_value (under)[1] -= meters_value (height) - 0.2f;
            const meters_t under_y = y_of (under);
            const bool wet = under_y < level_at (under) + 0.3f * u::m;
            session.dust ().emit (
              under,
              velocity (direction_value (out) *
                          (7.0f + 5.0f * strength.numerical_value_in (one)) +
                        Vec3 (0, 1.2f, 0)),
              wet ? 2
                  : std::max (1,
                              static_cast<int> (std::round (
                                2.0f * ground.dust.numerical_value_in (one)))),
              wet ? DisplayColor (0.85f, 0.92f, 1.0f) : ground.dust_color);
          }
        }
      }

      if (driven == Machine::tractor) {
        logic.m_odometer += tractor.velocity ().magnitude () * dt;
        // A puff from the stack now and then at idle, a stream under load.
        std::uniform_real_distribution<float> chance (0.0f, 1.0f);
        const proportion_t throttle =
          tractor.throttle ().numerical_value_in (one) * proportion[one];
        if (chance (logic.m_fx_rng) <
            0.12f + 0.5f * throttle.numerical_value_in (one)) {
          const scale_factor_t shade =
            (0.30f + 0.25f * chance (logic.m_fx_rng)) * scale_factor[one];
          session.dust ().emit (
            tractor.exhaust (),
            velocity (velocity_value (tractor.velocity ()) * 0.6f +
                      direction_value (tractor.up ()) *
                        (1.2f + 2.0f * throttle.numerical_value_in (one))),
            1,
            scale_display (DisplayColor (1.0f, 1.0f, 1.02f), shade));
        }
        emit_slide_dust (Machine::tractor, tractor);
      }

      if (driven == Machine::caddy) {
        const auto& caddy = session.caddy ();
        std::uniform_real_distribution<float> chance (0.0f, 1.0f);
        const proportion_t throttle =
          caddy.throttle ().numerical_value_in (one) * proportion[one];
        if (chance (logic.m_fx_rng) <
            0.05f + 0.25f * throttle.numerical_value_in (one)) {
          const scale_factor_t shade =
            (0.62f + 0.2f * chance (logic.m_fx_rng)) * scale_factor[one];
          session.dust ().emit (
            caddy.point (displacement (Vec3 (-0.45f, 0.05f, -2.33f))),
            velocity (velocity_value (caddy.velocity ()) * 0.5f -
                      direction_value (caddy.forward ()) * 0.8f +
                      Vec3 (0, 0.4f, 0)),
            1,
            scale_display (DisplayColor (1.0f, 1.0f, 1.03f), shade));
        }
      }

      boat_effects (surface, session, dt);
      jet_ski_effects (surface, session, dt);

      strain_machines (session, dt, ground);
    }
  }
}
