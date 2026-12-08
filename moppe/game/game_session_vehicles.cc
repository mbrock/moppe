// Fleet stepping: watercraft buoyancy and spray, helicopter downwash,
// wheeled-vehicle exhaust and slide dust, machine strain/bumping, and
// parked-vehicle torus wrapping.

#include <moppe/game/game_session_internal.hh>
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
        // The helicopter flies out of any hole.
        const control_signal_t throttle =
          driven == machine && machine != Machine::helicopter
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
      std::vector<MachineBody> bodies;
      bodies.reserve (machine_count + strangers.size ());
      for (int i = 0; i < machine_count; ++i) {
        const Machine machine = static_cast<Machine> (i);
        if (logic.m_jeep_in_pickup && machine == Machine::jeep)
          continue;
        bodies.push_back (session.machine_body (machine));
      }
      bodies.insert (bodies.end (), strangers.begin (), strangers.end ());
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
      return { [&world, &surface, water, time] (position_t at) {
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
                 Vec3 current = water.sample<terrain::water_velocity> (where)
                                  .numerical_value_in (u::m / u::s);
                 return waves.velocity +
                        velocity (Vec3 (current[0], 0.0f, current[2]));
               } };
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
        const float shade = 0.55f + 0.2f * chance (logic.m_fx_rng);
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
          DisplayColor (shade * 0.95f, shade, shade * 1.06f),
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
        Vec3 back = direction_value (aft);
        back[1] = 0.0f;
        back = length2 (back) > 1e-6f ? normalized (back)
                                      : -direction_value (boat.forward ());
        const float power =
          (boat.thrust () / (520.0f * u::N)).numerical_value_in (one);
        Dust::Style plume;
        plume.size = 0.12f * u::m;
        plume.lifetime = 1.0f * u::s;
        plume.downward_acceleration =
          9.0f * isq::acceleration[u::m / pow<2> (u::s)];
        plume.spread = 0.35f * one;
        plume.flake = true;
        const int drops = static_cast<int> (std::round (4.0f * power + 0.5f));
        session.dust ().emit (
          moppe::position (position_value (prop) + Vec3 (0, 0.05f, 0)),
          velocity (velocity_value (boat.velocity ()) * 0.6f +
                    back * (3.0f + 4.0f * power) +
                    Vec3 (0, 2.5f + 3.5f * power, 0)),
          drops,
          spray_color,
          plume);
        if (chance (logic.m_fx_rng) < 0.5f * power) {
          Dust::Style mist;
          mist.size = 0.6f * u::m;
          mist.lifetime = 1.1f * u::s;
          mist.downward_acceleration =
            1.0f * isq::acceleration[u::m / pow<2> (u::s)];
          mist.spread = 0.9f * one;
          session.dust ().emit (
            moppe::position (position_value (prop) + back * 0.8f +
                             Vec3 (0, 0.6f, 0)),
            velocity (velocity_value (boat.velocity ()) * 0.5f +
                      Vec3 (0, 0.8f, 0)),
            1,
            spray_color,
            mist);
        }
      }

      // The bow throws the water aside, a sheet either side of the stem
      // that runs aft as the boat lifts onto the plane.
      Vec3 way = velocity_value (boat.velocity ());
      way[1] = 0.0f;
      const speed_t speed = length (way) * (u::m / u::s);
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
        for (const float side : { 1.0f, -1.0f }) {
          const position_t at = boat.point (displacement (
            Vec3 (side * (0.45f + 0.25f * planing.numerical_value_in (one)),
                  0.10f,
                  2.4f - 1.6f * planing.numerical_value_in (one))));
          session.dust ().emit (
            at,
            velocity (velocity_value (boat.velocity ()) * 0.75f +
                      direction_value (boat.left ()) *
                        (side * (1.0f + 0.15f * speed_value (speed))) +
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
      const float power = (ski.thrust () / mov::JetSki::static_thrust ())
                            .numerical_value_in (one);
      if (power > 0.08f) {
        Vec3 back = direction_value (ski.jet_direction ());
        back[1] = 0.0f;
        back = length2 (back) > 1e-6f ? normalized (back)
                                      : -direction_value (ski.forward ());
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
                    back * (2.5f + 5.0f * power) +
                    Vec3 (0, 2.0f + 4.5f * power, 0)),
          static_cast<int> (std::round (5.0f * power + 0.5f)),
          spray_color,
          plume);
        if (chance (logic.m_fx_rng) < 0.6f * power) {
          Dust::Style mist;
          mist.size = 0.55f * u::m;
          mist.lifetime = 1.0f * u::s;
          mist.downward_acceleration =
            1.0f * isq::acceleration[u::m / pow<2> (u::s)];
          mist.spread = 0.9f * one;
          session.dust ().emit (
            moppe::position (position_value (ski.jet ()) + back * 0.9f +
                             Vec3 (0, 0.5f, 0)),
            velocity (velocity_value (ski.velocity ()) * 0.5f +
                      Vec3 (0, 0.8f, 0)),
            1,
            spray_color,
            mist);
        }
      }

      Vec3 way = velocity_value (ski.velocity ());
      way[1] = 0.0f;
      const speed_t speed = length (way) * (u::m / u::s);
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
        for (const float side : { 1.0f, -1.0f }) {
          const position_t at = ski.point (displacement (
            Vec3 (side * (0.3f + 0.2f * planing.numerical_value_in (one)),
                  0.12f,
                  1.2f - 1.3f * planing.numerical_value_in (one))));
          session.dust ().emit (
            at,
            velocity (velocity_value (ski.velocity ()) * 0.7f +
                      direction_value (ski.left ()) *
                        (side * (1.2f + 0.2f * speed_value (speed))) +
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
        const meters_t sx =
          period_x > 0.0f * u::m && abs (dx) > 0.55f * period_x
            ? terrain::whole_periods (meters_value (dx),
                                      meters_value (period_x)) *
                u::m
            : 0.0f * u::m;
        const meters_t sz =
          period_z > 0.0f * u::m && abs (dz) > 0.55f * period_z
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
      for (const Vec3& side :
           { Vec3 (meters_value (beside), 0.3f, meters_value (amidships)),
             Vec3 (-meters_value (beside), 0.3f, meters_value (amidships)),
             Vec3 (0.0f, 0.3f, meters_value (bow)) }) {
        position_t at = skiff ? session.boat ().point (displacement (side))
                              : session.jet_ski ().point (displacement (side));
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

      // The jeep stands braked wherever its driver left it, unless tucked into
      // the pickup's cargo bed where it rides rigidly along with the truck.
      mov::Car& jeep = session.jeep ();
      if (!logic.m_jeep_in_pickup) {
        jeep.set_trunks (trunks);
        jeep.set_parked (logic.m_doing != Doing::driving (Machine::jeep) &&
                         !hauled (Machine::jeep));
        jeep.update (dt, level_at (jeep.position ()));
      }
      // The helicopter's rotor runs down once its pilot has stepped out.
      mov::Helicopter& heli = session.helicopter ();
      heli.set_trunks (trunks);
      heli.set_parked (logic.m_doing != Doing::driving (Machine::helicopter));
      heli.update (dt, level_at (heli.position ()));
      if (logic.m_doing == Doing::driving (Machine::helicopter)) {
        logic.m_odometer += length (velocity_value (heli.velocity ())) *
                            seconds_value (elapsed) * u::m;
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
            const float under_y = position_value (under)[1];
            const bool wet = under_y * u::m < level_at (under) + 0.3f * u::m;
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
        logic.m_odometer += length (velocity_value (tractor.velocity ())) *
                            seconds_value (elapsed) * u::m;
        std::uniform_real_distribution<float> chance (0.0f, 1.0f);
        const float throttle = tractor.throttle ().numerical_value_in (one);
        if (chance (logic.m_fx_rng) < 0.12f + 0.5f * throttle) {
          const float shade = 0.30f + 0.25f * chance (logic.m_fx_rng);
          session.dust ().emit (
            tractor.exhaust (),
            velocity (velocity_value (tractor.velocity ()) * 0.6f +
                      direction_value (tractor.up ()) *
                        (1.2f + 2.0f * throttle)),
            1,
            DisplayColor (shade, shade, shade * 1.02f));
        }
        // Spinning or sliding wheels throw up what they turn on.
        const speed_t slide =
          std::fabs (dot (velocity_value (tractor.velocity ()),
                          direction_value (tractor.left ()))) *
          (u::m / u::s);
        if (tractor.grounded () && slide > 2.5f * (u::m / u::s))
          session.dust ().emit (
            tractor.point (displacement (Vec3 (0, 0.1f, -0.8f))),
            velocity (velocity_value (tractor.velocity ()) * 0.15f),
            static_cast<int> (
              std::round (std::min (3.0f, speed_value (slide) * 0.3f) *
                          ground.dust.numerical_value_in (one))),
            ground.dust_color);
      }
      // The Caddy as the jeep, with a breath of exhaust from under its
      // tail while it is driven: more as it pulls.
      mov::Car& caddy = session.caddy ();
      caddy.set_trunks (trunks);
      caddy.set_parked (logic.m_doing != Doing::driving (Machine::caddy) &&
                        !hauled (Machine::caddy));
      caddy.set_slung (logic.m_sling.hooked &&
                       logic.m_sling.load == Machine::caddy);
      caddy.update (dt, level_at (caddy.position ()));
      if (logic.m_doing == Doing::driving (Machine::caddy)) {
        logic.m_odometer += length (velocity_value (caddy.velocity ())) *
                            seconds_value (elapsed) * u::m;
        std::uniform_real_distribution<float> chance (0.0f, 1.0f);
        const float throttle = caddy.throttle ().numerical_value_in (one);
        if (chance (logic.m_fx_rng) < 0.05f + 0.25f * throttle) {
          const float shade = 0.62f + 0.2f * chance (logic.m_fx_rng);
          session.dust ().emit (
            caddy.point (displacement (Vec3 (-0.45f, 0.05f, -2.33f))),
            velocity (velocity_value (caddy.velocity ()) * 0.5f -
                      direction_value (caddy.forward ()) * 0.8f +
                      Vec3 (0, 0.4f, 0)),
            1,
            DisplayColor (shade, shade, shade * 1.03f));
        }
        const speed_t slide =
          std::fabs (dot (velocity_value (caddy.velocity ()),
                          direction_value (caddy.left ()))) *
          (u::m / u::s);
        if (caddy.grounded () && slide > 3.0f * (u::m / u::s))
          session.dust ().emit (
            caddy.point (displacement (Vec3 (0, -0.2f, -1.3f))),
            velocity (velocity_value (caddy.velocity ()) * 0.15f),
            static_cast<int> (
              std::round (std::min (3.0f, speed_value (slide) * 0.25f) *
                          ground.dust.numerical_value_in (one))),
            ground.dust_color);
      }
      auto& sled = session.fleet ().snowmobile;
      const bool riding_sled =
        logic.m_doing == Doing::driving (Machine::snowmobile);
      sled.set_trunks (trunks);
      sled.set_parked (!riding_sled && !hauled (Machine::snowmobile));
      sled.set_slung (logic.m_sling.hooked &&
                      logic.m_sling.load == Machine::snowmobile);
      if (riding_sled)
        logic.m_odometer += length (velocity_value (sled.velocity ())) *
                            seconds_value (elapsed) * u::m;
      sled.update (dt, level_at (sled.position ()), ground.snow);
      auto& truck = session.fleet ().fire_truck;
      const bool driving_truck =
        logic.m_doing == Doing::driving (Machine::fire_truck);
      truck.set_trunks (trunks);
      truck.set_parked (!driving_truck && !hauled (Machine::fire_truck));
      truck.set_slung (logic.m_sling.hooked &&
                       logic.m_sling.load == Machine::fire_truck);
      if (driving_truck) {
        logic.m_odometer += length (velocity_value (truck.velocity ())) *
                            seconds_value (elapsed) * u::m;
        const speed_t slide =
          std::fabs (dot (velocity_value (truck.velocity ()),
                          direction_value (truck.left ()))) *
          (u::m / u::s);
        if (truck.grounded () && slide > 2.8f * (u::m / u::s))
          session.dust ().emit (
            truck.point (displacement (Vec3 (0, -0.35f, -1.85f))),
            velocity (velocity_value (truck.velocity ()) * 0.15f),
            static_cast<int> (
              std::round (std::min (4.0f, speed_value (slide) * 0.30f) *
                          ground.dust.numerical_value_in (one))),
            ground.dust_color);
      }
      truck.update (dt, level_at (truck.position ()));
      auto& pickup = session.fleet ().pickup;
      const bool driving_pickup =
        logic.m_doing == Doing::driving (Machine::pickup);
      pickup.set_trunks (trunks);
      pickup.set_parked (!driving_pickup && !hauled (Machine::pickup));
      pickup.set_slung (logic.m_sling.hooked &&
                        logic.m_sling.load == Machine::pickup);
      if (driving_pickup) {
        logic.m_odometer += length (velocity_value (pickup.velocity ())) *
                            seconds_value (elapsed) * u::m;
        const speed_t slide =
          std::fabs (dot (velocity_value (pickup.velocity ()),
                          direction_value (pickup.left ()))) *
          (u::m / u::s);
        if (pickup.grounded () && slide > 2.5f * (u::m / u::s))
          session.dust ().emit (
            pickup.point (displacement (Vec3 (0, -0.32f, -1.48f))),
            velocity (velocity_value (pickup.velocity ()) * 0.15f),
            static_cast<int> (
              std::round (std::min (4.0f, speed_value (slide) * 0.28f) *
                          ground.dust.numerical_value_in (one))),
            ground.dust_color);
      }
      pickup.update (dt, level_at (pickup.position ()));
      if (logic.m_jeep_in_pickup) {
        const plan_displacement_t delta =
          plan (pickup.position ()) - plan (jeep.position ());
        if (dot (delta, delta) > 0.04f * u::m2)
          jeep.shift (delta);
      }
      auto& harvester = session.fleet ().harvester;
      const bool driving_harvester =
        logic.m_doing == Doing::driving (Machine::harvester);
      harvester.set_trunks (trunks);
      harvester.set_parked (!driving_harvester && !hauled (Machine::harvester));
      harvester.set_slung (logic.m_sling.hooked &&
                           logic.m_sling.load == Machine::harvester);
      if (driving_harvester) {
        logic.m_odometer += length (velocity_value (harvester.velocity ())) *
                            seconds_value (elapsed) * u::m;
        const speed_t slide =
          std::fabs (dot (velocity_value (harvester.velocity ()),
                          direction_value (harvester.left ()))) *
          (u::m / u::s);
        if (harvester.grounded () && slide > 2.2f * (u::m / u::s))
          session.dust ().emit (
            harvester.point (displacement (Vec3 (0, -0.52f, -1.72f))),
            velocity (velocity_value (harvester.velocity ()) * 0.14f),
            static_cast<int> (
              std::round (std::min (5.0f, speed_value (slide) * 0.32f) *
                          ground.dust.numerical_value_in (one))),
            ground.dust_color);
      }
      harvester.update (dt, level_at (harvester.position ()));
      auto& rally = session.fleet ().rally_car;
      const bool driving_rally =
        logic.m_doing == Doing::driving (Machine::rally_car);
      rally.set_trunks (trunks);
      rally.set_parked (!driving_rally && !hauled (Machine::rally_car));
      rally.set_slung (logic.m_sling.hooked &&
                       logic.m_sling.load == Machine::rally_car);
      if (driving_rally) {
        logic.m_odometer += length (velocity_value (rally.velocity ())) *
                            seconds_value (elapsed) * u::m;
        const speed_t slide =
          std::fabs (dot (velocity_value (rally.velocity ()),
                          direction_value (rally.left ()))) *
          (u::m / u::s);
        if (rally.grounded () && slide > 1.8f * (u::m / u::s))
          session.dust ().emit (
            rally.point (displacement (Vec3 (0, -0.26f, -1.32f))),
            velocity (velocity_value (rally.velocity ()) * 0.18f),
            static_cast<int> (
              std::round (std::min (6.0f, speed_value (slide) * 0.42f) *
                          ground.dust.numerical_value_in (one))),
            ground.dust_color);
      }
      rally.update (dt, level_at (rally.position ()));
      auto& police = session.fleet ().police_car;
      const bool driving_police =
        logic.m_doing == Doing::driving (Machine::police_car);
      police.set_trunks (trunks);
      police.set_parked (!driving_police && !hauled (Machine::police_car));
      police.set_slung (logic.m_sling.hooked &&
                        logic.m_sling.load == Machine::police_car);
      if (driving_police)
        logic.m_odometer += length (velocity_value (police.velocity ())) *
                            seconds_value (elapsed) * u::m;
      police.update (dt, level_at (police.position ()));
      auto& garbage = session.fleet ().garbage_truck;
      const bool driving_garbage =
        logic.m_doing == Doing::driving (Machine::garbage_truck);
      garbage.set_trunks (trunks);
      garbage.set_parked (!driving_garbage && !hauled (Machine::garbage_truck));
      garbage.set_slung (logic.m_sling.hooked &&
                         logic.m_sling.load == Machine::garbage_truck);
      if (driving_garbage)
        logic.m_odometer += length (velocity_value (garbage.velocity ())) *
                            seconds_value (elapsed) * u::m;
      garbage.update (dt, level_at (garbage.position ()));
      auto& timber = session.fleet ().timber_truck;
      const bool driving_timber =
        logic.m_doing == Doing::driving (Machine::timber_truck);
      timber.set_trunks (trunks);
      timber.set_parked (!driving_timber && !hauled (Machine::timber_truck));
      timber.set_slung (logic.m_sling.hooked &&
                        logic.m_sling.load == Machine::timber_truck);
      if (driving_timber)
        logic.m_odometer += length (velocity_value (timber.velocity ())) *
                            seconds_value (elapsed) * u::m;
      timber.update (dt, level_at (timber.position ()));
      mov::Helicopter& xwing = session.x_wing ();
      xwing.set_trunks (trunks);
      xwing.set_parked (logic.m_doing != Doing::driving (Machine::x_wing));
      xwing.update (dt, level_at (xwing.position ()));
      if (logic.m_doing == Doing::driving (Machine::x_wing))
        logic.m_odometer += length (velocity_value (xwing.velocity ())) *
                            seconds_value (elapsed) * u::m;
      mov::Helicopter& plane = session.plane ();
      plane.set_trunks (trunks);
      plane.set_parked (logic.m_doing != Doing::driving (Machine::plane));
      plane.update (dt, level_at (plane.position ()));
      if (logic.m_doing == Doing::driving (Machine::plane))
        logic.m_odometer += length (velocity_value (plane.velocity ())) *
                            seconds_value (elapsed) * u::m;
      auto& monster = session.fleet ().monster_truck;
      const bool driving_monster =
        logic.m_doing == Doing::driving (Machine::monster_truck);
      monster.set_trunks (trunks);
      monster.set_parked (!driving_monster && !hauled (Machine::monster_truck));
      monster.set_slung (logic.m_sling.hooked &&
                         logic.m_sling.load == Machine::monster_truck);
      if (driving_monster)
        logic.m_odometer += length (velocity_value (monster.velocity ())) *
                            seconds_value (elapsed) * u::m;
      monster.update (dt, level_at (monster.position ()));
      auto& ice_cream = session.fleet ().ice_cream_truck;
      const bool driving_ice_cream =
        logic.m_doing == Doing::driving (Machine::ice_cream_truck);
      ice_cream.set_trunks (trunks);
      ice_cream.set_parked (!driving_ice_cream &&
                            !hauled (Machine::ice_cream_truck));
      ice_cream.set_slung (logic.m_sling.hooked &&
                           logic.m_sling.load == Machine::ice_cream_truck);
      if (driving_ice_cream)
        logic.m_odometer += length (velocity_value (ice_cream.velocity ())) *
                            seconds_value (elapsed) * u::m;
      ice_cream.update (dt, level_at (ice_cream.position ()));
      mov::Helicopter& ufo = session.ufo ();
      ufo.set_trunks (trunks);
      ufo.set_parked (logic.m_doing != Doing::driving (Machine::ufo));
      ufo.update (dt, level_at (ufo.position ()));
      if (logic.m_doing == Doing::driving (Machine::ufo))
        logic.m_odometer += length (velocity_value (ufo.velocity ())) *
                            seconds_value (elapsed) * u::m;
      auto& shuttle = session.fleet ().spaceship;
      shuttle.set_trunks (trunks);
      const bool flying = logic.m_doing == Doing::driving (Machine::spaceship);
      shuttle.set_parked (!flying);
      shuttle.update (dt, level_at (shuttle.position ()));
      if (flying)
        logic.m_odometer += length (velocity_value (shuttle.velocity ())) *
                            seconds_value (elapsed) * u::m;
      auto& orbiter = session.nasa_shuttle ();
      orbiter.set_trunks (trunks);
      const bool flying_orbiter =
        logic.m_doing == Doing::driving (Machine::nasa_shuttle);
      orbiter.set_parked (!flying_orbiter);
      if (!flying_orbiter)
        orbiter.set_boost (0.0f * proportion[one]);
      orbiter.update (dt, level_at (orbiter.position ()));
      if (flying_orbiter)
        logic.m_odometer += length (velocity_value (orbiter.velocity ())) *
                            seconds_value (elapsed) * u::m;
      session.boat ().set_trunks (trunks);
      advance_boat (world, surface, session, water, elapsed);
      session.jet_ski ().set_trunks (trunks);
      advance_jet_ski (world, surface, session, water, elapsed);
      if (logic.m_doing == Doing::driving (Machine::jeep)) {
        logic.m_odometer += length (velocity_value (jeep.velocity ())) *
                            seconds_value (elapsed) * u::m;
        // Sliding wheels throw up what they slide on.
        const speed_t slide = std::fabs (dot (velocity_value (jeep.velocity ()),
                                              direction_value (jeep.left ()))) *
                              (u::m / u::s);
        if (jeep.grounded () && slide > 3.0f * (u::m / u::s))
          session.dust ().emit (
            jeep.point (displacement (Vec3 (0, -0.3f, -1.2f))),
            velocity (velocity_value (jeep.velocity ()) * 0.15f),
            static_cast<int> (
              std::round (std::min (3.0f, speed_value (slide) * 0.25f) *
                          ground.dust.numerical_value_in (one))),
            ground.dust_color);
      }

      strain_machines (session, dt, ground);
      bump_machines (session, strangers, ground);
      recenter_fleet (session, surface);
    }
  }
}
