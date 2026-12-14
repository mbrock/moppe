// Fleet stepping: watercraft buoyancy and spray, helicopter downwash,
// wheeled-vehicle exhaust and slide dust, machine strain/bumping, and
// parked-vehicle torus wrapping.

#include <moppe/game/game_session_internal.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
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
      for (int i = 0; i < machine_count; ++i) {
        const Machine machine = static_cast<Machine> (i);
        if (logic.m_jeep_in_pickup && machine == Machine::jeep)
          continue;
        const MachineBody body = session.machine_body (machine);
        Trouble& trouble = session_detail::trouble_of (logic, machine);
        // Flying machines lift out of any hole on their own.
        const control_signal_t throttle =
          driven == machine && machine_kind (machine).medium != Medium::air
            ? logic.m_controls.go
            : 0.0f * control_signal[one];
        if (!strain (trouble, body.position, throttle, dt))
          continue;
        const velocity_t kick = heave (trouble, body.forward, throttle);
        ++trouble.heaves;
        session.push_machine (machine,
                              body.point (machine_kind (machine).centre),
                              quantity_cast<isq::impulse> (kick * body.mass));
        puff (session,
              moppe::position (position_value (body.position) -
                               direction_value (body.up) * 0.3f),
              kick,
              10.0f * scale_factor[one],
              ground);
        logic.m_shake = std::max (logic.m_shake, 0.05f * u::deg);
        logic.m_shake_time = 0.0f * u::s;
      }
    }

    // Machines that meet knock each other apart, ours and the other
    // player's alike.
    void bump_machines (GameSession& session,
                        std::span<const MachineBody> strangers,
                        const GroundCover& ground) {
      GameLogicState& logic = session.logic ();
      std::array<MachineBody, machine_count> local {};
      std::size_t local_count = 0;
      for (int i = 0; i < machine_count; ++i) {
        const Machine machine = static_cast<Machine> (i);
        if (logic.m_jeep_in_pickup && machine == Machine::jeep)
          continue;
        local[local_count++] = session.machine_body (machine);
      }
      std::vector<MachineBody> combined;
      std::span<const MachineBody> bodies (local.data (), local_count);
      if (!strangers.empty ()) {
        combined.reserve (local_count + strangers.size ());
        combined.insert (combined.end (),
                         local.begin (),
                         local.begin () +
                           static_cast<std::ptrdiff_t> (local_count));
        combined.insert (combined.end (), strangers.begin (), strangers.end ());
        bodies = combined;
      }
      const std::optional<Machine> driven = driven_machine (logic.m_doing);
      for (const Bump& bump : find_bumps (bodies)) {
        const MachineBody& a = bodies[bump.a];
        const MachineBody& b = bodies[bump.b];
        const position_t at = bump.at;
        if (a.ours)
          session.push_machine (a.machine, at, bump.impulse);
        if (b.ours)
          session.push_machine (b.machine, at, -bump.impulse);
        const speed_t speed = bump.speed;
        if (speed < 2.5f * (u::m / u::s))
          continue;
        puff (session,
              at,
              velocity (velocity_value (a.velocity) * 0.5f +
                        velocity_value (b.velocity) * 0.5f),
              std::min (8.0f, speed_value (speed)) * scale_factor[one],
              ground);
        const bool felt =
          (a.ours && a.machine == driven) || (b.ours && b.machine == driven);
        if (felt) {
          logic.m_shake =
            std::max (logic.m_shake,
                      std::min (0.2f, 0.02f * speed_value (speed)) * u::deg);
          logic.m_shake_time = 0.0f * u::s;
        }
      }
    }

    // The water as what floats on it feels it at `time`: the waves lift
    // a hull and carry it to and fro, and a river's current carries it
    // downstream. What it borrows must outlive it.
    mov::BoatWater floating_water (const WorldParams& world,
                                   const map::SurfaceGeometry& surface,
                                   terrain::WaterView water,
                                   double time) {
      const meters_t sea = world.water_level;
      return {
        [&world, &surface, water, time] (position_t at) {
          return water_surface_at (world, surface, water, at, time);
        },
        [&surface, water, time, sea] (position_t at) {
          if (!water)
            return velocity (Vec3 ());
          const position_t where = at_height (plan (at), 0.f * u::m);
          const terrain::SeaWaves waves =
            water_waves_at (surface, water, where, time);
          const meters_t sheet =
            terrain::surface_elevation_value (
              water.sample<terrain::surface_elevation> (where)) *
            u::m;
          if (sheet <= session_detail::ground_at (surface, where) ||
              sheet <= sea + 0.05f * u::m)
            return waves.velocity;
          const velocity_t current = velocity (
            water.sample<terrain::water_velocity> (where).numerical_value_in (
              u::m / u::s));
          return waves.velocity + velocity (Vec3 (velocity_value (current)[0],
                                                  0.0f,
                                                  velocity_value (current)[2]));
        }
      };
    }

    // The boat floats on whatever water lies under it and is carried by
    // its current; driven, its long-tail smokes, throws its rooster tail
    // of spray up behind, and the bow throws water aside at speed.
    void advance_boat (const WorldParams& world,
                       const map::SurfaceGeometry& surface,
                       GameSession& session,
                       terrain::WaterView water,
                       seconds_t elapsed) {
      GameLogicState& logic = session.logic ();
      mov::Boat& boat = session.boat ();
      const mov::BoatWater floating = floating_water (
        world, surface, water, seconds_into_play (logic.m_total_time));
      boat.set_parked (logic.m_doing != Doing::driving (Machine::boat));
      boat.update (elapsed, floating);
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
      if (chance (logic.m_fx_rng) <
          0.10f + 0.45f * boat.rpm ().numerical_value_in (one)) {
        const proportion_t shade =
          (0.55f + 0.2f * chance (logic.m_fx_rng)) * proportion[one];
        const scale_factor_t s =
          shade.numerical_value_in (one) * scale_factor[one];
        Dust::Style smoke;
        smoke.size = 0.28f * u::m;
        smoke.lifetime = 1.2f * u::s;
        smoke.downward_acceleration =
          -1.2f * isq::acceleration[u::m / pow<2> (u::s)];
        smoke.spread = 0.3f * one;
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
        if (chance (logic.m_fx_rng) < 0.5f * scalar_value (power_m)) {
          Dust::Style mist;
          mist.size = 0.6f * u::m;
          mist.lifetime = 1.1f * u::s;
          mist.downward_acceleration =
            1.0f * isq::acceleration[u::m / pow<2> (u::s)];
          mist.spread = 0.9f * one;
          session.dust ().emit (
            moppe::position (position_value (prop) +
                             direction_value (back) * 0.8f + Vec3 (0, 0.6f, 0)),
            velocity (velocity_value (boat.velocity ()) * 0.5f +
                      Vec3 (0, 0.8f, 0)),
            1,
            spray_color,
            mist);
        }
      }

      // The bow throws the water aside, a sheet either side of the stem
      // that runs aft as the boat lifts onto the plane.
      const velocity_t boat_vel = boat.velocity ();
      const speed_t speed = std::hypot (velocity_value (boat_vel)[0],
                                        velocity_value (boat_vel)[2]) *
                            (u::m / u::s);
      if (boat.afloat () && speed > 2.5f * (u::m / u::s)) {
        const proportion_t planing =
          std::clamp ((speed_value (speed) - 4.0f) / 5.0f, 0.0f, 1.0f) *
          proportion[one];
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
      if (boat.grounded () && speed > 1.0f * (u::m / u::s) &&
          chance (logic.m_fx_rng) < 0.3f) {
        position_t under = boat.point (displacement (Vec3 (0, 0, 1.5f)));
        position_value (under)[1] =
          meters_value (session_detail::ground_at (surface, under)) + 0.1f;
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
    void advance_jet_ski (const WorldParams& world,
                          const map::SurfaceGeometry& surface,
                          GameSession& session,
                          terrain::WaterView water,
                          seconds_t elapsed) {
      GameLogicState& logic = session.logic ();
      mov::JetSki& ski = session.jet_ski ();
      ski.set_parked (logic.m_doing != Doing::driving (Machine::jet_ski));
      ski.update (
        elapsed,
        floating_water (
          world, surface, water, seconds_into_play (logic.m_total_time)));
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
        if (chance (logic.m_fx_rng) < 0.6f * scalar_value (power_m)) {
          Dust::Style mist;
          mist.size = 0.55f * u::m;
          mist.lifetime = 1.0f * u::s;
          mist.downward_acceleration =
            1.0f * isq::acceleration[u::m / pow<2> (u::s)];
          mist.spread = 0.9f * one;
          session.dust ().emit (
            moppe::position (position_value (ski.jet ()) +
                             direction_value (back) * 0.9f + Vec3 (0, 0.5f, 0)),
            velocity (velocity_value (ski.velocity ()) * 0.5f +
                      Vec3 (0, 0.8f, 0)),
            1,
            spray_color,
            mist);
        }
      }

      const velocity_t ski_vel = ski.velocity ();
      const speed_t speed =
        std::hypot (velocity_value (ski_vel)[0], velocity_value (ski_vel)[2]) *
        (u::m / u::s);
      if (ski.afloat () && speed > 3.0f * (u::m / u::s)) {
        const proportion_t planing =
          std::clamp ((speed_value (speed) - 5.0f) / 7.0f, 0.0f, 1.0f) *
          proportion[one];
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
      if (ski.grounded () && speed > 1.0f * (u::m / u::s) &&
          chance (logic.m_fx_rng) < 0.3f) {
        position_t under = ski.point (displacement (Vec3 (0, 0, 0.6f)));
        position_value (under)[1] =
          meters_value (session_detail::ground_at (surface, under)) + 0.1f;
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
      const Vec3& subject = position_value (session.subject_position ());
      for_each_machine (session.fleet (), [&] (Machine m, Drivable auto& b) {
        if (driven == m)
          return;
        if (logic.m_haul.active && logic.m_haul.machine == m)
          return;
        if (logic.m_sling.hooked && logic.m_sling.load == m)
          return;
        if (logic.m_jeep_in_pickup && m == Machine::jeep)
          return;
        const Vec3& at = position_value (b.position ());
        const meters_t dx = (subject[0] - at[0]) * u::m;
        const meters_t dz = (subject[2] - at[2]) * u::m;
        // Moving a machine also moves its physics world. Spread the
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
        const meters_t ground = ground_at (surface, at);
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

    void advance_fleet (const WorldParams& world,
                        const map::SurfaceGeometry& surface,
                        GameSession& session,
                        seconds_t dt,
                        const mov::TrunkField* trunks,
                        const GroundCover& ground,
                        terrain::WaterView water,
                        std::span<const MachineBody> strangers) {
      const seconds_t elapsed = dt;
      GameLogicState& logic = session.logic ();
      const auto level_at = [&] (const position_t& at) {
        return water_at (world, surface, water, logic, at);
      };
      const auto hauled = [&] (Machine machine) {
        return is_hauled (session, machine);
      };

      struct SlideDust {
        displacement_t offset;
        speed_t threshold;
        scale_factor_t rate;
        scale_factor_t max_count;
      };

      const auto add_odometer = [&] (const velocity_t& vel) {
        logic.m_odometer +=
          length (velocity_value (vel)) * seconds_value (elapsed) * u::m;
      };

      const auto emit_slide_dust = [&] (const auto& body,
                                        const SlideDust& spec) {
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

      const auto step_car =
        [&] (Machine machine,
             mov::Car& car,
             const std::optional<SlideDust>& slide = std::nullopt,
             const std::optional<proportion_t>& snow = std::nullopt) -> bool {
        const bool driving = logic.m_doing == Doing::driving (machine);
        car.set_trunks (trunks);
        car.set_parked (!driving && !hauled (machine));
        car.set_slung (logic.m_sling.hooked && logic.m_sling.load == machine);
        if (driving) {
          add_odometer (car.velocity ());
          if (slide)
            emit_slide_dust (car, *slide);
        }
        if (snow)
          car.update (dt, level_at (car.position ()), *snow);
        else
          car.update (dt, level_at (car.position ()));
        return driving;
      };

      const auto step_aircraft = [&] (Machine machine,
                                      mov::Helicopter& craft) -> bool {
        const bool flying = logic.m_doing == Doing::driving (machine);
        craft.set_trunks (trunks);
        craft.set_parked (!flying);
        if (!flying && machine == Machine::nasa_shuttle)
          craft.set_boost (0.0f * proportion[one]);
        craft.update (dt, level_at (craft.position ()));
        if (flying)
          add_odometer (craft.velocity ());
        return flying;
      };

      // The jeep stands braked wherever its driver left it, unless tucked into
      // the pickup's cargo bed where it rides rigidly along with the truck.
      mov::Car& jeep = session.jeep ();
      if (!logic.m_jeep_in_pickup)
        step_car (Machine::jeep,
                  jeep,
                  SlideDust { .offset = displacement (Vec3 (0, -0.3f, -1.2f)),
                              .threshold = 3.0f * (u::m / u::s),
                              .rate = 0.25f * scale_factor[one],
                              .max_count = 3.0f * scale_factor[one] });

      // The helicopter's rotor runs down once its pilot has stepped out.
      mov::Helicopter& heli = session.helicopter ();
      if (step_aircraft (Machine::helicopter, heli)) {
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

      // The tractor too, and it smokes while someone sits at its wheel:
      // a puff from the stack now and then at idle, a stream under load.
      mov::Tractor& tractor = session.tractor ();
      tractor.set_trunks (trunks);
      tractor.set_parked (logic.m_doing != Doing::driving (Machine::tractor) &&
                          !hauled (Machine::tractor));
      tractor.update (dt, level_at (tractor.position ()));
      if (logic.m_doing == Doing::driving (Machine::tractor)) {
        add_odometer (tractor.velocity ());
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
        // Spinning or sliding wheels throw up what they turn on.
        emit_slide_dust (
          tractor,
          SlideDust { .offset = displacement (Vec3 (0, 0.1f, -0.8f)),
                      .threshold = 2.5f * (u::m / u::s),
                      .rate = 0.30f * scale_factor[one],
                      .max_count = 3.0f * scale_factor[one] });
      }

      // The Caddy as the jeep, with a breath of exhaust from under its
      // tail while it is driven: more as it pulls.
      mov::Car& caddy = session.caddy ();
      if (step_car (Machine::caddy,
                    caddy,
                    SlideDust { .offset = displacement (Vec3 (0, -0.2f, -1.3f)),
                                .threshold = 3.0f * (u::m / u::s),
                                .rate = 0.25f * scale_factor[one],
                                .max_count = 3.0f * scale_factor[one] })) {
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

      step_car (Machine::snowmobile,
                session.fleet ().snowmobile,
                std::nullopt,
                ground.snow);
      step_car (Machine::fire_truck,
                session.fleet ().fire_truck,
                SlideDust { .offset = displacement (Vec3 (0, -0.35f, -1.85f)),
                            .threshold = 2.8f * (u::m / u::s),
                            .rate = 0.30f * scale_factor[one],
                            .max_count = 4.0f * scale_factor[one] });
      auto& pickup = session.fleet ().pickup;
      step_car (Machine::pickup,
                pickup,
                SlideDust { .offset = displacement (Vec3 (0, -0.32f, -1.48f)),
                            .threshold = 2.5f * (u::m / u::s),
                            .rate = 0.28f * scale_factor[one],
                            .max_count = 4.0f * scale_factor[one] });
      if (logic.m_jeep_in_pickup) {
        const plan_displacement_t delta =
          plan (pickup.position ()) - plan (jeep.position ());
        if (dot (delta, delta) > 0.04f * u::m2)
          jeep.shift (delta);
      }
      step_car (Machine::harvester,
                session.fleet ().harvester,
                SlideDust { .offset = displacement (Vec3 (0, -0.52f, -1.72f)),
                            .threshold = 2.2f * (u::m / u::s),
                            .rate = 0.32f * scale_factor[one],
                            .max_count = 5.0f * scale_factor[one] });
      step_car (Machine::rally_car,
                session.fleet ().rally_car,
                SlideDust { .offset = displacement (Vec3 (0, -0.26f, -1.32f)),
                            .threshold = 1.8f * (u::m / u::s),
                            .rate = 0.42f * scale_factor[one],
                            .max_count = 6.0f * scale_factor[one] });
      step_car (Machine::police_car,
                session.fleet ().police_car,
                SlideDust { .offset = displacement (Vec3 (0, -0.26f, -1.33f)),
                            .threshold = 2.2f * (u::m / u::s),
                            .rate = 0.35f * scale_factor[one],
                            .max_count = 5.0f * scale_factor[one] });
      step_car (Machine::garbage_truck,
                session.fleet ().garbage_truck,
                SlideDust { .offset = displacement (Vec3 (0, -0.35f, -1.85f)),
                            .threshold = 2.8f * (u::m / u::s),
                            .rate = 0.30f * scale_factor[one],
                            .max_count = 4.0f * scale_factor[one] });
      step_car (Machine::timber_truck,
                session.fleet ().timber_truck,
                SlideDust { .offset = displacement (Vec3 (0, -0.35f, -1.85f)),
                            .threshold = 2.8f * (u::m / u::s),
                            .rate = 0.30f * scale_factor[one],
                            .max_count = 4.0f * scale_factor[one] });
      step_car (Machine::monster_truck,
                session.fleet ().monster_truck,
                SlideDust { .offset = displacement (Vec3 (0, -0.55f, -1.85f)),
                            .threshold = 2.4f * (u::m / u::s),
                            .rate = 0.35f * scale_factor[one],
                            .max_count = 5.0f * scale_factor[one] });
      step_car (Machine::ice_cream_truck,
                session.fleet ().ice_cream_truck,
                SlideDust { .offset = displacement (Vec3 (0, -0.30f, -1.48f)),
                            .threshold = 2.6f * (u::m / u::s),
                            .rate = 0.28f * scale_factor[one],
                            .max_count = 4.0f * scale_factor[one] });

      step_aircraft (Machine::x_wing, session.x_wing ());
      step_aircraft (Machine::plane, session.plane ());
      step_aircraft (Machine::ufo, session.ufo ());
      step_aircraft (Machine::spaceship, session.fleet ().spaceship);
      step_aircraft (Machine::nasa_shuttle, session.nasa_shuttle ());

      session.boat ().set_trunks (trunks);
      advance_boat (world, surface, session, water, elapsed);
      session.jet_ski ().set_trunks (trunks);
      advance_jet_ski (world, surface, session, water, elapsed);

      strain_machines (session, dt, ground);
      bump_machines (session, strangers, ground);
      recenter_fleet (session, surface);
    }
  }
}
