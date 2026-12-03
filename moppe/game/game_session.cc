#include <moppe/game/affordances.hh>
#include <moppe/game/game_session.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace moppe::game {
  namespace {
    // The bike under the wing flies: its own world moves it, wheels and
    // all, with the wing's pull on it, and the wing rides where the bike
    // takes it.
    bool flies_bike (const GameSession& session) {
      return session.can_drop_bike ();
    }

    position_t wing_over_bike (const mov::Vehicle& bike) {
      return moppe::position (position_value (bike.position ()) +
                              direction_value (bike.up ()) *
                                meters_value (mov::Glider::bike_hang));
    }

    // True once a wheel is down.
    bool fly_bike (GameSession& session, seconds_t dt) {
      mov::Vehicle& bike = session.bike ();
      mov::Glider& glider = session.glider ();
      const acceleration_t pull =
        glider.fly (dt, wing_over_bike (bike), bike.velocity ());
      // The wing crabs into the wind; the wheels should meet the ground
      // the way they are going over it.
      velocity_t track = bike.velocity ();
      Vec3& level = velocity_value (track);
      level[1] = 0.0f;
      const direction_t ahead = unit_direction (
        length2 (level) > 4.0f ? normalized (level) : glider.heading ());
      bike.hang ({ pull, ahead, unit_direction (glider.up ()) });
      bike.update (dt);
      bike.unhang ();
      glider.follow (wing_over_bike (bike), bike.velocity ());
      return bike.grounded ();
    }

    // Hands the controls to whatever the player is getting about on.
    void steer (GameSession& session, Controls k) {
      GameLogicState& logic = session.logic ();
      k.boost =
        std::clamp (k.boost, 0.0f * proportion[one], 1.0f * proportion[one]);
      const bool pressed = k.boost > 0.1f * proportion[one] &&
                           logic.m_controls.boost <= 0.1f * proportion[one];
      logic.m_controls = k;
      switch (logic.m_doing.way) {
      case Doing::Way::foot: {
        // On foot the mouse turns; the steering keys step sideways.
        session.walker ().set_strafe (k.turn);
        // Hauling on a rope is slow work.
        const scale_factor_t burden =
          (logic.m_haul.active ? 0.6f : 1.0f) * scale_factor[one];
        session.walker ().set_walk (
          burden.numerical_value_in (one) *
          (k.go > 0.0f * control_signal[one] ? k.go : k.go * 0.6f));
        if (pressed)
          session.walker ().jump ();
        break;
      }
      case Doing::Way::glider:
        session.glider ().set_turn (k.turn);
        session.glider ().set_speed_control (k.go);
        session.glider ().set_flare (k.boost > 0.1f * proportion[one]);
        break;
      case Doing::Way::pogo:
        session.pogo ().set_strafe (k.turn);
        session.pogo ().set_drive (k.go);
        session.pogo ().set_pump (k.boost > 0.1f * proportion[one]);
        break;
      case Doing::Way::parachute:
        session.parachute ().set_turn (k.turn);
        session.parachute ().set_speed_control (k.go);
        session.parachute ().set_flare (k.boost > 0.1f * proportion[one]);
        break;
      case Doing::Way::passenger:
      case Doing::Way::bus:
        break;
      case Doing::Way::driving:
        drive (session.fleet (), logic.m_doing.machine, k, pressed);
        break;
      }
    }

    void finish_glide (GameSession& session) {
      GameLogicState& logic = session.logic ();
      if (session.glider ().bike_attached ()) {
        // The bike rides on with everything the glide gave it.
        session.glider ().drop_bike ();
        session.set_mode (Doing::driving (Machine::bike));
        Controls k = logic.m_controls;
        k.boost = 0.0f * proportion[one];
        steer (session, k);
        return;
      }

      // The pilot's feet swing down out of the harness and run the
      // landing out.
      const mov::Glider& glider = session.glider ();
      const position_t feet = moppe::position (
        position_value (glider.position ()) -
        Vec3 (0, meters_value (mov::Glider::pilot_clearance) - 0.1f, 0));
      session.walker ().spawn (
        feet, unit_direction (glider.heading ()), glider.velocity ());
      session.set_mode (Doing::on_foot ());
      Controls k = logic.m_controls;
      k.boost = 0.0f * proportion[one];
      steer (session, k);
    }

    void finish_parachute (GameSession& session) {
      GameLogicState& logic = session.logic ();
      const mov::Parachute& chute = session.parachute ();
      session.walker ().spawn (
        chute.position (), chute.heading (), chute.velocity ());
      session.set_mode (Doing::on_foot ());
      Controls k = logic.m_controls;
      k.boost = 0.0f * proportion[one];
      steer (session, k);
    }

    Trouble& trouble_of (GameLogicState& logic, Machine machine) {
      return logic.m_trouble[static_cast<std::size_t> (machine)];
    }

    // Lets the rope go; a machine let go of on purpose is taken to be
    // out of its trouble, so that the key gets into it again.
    void let_go (GameSession& session, bool freed) {
      GameLogicState& logic = session.logic ();
      Haul& haul = logic.m_haul;
      if (freed)
        trouble_of (logic, haul.machine) = {
          .anchor = session.machine_body (haul.machine).position
        };
      haul.active = false;
    }

    // Where the driver sits, in the world: a bike's rider over its
    // reference point.
    position_t seat_of (const mov::Vehicle& bike) {
      return bike.position ();
    }
    position_t seat_of (const mov::Car& car) {
      return car.driver_seat ();
    }
    position_t seat_of (const mov::Tractor& tractor) {
      return tractor.driver_seat ();
    }
    position_t seat_of (const mov::Helicopter& heli) {
      return heli.pilot_seat ();
    }
    position_t seat_of (const mov::Boat& boat) {
      return boat.helm_seat ();
    }
    position_t seat_of (const mov::JetSki& ski) {
      return ski.seat ();
    }

    // The ground's height under `at`, as a height above the datum.
    meters_t ground_at (const map::SurfaceGeometry& surface,
                        const position_t& at) {
      const Vec3& v = position_value (at);
      return terrain::surface_elevation_value (
               spatial::sample<terrain::surface_elevation> (
                 surface, moppe::position (Vec3 (v[0], 0.0f, v[2])))) *
             u::m;
    }

    // The line's pull between the helicopter and what hangs on it, each
    // taking its share.
    void tend_sling (GameSession& session, seconds_t dt) {
      GameLogicState& logic = session.logic ();
      Sling& sling = logic.m_sling;
      mov::Helicopter& heli = session.helicopter ();
      if (sling.hooked && logic.m_doing != Doing::driving (Machine::helicopter))
        sling.hooked = false;
      if (!sling.hooked) {
        if (logic.m_heli_bucket)
          heli.set_load (logic.m_heli_bucket_pull, logic.m_heli_bucket_hang);
        else
          heli.set_load (force (Vec3 ()), meters_t {});
        sling.stretch = {};
        return;
      }
      const position_t hook = heli.point (sling_hook ());
      const position_t ring = session.machine_body (sling.load)
                                .point (machine_kind (sling.load).ring);
      const force_t pull = sling_pull (sling, hook, ring, dt);
      if (length2 (force_value (pull)) > 0.0f) {
        session.push_machine (
          sling.load, ring, quantity_cast<isq::impulse> (pull * dt));
        heli.push (hook, quantity_cast<isq::impulse> (-pull * dt));
      }
      heli.set_load (-pull, sling_hang);
    }

    // Riding, driving, or gliding, a look the player has let go of finds
    // its way back to the way ahead: soon after a glance, later after a
    // long look aside, and gently, gathering pace as it comes round. A
    // machine at rest leaves the view where it was put, there being no
    // way ahead to watch. On foot the walker turns with the look, so it
    // is always ahead.
    void settle_look (GameLogicState& logic, speed_t speed, seconds_t elapsed) {
      logic.m_look_idle += elapsed;
      if (logic.m_doing == Doing::on_foot () ||
          logic.m_doing == Doing::pogoing ())
        return;
      const radians_t aside =
        std::max (abs (logic.m_look_yaw), radians_t (abs (logic.m_look_pitch)));
      const seconds_t wait =
        (0.6f + 1.4f * smoothstep (0.15f, 1.2f, radians_value (aside))) * u::s;
      const damping_t rate = 1.3f *
                             smoothstep (seconds_value (wait),
                                         seconds_value (wait) + 1.0f,
                                         seconds_value (logic.m_look_idle)) *
                             smoothstep (0.5f, 6.0f, speed_value (speed)) /
                             u::s;
      const blend_weight_t settle = smoothing_alpha (rate, elapsed);
      logic.m_look_yaw -= logic.m_look_yaw * settle.numerical_value_in (one);
      logic.m_look_pitch -=
        logic.m_look_pitch * settle.numerical_value_in (one);
    }

    // A cart road helps whoever drives along it. On its tread the steering
    // is eased toward the middle of the road a little way ahead, so it
    // follows the bends: all the way while the player leaves the bars
    // alone, topping up a turn the player makes the same way, and giving
    // way to one made against it. Wandering off the tread, it steers back
    // a little way past the shoulder before it lets go. And it eases off
    // the throttle before a bend tighter than the machine can take at its
    // speed. Crossing the road, crawling, in the air, or backing up, it
    // lets be.
    struct RoadHelp {
      control_signal_t turn {};
      control_signal_t drive {};
    };

    RoadHelp road_help (const GameSession& session,
                        const map::SurfaceGeometry& terrain,
                        control_signal_t turn,
                        control_signal_t drive) {
      const RoadHelp none { turn, drive };
      const Doing mode = session.logic ().m_doing;
      const bool bike =
        mode == Doing::driving (Machine::bike) || pedalled (mode);
      const terrain::RoadSurface* roads = mov::attached_roads (terrain);
      if (!roads || drive < 0.0f ||
          !(bike || mode == Doing::driving (Machine::jeep) ||
            mode == Doing::driving (Machine::tractor) ||
            mode == Doing::driving (Machine::caddy) ||
            mode == Doing::driving (Machine::fire_truck) ||
            mode == Doing::driving (Machine::pickup) ||
            mode == Doing::driving (Machine::harvester) ||
            mode == Doing::driving (Machine::rally_car)))
        return none;
      if (bike && !session.ridden_bike ().grounded ())
        return none;
      const position_t at = session.subject_position ();
      const Vec3& here = position_value (at);
      const terrain::RoadSample road =
        roads->nearest (plan_position (here[0], here[2]));
      if (!road.found || road.kind != terrain::Road::Kind::Road)
        return none;
      Vec3 ahead = direction_value (session.subject_heading ());
      ahead[1] = 0.0f;
      if (length2 (ahead) < 1e-6f)
        return none;
      ahead = normalized (ahead);
      const Vec3 right = normalized (cross (ahead, Vec3 (0.0f, 1.0f, 0.0f)));
      const plan_direction_t& road_way = road.direction;
      Vec3 way = lift (plan_value (road_way));
      if (dot (way, ahead) < 0.0f)
        way = -way;
      const radians_t askew =
        std::atan2 (dot (way, right), dot (way, ahead)) * u::rad;
      const terrain::RoadFormation& formation = roads->formation ();
      const meters_t tread = formation.half_width + formation.shoulder;
      const proportion_t reach =
        (1.0f - smoothstep (meters_value (tread) + 1.0f,
                            meters_value (tread) + 3.0f,
                            std::abs (meters_value (road.across)))) *
        proportion[one];
      const proportion_t along =
        (1.0f - smoothstep (0.4f, 0.7f, std::abs (radians_value (askew)))) *
        proportion[one];
      const kilometres_per_hour_t kmh = session.subject_speed_kmh ();
      const proportion_t moving =
        smoothstep (8.0f, 18.0f, kmh.numerical_value_in (u::km / u::h)) *
        proportion[one];
      const proportion_t help =
        quantity_cast<proportion> (reach * along * moving);
      if (help <= 0.0f)
        return none;
      const speed_t speed =
        kmh.numerical_value_in (u::km / u::h) / 3.6f * (u::m / u::s);

      // Walks the road's middle on from here, a few metres a step, and
      // calls `visit` with the distance and the way at each step.
      const auto walk = [&] (meters_t far, meters_t step, auto&& visit) {
        Vec3 p =
          here -
          Vec3 (-plan_value (road_way).z (), 0.0f, plan_value (road_way).x ()) *
            meters_value (road.across);
        Vec3 w = way;
        for (meters_t d = step; d <= far; d += step) {
          const Vec3 q = p + w * meters_value (step);
          const terrain::RoadSample s =
            roads->nearest (plan_position (q[0], q[2]));
          if (!s.found || s.kind != terrain::Road::Kind::Road)
            return;
          const plan_direction_t& s_way = s.direction;
          Vec3 next = lift (plan_value (s_way));
          if (dot (next, w) < 0.0f)
            next = -next;
          p =
            q - Vec3 (-plan_value (s_way).z (), 0.0f, plan_value (s_way).x ()) *
                  meters_value (s.across);
          w = next;
          visit (d, moppe::position (p), unit_direction (w));
        }
      };

      // The middle of the road some way on, steered for.
      const meters_t lookahead =
        std::max (6.0f * u::m, 0.7f * speed_value (speed) * u::m);
      position_t aim = moppe::position (here + way * meters_value (lookahead));
      walk (
        lookahead,
        lookahead / 3.0f,
        [&] (meters_t, const position_t& p, const direction_t&) { aim = p; });
      Vec3 to = position_value (aim) - here;
      to[1] = 0.0f;
      const radians_t error =
        std::atan2 (dot (to, right), dot (to, ahead)) * u::rad;
      const control_signal_t want = quantity_cast<control_signal> (
        std::clamp (2.5f * radians_value (error), -0.5f, 0.5f) *
        control_signal[one] * help);
      control_signal_t steer = turn;
      if (want * turn >= 0.0f)
        // The same way, or the bars let be: at least as far as it wants.
        steer = abs (want) > abs (turn) ? want : turn;
      else
        steer =
          turn +
          want * (1.0f - std::min (1.0f, input_value (abs (turn)) / 0.4f));

      // How fast the bends ahead may be taken: a machine corners at about
      // `grip` across (m/s²), and slows by about `slowing` with the
      // throttle eased, so each bend asks for a speed some way before it.
      // Over that the throttle eases off, and well over it the brakes go
      // on gently.
      constexpr metres_per_second_squared_t grip = 2.8f * u::m / pow<2> (u::s),
                                            slowing =
                                              3.0f * u::m / pow<2> (u::s);
      constexpr meters_t step = 3.0f * u::m;
      speed_t allowed = 1e9f * (u::m / u::s);
      Vec3 last_way = way;
      meters_t last_d = 0.0f * u::m;
      walk (
        std::max (24.0f * u::m,
                  (speed * speed / (2.0f * slowing)) + 12.0f * u::m),
        step,
        [&] (meters_t d, const position_t&, const direction_t& w) {
          if (d - last_d >= (9.0f - 1e-3f) * u::m) {
            const radians_t bend =
              std::acos (
                std::clamp (dot (direction_value (w), last_way), -1.0f, 1.0f)) *
              u::rad;
            const per_metre_t curvature =
              radians_value (bend) / meters_value (d - last_d) / u::m;
            if (curvature > 1e-4f / u::m) {
              const speed_t corner =
                std::sqrt (grip.numerical_value_in (u::m / pow<2> (u::s)) /
                           per_metre_value (curvature)) *
                (u::m / u::s);
              const meters_t before = std::max (0.0f * u::m, d - 9.0f * u::m);
              allowed = std::min (
                allowed,
                std::sqrt (speed_value (corner) * speed_value (corner) +
                           2.0f *
                             slowing.numerical_value_in (u::m / pow<2> (u::s)) *
                             meters_value (before)) *
                  (u::m / u::s));
            }
            last_way = direction_value (w);
            last_d = d;
          }
        });
      const speed_t over = speed - allowed;
      const proportion_t eased_off = quantity_cast<proportion> (
        smoothstep (0.0f, 3.0f, speed_value (over)) * proportion[one] * help);
      const control_signal_t eased =
        quantity_cast<control_signal> (drive *
                                       (1.0f * proportion[one] - eased_off)) -
        quantity_cast<control_signal> (
          0.4f * smoothstep (3.0f, 8.0f, speed_value (over)) *
          control_signal[one] * help);
      return { steer, std::min (drive, eased) };
    }

    void apply_input_frame (GameSession& session,
                            const map::SurfaceGeometry& terrain,
                            const InputFrame& input) {
      const RoadHelp help =
        road_help (session, terrain, input.turn, input.drive);
      // The helicopter climbs on what boosts the bike and descends on
      // what runs on foot (or the held deploy key, a controller's A).
      const proportion_t climb = input.boost;
      const bool descend = input.run || input.use_held;
      const bool space_edge =
        input.boost > 0.1f * proportion[one] &&
        session.logic ().m_controls.boost <= 0.1f * proportion[one];
      steer (session,
             { .turn = help.turn,
               .go = help.drive,
               .boost = input.boost,
               .lift = (climb > 0.1f * proportion[one] ? input_value (climb)
                        : descend                      ? -1.0f
                                                       : 0.0f) *
                       control_signal[one],
               // Riding, what runs on foot stamps on the rear brake.
               .skid = input.run,
               .wheelie = input.lean_back });
      GameLogicState& logic = session.logic ();
      logic.m_look_pitch =
        std::clamp (inclination_t (logic.m_look_pitch + input.look_pitch),
                    -1.35f * inclination[u::rad],
                    1.35f * inclination[u::rad]);
      if (input.look_yaw != radians_t {} || input.look_pitch != radians_t {})
        logic.m_look_idle = 0.0f * u::s;
      if (logic.m_doing == Doing::on_foot ()) {
        // The walker turns with the look, and a following camera turns
        // with them at once rather than catching up.
        session.walker ().turn_by (input.look_yaw);
        session.walker ().set_run (input.run && !logic.m_haul.active);
        if (logic.m_cam_mode != CAM_HELMET)
          session.camera ().turn (input.look_yaw, 0.0f * u::rad);
        logic.m_look_yaw = 0.0f * u::rad;
      } else if (logic.m_doing == Doing::pogoing ()) {
        session.pogo ().turn_by (input.look_yaw);
        if (logic.m_cam_mode != CAM_HELMET)
          session.camera ().turn (input.look_yaw, 0.0f * u::rad);
        logic.m_look_yaw = 0.0f * u::rad;
      } else {
        // Riding, the look swings about the way ahead, all the way round.
        logic.m_look_yaw =
          std::remainder (radians_value (logic.m_look_yaw + input.look_yaw),
                          6.2831853f) *
          u::rad;
      }

      InputFrame presses = input;
      press_buttons (session, terrain, nullptr, presses);
      // Pressing Space in freefall also pops the parachute.
      if (space_edge && logic.m_doing == Doing::on_foot () &&
          session.can_deploy_parachute (terrain))
        deploy_parachute (session, terrain);
      // Held, the use key opens the wing as soon as the bike leaves the
      // ground, or the parachute once airborne on foot.
      if (input.use_held && session.logic ().m_doing != Doing::gliding () &&
          session.logic ().m_doing != Doing::parachuting ()) {
        deploy_glider (session, terrain);
        if (session.logic ().m_doing == Doing::on_foot ())
          deploy_parachute (session, terrain);
      }
      if (input.cycle_camera) {
        GameLogicState& logic = session.logic ();
        logic.m_cam_mode = (CamMode)((logic.m_cam_mode + 1) % 3);
        if (logic.m_cam_mode == CAM_HELMET)
          logic.m_fp_eye = session.camera ().position ();
      }
    }
  }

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

    // Pulls the machine on the rope after the walker, and holds the
    // walker to the rope's length.
    void tend_haul (GameSession& session, seconds_t step) {
      GameLogicState& logic = session.logic ();
      const Haul& haul = logic.m_haul;
      if (!haul.active)
        return;
      if (logic.m_doing != Doing::on_foot ()) {
        let_go (session, false);
        return;
      }
      const MachineBody body = session.machine_body (haul.machine);
      const position_t tie = body.point (haul.tie);
      Walker& walker = session.walker ();
      displacement_t out = displacement (position_value (walker.position ()) -
                                         position_value (tie));
      Vec3& level = out.numerical_value_ref_in (si::metre);
      const meters_t drop = std::abs (level[1]) * u::m;
      level[1] = 0.0f;
      // Pulled out of the hand: the machine fell away, or the walker did.
      if (length (level) > meters_value (haul.rope + 4.0f * u::m) ||
          drop > 4.0f * u::m) {
        let_go (session, false);
        return;
      }
      const HaulForce force =
        haul_force (haul, body, walker.position (), walker.velocity ());
      session.push_machine (
        haul.machine, tie, quantity_cast<isq::impulse> (force.pull * step));
      session.push_machine (haul.machine,
                            body.point (machine_kind (haul.machine).centre),
                            quantity_cast<isq::impulse> (force.lift * step));
      walker.tether (tie,
                     std::max (0.6f * u::m, haul.rope - rope_give),
                     haul.rope + rope_give);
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
        Trouble& trouble = trouble_of (logic, machine);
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
  }

  // Where the mountainbike first stands: on the far side of the motocross,
  // both facing 45 degrees round from +z, from where its rider gets off,
  // a little behind it (game.cc parks it there again on the ground).
  namespace {
    position_t mountain_bike_stand (const WorldParams& world) {
      const direction_t heading =
        unit_direction (Vec3 (0.70710678f, 0.0f, 0.70710678f));
      const Vec3& way = direction_value (heading);
      const direction_t side = unit_direction (Vec3 (way[2], 0.0f, -way[0]));
      return moppe::position (position_value (world.spawn_position ()) -
                              direction_value (side) * 2.6f - way * 1.2f);
    }

    // The Long John back down the trail behind the motocross; game.cc
    // parks it on open ground there.
    position_t long_john_stand (const WorldParams& world) {
      const direction_t heading =
        unit_direction (Vec3 (0.70710678f, 0.0f, 0.70710678f));
      return moppe::position (position_value (world.spawn_position ()) -
                              direction_value (heading) * 20.0f);
    }
  }

  // What the hands do with the machines; game/affordances.hh says when.
  void deploy_glider (GameSession& session,
                      const map::SurfaceGeometry& terrain) {
    if (!session.can_deploy_glider (terrain))
      return;
    const position_t position = session.bike ().position ();
    const direction_t heading = session.bike ().orientation ();
    const velocity_t inherited = session.bike ().velocity ();
    session.bike ().set_thrust (0.0f * control_signal[one]);
    session.bike ().set_yaw (0 * u::deg);
    session.bike ().set_boost (0.0f * proportion[one],
                               0.0f * control_signal[one]);
    session.glider ().launch (
      moppe::position (position_value (position) +
                       Vec3 (0, meters_value (mov::Glider::bike_hang), 0)),
      inherited,
      direction_value (heading),
      true);
    GameLogicState& logic = session.logic ();
    session.set_mode (Doing::gliding ());
    steer (session, logic.m_controls);
  }

  void drop_bike (GameSession& session) {
    session.glider ().drop_bike ();
  }

  void mount_pogo (GameSession& session) {
    if (!session.can_mount_pogo ())
      return;
    const Walker& walker = session.walker ();
    session.pogo ().spawn (
      walker.position (), walker.heading (), walker.velocity ());
    session.set_mode (Doing::pogoing ());
    steer (session, session.logic ().m_controls);
  }

  void dismount_pogo (GameSession& session) {
    if (session.logic ().m_doing != Doing::pogoing ())
      return;
    const mov::Pogo& pogo = session.pogo ();
    session.walker ().spawn (
      pogo.position (), pogo.heading (), pogo.velocity ());
    session.set_mode (Doing::on_foot ());
    Controls k = session.logic ().m_controls;
    k.boost = 0.0f * proportion[one];
    steer (session, k);
  }

  void deploy_parachute (GameSession& session,
                         const map::SurfaceGeometry& terrain) {
    if (!session.can_deploy_parachute (terrain))
      return;
    const Doing doing = session.logic ().m_doing;
    position_t feet {};
    velocity_t vel {};
    direction_t heading = unit_direction (Vec3 (0, 0, 1));
    if (doing == Doing::pogoing ()) {
      feet = session.pogo ().position ();
      vel = session.pogo ().velocity ();
      heading = session.pogo ().heading ();
    } else {
      feet = session.walker ().position ();
      vel = session.walker ().velocity ();
      heading = session.walker ().heading ();
    }
    session.parachute ().deploy (feet, vel, heading);
    session.set_mode (Doing::parachuting ());
    Controls k = session.logic ().m_controls;
    k.boost = 0.0f * proportion[one];
    steer (session, k);
  }

  void cut_parachute (GameSession& session) {
    if (session.logic ().m_doing != Doing::parachuting ())
      return;
    finish_parachute (session);
  }

  // Takes up a rope tied to the nearer end of a stuck machine, as long
  // as it reaches from there to the walker's feet.
  void take_rope (GameSession& session, Machine machine) {
    const MachineBody body = session.machine_body (machine);
    const position_t feet = session.walker ().position ();
    const bool front =
      dot (position_value (feet) - position_value (body.position),
           direction_value (body.forward)) >= 0.0f;
    Haul& haul = session.logic ().m_haul;
    haul = { .active = true,
             .machine = machine,
             .tie = (front ? machine_kind (machine).front_tie
                           : machine_kind (machine).back_tie) };
    displacement_t out = displacement (position_value (feet) -
                                       position_value (body.point (haul.tie)));
    Vec3& level = out.numerical_value_ref_in (si::metre);
    level[1] = 0.0f;
    haul.rope = std::clamp (length (level), 1.0f, 1.8f) * u::m;
  }

  void let_go_rope (GameSession& session) {
    let_go (session, true);
  }

  void take_fire_hose (GameSession& session) {
    if (!session.can_take_fire_hose ())
      return;
    GameLogicState& logic = session.logic ();
    logic.m_fire_hose = true;
    logic.m_fire_hose_spraying = false;
    logic.m_fire_hose_aim = session.subject_heading ();
  }

  void drop_fire_hose (GameSession& session) {
    GameLogicState& logic = session.logic ();
    logic.m_fire_hose = false;
    logic.m_fire_hose_spraying = false;
  }

  void load_jeep_in_pickup (GameSession& session) {
    if (!session.can_load_jeep_in_pickup ())
      return;
    GameLogicState& logic = session.logic ();
    if (logic.m_haul.active && logic.m_haul.machine == Machine::jeep)
      let_go_rope (session);
    const bool was_driving_jeep =
      logic.m_doing == Doing::driving (Machine::jeep);
    drive (session.fleet (), Machine::jeep, Controls {}, false);
    session.jeep ().set_parked (true);
    logic.m_jeep_in_pickup = true;
    const plan_displacement_t delta =
      plan (session.pickup ().position ()) - plan (session.jeep ().position ());
    session.jeep ().shift (delta);
    if (was_driving_jeep)
      get_in (session, Machine::pickup);
  }

  void unload_jeep_from_pickup (GameSession& session,
                                const map::SurfaceGeometry& surface) {
    GameLogicState& logic = session.logic ();
    if (!logic.m_jeep_in_pickup)
      return;
    logic.m_jeep_in_pickup = false;
    const mov::Car& pickup = session.pickup ();
    const position_t behind =
      pickup.point (displacement (Vec3 (0.0f, 0.0f, -4.6f)));
    const meters_t ground = ground_at (surface, behind);
    const position_t at = at_height (plan (behind), ground + 0.05f * u::m);
    const direction_t heading = [&] {
      const displacement_t flat = displacement (
        Vec3 (static_cast<float> (direction_value (pickup.forward ())[0]),
              0.0f,
              static_cast<float> (direction_value (pickup.forward ())[2])));
      return flat.magnitude () > 1e-3f * u::m
               ? direction_of (flat)
               : unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    }();
    session.jeep ().place (at, heading);
    session.jeep ().set_parked (true);
  }

  void get_in (GameSession& session, Machine machine) {
    session.set_mode (Doing::driving (machine));
    steer (session, session.logic ().m_controls);
  }

  void take_over (GameSession& session, Machine machine) {
    GameLogicState& logic = session.logic ();
    if (logic.m_haul.active)
      let_go_rope (session);
    let_load_go (session);
    if (machine == Machine::jeep && logic.m_jeep_in_pickup) {
      logic.m_jeep_in_pickup = false;
      const mov::Car& pickup = session.pickup ();
      const position_t behind =
        pickup.point (displacement (Vec3 (0.0f, 0.0f, -4.6f)));
      const direction_t heading = unit_direction (normalized (
        Vec3 (static_cast<float> (direction_value (pickup.forward ())[0]),
              0.0f,
              static_cast<float> (direction_value (pickup.forward ())[2]))));
      session.jeep ().place (behind, heading);
    }
    if (const std::optional<Machine> from = driven_machine (logic.m_doing))
      drive (session.fleet (), *from, Controls {}, false);
    get_in (session, machine);
  }

  // Out of `machine` and onto the feet, where its kind says
  // (MachineKind::step_out), letting go of everything. Bailing out mid-air
  // from a helicopter or airborne machine gives a clean hop clear of it.
  void step_out (GameSession& session, Machine machine) {
    GameLogicState& logic = session.logic ();
    const MachineKind& kind = machine_kind (machine);
    const bool heli_bail =
      machine == Machine::helicopter && !session.can_step_out_of_helicopter ();
    drive (session.fleet (), machine, Controls {}, false);
    visit (session.fleet (), machine, [&] (Machine, const Drivable auto& b) {
      const position_t at =
        kind.step_out ? b.point (*kind.step_out) : session.boat_landing ();
      // Off the water's machines one steps with half their way on.
      const proportion_t keep =
        (kind.medium == Medium::water ? 0.5f : 1.0f) * proportion[one];
      velocity_t vel = moppe::velocity (velocity_value (b.velocity ()) *
                                        keep.numerical_value_in (one));
      if (heli_bail) {
        const direction_t out = unit_direction (normalized (
          cross (direction_value (b.forward ()), direction_value (b.up ()))));
        vel += moppe::velocity (direction_value (out) * 2.5f +
                                Vec3 (0.0f, 1.8f, 0.0f));
      } else if constexpr (requires { b.grounded (); }) {
        if (!b.grounded () && kind.medium == Medium::land)
          vel += moppe::velocity (Vec3 (0.0f, 2.2f, 0.0f));
      }
      session.walker ().spawn (at, b.forward (), vel);
    });
    session.set_mode (Doing::on_foot ());
    steer (session, logic.m_controls);
  }

  // The line goes on as long as it is: no slack, and none too little.
  void hook_load (GameSession& session, Machine under) {
    stow_heli_bucket (session);
    const position_t hook = session.helicopter ().point (sling_hook ());
    const position_t ring =
      session.machine_body (under).point (machine_kind (under).ring);
    const meters_t span =
      length (position_value (hook) - position_value (ring)) * u::m;
    session.logic ().m_sling = { .hooked = true,
                                 .load = under,
                                 .stretch =
                                   std::min (span - sling_line, meters_t {}),
                                 .payout =
                                   std::max (span - sling_line, meters_t {}) };
  }

  void let_load_go (GameSession& session) {
    session.logic ().m_sling.hooked = false;
  }

  void deploy_heli_bucket (GameSession& session) {
    GameLogicState& logic = session.logic ();
    if (logic.m_sling.hooked)
      return;
    logic.m_heli_bucket = true;
    logic.m_heli_bucket_dumping = false;
    const position_t hook = session.helicopter ().point (sling_hook ());
    logic.m_heli_bucket_pos = hook + quantity_cast<isq::position_vector> (
                                       displacement (Vec3 (0.0f, -6.5f, 0.0f)));
  }

  void stow_heli_bucket (GameSession& session) {
    GameLogicState& logic = session.logic ();
    logic.m_heli_bucket = false;
    logic.m_heli_bucket_dumping = false;
    logic.m_heli_bucket_scooping = false;
    logic.m_heli_bucket_fill = 0.0f * proportion[one];
    logic.m_heli_bucket_pull = force (Vec3 ());
    logic.m_heli_bucket_hang = 0.0f * u::m;
  }

  void toggle_heli_bucket_dump (GameSession& session) {
    GameLogicState& logic = session.logic ();
    if (!logic.m_heli_bucket)
      return;
    if (logic.m_heli_bucket_dumping) {
      logic.m_heli_bucket_dumping = false;
    } else if (logic.m_heli_bucket_fill > 0.03f * proportion[one]) {
      logic.m_heli_bucket_dumping = true;
    }
  }

  MachineBody GameSession::machine_body (Machine machine) const {
    return visit (m_fleet, machine, [] (Machine m, const Drivable auto& b) {
      MachineBody body;
      body.machine = m;
      body.position = b.position ();
      body.forward = b.forward ();
      body.up = b.up ();
      body.velocity = b.velocity ();
      body.mass = b.mass ();
      if constexpr (requires { b.trailer_position (); }) {
        body.towing = true;
        body.towed_position = b.trailer_position ();
        body.towed_forward = b.trailer_forward ();
        body.towed_up = b.trailer_up ();
        body.towed_mass = b.trailer_mass ();
      }
      return body;
    });
  }

  void GameSession::push_machine (Machine machine,
                                  const position_t& at,
                                  const impulse_t& impulse) {
    visit (m_fleet, machine, [&] (Machine, Drivable auto& b) {
      b.push (at, impulse);
    });
  }

  std::optional<Machine> GameSession::haul_within_reach () const {
    if (m_logic.m_doing != Doing::on_foot () || m_logic.m_haul.active)
      return std::nullopt;
    const std::optional<Machine> machine = mount_within_reach ();
    if (!machine)
      return std::nullopt;
    // The boat run up on the land is dragged back to the water by its
    // bow handle; it goes nowhere under its own power there.
    if (*machine == Machine::boat && m_fleet.boat.grounded () &&
        !m_fleet.boat.afloat ())
      return machine;
    // And the jet ski, whose pump has nothing to work on there, by the
    // eye in its stem.
    if (*machine == Machine::jet_ski && m_fleet.jet_ski.grounded () &&
        !m_fleet.jet_ski.afloat ())
      return machine;
    if (!m_logic.m_trouble[static_cast<std::size_t> (*machine)].stuck)
      return std::nullopt;
    return machine;
  }

  std::optional<Machine> GameSession::hauling () const {
    if (m_logic.m_doing != Doing::on_foot () || !m_logic.m_haul.active)
      return std::nullopt;
    return m_logic.m_haul.machine;
  }

  position_t GameSession::rope_end () const {
    const Haul& haul = m_logic.m_haul;
    return machine_body (haul.machine).point (haul.tie);
  }

  bool GameSession::stuck () const {
    const std::optional<Machine> driven = driven_machine (m_logic.m_doing);
    return driven &&
           m_logic.m_trouble[static_cast<std::size_t> (*driven)].stuck;
  }

  GameSession::GameSession (const WorldParams& world,
                            const map::SurfaceGeometry& surface)
      : m_fleet {
          .bike = mov::Vehicle (world.spawn_position (),
                                45 * u::deg,
                                surface,
                                1800 * u::N,
                                5.2f * u::kW,
                                175 * u::kg),
          // A rider of 80 kg on 15 kg of bike, putting down some 750 W
          // at most and 320 N at the tyre.
          .mountain_bike = mov::Vehicle (mountain_bike_stand (world),
                                         45 * u::deg,
                                         surface,
                                         320 * u::N,
                                         750 * u::W,
                                         95 * u::kg,
                                         mov::mountain_bike_rig),
          // A rider of 80 kg on 35 kg of bike with its hub motor,
          // pedalling with the motor's help: some 600 W at most and
          // 420 N at the tyre.
          .long_john = mov::Vehicle (long_john_stand (world),
                                     45 * u::deg,
                                     surface,
                                     420 * u::N,
                                     600 * u::W,
                                     115 * u::kg,
                                     mov::long_john_rig),
          .jeep = mov::Car (surface, mov::jeep_rig),
          .helicopter = mov::Helicopter (surface),
          .tractor = mov::Tractor (surface),
          .caddy = mov::Car (surface, mov::caddy_rig),
          .boat = mov::Boat (surface),
          .jet_ski = mov::JetSki (surface),
          .snowmobile = mov::Car (surface, mov::snowmobile_rig),
          .fire_truck = mov::Car (surface, mov::fire_truck_rig),
          .pickup = mov::Car (surface, mov::pickup_rig),
          .harvester = mov::Car (surface, mov::harvester_rig),
          .rally_car = mov::Car (surface, mov::rally_car_rig),
        },
        m_glider (surface), m_parachute (surface),
        m_camera (18 * u::deg, 6.5f * u::m) {}

  position_t GameSession::subject_position () const {
    switch (m_logic.m_doing.way) {
    case Doing::Way::foot:
      return m_walker.position ();
    case Doing::Way::glider:
      return m_glider.position ();
    case Doing::Way::pogo:
      return m_pogo.position ();
    case Doing::Way::parachute:
      return m_parachute.position ();
    case Doing::Way::passenger:
    case Doing::Way::bus:
      return m_logic.m_seat_position;
    case Doing::Way::driving:
      return visit (
        m_fleet, m_logic.m_doing.machine, [] (Machine, const Drivable auto& b) {
          return b.position ();
        });
    }
    std::unreachable ();
  }

  direction_t GameSession::subject_heading () const {
    switch (m_logic.m_doing.way) {
    case Doing::Way::foot:
      return m_walker.heading ();
    case Doing::Way::glider:
      return unit_direction (m_glider.heading ());
    case Doing::Way::pogo:
      return m_pogo.heading ();
    case Doing::Way::parachute:
      return m_parachute.heading ();
    case Doing::Way::passenger:
    case Doing::Way::bus:
      return m_logic.m_seat_heading;
    case Doing::Way::driving:
      return visit (
        m_fleet, m_logic.m_doing.machine, [] (Machine, const Drivable auto& b) {
          return b.forward ();
        });
    }
    std::unreachable ();
  }

  kilometres_per_hour_t GameSession::subject_speed_kmh () const {
    // Metres a second times 3.6, as the speedometer has always counted.
    constexpr auto kmh = u::km / u::h;
    switch (m_logic.m_doing.way) {
    case Doing::Way::foot:
      return 0.0f * kmh;
    case Doing::Way::glider:
      return m_glider.airspeed ().numerical_value_in (u::m / u::s) * 3.6f * kmh;
    case Doing::Way::pogo: {
      const Vec3& v = velocity_value (m_pogo.velocity ());
      return std::hypot (v[0], v[2]) * 3.6f * kmh;
    }
    case Doing::Way::parachute:
      return m_parachute.airspeed ().numerical_value_in (u::m / u::s) * 3.6f *
             kmh;
    case Doing::Way::passenger:
    case Doing::Way::bus:
      return length (velocity_value (m_logic.m_seat_velocity)) * 3.6f * kmh;
    case Doing::Way::driving:
      return visit (m_fleet,
                    m_logic.m_doing.machine,
                    [kmh] (Machine, const Drivable auto& b) {
                      return length (velocity_value (b.velocity ())) * 3.6f *
                             kmh;
                    });
    }
    std::unreachable ();
  }

  bool GameSession::can_load_jeep_in_pickup () const {
    if (m_logic.m_jeep_in_pickup || m_logic.m_fire_hose)
      return false;
    if (m_logic.m_sling.hooked && (m_logic.m_sling.load == Machine::jeep ||
                                   m_logic.m_sling.load == Machine::pickup))
      return false;
    const position_t bed =
      m_fleet.pickup.point (displacement (Vec3 (0.0f, 0.36f, -1.52f)));
    const meters_t apart =
      quantity_cast<isq::displacement> (m_fleet.jeep.position () - bed)
        .magnitude ();
    if (apart > 7.5f * u::m)
      return false;

    const Doing doing = m_logic.m_doing;
    if (doing == Doing::driving (Machine::jeep) ||
        doing == Doing::driving (Machine::pickup))
      return true;
    if (doing == Doing::on_foot ()) {
      const position_t feet = m_walker.position ();
      const meters_t to_bed =
        quantity_cast<isq::displacement> (feet - bed).magnitude ();
      const meters_t to_jeep =
        quantity_cast<isq::displacement> (feet - m_fleet.jeep.position ())
          .magnitude ();
      return to_bed <= 4.5f * u::m || to_jeep <= 4.5f * u::m;
    }
    return false;
  }

  bool GameSession::can_unload_jeep_from_pickup () const {
    if (!m_logic.m_jeep_in_pickup)
      return false;
    const Doing doing = m_logic.m_doing;
    if (doing == Doing::driving (Machine::pickup)) {
      const speed_t spd =
        length (velocity_value (m_fleet.pickup.velocity ())) * (u::m / u::s);
      return spd < 6.0f * (u::m / u::s);
    }
    if (doing == Doing::on_foot ()) {
      const position_t bed =
        m_fleet.pickup.point (displacement (Vec3 (0.0f, 0.36f, -1.52f)));
      const meters_t to_bed =
        quantity_cast<isq::displacement> (m_walker.position () - bed)
          .magnitude ();
      return to_bed <= 4.5f * u::m;
    }
    return false;
  }

  std::optional<Machine> GameSession::mount_within_reach () const {
    if (m_logic.m_doing != Doing::on_foot ())
      return std::nullopt;
    const position_t feet = m_walker.position ();
    std::optional<Machine> nearest;
    square_meters_t best = 1e30f * u::m2;
    for_each_machine (m_fleet, [&] (Machine m, const Drivable auto& b) {
      if (m_logic.m_jeep_in_pickup && m == Machine::jeep)
        return;
      const MachineKind& kind = machine_kind (m);
      const meters_t reach = kind.reach;
      const square_meters_t d =
        length2 (position_value (feet) -
                 position_value (b.point (kind.reach_from))) *
        u::m2;
      if (d < reach * reach && d < best) {
        best = d;
        nearest = m;
      }
    });
    return nearest;
  }

  std::optional<Machine> GameSession::hook_within_reach () const {
    if (m_logic.m_doing != Doing::driving (Machine::helicopter) ||
        m_logic.m_sling.hooked || m_fleet.helicopter.altitude () < 2.0f * u::m)
      return std::nullopt;
    const position_t hook = m_fleet.helicopter.point (sling_hook ());
    std::optional<Machine> nearest;
    meters_t best = 1e30f * u::m;
    for (int i = 0; i < machine_count; ++i) {
      const Machine machine = static_cast<Machine> (i);
      if (machine == Machine::helicopter ||
          (m_logic.m_jeep_in_pickup && machine == Machine::jeep))
        continue;
      const position_t ring =
        machine_body (machine).point (machine_kind (machine).ring);
      const displacement_t off =
        displacement (position_value (hook) - position_value (ring));
      const Vec3& v = displacement_value (off);
      const meters_t aside = std::hypot (v[0], v[2]) * u::m;
      if (v[1] < 1.0f || aside > sling_reach ||
          length (v) > meters_value (sling_line + sling_slack))
        continue;
      if (aside < best) {
        best = aside;
        nearest = machine;
      }
    }
    return nearest;
  }

  bool GameSession::can_step_out_of_helicopter () const {
    return m_logic.m_doing == Doing::driving (Machine::helicopter) &&
           m_fleet.helicopter.altitude () < 1.2f * u::m &&
           length (velocity_value (m_fleet.helicopter.velocity ())) *
               (u::m / u::s) <
             4.0f * (u::m / u::s);
  }

  bool
  GameSession::can_deploy_glider (const map::SurfaceGeometry& terrain) const {
    if (m_logic.m_doing != Doing::driving (Machine::bike) ||
        !m_fleet.bike.airborne ())
      return false;
    const position_t position = m_fleet.bike.position ();
    const meters_t ground = ground_at (terrain, position);
    return position_value (position)[1] * u::m - ground > 3.0f * u::m;
  }

  bool GameSession::can_drop_bike () const {
    return m_logic.m_doing == Doing::gliding () && m_glider.bike_attached ();
  }

  bool GameSession::can_deploy_parachute (
    const map::SurfaceGeometry& terrain) const {
    if (m_logic.m_fire_hose)
      return false;
    if (m_logic.m_doing == Doing::on_foot ()) {
      if (m_walker.grounded () || m_walker.swimming () ||
          m_logic.m_camp.resting)
        return false;
      const position_t pos = m_walker.position ();
      const meters_t agl =
        position_value (pos)[1] * u::m - ground_at (terrain, pos);
      const speed_t vy =
        velocity_value (m_walker.velocity ())[1] * (u::m / u::s);
      return agl >= 3.0f * u::m ||
             (agl >= 2.0f * u::m && vy < -1.5f * (u::m / u::s));
    }
    if (m_logic.m_doing == Doing::pogoing ()) {
      if (m_pogo.grounded ())
        return false;
      const position_t pos = m_pogo.position ();
      const meters_t agl =
        position_value (pos)[1] * u::m - ground_at (terrain, pos);
      return agl >= 3.2f * u::m;
    }
    return false;
  }

  bool GameSession::can_mount_pogo () const {
    return m_logic.m_doing == Doing::on_foot () && !m_walker.swimming () &&
           !m_logic.m_camp.resting && !m_logic.m_haul.active;
  }

  position_t GameSession::fire_hose_reel () const {
    return m_fleet.fire_truck.point (
      displacement (Vec3 (0.46f, 1.44f, -3.23f)));
  }

  bool GameSession::can_take_fire_hose () const {
    if (m_logic.m_fire_hose)
      return false;
    const bool on_foot = m_logic.m_doing == Doing::on_foot () &&
                         !m_walker.swimming () && !m_logic.m_camp.resting &&
                         !m_logic.m_haul.active;
    const bool on_pogo = m_logic.m_doing == Doing::pogoing ();
    if (!on_foot && !on_pogo)
      return false;
    const position_t me = subject_position ();
    const position_t reel = fire_hose_reel ();
    const position_t truck = m_fleet.fire_truck.position ();
    const meters_t to_reel =
      quantity_cast<isq::displacement> (me - reel).magnitude ();
    const meters_t to_truck =
      quantity_cast<isq::displacement> (me - truck).magnitude ();
    return to_reel <= 5.2f * u::m || to_truck <= 5.6f * u::m;
  }

  void GameSession::set_mode (Doing mode) {
    const bool was_on_foot = m_logic.m_doing == Doing::on_foot ();
    const bool on_foot = mode == Doing::on_foot ();
    m_logic.m_doing = mode;
    if (mode != Doing::on_foot () && mode != Doing::pogoing ()) {
      m_logic.m_fire_hose = false;
      m_logic.m_fire_hose_spraying = false;
    }
    if (was_on_foot == on_foot)
      return;
    (was_on_foot ? m_logic.m_foot_cam : m_logic.m_ride_cam) =
      m_logic.m_cam_mode;
    m_logic.m_cam_mode = on_foot ? m_logic.m_foot_cam : m_logic.m_ride_cam;
    // Eyes open where the camera was and settle into the head, as when
    // Tab chooses them.
    if (m_logic.m_cam_mode == CAM_HELMET)
      m_logic.m_fp_eye = m_camera.position ();
  }

  void GameSession::start_on_foot () {
    if (m_logic.m_doing == Doing::driving (Machine::bike))
      step_out (*this, Machine::bike);
    m_logic.m_cam_mode = CAM_CHASE;
    m_logic.m_look_pitch = 0.0f * inclination[u::rad];
    m_logic.m_fp_eye = m_walker.eye_position ();
    m_camera.reset ();
  }

  CameraRig GameSession::camera_rig () const {
    CameraRig rig;
    switch (m_logic.m_doing.way) {
    case Doing::Way::foot:
      rig.eye =
        m_walker.eye_position () + quantity_cast<isq::position_vector> (
                                     along (m_walker.heading (), 0.12f * u::m));
      rig.ahead = m_walker.heading ();
      rig.pivot = moppe::position (position_value (m_walker.position ()) +
                                   Vec3 (0, 1.35f, 0));
      rig.velocity = m_walker.velocity ();
      rig.distance = 3.8f * u::m;
      rig.nearest = 0.9f * u::m;
      rig.elevation = 10.0f * u::deg;
      break;
    case Doing::Way::glider:
      rig.eye = moppe::position (position_value (m_glider.position ()) -
                                 Vec3 (0, 0.75f, 0));
      rig.ahead = unit_direction (m_glider.heading ());
      rig.pivot = m_glider.position ();
      rig.velocity = m_glider.velocity ();
      break;
    case Doing::Way::pogo:
      rig.eye = m_pogo.eye_position ();
      rig.ahead = m_pogo.heading ();
      rig.pivot = moppe::position (position_value (m_pogo.position ()) +
                                   Vec3 (0, 1.65f, 0));
      rig.velocity = m_pogo.velocity ();
      rig.distance = 4.9f * u::m;
      rig.nearest = 1.6f * u::m;
      rig.elevation = 14.0f * u::deg;
      break;
    case Doing::Way::parachute:
      rig.eye = moppe::position (position_value (m_parachute.position ()) +
                                 Vec3 (0, 1.55f, 0));
      rig.ahead = m_parachute.heading ();
      rig.pivot = moppe::position (position_value (m_parachute.position ()) +
                                   Vec3 (0, 2.3f, 0));
      rig.velocity = m_parachute.velocity ();
      rig.distance = 8.2f * u::m;
      rig.nearest = 3.2f * u::m;
      rig.elevation = 14.0f * u::deg;
      break;
    case Doing::Way::passenger: {
      // From the seat, or from behind as the machine's driver is seen.
      const SeatView& view = machine_kind (m_logic.m_doing.machine).view;
      const Vec3& seat = position_value (m_logic.m_seat_position);
      rig.eye =
        moppe::position (seat + direction_value (m_logic.m_seat_up) * 0.78f +
                         direction_value (m_logic.m_seat_heading) * 0.08f);
      rig.ahead = m_logic.m_seat_heading;
      rig.pivot = moppe::position (seat + Vec3 (0, 0.5f, 0));
      rig.velocity = m_logic.m_seat_velocity;
      rig.distance = view.distance;
      rig.nearest = view.nearest;
      rig.elevation = view.elevation;
      break;
    }
    case Doing::Way::bus: {
      // From the front seat, a sitter's head over it, looking out
      // through the windscreen; or from well behind and above the bus.
      const Vec3& seat = position_value (m_logic.m_seat_position);
      const Vec3& up = direction_value (m_logic.m_seat_up);
      rig.eye = moppe::position (
        seat + up * 0.8f + direction_value (m_logic.m_seat_heading) * 0.1f);
      rig.ahead = m_logic.m_seat_heading;
      rig.pivot = moppe::position (seat + up * 1.3f);
      rig.velocity = m_logic.m_seat_velocity;
      rig.distance = 15.0f * u::m;
      rig.nearest = 7.0f * u::m;
      rig.elevation = 14.0f * u::deg;
      break;
    }
    case Doing::Way::driving: {
      const Machine machine = m_logic.m_doing.machine;
      const SeatView& view = machine_kind (machine).view;
      const Vec3& eye = displacement_value (view.eye);
      visit (m_fleet, machine, [&] (Machine, const Drivable auto& b) {
        rig.eye = moppe::position (position_value (seat_of (b)) +
                                   direction_value (b.up ()) * eye[1] +
                                   direction_value (b.forward ()) * eye[2]);
        rig.ahead = b.forward ();
        rig.pivot =
          moppe::position (position_value (b.position ()) +
                           Vec3 (0, meters_value (view.pivot_height), 0));
        rig.velocity = b.velocity ();
      });
      rig.distance = view.distance;
      rig.nearest = view.nearest;
      rig.elevation = view.elevation;
      if (machine != Machine::helicopter)
        break;
      // Behind the way it heads, level, whatever its nose is doing.
      Vec3 ahead = direction_value (rig.ahead);
      ahead[1] = 0.0f;
      rig.ahead = unit_direction (length2 (ahead) > 1e-6f ? normalized (ahead)
                                                          : Vec3 (0, 0, 1));
      // Further off and lower, to see what hangs under it too.
      if (m_logic.m_sling.hooked) {
        rig.pivot = moppe::position (
          position_value (rig.pivot) * 0.65f +
          position_value (machine_body (m_logic.m_sling.load).position) *
            0.35f);
        rig.distance = 24.0f * u::m;
        rig.nearest = 8.0f * u::m;
        rig.elevation = 14.0f * u::deg;
      } else if (m_logic.m_heli_bucket) {
        rig.pivot =
          moppe::position (position_value (rig.pivot) * 0.68f +
                           position_value (m_logic.m_heli_bucket_pos) * 0.32f);
        rig.distance = 22.0f * u::m;
        rig.nearest = 8.0f * u::m;
        rig.elevation = 16.0f * u::deg;
      }
      break;
    }
    }
    return rig;
  }

  void GameSession::follow_camera (const map::SurfaceGeometry& surface,
                                   seconds_t dt) {
    const CameraRig rig = camera_rig ();
    if (m_logic.m_cam_mode == CAM_HELMET) {
      // Ride inside the head, keeping gaze pitch steadier than chassis bounce
      // (vestibulo-ocular reflex) while keeping heading turns crisp.
      direction_t gaze = rig.ahead;
      if (m_logic.m_doing.way == Doing::Way::driving &&
          m_logic.m_doing.machine != Machine::helicopter) {
        const plan_displacement_t flat =
          plan_displacement (direction_value (rig.ahead)[0] * u::m,
                             direction_value (rig.ahead)[2] * u::m);
        const meters_t flat_len = hypot (flat);
        if (flat_len > 0.01f * u::m) {
          // Attenuate fast chassis pitch chatter while still tilting cleanly
          // on steep hills and wheelies.
          gaze = unit_direction (Vec3 (
            meters_value (x_of (flat) / flat_len.numerical_value_in (u::m)),
            direction_value (rig.ahead)[1] * 0.45f,
            meters_value (z_of (flat) / flat_len.numerical_value_in (u::m))));
        }
      }
      const direction_t up = unit_direction (Vec3 (0, 1, 0));
      Vec3 look = Quaternion::rotate (
        direction_value (gaze), direction_value (up), -m_logic.m_look_yaw);
      Vec3 right = cross (look, direction_value (up));
      if (length2 (right) > 1e-6f) {
        normalize (right);
        look =
          Quaternion::rotate (look, right, radians_t (m_logic.m_look_pitch));
      }
      Vec3& eye = position_value (m_logic.m_fp_eye);
      // Carry the eye with the machine's travel so speed does not drag it
      // behind the rider's head; absorb vertical suspension chatter more
      // softly than horizontal motion.
      if (m_logic.m_doing.way == Doing::Way::driving) {
        eye += velocity_value (rig.velocity) *
               static_cast<float> (dt.numerical_value_in (u::s));
        const blend_weight_t horiz = smoothing_alpha (30.0f / u::s, dt);
        const blend_weight_t vert = smoothing_alpha (10.0f / u::s, dt);
        const displacement_t delta = rig.eye - m_logic.m_fp_eye;
        eye[0] +=
          displacement_value (delta)[0] * horiz.numerical_value_in (one);
        eye[1] += displacement_value (delta)[1] * vert.numerical_value_in (one);
        eye[2] +=
          displacement_value (delta)[2] * horiz.numerical_value_in (one);
      } else {
        eye += (position_value (rig.eye) - eye) *
               smoothing_alpha (25.0f / u::s, dt).numerical_value_in (one);
      }
      m_camera.place (m_logic.m_fp_eye, moppe::position (eye + look * 10.0f));
      return;
    }
    // Looking up swings the camera down behind the subject, below its
    // level and in close over the ground; looking down lifts it nearly
    // overhead. The look is held to what the camera can show, so turning
    // back answers at once.
    const radians_t base = rig.elevation.numerical_value_in (u::rad) * u::rad;
    const radians_t raised = std::clamp (
      radians_t (base - m_logic.m_look_pitch), -0.75f * u::rad, 1.35f * u::rad);
    m_logic.m_look_pitch = inclination_t (base - raised);
    // Behind the subject, or before it facing back.
    const float flip = m_logic.m_cam_mode == CAM_FRONT ? -1.0f : 1.0f;
    m_camera.frame (rig.elevation, rig.distance, rig.nearest);
    m_camera.aim (m_logic.m_look_yaw, raised - base);
    m_camera.update (rig.pivot,
                     unit_direction (direction_value (rig.ahead) * flip),
                     rig.velocity,
                     dt);
    m_camera.limit (surface, dt);
    const Vec3& pivot = position_value (rig.pivot);
    const Vec2& period = plan_value (m_room_period);
    for (ChaseCamera::Room room : m_rooms) {
      position_value (room.centre)[0] += terrain::whole_periods (
        pivot[0] - position_value (room.centre)[0], period.x ());
      position_value (room.centre)[2] += terrain::whole_periods (
        pivot[2] - position_value (room.centre)[2], period.z ());
      m_camera.confine (room);
    }
  }

  void GameSession::settle_camera (const map::SurfaceGeometry& surface) {
    m_logic.m_fp_eye = camera_rig ().eye;
    m_camera.reset ();
    follow_camera (surface, 0 * u::s);
  }

  void GameSession::clear_controls () {
    steer (*this, Controls {});
  }

  GameSession::State GameSession::state () const {
    State state { .logic = m_logic,
                  .glider = m_glider.state (),
                  .pogo = m_pogo.state (),
                  .parachute = m_parachute.state (),
                  .walker = m_walker.state (),
                  .camera = m_camera.state (),
                  .stars = m_stars.state (),
                  .dust = m_dust.state (),
                  .animals = m_animals.state (),
                  .hens = m_hens.state () };
    for_each_machine_across (
      [] (Machine, const auto& body, auto& kept) { kept = body.state (); },
      m_fleet,
      state.fleet);
    return state;
  }

  void GameSession::restore (const State& state) {
    m_logic = state.logic;
    for_each_machine_across (
      [] (Machine, auto& body, const auto& kept) { body.restore (kept); },
      m_fleet,
      state.fleet);
    m_glider.restore (state.glider);
    m_pogo.restore (state.pogo);
    m_parachute.restore (state.parachute);
    m_walker.restore (state.walker);
    m_camera.restore (state.camera);
    m_stars.restore (state.stars);
    m_dust.restore (state.dust);
    m_animals.restore (state.animals);
    m_hens.restore (state.hens);
  }

  namespace {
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
                 if (sheet <= ground_at (surface, where) ||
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
          meters_value (ground_at (surface, under)) + 0.1f;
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
          meters_value (ground_at (surface, under)) + 0.1f;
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

  GameSessionAdvanceResult
  advance_game_session (const WorldParams& world,
                        const map::SurfaceGeometry& surface,
                        GameSession& session,
                        const InputFrame& input,
                        seconds_t dt,
                        const mov::TrunkField* trunks,
                        const GroundCover& ground,
                        terrain::WaterView water,
                        std::span<const MachineBody> strangers,
                        const Surroundings* around) {
    if (around) {
      // What the walker does by hand takes from the input what it uses
      // before the bodies move, and the animals mind where they went.
      InputFrame rest = input;
      press_buttons (session, surface, around, rest);
      if (around->bus)
        ride_bus (session, *around->bus);
      tend_by_hand (session, *around, rest, dt);
      const GameSessionAdvanceResult result = advance_game_session (
        world, surface, session, rest, dt, trunks, ground, water, strangers);
      tend_animals (session, *around, dt);
      return result;
    }
    const seconds_t elapsed = dt;
    GameLogicState& logic = session.logic ();
    // Rivers and lakes hold back what goes through them as the sea does,
    // except high alpine lakes locked under solid ice.
    const auto water_at = [&] (const position_t& at) {
      if (mov::on_frozen_ice (surface, at))
        return world.water_level;
      return water_surface_at (
        world, surface, water, at, seconds_into_play (logic.m_total_time));
    };
    session.bike ().set_water_level (water_at (session.bike ().position ()));
    session.bike ().set_trunks (trunks);
    mov::Vehicle& mountain_bike = session.mountain_bike ();
    mountain_bike.set_water_level (water_at (mountain_bike.position ()));
    mountain_bike.set_trunks (trunks);
    mov::Vehicle& long_john = session.long_john ();
    long_john.set_water_level (water_at (long_john.position ()));
    long_john.set_trunks (trunks);

    // Where one would step out of the boat, or off the jet ski: over
    // whichever side, or the bow, has the shallowest water.
    if (logic.m_doing == Doing::driving (Machine::boat) ||
        logic.m_doing == Doing::driving (Machine::jet_ski)) {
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
        const meters_t depth = water_at (at) - ground;
        if (depth < shallowest) {
          shallowest = depth;
          position_value (at)[1] = meters_value (ground) + 0.1f;
          best = at;
        }
      }
      session.set_boat_landing (best);
    }

    apply_input_frame (session, surface, input);
    tend_haul (session, dt);
    tend_sling (session, dt);
    // What is on the rope rolls free after the walker, and what hangs on
    // the helicopter's line after it.
    const auto hauled = [&] (Machine machine) {
      return session.hauling () == machine ||
             (logic.m_sling.hooked && logic.m_sling.load == machine);
    };
    // Only a ridden bike moves under its own physics; one left standing is
    // parked until someone mounts it again.
    session.bike ().set_parked (
      logic.m_doing != Doing::driving (Machine::bike) &&
      !session.can_drop_bike () && !hauled (Machine::bike));

    if (flies_bike (session)) {
      if (fly_bike (session, dt)) {
        session.glider ().land ();
        finish_glide (session);
      }
    } else {
      if (!session.can_drop_bike ())
        session.bike ().update (dt);
      if (logic.m_doing == Doing::gliding ()) {
        if (session.glider ().update (dt))
          finish_glide (session);
      }
    }
    // The mountainbike stands where it was left too.
    mountain_bike.set_parked (logic.m_doing !=
                                Doing::driving (Machine::mountain_bike) &&
                              !hauled (Machine::mountain_bike));
    mountain_bike.update (dt);
    long_john.set_parked (logic.m_doing !=
                            Doing::driving (Machine::long_john) &&
                          !hauled (Machine::long_john));
    long_john.update (dt);
    if (logic.m_doing == Doing::on_foot ())
      session.walker ().update (dt,
                                surface,
                                world,
                                trunks,
                                water,
                                seconds_into_play (logic.m_total_time),
                                logic.m_controls.lift);
    if (logic.m_doing == Doing::pogoing ()) {
      mov::Pogo& pogo = session.pogo ();
      pogo.update (dt, surface, trunks);
      const Vec3& pv = velocity_value (pogo.velocity ());
      logic.m_odometer +=
        std::hypot (pv[0], pv[2]) * seconds_value (elapsed) * u::m;
      const meters_t tip_water = water_at (pogo.position ());
      const meters_t tip_depth =
        tip_water - position_value (pogo.position ())[1] * u::m;
      if (tip_depth > 1.35f * u::m) {
        // Deep water: stow the pogo stick and swim.
        dismount_pogo (session);
      } else if (pogo.just_bounced () || pogo.just_landed ()) {
        const bool wet = tip_depth > 0.02f * u::m;
        const speed_t energy =
          pogo.just_bounced () ? pogo.last_launch () : pogo.impact_speed ();
        const scale_factor_t vigour =
          std::clamp (speed_value (energy) / 14.0f, 0.25f, 1.5f) *
          scale_factor[one];
        Dust::Style burst;
        burst.size = (0.24f + 0.16f * vigour.numerical_value_in (one)) * u::m;
        burst.lifetime = 0.75f * u::s;
        burst.downward_acceleration =
          5.0f * isq::acceleration[u::m / pow<2> (u::s)];
        burst.spread = (1.1f + 0.5f * vigour.numerical_value_in (one)) * one;
        burst.flake = wet;
        const int count = std::max (
          2,
          static_cast<int> (std::round (
            (wet ? 8.0f : 6.0f * ground.dust.numerical_value_in (one)) *
            vigour.numerical_value_in (one))));
        session.dust ().emit (
          moppe::position (position_value (pogo.position ()) +
                           Vec3 (0, 0.08f, 0)),
          velocity (velocity_value (pogo.velocity ()) * 0.15f +
                    Vec3 (0, 1.4f + 1.8f * vigour.numerical_value_in (one), 0)),
          count,
          wet ? DisplayColor (0.85f, 0.92f, 1.0f) : ground.dust_color,
          burst);
        if (pogo.just_landed () &&
            pogo.impact_speed () > 11.0f * (u::m / u::s)) {
          logic.m_shake = std::max (
            logic.m_shake,
            std::min (0.20f, 0.012f * speed_value (pogo.impact_speed ())) *
              u::deg);
          logic.m_shake_time = 0.0f * u::s;
        }
      }
    }
    if (logic.m_doing == Doing::parachuting ()) {
      mov::Parachute& chute = session.parachute ();
      const meters_t wlevel = water_at (chute.position ());
      if (chute.update (dt, wlevel))
        finish_parachute (session);
      else
        logic.m_odometer += length (velocity_value (chute.velocity ())) *
                            seconds_value (elapsed) * u::m;
    }
    // The jeep stands braked wherever its driver left it, unless tucked into
    // the pickup's cargo bed where it rides rigidly along with the truck.
    mov::Car& jeep = session.jeep ();
    if (!logic.m_jeep_in_pickup) {
      jeep.set_trunks (trunks);
      jeep.set_parked (logic.m_doing != Doing::driving (Machine::jeep) &&
                       !hauled (Machine::jeep));
      jeep.update (dt, water_at (jeep.position ()));
    }
    // The helicopter's rotor runs down once its pilot has stepped out.
    mov::Helicopter& heli = session.helicopter ();
    heli.set_trunks (trunks);
    heli.set_parked (logic.m_doing != Doing::driving (Machine::helicopter));
    heli.update (dt, water_at (heli.position ()));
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
          const bool wet = under_y * u::m < water_at (under) + 0.3f * u::m;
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
    tractor.update (dt, water_at (tractor.position ()));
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
                    direction_value (tractor.up ()) * (1.2f + 2.0f * throttle)),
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
    caddy.update (dt, water_at (caddy.position ()));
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
      const speed_t slide = std::fabs (dot (velocity_value (caddy.velocity ()),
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
    sled.update (dt, water_at (sled.position ()), ground.snow);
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
      const speed_t slide = std::fabs (dot (velocity_value (truck.velocity ()),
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
    truck.update (dt, water_at (truck.position ()));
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
      const speed_t slide = std::fabs (dot (velocity_value (pickup.velocity ()),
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
    pickup.update (dt, water_at (pickup.position ()));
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
    harvester.update (dt, water_at (harvester.position ()));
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
      const speed_t slide = std::fabs (dot (velocity_value (rally.velocity ()),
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
    rally.update (dt, water_at (rally.position ()));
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

    const position_t subject = session.subject_position ();
    const Vec3& vehicle_position = position_value (subject);
    // What follows is the ridden bike's: the motocross, or the pedalled
    // mountainbike, which has no engine to roost, smoke, or burn.
    mov::Vehicle& vehicle = session.ridden_bike ();
    const bool pedalled = game::pedalled (logic.m_doing);

    // A parked bike's impacts shouldn't linger until remount.
    for (mov::Vehicle* bike : { &session.bike (), &mountain_bike, &long_john })
      if (bike != &vehicle ||
          !(logic.m_doing == Doing::driving (Machine::bike) || pedalled)) {
        bike->pop_impact ();
        bike->pop_fall_drop ();
      }

    const bool in_water =
      vehicle_position[1] * u::m < water_at (subject) + 0.3f * u::m;
    const bool driving =
      logic.m_doing == Doing::driving (Machine::bike) || pedalled;
    const speed_t impact =
      driving ? vehicle.pop_impact () : 0.0f * (u::m / u::s);

    // Air steering is a visible motocross whip and a scoring mechanic. The
    // shortest signed angle between successive headings survives wraparound.
    // Returning the bike to line unwinds the live angle, but the largest
    // committed angle stays banked so a proper whip-and-recover earns credit.
    bool clean_stunt_landing = false;
    int landed_trick_quarters = 0;
    if (driving && vehicle.airtime () > 0.0f * u::s) {
      Vec3 heading = direction_value (vehicle.orientation ());
      heading[1] = 0.0f;
      if (length2 (heading) > 0.0001f)
        normalize (heading);
      else
        heading = direction_value (logic.m_jump_last_heading);

      if (logic.m_jump_airtime > 0.0f * u::s) {
        Vec3 previous = direction_value (logic.m_jump_last_heading);
        previous[1] = 0.0f;
        if (length2 (previous) > 0.0001f) {
          normalize (previous);
          const float sine = cross (previous, heading)[1];
          const float cosine =
            std::clamp (dot (previous, heading), -1.0f, 1.0f);
          logic.m_jump_spin += std::atan2 (sine, cosine) * u::rad;
          logic.m_jump_peak_spin =
            std::max (logic.m_jump_peak_spin, abs (logic.m_jump_spin));
        }
      } else {
        logic.m_jump_spin = 0.0f * u::rad;
        logic.m_jump_peak_spin = 0.0f * u::rad;
      }
      logic.m_jump_last_heading = unit_direction (heading);
      logic.m_jump_airtime = vehicle.airtime ();
      logic.m_landed_age += elapsed;
    } else {
      if (driving && logic.m_jump_airtime >= 0.75f * u::s) {
        // Degrees as the scoring has always counted them: radians times
        // 180 over pi, in that order.
        constexpr float pi = 3.14159265f;
        const degrees_t spin =
          radians_value (logic.m_jump_peak_spin) * 180.0f / pi * u::deg;
        landed_trick_quarters =
          (int)std::floor ((spin.numerical_value_in (u::deg) + 10.0f) / 90.0f);

        Vec3 horizontal_velocity = velocity_value (vehicle.velocity ());
        horizontal_velocity[1] = 0.0f;
        proportion_t alignment = 1.0f * proportion[one];
        if (length2 (horizontal_velocity) > 1.0f) {
          normalize (horizontal_velocity);
          alignment =
            std::abs (dot (horizontal_velocity,
                           direction_value (vehicle.orientation ()))) *
            proportion[one];
        }
        clean_stunt_landing =
          impact < 7.0f * (u::m / u::s) && alignment > 0.82f * proportion[one];

        const float airtime = seconds_value (logic.m_jump_airtime);
        const float air_points = 60.0f * airtime * airtime;
        const float trick_points =
          125.0f * landed_trick_quarters * landed_trick_quarters;
        const scale_factor_t landing_multiplier =
          (clean_stunt_landing ? 1.5f : 1.0f) * scale_factor[one];
        logic.m_landed_airtime = logic.m_jump_airtime;
        logic.m_landed_spin = spin;
        logic.m_landed_clean = clean_stunt_landing;
        logic.m_landed_points =
          (int)std::round ((air_points + trick_points) *
                           landing_multiplier.numerical_value_in (one));
        logic.m_score += logic.m_landed_points;
        logic.m_landed_age = 0.0f * u::s;

        // A clean stunt keeps the ride flowing: the better the whip, the more
        // jump-jet reserve comes back for the next launch.
        if (clean_stunt_landing)
          vehicle.replenish_boost (std::min (
            0.35f * proportion[one],
            (0.10f + 0.04f * landed_trick_quarters) * proportion[one]));
      }
      logic.m_jump_airtime = 0.0f * u::s;
      logic.m_jump_spin = 0.0f * u::rad;
      logic.m_jump_peak_spin = 0.0f * u::rad;
      logic.m_landed_age += elapsed;
    }

    // A wheelie scores the ground it covers on the back wheel, two points a
    // metre once it has gone five, unless it ends in a loop. Once up it
    // lasts until the front wheel comes down (for a moment more than a
    // bump's), or the bike leaves the ground for a jump.
    logic.m_wheelie_age += elapsed;
    const bool riding_up =
      logic.m_doing == Doing::driving (Machine::bike) &&
      (vehicle.wheeling () ||
       (logic.m_wheelie_m > 0.0f * u::m && !vehicle.front_down () &&
        vehicle.airtime () < 0.5f * u::s));
    if (riding_up) {
      Vec3 ground_speed = velocity_value (vehicle.velocity ());
      ground_speed[1] = 0.0f;
      logic.m_wheelie_m +=
        length (ground_speed) * seconds_value (elapsed) * u::m;
      logic.m_wheelie_gap = 0.0f * u::s;
    } else if (logic.m_wheelie_m > 0.0f * u::m) {
      logic.m_wheelie_gap += elapsed;
      if (logic.m_wheelie_gap > 0.15f * u::s ||
          logic.m_doing != Doing::driving (Machine::bike)) {
        logic.m_last_wheelie_m = logic.m_wheelie_m;
        // One looped over onto its back scores nothing.
        const bool looped = direction_value (vehicle.up ())[1] < 0.3f;
        logic.m_last_wheelie_points =
          logic.m_wheelie_m >= 5.0f * u::m && !looped
            ? (int)std::round (2.0f * meters_value (logic.m_wheelie_m))
            : 0;
        logic.m_score += logic.m_last_wheelie_points;
        logic.m_best_wheelie_m =
          std::max (logic.m_best_wheelie_m, logic.m_wheelie_m);
        logic.m_wheelie_m = 0.0f * u::m;
        logic.m_wheelie_age = 0.0f * u::s;
      }
    }
    const DisplayColor dust_color = ground.dust_color;
    const DisplayColor clod_color = ground.clod_color;
    // Loose ground gives up its dust; turf and litter hold most of theirs.
    const auto loose = [&ground] (float count) {
      return static_cast<int> (
        std::round (count * ground.dust.numerical_value_in (one)));
    };
    const DisplayColor spray_color (0.85f, 0.92f, 1.0f);
    const direction_t heading = session.subject_heading ();
    const Vec3& forward = direction_value (heading);
    const position_t rear_wheel = moppe::position (
      vehicle_position -
      forward * (logic.m_doing == Doing::driving (Machine::long_john) ? 0.95f
                 : pedalled                                           ? 0.55f
                                                                      : 0.61f) +
      Vec3 (0, -0.25f, 0));

    if (clean_stunt_landing && landed_trick_quarters > 0) {
      Dust::Style trick_flash;
      trick_flash.size = 0.22f * u::m;
      trick_flash.lifetime = 0.65f * u::s;
      trick_flash.downward_acceleration =
        5.0f * isq::acceleration[u::m / pow<2> (u::s)];
      trick_flash.spread = 1.2f * one;
      trick_flash.additive = true;
      session.dust ().emit (
        moppe::position (vehicle_position + Vec3 (0, 0.1f, 0)),
        velocity (velocity_value (vehicle.velocity ()) * 0.15f +
                  Vec3 (0, 3, 0)),
        std::min (24, 8 + landed_trick_quarters * 4),
        DisplayColor (0.25f, 0.78f, 1.0f),
        trick_flash);
    }

    // Drift kicks up dirt from the rear wheel (or spray), and so does a
    // tyre sliding under the locked rear brake, in a low fan swept out
    // sideways as the tail comes round.
    if (driving && vehicle.grounded () &&
        vehicle.drift_speed () > 6.0f * u::m / u::s) {
      const float count =
        std::min (4.0f, speed_value (vehicle.drift_speed ()) * 0.2f);
      session.dust ().emit (
        rear_wheel,
        velocity (velocity_value (vehicle.velocity ()) * 0.15f),
        in_water ? (int)count : loose (count),
        in_water ? spray_color : dust_color);
    }
    const speed_t sliding =
      length (velocity_value (vehicle.velocity ())) * (u::m / u::s);
    if (driving && vehicle.grounded () &&
        vehicle.skid () > 0.3f * proportion[one] &&
        sliding > 1.5f * (u::m / u::s)) {
      const float count =
        std::min (3.0f, speed_value (sliding) * (pedalled ? 0.25f : 0.15f)) *
        vehicle.skid ().numerical_value_in (one);
      Dust::Style spray;
      spray.size = (pedalled ? 0.22f : 0.35f) * u::m;
      spray.lifetime = 0.8f * u::s;
      spray.downward_acceleration =
        2.0f * isq::acceleration[u::m / pow<2> (u::s)];
      spray.spread = 0.8f * one;
      session.dust ().emit (
        rear_wheel,
        velocity (velocity_value (vehicle.velocity ()) * 0.4f +
                  Vec3 (0, 0.6f, 0)),
        std::max (1, in_water ? (int)std::round (count) : loose (count)),
        in_water ? spray_color : dust_color,
        spray);
    }

    // Fallen leaves fly up behind the rear wheel and flutter back down.
    if (driving && vehicle.grounded () && !in_water &&
        ground.leaves > 0.15f * proportion[one]) {
      const speed_t speed =
        length (velocity_value (vehicle.velocity ())) * (u::m / u::s);
      const int count = static_cast<int> (std::min (
        3.0f,
        ground.leaves.numerical_value_in (one) * speed_value (speed) * 0.08f));
      if (count > 0) {
        Dust::Style leaf;
        leaf.size = 0.08f * u::m;
        leaf.lifetime = 1.8f * u::s;
        leaf.downward_acceleration =
          1.6f * isq::acceleration[u::m / pow<2> (u::s)];
        leaf.spread = 1.1f * one;
        leaf.flake = true;
        const velocity_t lift = velocity (
          velocity_value (vehicle.velocity ()) * 0.25f + Vec3 (0, 2.4f, 0));
        session.dust ().emit (rear_wheel,
                              lift,
                              (count + 1) / 2,
                              DisplayColor (0.93f, 0.67f, 0.20f),
                              leaf);
        session.dust ().emit (rear_wheel,
                              lift,
                              count / 2,
                              DisplayColor (0.86f, 0.44f, 0.14f),
                              leaf);
      }
    }

    // Roost: hard throttle sprays an arc of dirt clods backward off the rear
    // knobby, heaviest when the engine wins against the ground.
    if (driving && !pedalled && vehicle.grounded () && !in_water &&
        vehicle.thrust () > 0.6f * control_signal[one]) {
      const speed_t speed =
        length (velocity_value (vehicle.velocity ())) * (u::m / u::s);
      const float slip = vehicle.thrust ().numerical_value_in (one) *
                         (1.0f - std::min (1.0f, speed_value (speed) / 30.0f));
      if (slip > 0.15f) {
        Dust::Style roost;
        roost.size = 0.16f * u::m;
        roost.flake = true;
        roost.lifetime = 0.9f * u::s;
        roost.downward_acceleration =
          12.0f * isq::acceleration[u::m / pow<2> (u::s)];
        roost.spread = 0.5f * one;
        session.dust ().emit (rear_wheel,
                              velocity (forward * (-6.0f - 14.0f * slip) +
                                        Vec3 (0, 3.5f + 3.0f * slip, 0)),
                              1 + (int)(slip * 3.0f),
                              clod_color,
                              roost);
      }
    }

    // While the jets burn: hot additive embers shot out along them, a
    // thin smoke trailing off their ends, and, close over the ground, a
    // blast of whatever the ground is made of. The nozzles swing from
    // straight down at rest to back and down under full drive.
    if (driving && vehicle.boost_level () > 0.05f * proportion[one]) {
      const proportion_t level = vehicle.boost_level ();
      const radians_t swing = quantity_cast<isq::angular_measure> (
        1.047f * u::rad * vehicle.boost_drive ());
      const direction_t jet_way = unit_direction (
        normalized (Vec3 (0, -std::cos (radians_value (swing)), 0) -
                    forward * std::sin (radians_value (swing))));
      const Vec3& jet = direction_value (jet_way);
      const position_t nozzles = moppe::position (
        vehicle_position - forward * 0.18f + Vec3 (0, -0.04f, 0));
      std::uniform_real_distribution<float> chance (0.0f, 1.0f);
      const auto happens = [&] (per_second_t rate) {
        const probability_t odds (rate * elapsed);
        return chance (logic.m_fx_rng) * probability[one] < odds;
      };
      if (happens (per_second_t (90.0f * level / u::s))) {
        Dust::Style ember;
        ember.size = 0.12f * u::m;
        ember.lifetime = 0.40f * u::s;
        ember.downward_acceleration =
          6.0f * isq::acceleration[u::m / pow<2> (u::s)];
        ember.spread = 0.35f * one;
        ember.additive = true;
        session.dust ().emit (
          moppe::position (position_value (nozzles) + jet * 0.4f),
          velocity (velocity_value (vehicle.velocity ()) * 0.6f + jet * 16.0f),
          2,
          chance (logic.m_fx_rng) < 0.5f ? DisplayColor (1.0f, 0.62f, 0.20f)
                                         : DisplayColor (1.0f, 0.86f, 0.50f),
          ember);
      }
      if (happens (per_second_t (22.0f * level / u::s))) {
        Dust::Style smoke;
        smoke.size = 0.55f * u::m;
        smoke.lifetime = 1.1f * u::s;
        smoke.downward_acceleration =
          -1.5f * isq::acceleration[u::m / pow<2> (u::s)];
        smoke.spread = 0.45f * one;
        session.dust ().emit (
          moppe::position (position_value (nozzles) +
                           jet *
                             (2.0f + 2.5f * level.numerical_value_in (one))),
          velocity (velocity_value (vehicle.velocity ()) * 0.3f + jet * 3.0f),
          1,
          DisplayColor (0.62f, 0.60f, 0.58f),
          smoke);
      }
      if (vehicle.grounded () && jet[1] < -0.5f &&
          happens (per_second_t (40.0f * level / u::s))) {
        Dust::Style blast;
        blast.size = 0.30f * u::m;
        blast.lifetime = 0.9f * u::s;
        blast.downward_acceleration =
          3.0f * isq::acceleration[u::m / pow<2> (u::s)];
        blast.spread = 1.4f * one;
        const radians_t around = 6.2831853f * chance (logic.m_fx_rng) * u::rad;
        const direction_t out =
          unit_direction (Vec3 (std::cos (radians_value (around)),
                                0,
                                std::sin (radians_value (around))));
        session.dust ().emit (
          moppe::position (position_value (nozzles) + Vec3 (0, -0.4f, 0)),
          velocity (direction_value (out) * 7.0f + Vec3 (0, 1.5f, 0)),
          in_water ? 3 : std::max (1, loose (3.0f)),
          in_water ? spray_color : dust_color);
      }
    }

    // Exhaust smoke: faint gray puffs rise off the muffler while the
    // throttle is open.
    if (driving && !pedalled &&
        abs (vehicle.thrust ()) > 0.3f * control_signal[one]) {
      std::uniform_real_distribution<float> chance (0.0f, 1.0f);
      const probability_t puff (14.0f / u::s * elapsed);
      if (chance (logic.m_fx_rng) * probability[one] < puff) {
        Dust::Style smoke;
        smoke.size = 0.35f * u::m;
        smoke.lifetime = 0.8f * u::s;
        smoke.downward_acceleration =
          -2.5f * isq::acceleration[u::m / pow<2> (u::s)];
        smoke.spread = 0.25f * one;
        session.dust ().emit (
          moppe::position (vehicle_position - forward * 1.2f +
                           Vec3 (0, -0.4f, 0)),
          velocity (velocity_value (vehicle.velocity ()) * 0.25f),
          1,
          DisplayColor (0.45f, 0.45f, 0.48f),
          smoke);
      }
    }

    // Wading fast throws up a bow wave.
    if (driving && in_water &&
        length (velocity_value (vehicle.velocity ())) * (u::m / u::s) >
          15.0f * (u::m / u::s))
      session.dust ().emit (
        moppe::position (vehicle_position + Vec3 (0, -0.2f, 0)),
        velocity (velocity_value (vehicle.velocity ()) * 0.3f),
        3,
        spray_color);

    // Hard landings shake the camera and burst dirt outward: a low pancake of
    // dust plus a ring of ballistic clods.
    if (impact > 8.0f * (u::m / u::s)) {
      logic.m_shake = std::min (0.28f, 0.010f * speed_value (impact)) * u::deg;
      logic.m_shake_time = 0.0f * u::s;
      session.dust ().emit (
        moppe::position (vehicle_position + Vec3 (0, -0.25f, 0)),
        velocity (velocity_value (vehicle.velocity ()) * 0.2f),
        in_water ? 12 : loose (12.0f),
        in_water ? spray_color : dust_color);
      if (!in_water) {
        Dust::Style burst;
        burst.size = 0.2f * u::m;
        burst.flake = true;
        burst.lifetime = 1.1f * u::s;
        burst.downward_acceleration =
          10.0f * isq::acceleration[u::m / pow<2> (u::s)];
        burst.spread = 1.4f * one;
        session.dust ().emit (
          moppe::position (vehicle_position + Vec3 (0, -0.2f, 0)),
          velocity (velocity_value (vehicle.velocity ()) * 0.15f +
                    Vec3 (0, 2.0f + 0.15f * speed_value (impact), 0)),
          (int)std::min (10.0f, speed_value (impact) * 0.5f),
          clod_color,
          burst);
      }
    }

    GameSessionAdvanceResult result;
    // Crashes hurt; health trickles back slowly. Falls from above a hundred
    // metres are simply fatal -- house rule.
    if (impact > 9.0f * (u::m / u::s))
      logic.m_health -= (speed_value (impact) - 9.0f) * 4.5f * health[one];
    if (driving && vehicle.pop_fall_drop () > 100.0f * u::m)
      logic.m_health = 0.0f * health[one];
    logic.m_health =
      std::min (100.0f * health[one],
                logic.m_health + 1.5f * seconds_value (elapsed) * health[one]);
    if (logic.m_health <= 0.0f * health[one]) {
      session.dust ().emit (subject,
                            velocity (Vec3 (0, 6, 0)),
                            40,
                            DisplayColor (1.0f, 0.5f, 0.1f));
      --logic.m_lives;
      if (logic.m_lives <= 0) {
        logic.m_game_over = true;
      } else {
        // Halfway through the hearts, the game offers its sympathies out
        // loud. The app realizes this platform effect after the advance.
        result.say_ouchies = logic.m_lives == 5;

        // Respawn where you crashed, upright on the ground.
        const meters_t ground = ground_at (surface, subject);
        vehicle.reset (Vec3 (vehicle_position[0],
                             meters_value (ground) + (pedalled ? 0.5f : 1.2f),
                             vehicle_position[2]));
        logic.m_health = 100.0f * health[one];
        logic.m_shake = 1.0f * u::deg;
        logic.m_shake_time = 0.0f * u::s;
      }
    }

    // Star pickups sparkle gold and top up the boost reserve.
    {
      const int picked =
        session.stars ().update (subject, logic.m_total_time, elapsed);
      if (picked > 0) {
        Dust::Style sparkle;
        sparkle.size = 0.38f * u::m;
        sparkle.lifetime = 0.85f * u::s;
        sparkle.downward_acceleration =
          -1.5f * isq::acceleration[u::m / pow<2> (u::s)];
        sparkle.spread = 1.7f * one;
        sparkle.additive = true;
        session.dust ().emit (session.stars ().last_pos (),
                              velocity (Vec3 (0, 4, 0)),
                              32,
                              DisplayColor (1.0f, 0.72f, 0.12f),
                              sparkle);
        Dust::Style flash;
        flash.size = 0.9f * u::m;
        flash.lifetime = 0.35f * u::s;
        flash.spread = 0.25f * one;
        flash.additive = true;
        session.dust ().emit (session.stars ().last_pos (),
                              velocity (Vec3 ()),
                              5,
                              DisplayColor (1.0f, 0.95f, 0.55f),
                              flash);
        if (logic.m_doing != Doing::gliding ())
          vehicle.replenish_boost (0.25f * picked * proportion[one]);
      }
    }

    if (driving)
      logic.m_odometer += length (velocity_value (vehicle.velocity ())) *
                          seconds_value (elapsed) * u::m;

    disturb_snow (session, ground.snow);
    session.dust ().update (dt);
    logic.m_shake_time += elapsed;
    logic.m_shake = degrees_t (logic.m_shake * decay (7.0f / u::s, elapsed));

    settle_look (logic,
                 length (velocity_value (session.camera_rig ().velocity)) *
                   (u::m / u::s),
                 elapsed);
    session.follow_camera (surface, dt);

    // Speed widens the field of view a touch.
    const kilometres_per_hour_t kmh = logic.m_doing != Doing::on_foot ()
                                        ? session.subject_speed_kmh ()
                                        : 0.0f * (u::km / u::h);
    const blend_weight_t fov_target =
      std::min (
        1.0f,
        std::max (0.0f,
                  (kmh.numerical_value_in (u::km / u::h) - 70.0f) / 180.0f)) *
      blend_weight[one];
    logic.m_fov_k +=
      (fov_target - logic.m_fov_k) *
      smoothing_alpha (5.0f / u::s, elapsed).numerical_value_in (one);

    return result;
  }
}
