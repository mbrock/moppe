#include <moppe/game/affordances.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/crane_truck.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/game_session_internal.hh>
#include <moppe/game/irrigation_play.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/lunar_realm.hh>
#include <moppe/game/market_ride.hh>
#include <moppe/game/snow.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/water_trailer.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/roads.hh>

#include <algorithm>
#include <cmath>
#include <utility>

namespace moppe::game {
  namespace {
    // The bike under the wing flies: the fleet solver moves it, wheels and
    // all, with the wing's pull on it, and the wing rides where the bike
    // takes it.
    bool flies_bike (const GameSession& session) {
      return session.can_drop_bike ();
    }

    position_t wing_over_bike (const mov::Vehicle& bike) {
      return bike.point (
        displacement (meters_t {}, mov::Glider::bike_hang, meters_t {}));
    }

    void hang_bike (GameSession& session, seconds_t dt) {
      mov::Vehicle& bike = session.bike ();
      mov::Glider& glider = session.glider ();
      const acceleration_t pull =
        glider.fly (dt, wing_over_bike (bike), bike.velocity ());
      // The wing crabs into the wind; the wheels should meet the ground
      // the way they are going over it.
      velocity_t track = bike.velocity ();
      Vec3& level = velocity_value (track);
      level[1] = 0.0f;
      const direction_t ahead = length2 (level) > 4.0f
                                  ? unit_direction (normalized (level))
                                  : glider.heading ();
      bike.hang ({ pull, ahead, glider.up () });
    }

    void finish_glide (GameSession& session) {
      GameLogicState& logic = session.logic ();
      if (session.glider ().bike_attached ()) {
        // The bike rides on with everything the glide gave it.
        session.glider ().drop_bike ();
        session.set_mode (Doing::driving (Machine::bike));
        Controls k = logic.m_controls;
        k.boost = 0.0f * proportion[one];
        session_detail::steer (session, k);
        return;
      }

      // The pilot's feet swing down out of the harness and run the
      // landing out.
      const mov::Glider& glider = session.glider ();
      const meters_t drop =
        (mov::Glider::pilot_clearance - .1f * u::m) *
        logic.m_customization.avatar.scale ().numerical_value_in (one);
      const position_t feet =
        glider.position () -
        as_move (displacement (meters_t {}, drop, meters_t {}));
      session.walker ().spawn (feet, glider.heading (), glider.velocity ());
      session.set_mode (Doing::on_foot ());
      Controls k = logic.m_controls;
      k.boost = 0.0f * proportion[one];
      session_detail::steer (session, k);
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
                        const InputFrame& input) {
      const auto turn = input.turn;
      const auto drive = input.drive;
      const RoadHelp none { turn, drive };
      const Doing mode = session.logic ().m_doing;
      const std::optional<Machine> driven = driven_machine (mode);
      const bool bike =
        mode == Doing::driving (Machine::bike) || pedalled (mode);
      const terrain::RoadSurface* roads = mov::attached_roads (terrain);
      if (!roads || !driven || machine_kind (*driven).medium != Medium::land ||
          *driven == Machine::snowmobile)
        return none;
      if (bike && !session.ridden_bike ().grounded ())
        return none;
      const auto here = plan (session.subject_position ());
      const auto road = roads->nearest (here);
      // Look through the bend before committing the rear tyres to power.
      // Compare successive chords so lateral error does not look like a turn.
      if (road.benched && *driven == Machine::rally_car && drive > 0.f &&
          turn == control_signal_t {} && !input.run && !input.use_held &&
          input.boost == proportion_t {}) {
        const auto f = plan (direction_value (session.subject_heading ()));
        if (dot (f, plan_value (road.direction)) < .65f)
          return none;
        const auto aim = roads->downhill_aim (here, road, 6);
        if (!aim)
          return none;
        auto pace = 24.f * u::m / u::s;
        auto previous = *aim;
        auto tangent = road.direction;
        for (std::size_t k : { 12, 18, 24, 30 }) {
          const auto next = roads->downhill_aim (here, road, k);
          if (!next)
            break;
          const auto along_track = direction_of (*next - previous);
          const auto alignment =
            dot (plan_value (tangent), plan_value (along_track));
          if (alignment < .985f)
            pace = std::min (pace, (k <= 18 ? 15.f : 19.f) * u::m / u::s);
          previous = *next;
          tangent = along_track;
        }
        const auto speed = session.subject_speed_kmh ().in (u::m / u::s);
        const auto cross = f.x () * z_of (*aim) - f.z () * x_of (*aim);
        const auto steer =
          std::clamp (1.35f * float (cross / hypot (*aim)), -.8f, .8f);
        const auto gas =
          std::clamp (.28f * speed_value (pace - speed), -.75f, .82f);
        return { steer * control_signal[one],
                 std::min (drive, gas * control_signal[one]) };
      }
      // Like a cart road, the racing line can be ridden hands off.
      // Ease toward the design speed. Let go on a crossing, uphill,
      // in flight, or the moment the rider takes the bars or boosts.
      if (road.benched && *driven == Machine::bike &&
          turn == control_signal_t {} && !input.run && !input.lean_back &&
          input.boost == proportion_t {}) {
        const auto& rider = session.ridden_bike ();
        const auto f = direction_value (rider.forward ());
        const auto v = velocity_value (rider.velocity ());
        // Keep tracking the exit through braking, until walking pace.
        if (dot (plan (f), plan_value (road.direction)) < .8f ||
            (drive <= 0.f && dot (v, f) < 1.f))
          return none;
        if (const auto aim = roads->downhill_aim (here, road)) {
          const auto cross = f[0] * z_of (*aim) - f[2] * x_of (*aim);
          const auto speed = length (v) * u::m / u::s;
          const auto excess = speed - 17.f * u::m / u::s;
          const auto limit =
            std::clamp (-.36f * speed_value (excess), -1.f, 1.f);
          return { std::clamp (meters_value (cross) * .17f, -1.f, 1.f) *
                     control_signal[one],
                   drive > 0.f ? std::min (drive, limit * control_signal[one])
                               : drive };
        }
      }
      if (drive < 0.f || !road.found || road.kind != terrain::Road::Kind::Road)
        return none;
      const auto horizontal =
        plan (direction_value (session.subject_heading ()));
      if (length2 (horizontal) < 1e-6f)
        return none;
      const plan_direction_t ahead =
        plan_unit_direction (normalized (horizontal));
      const auto right = spatial::right_of (ahead);
      const auto relative_angle = [&] (const auto& to) {
        return std::atan2 (dot (plan_value (to), plan_value (right)),
                           dot (plan_value (to), plan_value (ahead))) *
               u::rad;
      };
      // The sampled tangent can point either way along the road. Its
      // signed offset always uses the original direction.
      const auto onward = [] (const terrain::RoadSample& lane,
                              const plan_direction_t& previous) {
        return dot (plan_value (lane.direction), plan_value (previous)) < 0.f
                 ? -lane.direction
                 : lane.direction;
      };
      const auto middle = [] (plan_position_t p,
                              const terrain::RoadSample& lane) {
        return p - along (spatial::right_of (lane.direction), lane.across);
      };
      const auto way = onward (road, ahead);
      const radians_t askew = relative_angle (way);
      const terrain::RoadFormation& formation = roads->formation ();
      const meters_t tread = formation.half_width + formation.shoulder;
      const proportion_t reach =
        (1.0f - smoothstep (meters_value (tread) + 1.0f,
                            meters_value (tread) + 3.0f,
                            std::abs (meters_value (road.across)))) *
        proportion[one];
      const proportion_t aligned =
        (1.0f - smoothstep (0.4f, 0.7f, std::abs (radians_value (askew)))) *
        proportion[one];
      const kilometres_per_hour_t kmh = session.subject_speed_kmh ();
      const proportion_t moving =
        smoothstep (8.0f, 18.0f, kmh.numerical_value_in (u::km / u::h)) *
        proportion[one];
      const proportion_t help =
        quantity_cast<proportion> (reach * aligned * moving);
      if (help <= 0.0f)
        return none;
      const speed_t speed =
        kmh.numerical_value_in (u::km / u::h) / 3.6f * (u::m / u::s);

      // Walks the road's middle on from here, a few metres a step, and
      // calls `visit` with the distance and the way at each step.
      const auto walk = [&] (meters_t far, meters_t step, auto&& visit) {
        auto p = middle (here, road);
        auto w = way;
        for (meters_t d = step; d <= far; d += step) {
          const auto q = p + along (w, step);
          const auto s = roads->nearest (q);
          if (!s.found || s.kind != terrain::Road::Kind::Road)
            return;
          p = middle (q, s);
          w = onward (s, w);
          visit (d, p, w);
        }
      };

      // The middle of the road some way on, steered for.
      const meters_t lookahead = std::max (6.0f * u::m, 0.7f * u::s * speed);
      plan_position_t aim = here + along (way, lookahead);
      walk (lookahead,
            lookahead / 3.0f,
            [&] (meters_t, const plan_position_t& p, const plan_direction_t&) {
              aim = p;
            });
      const radians_t error = relative_angle (aim - here);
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
      plan_direction_t last_way = way;
      meters_t last_d = 0.0f * u::m;
      walk (
        std::max (24.0f * u::m,
                  (speed * speed / (2.0f * slowing)) + 12.0f * u::m),
        step,
        [&] (meters_t d, const plan_position_t&, const plan_direction_t& w) {
          if (d - last_d >= (9.0f - 1e-3f) * u::m) {
            const radians_t bend =
              std::acos (std::clamp (
                dot (plan_value (w), plan_value (last_way)), -1.0f, 1.0f)) *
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
            last_way = w;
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
      const bool craning = operating_crane (session);
      const RoadHelp help = input.following_path || craning
                              ? RoadHelp { input.turn, input.drive }
                              : road_help (session, terrain, input);
      // The helicopter climbs on what boosts the bike and descends on
      // what runs on foot (or the held deploy key, a controller's A).
      const proportion_t climb = input.boost;
      const bool use_is_equip =
        session.logic ().m_doing == Doing::driving (Machine::plane) ||
        session.logic ().m_doing == Doing::driving (Machine::nasa_shuttle);
      const bool descend = input.run || (!use_is_equip && input.use_held);
      const bool shuttle_burn =
        session.logic ().m_doing == Doing::driving (Machine::nasa_shuttle) &&
        input.use_held;
      session.nasa_shuttle ().set_boost ((shuttle_burn ? 1.0f : 0.0f) *
                                         proportion[one]);
      const bool space_edge =
        input.boost > 0.1f * proportion[one] &&
        session.logic ().m_controls.boost <= 0.1f * proportion[one];
      session_detail::steer (
        session,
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
      const radians_t look_pitch =
        std::isfinite (radians_value (input.look_pitch)) ? input.look_pitch
                                                         : radians_t {};
      const radians_t look_yaw = std::isfinite (radians_value (input.look_yaw))
                                   ? input.look_yaw
                                   : radians_t {};
      logic.m_look_pitch =
        std::clamp (inclination_t (logic.m_look_pitch + look_pitch),
                    -1.35f * inclination[u::rad],
                    1.35f * inclination[u::rad]);
      if (look_yaw != radians_t {} || look_pitch != radians_t {})
        logic.m_look_idle = 0.0f * u::s;
      if (logic.m_doing == Doing::on_foot ()) {
        // The walker turns with the look, and a following camera turns
        // with them at once rather than catching up.
        session.walker ().turn_by (look_yaw);
        session.walker ().set_run (input.run && !logic.m_haul.active,
                                   input.crouch && !logic.m_haul.active);
        if (logic.m_cam_mode != CAM_HELMET &&
            !(session.orbit && logic.m_riga.yard.pushing))
          session.camera ().turn (look_yaw, 0.0f * u::rad);
        logic.m_look_yaw = 0.0f * u::rad;
      } else if (logic.m_doing == Doing::pogoing ()) {
        session.pogo ().turn_by (look_yaw);
        if (logic.m_cam_mode != CAM_HELMET)
          session.camera ().turn (look_yaw, 0.0f * u::rad);
        logic.m_look_yaw = 0.0f * u::rad;
      } else {
        // Riding, the look swings about the way ahead, all the way round.
        logic.m_look_yaw =
          std::remainder (radians_value (logic.m_look_yaw + look_yaw),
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

    void advance_gestures (GameSession& session,
                           const InputFrame& input,
                           seconds_t dt) {
      auto& logic = session.logic ();
      const auto& walker = session.walker ();
      constexpr seconds_t min_hold = 0.35f * u::s;
      constexpr seconds_t raise_tau = 0.08f * u::s;
      constexpr seconds_t lower_tau = 0.13f * u::s;
      const bool allowed = logic.m_doing == Doing::on_foot () &&
                           !logic.m_camp.resting && !logic.m_sauna.busy () &&
                           !logic.m_sand.active && !session.carry.carried_by &&
                           session.carry.load == Load::none;
      if (input.sit)
        logic.m_sitting = !logic.m_sitting;
      if (!allowed || !walker.grounded () || walker.on_runners () ||
          input.drive != control_signal_t {} ||
          input.turn != control_signal_t {} || input.boost > proportion_t {} ||
          input.use || input.light_fire || input.hang_hammock ||
          logic.m_camp.pan.on || logic.m_fire_hose ||
          logic.m_riga.yard.sliding || logic.m_riga.yard.pushing ||
          session.hauling () || line_out (logic.m_fishing.line))
        logic.m_sitting = false;
      constexpr auto sit_down = .58f * u::s, stand_up = .32f * u::s;
      const auto step =
        scalar_value (dt / (logic.m_sitting ? sit_down : -stand_up));
      logic.m_sit = std::clamp (logic.m_sit + step * proportion[one],
                                proportion_t {},
                                1.f * proportion[one]);
      for (int i = 0; i < 2; ++i) {
        const bool down =
          allowed && (input.point_hand[i] || input.wave[i] || input.signal);
        if (down) {
          logic.m_waving[i] = input.wave[i] && !input.signal;
          if (input.signal) {
            const auto up = Vec3 (0, 1, 0);
            const auto left = cross (up, direction_value (walker.facing ()));
            logic.m_point_dir[i] =
              unit_direction (input.wave[i] ? (i ? left : -left) : up);
          } else if (input.wave[i])
            logic.m_point_dir[i].reset ();
        }
        if (down && !logic.m_point_pressed[i])
          logic.m_point_hold[i] = min_hold;
        logic.m_point_pressed[i] = down;
        if (!allowed)
          logic.m_point_hold[i] = seconds_t {};
        else if (logic.m_point_hold[i] > seconds_t {})
          logic.m_point_hold[i] =
            std::max (seconds_t {}, logic.m_point_hold[i] - dt);
        const bool active = down || logic.m_point_hold[i] > seconds_t {};
        const proportion_t target = (active ? 1.0f : 0.0f) * proportion[one];
        const seconds_t tau = active ? raise_tau : lower_tau;
        const blend_weight_t alpha =
          dt > seconds_t {}
            ? (1.0f - std::exp (-scalar_value (dt / tau))) * blend_weight[one]
            : blend_weight_t {};
        logic.m_point_hand[i] +=
          (target - logic.m_point_hand[i]) * alpha.numerical_value_in (one);
        if (!active && logic.m_point_hand[i] < 0.002f * proportion[one]) {
          logic.m_point_hand[i] = proportion_t {};
          logic.m_waving[i] = false;
          logic.m_point_dir[i].reset ();
        }
      }
    }

    // Where the mountainbike first stands: on the far side of the motocross,
    // both facing 45 degrees round from +z, from where its rider gets off,
    // a little behind it (game.cc parks it there again on the ground).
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

    // Neither the odometer nor the speedometer counts the bounce.
    speed_t pogo_ground_speed (const mov::Pogo& pogo) {
      const auto& v = pogo.velocity ();
      return libm::hypot (x_of (v), z_of (v));
    }

    void advance_pogo (const WorldParams& world,
                       const map::SurfaceGeometry& surface,
                       GameSession& session,
                       seconds_t dt,
                       const mov::MoverScene* obstacles,
                       const GroundCover& ground,
                       terrain::WaterView water,
                       scale_factor_t gravity_scale = 1.0f *
                                                      scale_factor[one]) {
      GameLogicState& logic = session.logic ();
      mov::Pogo& pogo = session.pogo ();
      pogo.update (dt, surface, obstacles, gravity_scale);
      logic.m_odometer += pogo_ground_speed (pogo) * dt;
      const meters_t tip_depth =
        logic.m_on_moon ? -100.0f * u::m
                        : session_detail::water_at (
                            world, surface, water, logic, pogo.position ()) -
                            position_value (pogo.position ())[1] * u::m;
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
        burst.lifetime = (logic.m_on_moon ? 1.25f : 0.75f) * u::s;
        burst.downward_acceleration = 5.0f *
                                      gravity_scale.numerical_value_in (one) *
                                      isq::acceleration[u::m / pow<2> (u::s)];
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
  }

  namespace session_detail {
    void steer (GameSession& session, Controls k) {
      GameLogicState& logic = session.logic ();
      k.boost =
        std::isfinite (k.boost.numerical_value_in (one))
          ? std::clamp (k.boost, 0.0f * proportion[one], 1.0f * proportion[one])
          : 0.0f * proportion[one];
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
          (k.go > 0.0f * control_signal[one] || session.walker ().on_runners ()
             ? k.go
             : k.go * 0.6f));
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
      case Doing::Way::market:
      case Doing::Way::ferry:
      case Doing::Way::train:
      case Doing::Way::bus:
        break;
      case Doing::Way::driving: {
        const auto machine = logic.m_doing.machine;
        // Set up, the crane has the controls and the wheels stand still.
        if (machine == Machine::crane_truck &&
            logic.m_equip.crane_truck.working ())
          k = {};
        drive (session.fleet (), machine, k, pressed);
        if (machine_kind (machine).medium != Medium::land)
          break;
        const auto speed =
          visit (session.fleet (), machine, [] (Machine, const auto& body) {
            return quantity_cast<isq::speed> (
              dot (body.velocity (), body.forward ()));
          });
        auto signals = road_signals (machine, k, speed);
        const auto now = logic.m_total_time;
        // Keep flashing across brief steering corrections, starting with
        // a bright half-cycle even if the driver only taps a key.
        const bool continuing =
          machine == logic.m_signal_machine && now < logic.m_signal_until;
        const bool turning = signals.left || signals.right;
        const auto lit = logic.signals ();
        if (turning) {
          if (!continuing)
            logic.m_signal_start = now;
          logic.m_signal_until = now + 1.2 * u::s;
        }
        // Change sides only between flashes. Countersteering must not
        // throw the amber pool across the road in a single frame.
        if (continuing && (!turning || lit.left || lit.right)) {
          signals.left = logic.m_signals.left;
          signals.right = logic.m_signals.right;
        }
        logic.m_signal_machine = machine;
        logic.m_signals = signals;
        break;
      }
      }
    }
  }

  GameSession::GameSession (const WorldParams& world,
                            const map::SurfaceGeometry& surface)
      : m_fleet {
#define MOPPE_MACHINE(name, body, label, ...) .name = mov::body (__VA_ARGS__),
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
        },
        m_glider (surface), m_parachute (surface),
        m_camera (18 * u::deg, 6.5f * u::m) {
    // Give each default-constructed machine its own non-overlapping stand so a
    // bare session does not launch stacked vehicles apart on its first step.
    const direction_t north = unit_direction (Vec3 (0, 0, 1));
    int slot = 0;
    for_each_machine (m_fleet, [&] (Machine m, auto& body) {
      body.join (m_physics.id (), static_cast<int> (m));
      if (m == Machine::bike || m == Machine::mountain_bike ||
          m == Machine::long_john)
        return;
      const meters_t x = static_cast<float> (slot % 5) * 22.0f * u::m;
      const meters_t z = static_cast<float> (slot / 5) * 22.0f * u::m;
      ++slot;
      const position_t spot = at_height (plan_position (x, z), 0.0f * u::m);
      if constexpr (requires { body.place (spot, north, -1e6f * u::m); })
        body.place (spot, north, -1e6f * u::m);
      else if constexpr (requires { body.place (spot, north); })
        body.place (spot, north);
    });
  }

  void GameSession::settle_bike () {
    // Settle the spawn pose without advancing the rest of the fleet.
    bike ().join (b3_nullWorldId, 0);
    bike ().set_parked (true);
    bike ().update (.9f * u::s);
    bike ().pop_impact ();
    bike ().pop_fall_drop ();
    bike ().join (m_physics.id (), static_cast<int> (Machine::bike));
  }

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
    case Doing::Way::market:
    case Doing::Way::ferry:
    case Doing::Way::passenger:
    case Doing::Way::train:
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
      return m_glider.heading ();
    case Doing::Way::pogo:
      return m_pogo.heading ();
    case Doing::Way::parachute:
      return m_parachute.heading ();
    case Doing::Way::market:
    case Doing::Way::ferry:
    case Doing::Way::passenger:
    case Doing::Way::train:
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
    case Doing::Way::pogo:
      return speed_value (pogo_ground_speed (m_pogo)) * 3.6f * kmh;
    case Doing::Way::parachute:
      return m_parachute.airspeed ().numerical_value_in (u::m / u::s) * 3.6f *
             kmh;
    case Doing::Way::market:
    case Doing::Way::ferry:
    case Doing::Way::passenger:
    case Doing::Way::train:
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

  void GameSession::apply_avatar_scale () {
    const auto& avatar = m_logic.m_customization.avatar;
    m_walker.set_scale (avatar.scale ());
    for_each_machine (m_fleet, [&] (Machine m, auto& body) {
      body.set_scale (avatar.vehicle_scale (m));
    });
  }

  void GameSession::set_mode (Doing mode) {
    if (auto m = driven_machine (mode)) {
      if (!unlocked (*m) || m_logic.m_equip.water_cargo.carries (*m))
        return;
      if (*m == Machine::pickup && badges () != 99)
        water_trailer::collect (*this);
      if (*m == Machine::boat)
        m_logic.m_boat_dispatched = true;
      if (*m == Machine::jet_ski)
        m_logic.m_ski_dispatched = true;
    }
    const bool was_on_foot = m_logic.m_doing == Doing::on_foot ();
    const bool on_foot = mode == Doing::on_foot ();
    if (mode != m_logic.m_doing)
      m_logic.m_tyre_trace.lift ();
    m_logic.m_doing = mode;
    if (!on_foot) {
      carry = {};
      m_logic.m_point_hand = {};
      m_logic.m_point_hold = {};
      m_logic.m_point_pressed = {};
      m_logic.m_point_dir = {};
      m_logic.m_waving = {};
      m_logic.m_sitting = false;
      m_logic.m_sit = {};
    }
    if (!on_foot)
      m_walker.stow_runners ();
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
    m_logic.m_cam_mode = m_logic.m_foot_cam;
    m_logic.m_look_pitch = 0.0f * inclination[u::rad];
    m_logic.m_fp_eye = m_walker.eye_position ();
    m_camera.reset ();
  }

  void GameSession::clear_controls () {
    session_detail::steer (*this, Controls {});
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
                  .hens = m_hens.state (),
                  .firefighting = m_firefighting };
    for_each_machine_across (
      [] (Machine, const auto& body, auto& kept) { kept = body.state (); },
      m_fleet,
      state.fleet);
    return state;
  }

  void GameSession::restore (const State& state) {
    m_logic = state.logic;
    apply_avatar_scale ();
    sync_traffic ({});
    for (auto* body : { &lift_deck, &lift_weights }) {
      if (B3_IS_NON_NULL (*body))
        b3DestroyBody (*body);
      *body = b3_nullBodyId;
    }
    jeep ().set_enabled (!m_logic.m_jeep_in_pickup);
    boat ().set_enabled (!m_logic.m_equip.water_cargo.boat);
    jet_ski ().set_enabled (!m_logic.m_equip.water_cargo.ski);
    for_each_machine_across (
      [] (Machine, auto& body, const auto& kept) { body.restore (kept); },
      m_fleet,
      state.fleet);
    sync_work_equipment (seconds_t {});
    m_glider.restore (state.glider);
    m_pogo.restore (state.pogo);
    m_parachute.restore (state.parachute);
    m_walker.restore (state.walker);
    m_adventure.reset ();
    m_interior.reset ();
    adventure.reset ();
    m_camera.restore (state.camera);
    m_stars.restore (state.stars);
    m_dust.restore (state.dust);
    m_animals.restore (state.animals);
    m_hens.restore (state.hens);
    m_firefighting = state.firefighting;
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
      if (session.logic ().m_doing == Doing::on_market_run ())
        market::follow_ride (session, *around);
      else if (around->ferry &&
               session.logic ().m_doing == Doing::on_the_ferry ())
        ride_bus (session, *around->ferry);
      else if (around->rail &&
               session.logic ().m_doing == Doing::on_the_train ())
        ride_bus (session, *around->rail);
      else if (around->bus)
        ride_bus (session, *around->bus);
      tend_by_hand (session, *around, rest, dt);
      irrigation_play::before (session, *around, rest);
      market::watch_keeper (session, *around, dt);
      const GameSessionAdvanceResult result = advance_game_session (
        world, surface, session, rest, dt, trunks, ground, water, strangers);
      irrigation_play::after (session, *around, rest, dt);
      auto& host = session.logic ().m_hospitality;
      if (host.carrying)
        market::fresh_round (host, bus_time (session.logic ()));
      tend_animals (session, *around, strangers, dt);
      return result;
    }

    GameLogicState& logic = session.logic ();
    session.apply_avatar_scale ();
    // The Moon has its own surface and clock. Earth stays frozen while
    // the shuttle flies there, including across checkpoint restores.
    auto& shuttle = session.nasa_shuttle ();
    const bool on_earth = b3StoreWorldId (shuttle.collision_world ()) ==
                          b3StoreWorldId (session.physics ().id ());
    if (logic.m_on_moon == on_earth)
      shuttle.join (logic.m_on_moon ? b3_nullWorldId : session.physics ().id (),
                    static_cast<int> (Machine::nasa_shuttle));
    if (logic.m_on_moon) {
      apply_input_frame (session, surface, input);
      advance_gestures (session, input, dt);
      shuttle.set_trunks (trunks);
      shuttle.set_parked (logic.m_doing !=
                          Doing::driving (Machine::nasa_shuttle));
      shuttle.update (dt, -1e6f * u::m);
      if (logic.m_doing == Doing::driving (Machine::nasa_shuttle)) {
        logic.m_odometer += length (velocity_value (shuttle.velocity ())) *
                            seconds_value (dt) * u::m;
        // Lunar regolith dust kicked radially outward by RS-25 / RCS exhaust
        // when hovering or landing low over Mare Tranquillitatis.
        const meters_t height = shuttle.altitude ();
        if (height < 18.0f * u::m &&
            (shuttle.rotor () > 0.35f * proportion[one] ||
             shuttle.boost () > 0.05f * proportion[one])) {
          std::uniform_real_distribution<float> chance (0.0f, 1.0f);
          const proportion_t str =
            (1.0f - std::clamp (meters_value (height) / 18.0f, 0.0f, 1.0f)) *
            (0.45f + 0.55f * shuttle.boost ().numerical_value_in (one)) *
            proportion[one];
          if (chance (logic.m_fx_rng) < str.numerical_value_in (one) * 0.75f) {
            const radians_t ang = 6.2831853f * chance (logic.m_fx_rng) * u::rad;
            const direction_t out =
              unit_direction (Vec3 (std::cos (radians_value (ang)),
                                    0.0f,
                                    std::sin (radians_value (ang))));
            position_t under =
              shuttle.position () +
              quantity_cast<isq::position_vector> (
                along (out, (3.5f + 4.0f * chance (logic.m_fx_rng)) * u::m) -
                displacement (0.0f * u::m, height - 0.18f * u::m, 0.0f * u::m));
            Dust::Style plume;
            plume.size = 0.72f * u::m;
            plume.lifetime = 1.15f * u::s;
            plume.downward_acceleration =
              1.6f * isq::acceleration[u::m / pow<2> (u::s)];
            plume.spread = 1.2f * one;
            session.dust ().emit (
              under,
              velocity (direction_value (out) *
                          (8.5f + 7.5f * str.numerical_value_in (one)) +
                        Vec3 (0.0f, 1.4f, 0.0f)),
              2,
              ground.dust_color,
              plume);
          }
        }
      }
      const mov::MoverScene lunar_scene (trunks, shuttle.collision_world ());
      if (logic.m_doing == Doing::on_foot ()) {
        session.walker ().update (dt,
                                  surface,
                                  world,
                                  &lunar_scene,
                                  nullptr,
                                  logic.m_total_time,
                                  logic.m_controls.lift,
                                  LunarRealm::lunar_gravity_scale);
        logic.m_odometer +=
          length (velocity_value (session.walker ().velocity ())) *
          seconds_value (dt) * u::m;
      }
      if (logic.m_doing == Doing::pogoing ()) {
        advance_pogo (world,
                      surface,
                      session,
                      dt,
                      &lunar_scene,
                      ground,
                      terrain::WaterView {},
                      LunarRealm::lunar_gravity_scale);
      }
      session.dust ().update (dt);
      logic.m_shake_time += dt;
      logic.m_shake = degrees_t (logic.m_shake * decay (7.0f / u::s, dt));
      session_detail::advance_body (session, dt, ground, {});
      session_detail::advance_session_camera (session, surface, dt);
      return {};
    }

    const auto level_at = [&] (const position_t& at) {
      return session_detail::water_at (world, surface, water, logic, at);
    };
    for_each_body<mov::Vehicle> (session.fleet (), [&] (Machine, auto& bike) {
      bike.set_water_level (level_at (bike.position ()));
      bike.set_trunks (trunks);
    });

    session_detail::update_boat_landing (world, surface, session, water);

    apply_input_frame (session, surface, input);
    advance_gestures (session, input, dt);
    session_detail::tend_haul (session, dt);
    session_detail::tend_sling (session, dt);
    session_detail::tend_crane (session, surface, dt);

    // Only a ridden bike moves under its own physics; one left standing is
    // parked until someone mounts it again.
    session.bike ().set_parked (
      logic.m_doing != Doing::driving (Machine::bike) &&
      !session.can_drop_bike () &&
      !session_detail::is_hauled (session, Machine::bike));

    const bool hanging = flies_bike (session);
    if (hanging)
      hang_bike (session, dt);
    for_each_body<mov::Vehicle> (session.fleet (), [&] (Machine m, auto& bike) {
      if (m == Machine::bike)
        return;
      bike.set_parked (logic.m_doing != Doing::driving (m) &&
                       !session_detail::is_hauled (session, m));
    });
    session_detail::advance_fleet (
      world, surface, session, dt, trunks, ground, water, strangers);
    if (logic.m_doing == Doing::gliding ()) {
      auto& wing = session.glider ();
      const position_t from = wing.position ();
      const scale_factor_t size = logic.m_customization.avatar.scale ();
      if (hanging) {
        auto& bike = session.bike ();
        bike.unhang ();
        wing.follow (wing_over_bike (bike), bike.velocity ());
        if (bike.grounded ())
          wing.land ();
      } else
        wing.update (dt, size);
      // The attached bike already meets machines in the fleet solve.
      const mov::MoverScene scene (
        trunks, hanging ? b3_nullWorldId : session.physics ().id ());
      wing.sweep (from, scene, size);
      if (wing.landed ())
        finish_glide (session);
    }
    if (logic.m_doing == Doing::on_foot () ||
        logic.m_doing == Doing::pogoing ()) {
      const mov::MoverScene scene (trunks, session.physics ().id ());
      if (logic.m_doing == Doing::on_foot ()) {
        if (!logic.m_sauna.climbing () && !logic.m_riga.yard.sliding)
          session.walker ().update (dt,
                                    surface,
                                    world,
                                    &scene,
                                    water,
                                    logic.m_total_time,
                                    logic.m_controls.lift,
                                    1.f * scale_factor[one],
                                    ground.snow);
      } else
        advance_pogo (world, surface, session, dt, &scene, ground, water);
    }
    if (logic.m_doing == Doing::parachuting ()) {
      mov::Parachute& chute = session.parachute ();
      const meters_t wlevel = level_at (chute.position ());
      if (chute.update (dt, wlevel))
        session_detail::finish_parachute (session);
      else
        logic.m_odometer += length (velocity_value (chute.velocity ())) *
                            seconds_value (dt) * u::m;
    }

    const GameSessionAdvanceResult result =
      session_detail::advance_ridden_bike (
        world, surface, session, dt, ground, water);

    session_detail::advance_body (session, dt, ground, strangers);
    disturb_snow (session, ground.snow);
    session.dust ().update (dt);
    logic.m_shake_time += dt;
    logic.m_shake = degrees_t (logic.m_shake * decay (7.0f / u::s, dt));

    session_detail::advance_session_camera (session, surface, dt);

    return result;
  }
}
