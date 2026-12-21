#include <moppe/game/boarding.hh>
#include <moppe/game/fleet_scale.hh>
#include <moppe/shared/boarding_gesture.hh>

#include <moppe/game/bike_model.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/shared/caddy_model.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/garments.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  Mat4 helmet_on_saddle (const VehiclePose& bike) {
    const auto frame =
      model_mesh::body_frame ({}, bike.render_orientation, bike.render_normal);
    // The exported origin is the neck. The foam roll sits 4 cm above.
    return frame * Mat4::rotation (bike.lean, Vec3 (0, 0, 1)) *
           Mat4::translation (bike_model::saddle - Vec3 (0, .04f, .063f));
  }

  Mat4 helmet_on_head (const AvatarSkeleton& k) {
    const auto& up = direction_value (k.head_up);
    const auto& gaze = direction_value (k.head_forward);
    return Mat4::basis (cross (up, gaze), up, gaze, position_value (k.neck));
  }

  namespace boarding {
    // Match the exact free pose at the two ends of the solve. Stance
    // feet, a twisted spine and a steered grip each have extra degrees
    // of freedom that the intermediate holding pose doesn't need.
    void joints (AvatarSkeleton& k, const auto& fn) {
      fn (k.pelvis);
      fn (k.waist);
      fn (k.chest);
      fn (k.neck);
      fn (k.head);
      if (k.loose_pack)
        fn (k.loose_pack->centre);
      for (int i = 0; i < 2; ++i) {
        fn (k.hip[i]);
        fn (k.knee[i]);
        fn (k.ankle[i]);
        fn (k.heel[i]);
        fn (k.toe[i]);
        fn (k.shoulder[i]);
        fn (k.elbow[i]);
        fn (k.wrist[i]);
      }
    }

    void axes (AvatarSkeleton& k, const auto& fn) {
      fn (k.forward);
      fn (k.up);
      fn (k.right);
      fn (k.chest_up);
      fn (k.chest_forward);
      fn (k.head_up);
      fn (k.head_forward);
      if (k.loose_pack) {
        fn (k.loose_pack->up);
        fn (k.loose_pack->forward);
      }
      for (auto& hand : k.hand)
        if (hand) {
          fn (hand->fingers);
          fn (hand->knuckles);
        }
    }

    AvatarSkeleton driver (const CarPose& car) {
      auto pose = caddy_driver (car);
      const auto frame = model_mesh::body_frame ({}, car.forward, car.up);
      joints (pose, [&] (position_t& p) {
        p = position (frame.transform_point (position_value (p)));
      });
      axes (pose, [&] (direction_t& v) {
        v = unit_direction (
          normalized (frame.transform_vector (direction_value (v))));
      });
      return pose;
    }

    // Lift the real helmet off the saddle, turn the opening toward
    // the crown, then guide it down past both ears. On dismount the
    // same contacts run in reverse, back to its spot on the saddle.
    Mat4 helmet (AvatarSkeleton& k,
                 const VehiclePose& bike,
                 const AvatarSkeleton& riding,
                 int side,
                 Gesture step) {
      const auto rest = helmet_on_saddle (bike);
      if (step.progress <= proportion_t {})
        return rest;
      const auto up = k.up;
      const auto rise = direction_value (up);
      const auto& ahead = direction_value (riding.forward);
      const auto out = direction_value (riding.right) * side;
      const auto bend = step (.0f, .29f) * step (.70f, .31f);
      const auto lift = step (.25f, .73f);
      const auto down = step (.67f, .975f);
      const auto reach = step (0.f, .26f);
      const auto face = unit_direction (normalized (ahead * .11f - out * .99f));
      const auto ready =
        unit_direction (normalized (ahead * .69f - out * .72f));

      HoldPose h;
      h.body = k.body;
      h.up = up;
      h.facing = turn (turn (k.forward, face, up, reach), ready, up, lift);
      const auto toward = direction_value (h.facing);
      const auto right = normalized (cross (rise, toward));
      h.lean = mix (lean (k), .13f * u::rad, reach) + .43f * bend * u::rad;
      h.pelvis = board_move (k.pelvis, along (up, -.073f * bend * u::m));
      h.gaze = mix (direction_value (k.head_forward),
                    toward - rise * (.17f + .56f * bend + .22f * arc (down)),
                    reach);
      h.head_up = mix (direction_value (k.head_up), rise, reach);
      h.sole = h.facing;
      h.instep = up;
      h.wearing_pack = k.wearing_pack;
      for (int i = 0; i < 2; ++i) {
        const auto sign = i ? 1 : -1;
        h.ankle[i] = k.ankle[i];
        h.wrist[i] = k.wrist[i];
        h.knee_pole[i] =
          mix (direction_value (pole (k.hip[i], k.knee[i], k.ankle[i])),
               toward + right * (.24f * sign),
               reach);
        h.elbow_pole[i] =
          mix (direction_value (pole (k.shoulder[i], k.elbow[i], k.wrist[i])),
               right * (.83f * sign) - rise * .57f - toward * .38f,
               reach);
        h.relax[i] = mix (k.relax[i], .20f * blend_weight[one], reach);
      }
      const auto body = pose_holding (h);
      const auto deck = position (rest.transform_point (Vec3 ()));
      // Bring the opening forward clear of the face on the way up.
      const auto top = board_move (
        body.neck, along (up, .295f * u::m) + along (h.facing, .088f * u::m));
      const auto pivot =
        board_move (mix (mix (deck, top, lift), body.neck, down),
                    along (h.facing, .17f * arc (lift) * u::m));
      const auto vertical = blend (riding.up, body.head_up, lift);
      const auto forward =
        turn (riding.forward, body.head_forward, vertical, lift);
      for (int i = 0; i < 2; ++i) {
        const auto across = unit_direction (right * (i ? 1 : -1));
        const auto at = board_move (pivot,
                                    along (across, .136f * u::m) +
                                      along (vertical, .128f * u::m) +
                                      along (h.facing, .084f * lift * u::m));
        h.grasp (i,
                 at,
                 { unit_direction (normalized (rise * .94f + toward * .34f)),
                   across });
        h.wrist[i] = mix (k.wrist[i], h.wrist[i], reach);
        h.hand[i]->fingers = blend (
          direction_of (k.wrist[i] - k.elbow[i]), h.hand[i]->fingers, reach);
      }
      auto lifting = pose_holding (h);
      release_shoulders (lifting, k, step (.13f, 0.f) * proportion[one]);
      lifting.pack_lift = mix (k.pack_lift, .023f * bend * u::m, reach);
      lifting.pack_roll = k.pack_roll * (1.f - reach);
      lifting.strap_swing = k.strap_swing * (1.f - reach);
      lifting.strap_pull = k.strap_pull * (1.f - reach);
      lifting.strap_hold = k.strap_hold * (1.f - reach);
      lifting.scarf_pitch = k.scarf_pitch * (1.f - reach);
      lifting.scarf_sway = k.scarf_sway * (1.f - reach);
      lifting.focus = mix (k.focus, lifting.focus, reach);
      lifting.eyes_aside = k.eyes_aside * (1.f - reach);
      lifting.full_face_helmet = down >= .81f;
      k = lifting;
      return Mat4::basis (
        cross (direction_value (vertical), direction_value (forward)),
        direction_value (vertical),
        direction_value (forward),
        position_value (pivot));
    }
  }

  namespace boarding {
    bool supported (Machine machine) {
      return machine == Machine::bike || machine == Machine::mountain_bike ||
             machine == Machine::long_john || machine == Machine::caddy;
    }

    AvatarSkeleton seat (const FleetPoses& fleet,
                         Machine machine,
                         seconds_t time,
                         proportion_t dismount_brace) {
      switch (machine) {
      case Machine::mountain_bike:
        return mountain_bike_rider (fleet.mountain_bike);
      case Machine::long_john:
        return long_john_rider (fleet.long_john);
      case Machine::caddy:
        return driver (fleet.caddy);
      default: {
        // Parking clears the machine's brace immediately. On the way
        // out the walker has inherited it and is still letting go.
        auto bike = fleet.bike;
        bike.rider_tension = std::max (bike.rider_tension, dismount_brace);
        return motocross_rider (bike, time);
      }
      }
    }

    position_t beside (const AvatarSkeleton& k, int side, bool cab) {
      const auto offset = along (k.right, side * (cab ? 1.28f : .52f) * u::m) -
                          along (k.forward, (cab ? .04f : .06f) * u::m);
      return board_move (cab ? position_t {} : k.pelvis, offset);
    }

    // The F key also works several steps away. Let those steps use the
    // normal gait and terrain probes, then shift the weight to the peg.
    void approach (WalkerPose& walker,
                   position_t target,
                   seconds_t elapsed,
                   seconds_t duration,
                   bool mounting) {
      const auto t = std::clamp (scalar_value (elapsed / duration), 0.f, 1.f);
      const auto path = target - walker.position;
      const auto distance = path.magnitude ();
      if (distance < .001f * u::m)
        return;
      const auto stride = direction_of (path);
      // Spot the bike, pivot, then take the first step. A half-turn
      // takes longer than stepping directly up to the saddle.
      const auto yaw = yaw_between (walker.heading, stride);
      const auto pivot =
        smoothstep (.40f, 2.95f, std::abs (radians_value (yaw)));
      const auto lead = .20f * pivot;
      const auto step = std::clamp ((t - lead) / (1.f - lead), 0.f, 1.f);
      const auto aligned = std::min (1.f, t / .68f);
      const auto steer = aligned * aligned * (3.f - 2.f * aligned);
      const auto w = step * step * (3.f - 2.f * step);
      const auto speed =
        std::min (distance / (duration * (1.f - lead)), 3.8f * u::m / u::s);
      const auto rate = 6.f * step * (1.f - step);
      const auto pace = speed * rate;
      const auto dir = mounting ? stride : -stride;
      const auto travel = velocity (direction_value (dir) *
                                    speed.numerical_value_in (u::m / u::s));
      walker.heading = unit_direction (
        normalized (yawed (direction_value (walker.heading), yaw * steer)));
      const auto gait =
        gait_timing (speed, {}, stride, travel, walker.ground_normal);
      const auto advance =
        scalar_value (distance / gait.distance) * w + .31f * pivot * steer;
      // Rewind cyclically on the way out. A negative phase would
      // extrapolate the standing foot by more than a stride.
      const auto phase = walker.stride_phase.numerical_value_in (one) +
                         (mounting ? advance : -advance);
      walker.stride_phase = (phase - std::floor (phase)) * proportion[one];
      walker.stride_speed = walker.stride_speed * (1.f - steer) + pace;
      walker.velocity = walker.velocity * (1.f - steer) + travel * rate;
      walker.position = mix (walker.position, target, w);
      walker.turn_speed =
        walker.turn_speed * (1.f - steer) +
        yaw / duration * ((mounting ? 1.f : -1.f) * arc (aligned));
      walker.look_aside =
        walker.look_aside * (1.f - steer) + yaw * (.33f * arc (aligned));
      walker.look_pitch *= 1.f - w;
    }
  }

  namespace boarding {
    // Whichever pass requests the pose first needs the same contacts.
    void with_seat (const FleetPoses& fleet,
                    Machine machine,
                    const BoardingFigure* step,
                    auto show) {
      if (machine == Machine::bike) {
        const auto obstacles = motocross_obstacles (fleet.bike);
        const figure::ScopedSeat seat (obstacles, !step || step->seated);
        show ();
      } else if (machine == Machine::caddy && step) {
        const auto obstacles = caddy_obstacles (fleet.caddy, step->side);
        // A closed cab stows the cloak. As soon as the driver is out,
        // the open door protects the fabric from passing through it.
        const figure::ScopedSeat seat (
          std::span (obstacles).first (step->seated ? 0 : obstacles.size ()),
          false);
        show ();
      } else {
        show ();
      }
    }
  }

  void draw_boarding (render::DrawList& dl,
                      const FleetPoses& fleet,
                      const BoardingFigure& step,
                      Outfit outfit) {
    boarding::with_seat (fleet, step.machine, &step, [&] {
      figure::draw (dl, step.local, outfit);
    });
  }

  void cast_rider_shadow (render::Renderer& r,
                          seconds_t time,
                          const FleetPoses& fleet,
                          Machine machine,
                          const BoardingFigure* transfer,
                          std::uint32_t slot) {
    if (!transfer && !boarding::supported (machine))
      return;
    const auto origin = transfer
                          ? transfer->origin
                          : visit (fleet, machine, [] (Machine, const auto& p) {
                              return p.position;
                            });
    const FleetScale scale (machine, origin);
    const figure::ScopedGarments clothing (slot,
                                           time,
                                           origin,
                                           false,
                                           !transfer && enclosed_cab (machine),
                                           !transfer);
    boarding::with_seat (fleet, machine, transfer, [&] {
      if (transfer) {
        figure::cast_shadow (r, transfer->local, origin, time);
        if (transfer->helmet)
          render_bike_helmet (r, *transfer->helmet, origin, 0);
      } else if (machine == Machine::caddy) {
        // render_car dresses the driver before turning the whole cab.
        // Match those axes or we will rotate the same hair swing twice.
        const auto& car = fleet.caddy;
        const auto frame =
          model_mesh::body_frame ({}, car.forward, car.up) *
          Mat4::scaling (Vec3 (1, 1, 1) * car.scale.numerical_value_in (one));
        figure::cast_shadow (r, caddy_driver (car), origin, time, frame);
      } else {
        const auto pose = boarding::seat (fleet, machine, time, {});
        figure::cast_shadow (r, pose, origin, time);
        if (machine == Machine::bike)
          render_bike_helmet (r, helmet_on_head (pose), origin, 0);
      }
    });
  }

  void BoardingMotion::update (FrameActors& actors,
                               play_time_t now,
                               const WorldGround* ground,
                               bool basket,
                               bool wearing_pack) {
    using namespace boarding;
    actors.fleet.caddy.door = {};
    if (actors.preview_time || actors.helmet_camera || actors.over_pan) {
      *this = {};
      return;
    }
    const auto dt = seconds_between (now, m_last);
    if (dt < seconds_t {} || dt > .30f * u::s)
      *this = {};

    figure.reset ();
    const auto previous = m_previous;
    const auto mode = actors.active_mode;
    const bool mounting = mode != Doing::on_foot ();
    m_last = now;
    m_previous = mode;
    if (!mounting && previous != mode && m_machine && m_walker &&
        actors.walker) {
      // F again on the way in: the safe landing may be on the other
      // side. Finish unwinding from the exact boot and arm positions
      // before transferring to the simulation's new ground contact.
      const auto gap =
        (m_walker->position - actors.walker->position).magnitude ();
      const auto left =
        std::min (m_elapsed, std::max (.25f * u::s, m_approach));
      if (left > seconds_t {})
        m_return = Return {
          *m_walker,
          left,
          std::max (left, std::min (gap / (3.5f * u::m / u::s), 1.1f * u::s))
        };
    }
    if (!mounting)
      m_walker = actors.walker;
    const auto prior = m_machine;
    if (previous != mode) {
      m_machine.reset ();
      if (previous && m_walker)
        m_machine = mounting && *previous == Doing::on_foot ()
                      ? driven_machine (mode)
                      : (!mounting ? driven_machine (*previous) : std::nullopt);
      if (m_machine && !supported (*m_machine))
        m_machine.reset ();
    }
    if (!m_machine || !m_walker)
      return;

    const auto machine = *m_machine;
    const bool cab = machine == Machine::caddy;
    const auto origin =
      visit (actors.fleet, machine, [] (Machine, const auto& p) {
        return p.position;
      });
    const auto time = seconds (static_cast<float> (seconds_into_play (now)));
    const auto riding = seat (actors.fleet,
                              machine,
                              time,
                              mounting ? proportion_t {} : m_walker->tension);
    const auto gear = machine == Machine::bike ? .68f * u::s : seconds_t {};
    auto walker = *m_walker;

    if (prior != m_machine) {
      m_approaching = mounting;
      m_return.reset ();
      const auto offset = walker.position - origin;
      if (walker.swimming || walker.runners.equipped () ||
          walker.airborne > .14f * u::s ||
          abs (y_of (walker.position) - y_of (origin)) > 1.1f * u::m ||
          offset.magnitude () > 5.2f * u::m ||
          (!mounting && length (velocity_value (walker.velocity)) > 3.f)) {
        // A bail-out, load or teleport has no continuous foothold.
        m_machine.reset ();
        return;
      }
      m_origin = origin;
      m_side =
        dot (displacement_value (offset), direction_value (riding.right)) < 0.f
          ? -1
          : 1;
      const auto to = beside (riding, m_side, cab);
      const auto gap = length (plan (walker.position) - plan (origin) -
                               (plan (to) - plan (position_t {})));
      m_approach = gap > .40f * u::m
                     ? std::clamp (gap / (2.5f * u::m / u::s) + .21f * u::s,
                                   .36f * u::s,
                                   .76f * u::s)
                     : seconds_t {};
    }
    const bool passenger = cab && m_side < 0;
    const auto duration =
      cab ? (passenger ? across_cab : doorway) : .94f * u::s;
    const auto total = duration + gear;
    if (prior != m_machine) {
      m_elapsed = mounting ? seconds_t {} : total + m_approach;
    } else {
      const auto moved = meters_value ((origin - m_origin).magnitude ());
      const auto hurry =
        mounting
          ? smoothstep (.05f, .97f, moved)
          : smoothstep (.18f, 3.2f, length (velocity_value (walker.velocity)));
      // Finish stowing the equipment promptly when the player starts
      // running. Let the following steps catch up at a natural cadence.
      const bool stepping = !mounting && m_elapsed < m_approach;
      // A quiet doorway transfer takes just over two seconds. Once
      // the wheels turn, keep the same response as a quick mount.
      const auto catch_up = cab ? 4.15f : 1.95f;
      auto delta = dt * (1.f + (stepping ? .15f : catch_up) * hurry);
      if (!mounting && m_return && m_elapsed <= m_return->remaining)
        delta *= scalar_value (m_return->remaining / m_return->duration);
      m_elapsed += mounting ? delta : -delta;
      if (mounting ? m_elapsed >= total + m_approach
                   : m_elapsed <= seconds_t {}) {
        m_machine.reset ();
        return;
      }
    }

    const auto progress =
      std::clamp (
        scalar_value ((m_elapsed - m_approach - gear) / duration), 0.f, 1.f) *
      full;
    m_follow =
      std::clamp (scalar_value (m_elapsed / (m_approach + total)), 0.f, 1.f) *
      full;
    if (cab)
      actors.fleet.caddy.door =
        m_side * door_swing (door_step (progress, passenger));

    // Keep the walk small even at 70 km. After pressing the gas, carry
    // the local pose with the accelerating bike, not a trailing arm
    // stretched between a stationary body and receding handlebars.
    const auto anchor = mounting ? m_origin : origin;
    if (m_return)
      walker = m_return->from;
    // The approach stores the old step and terrain contacts, not
    // the breath or pulse at the instant F was pressed.
    if (riding.body.active)
      walker.body = riding.body;
    auto footing = ground ? walker_footing (*ground, walker) : Footing {};
    footing.origin = anchor;
    walker = local_walker (walker, anchor);
    if (m_approach > seconds_t {}) {
      auto target = beside (riding, m_side, cab);
      auto floor = y_of (walker.position);
      if (ground) {
        const auto point = anchor + target.delta_from_zero ();
        floor = y_of (ground->on_ground (plan (point))) - y_of (anchor);
      }
      target = at_height (plan (target), floor);
      approach (walker, target, m_elapsed, m_approach, m_approaching);
    }
    if (m_return && m_elapsed < m_return->remaining) {
      const auto t = 1.f - scalar_value (m_elapsed / m_return->remaining);
      const auto ease = smoothstep (0.f, 1.f, t);
      const auto& to = *m_walker;
      const auto goal = to.position - anchor.delta_from_zero ();
      const auto change = goal - walker.position;
      const auto v = velocity (displacement_value (change) /
                               seconds_value (m_return->duration));
      // Step round the tail when the only safe landing is across
      // the machine. Preserve the final walker pose and stride phase.
      const auto across =
        dot (position_value (goal), direction_value (riding.right));
      const auto arc_m = m_side * across < 0.f ? (cab ? 2.71f : 1.19f) : 0.f;
      walker.position =
        board_move (mix (walker.position, goal, ease),
                    along (riding.forward, -arc_m * arc (ease) * u::m));
      // The old pivot can pass directly through the reciprocal of
      // the new heading. Unwind both turns about one fixed bearing.
      const auto home = m_return->from.heading;
      const auto yaw = mix (yaw_between (home, walker.heading),
                            yaw_between (home, to.heading),
                            ease);
      walker.heading =
        unit_direction (normalized (yawed (direction_value (home), yaw)));
      const auto walk = arc (t) * .85f;
      walker.velocity = mix (mix (walker.velocity, to.velocity, ease), v, walk);
      walker.stride_speed = mix (
        mix (walker.stride_speed, to.stride_speed, ease), v.magnitude (), walk);
      walker.turn_speed = mix (walker.turn_speed, to.turn_speed, ease);
      walker.look_aside = mix (walker.look_aside, to.look_aside, ease);
      walker.look_pitch = mix (walker.look_pitch, to.look_pitch, ease);
    }
    // A waist pouch stays attached. Keep the spare hand braced on the
    // doorpost instead of reaching for the loop on a shoulder pack.
    if (!wearing_pack)
      walker.adjusting_pack = {};
    auto walking = pose_avatar (walker, time, basket, footing);
    walking.wearing_pack = wearing_pack;
    std::optional<Mat4> shell;
    if (gear > seconds_t {}) {
      const auto raised =
        std::clamp (scalar_value ((m_elapsed - m_approach) / gear), 0.f, 1.f);
      shell = helmet (
        walking, actors.fleet.bike, riding, m_side, Gesture { raised * full });
    }
    const auto pose = pose_boarding (walking, riding, m_side, progress, cab);
    if (shell && progress > proportion_t {})
      shell = helmet_on_head (pose);
    figure = BoardingFigure {
      machine, origin, pose,
      shell,   m_side, door_step (progress, passenger).progress >= .48f * full
    };
  }

  bool BoardingMotion::follow (FrameCameraReading& camera, bool chase) {
    using namespace boarding;
    if (!chase || !m_previous || *m_previous == Doing::on_foot () || !figure) {
      m_on_foot.reset ();
      m_around = {};
      if (chase && m_previous && *m_previous == Doing::on_foot ())
        m_on_foot = camera;
      return false;
    }
    if (!m_on_foot)
      return false;

    // Give the driver time to open the door before the roof crosses
    // the frame. Leave immediately when they set the machine in motion.
    const auto distance = (figure->origin - m_origin).magnitude ();
    const auto take_over = smoothstep (.02f, .73f, meters_value (distance));
    const bool cab = figure->machine == Machine::caddy;
    const auto roll = Gesture { m_follow }(cab ? .31f : .05f, .98f);
    // Keep the profile through the leg swing, then pass behind.
    const auto w =
      std::max (cab ? roll : roll * (.33f + .67f * roll), take_over);
    if (w >= 1.f) {
      m_on_foot.reset ();
      return false;
    }

    // Follow an orbit around the machine. Unwrap the yaw so the arc
    // stays continuous even as the driving camera turns through 180°.
    const auto& start = *m_on_foot;
    const auto offset = [] (const FrameCameraReading& c, position_t pivot) {
      return quantity_cast<isq::displacement> (c.position - pivot) +
             c.eye_residual;
    };
    const auto from = offset (start, m_origin);
    const auto to = offset (camera, figure->origin);
    const auto a = displacement (x_of (from), meters_t {}, z_of (from));
    const auto b = displacement (x_of (to), meters_t {}, z_of (to));
    if (a.magnitude () < 1.f * u::m || b.magnitude () < 1.f * u::m) {
      m_on_foot.reset ();
      return false;
    }
    const auto first = direction_of (a);
    const auto last = direction_of (b);
    const auto yaw = yaw_between (first, last);
    m_around =
      yaw + PI2 * std::round (radians_value (m_around - yaw) / PI2) * u::rad;
    const auto close = arc (roll) * (1.f - take_over);
    const auto bearing =
      unit_direction (yawed (direction_value (first), m_around * w));
    auto flat = along (bearing, mix (a.magnitude (), b.magnitude (), w));
    if (cab) {
      // Stay outside the camper's rear corner while the driver ducks in.
      const auto projection =
        a.magnitude () * dot (direction_value (first), direction_value (last));
      flat += (a - along (last, projection)) * (.33f * close);
    } else {
      flat *= 1.f - .215f * close;
    }
    const auto height =
      mix (y_of (from), y_of (to), w) - (cab ? .14f : .30f) * close * u::m;
    const auto eye = displacement (x_of (flat), height, z_of (flat));
    const auto anchor = [] (displacement_t point, direction_t sight) {
      return point + along (sight, point.magnitude ());
    };
    const auto focus =
      mix (anchor (from, start.forward), anchor (to, camera.forward), w);
    const auto look = focus - eye;
    if (displacement (x_of (look), meters_t {}, z_of (look)).magnitude () <
        .1f * u::m)
      return false;
    camera.position = board_move (figure->origin, eye);
    camera.eye_residual = eye_residual (figure->origin, eye, camera.position);
    camera.forward = direction_of (look);
    camera.view = Mat4::look_at (
                    Vec3 (), direction_value (camera.forward), Vec3 (0, 1, 0)) *
                  Mat4::translation (-position_value (camera.position));
    return true;
  }
}
