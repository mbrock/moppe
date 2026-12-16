#include <moppe/game/boarding.hh>

#include <moppe/game/bike_model.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/player_render.hh>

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
    constexpr auto full = 1.f * proportion[one];

    // Hermite ease, also used in reverse for stepping off.
    struct Gesture {
      proportion_t progress;

      auto operator() (auto start, auto end) const {
        const auto t = std::clamp ((progress.numerical_value_in (one) - start) /
                                     (end - start),
                                   0.f,
                                   1.f);
        return t * t * (3.f - 2.f * t);
      }
    };

    auto arc (auto t) {
      return 4.f * t * (1.f - t);
    }

    auto mix (const auto& a, const auto& b, auto t) {
      return a + (b - a) * t;
    }

    position_t moved (position_t p, displacement_t step) {
      return p + quantity_cast<isq::position_vector> (step);
    }

    direction_t unit (const Vec3& v) {
      return unit_direction (normalized (v));
    }

    // Work in the machine's tangent plane. Starting with one's back
    // to the handlebars is common. A linear blend would flip halfway.
    direction_t
    turn (direction_t from, direction_t to, direction_t up, auto t) {
      const auto a = direction_value (from);
      const auto b = direction_value (to);
      const auto n = direction_value (up);
      const auto side = normalized (cross (n, b));
      const auto angle =
        std::atan2 (dot (a, side), dot (a, b)) * (1.f - t) * u::rad;
      return unit (cross (side, n) * libm::cos (angle) +
                   side * libm::sin (angle));
    }

    direction_t blend (direction_t a, direction_t b, auto t) {
      const auto v = mix (direction_value (a), direction_value (b), t);
      return length2 (v) > 1e-8f ? unit (v) : b;
    }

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
        v = unit (frame.transform_vector (direction_value (v)));
      });
      return pose;
    }

    // How far the near door has opened. The same hinge drives the
    // reach to the handle and the painted panel, mirror and glass.
    radians_t door_swing (Gesture step) {
      return 1.14f * step (.13f, .37f) * step (.985f, .72f) * u::rad;
    }

    // A bend pole reconstructed from a solved limb, to keep the knee
    // and elbow planes continuous as soon as the grip takes weight.
    direction_t pole (position_t root, position_t joint, position_t end) {
      const displacement_t line = end - root;
      const displacement_t bend = joint - root;
      const square_meters_t span = dot (line, line);
      const auto projection =
        dot (line, bend) / std::max (span, 1e-7f * u::m * u::m);
      const auto out = bend - line * scalar_value (projection);
      return dot (out, out) > 1e-8f * u::m * u::m
               ? direction_of (out)
               : unit_direction (Vec3 (0, 0, 1));
    }

    // Holding poses blend the bend axes with unnormalised reach vectors.
    auto knee_axis (const AvatarSkeleton& k, int i) {
      return direction_value (pole (k.hip[i], k.knee[i], k.ankle[i]));
    }

    auto elbow_axis (const AvatarSkeleton& k, int i) {
      return direction_value (pole (k.shoulder[i], k.elbow[i], k.wrist[i]));
    }

    radians_t lean (const AvatarSkeleton& k) {
      const auto chest = direction_value (k.chest_up);
      return std::atan2 (dot (chest, direction_value (k.forward)),
                         dot (chest, direction_value (k.up))) *
             u::rad;
    }

    // A boot starts on the ground behind the other leg, swings round
    // the tail while clear of the seat and comes down on the far peg.
    // The sweep is widest as the shin clears each side of the saddle.
    position_t swing_over (const AvatarSkeleton& riding,
                           direction_t outer,
                           position_t ground,
                           position_t peg,
                           Gesture step) {
      const auto sweep = step (.34f, .84f);
      const auto theta = 3.14159265f * sweep * u::rad;
      const auto height = step (.29f, .58f) * step (.93f, .62f);
      const auto behind = .06f + .61f * libm::sin (theta);
      const auto through =
        moved (riding.pelvis,
               along (outer, .53f * libm::cos (theta) * u::m) +
                 along (riding.up, .145f * u::m) -
                 along (riding.forward, behind * u::m));
      return mix (mix (ground, peg, sweep), through, height);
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
      const auto face = unit (ahead * .11f - out * .99f);
      const auto ready = unit (ahead * .69f - out * .72f);

      HoldPose h;
      h.up = up;
      h.facing = turn (turn (k.forward, face, up, reach), ready, up, lift);
      const auto toward = direction_value (h.facing);
      const auto right = normalized (cross (rise, toward));
      h.lean = mix (lean (k), .13f * u::rad, reach) + .43f * bend * u::rad;
      h.pelvis = moved (k.pelvis, along (up, -.073f * bend * u::m));
      h.gaze = mix (direction_value (k.head_forward),
                    toward - rise * (.17f + .56f * bend + .22f * arc (down)),
                    reach);
      h.head_up = rise;
      h.sole = h.facing;
      h.instep = up;
      h.wearing_pack = k.wearing_pack;
      for (int i = 0; i < 2; ++i) {
        const auto sign = i ? 1 : -1;
        h.ankle[i] = k.ankle[i];
        h.wrist[i] = k.wrist[i];
        h.knee_pole[i] =
          mix (knee_axis (k, i), toward + right * (.24f * sign), reach);
        h.elbow_pole[i] =
          mix (elbow_axis (k, i),
               right * (.83f * sign) - rise * .57f - toward * .38f,
               reach);
        h.relax[i] = mix (k.relax[i], .20f * blend_weight[one], reach);
      }
      const auto body = pose_holding (h);
      const auto deck = position (rest.transform_point (Vec3 ()));
      // Bring the opening forward clear of the face on the way up.
      const auto top = moved (
        body.neck, along (up, .295f * u::m) + along (h.facing, .088f * u::m));
      const auto pivot = moved (mix (mix (deck, top, lift), body.neck, down),
                                along (h.facing, .17f * arc (lift) * u::m));
      const auto vertical = blend (riding.up, body.head_up, lift);
      const auto forward =
        turn (riding.forward, body.head_forward, vertical, lift);
      for (int i = 0; i < 2; ++i) {
        const auto across = unit_direction (right * (i ? 1 : -1));
        const auto at =
          moved (pivot,
                 along (across, .136f * u::m) + along (vertical, .128f * u::m) +
                   along (h.facing, .084f * lift * u::m));
        h.grasp (i, at, { unit (rise * .94f + toward * .34f), across });
        h.wrist[i] = mix (k.wrist[i], h.wrist[i], reach);
        h.hand[i]->fingers = blend (
          direction_of (k.wrist[i] - k.elbow[i]), h.hand[i]->fingers, reach);
      }
      k = pose_holding (h);
      k.pack_lift = .023f * bend * u::m;
      k.full_face_helmet = down >= .81f;
      return Mat4::basis (
        cross (direction_value (vertical), direction_value (forward)),
        direction_value (vertical),
        direction_value (forward),
        position_value (pivot));
    }
  }

  AvatarSkeleton pose_boarding (const AvatarSkeleton& walking,
                                const AvatarSkeleton& riding,
                                int side,
                                proportion_t progress,
                                bool cab) {
    using namespace boarding;
    if (progress <= proportion_t {})
      return walking;
    if (progress >= full)
      return riding;

    const Gesture step { progress };
    const auto& way = riding.forward;
    const auto& up = riding.up;
    const auto outer = side > 0 ? riding.right : -riding.right;
    const auto ahead = direction_value (way);
    const auto out = direction_value (outer);
    const auto rise = direction_value (up);
    const auto turn_in = step (0.f, cab ? .24f : .30f);
    const auto square = cab ? step (.30f, .72f) : step (.24f, .64f);
    const auto seated = cab ? step (.39f, .78f) : step (.32f, .83f);
    const auto approach =
      unit (ahead * (cab ? .35f : .89f) - out * (cab ? .94f : .46f));
    const auto settle = step (.74f, .985f);
    HoldPose h;
    h.up = blend (walking.up, up, step (.02f, .52f));
    h.facing =
      turn (turn (walking.forward, approach, h.up, turn_in), way, h.up, square);
    h.sole = h.facing;
    h.instep = h.up;
    const auto look =
      turn (walking.head_forward, approach, h.up, step (0.f, .19f));
    const auto aim = turn (look, way, h.up, step (.21f, .54f));
    const auto dip = step (0.f, .27f) * step (.76f, .46f);
    const auto release = step (0.f, .16f);
    h.gaze = mix (mix (direction_value (walking.head_forward),
                       direction_value (aim) - rise * (.42f * dip),
                       release),
                  direction_value (riding.head_forward),
                  settle);
    h.head_up = mix (
      mix (direction_value (walking.head_up), direction_value (h.up), release),
      direction_value (riding.head_up),
      settle);

    std::optional<AvatarSkeleton::Pack> luggage;
    if (cab) {
      // Step back from the moving door, duck through the opening, sit
      // on the near edge and slide across to the wheel. Either verge
      // can be the safe one, even across the passenger seat.
      const auto edge = position (out * .91f + rise * .28f + ahead * .075f);
      const auto back = step (.02f, .26f) * step (.43f, .26f);
      const auto duck = step (.22f, .47f) * step (.77f, .50f);
      const auto threshold = mix (walking.pelvis, edge, step (.25f, .53f));
      h.pelvis = moved (mix (threshold, riding.pelvis, seated),
                        along (way, -.17f * back * u::m));
      h.lean = mix (lean (walking), lean (riding), seated) +
               (.21f * dip + .50f * duck) * u::rad;
      // Slip one shoulder clear and swing the roll into the footwell
      // before ducking through the door. Keep it visible until the
      // panel closes over the floor, then the seated pose takes over.
      h.wearing_pack = walking.wearing_pack && progress < .23f * full;
      if (walking.wearing_pack && !h.wearing_pack && progress < .97f * full) {
        const auto lift = step (.23f, .52f);
        const auto stow = step (.42f, .79f);
        const auto tip = .28f * arc (lift) * u::rad;
        const auto upper =
          unit (rise * libm::cos (tip) + ahead * libm::sin (tip));
        const auto across = turn (h.facing, -outer, upper, lift);
        const auto back = moved (
          h.pelvis, along (h.up, .30f * u::m) - along (h.facing, .19f * u::m));
        const auto pass = position (out * .90f + rise * .49f + ahead * .29f);
        const auto floor = position (ahead * .48f + rise * .29f -
                                     direction_value (riding.right) * .28f);
        const auto load = moved (mix (mix (back, pass, lift), floor, stow),
                                 along (way, -.19f * arc (lift) * u::m) +
                                   along (up, .073f * arc (stow) * u::m));
        luggage = AvatarSkeleton::Pack { load, across, upper };
      }
    } else {
      // Load the inside step, push through the peg and lift the hips.
      // Let the shoulders lead, then settle the weight into the saddle.
      const auto brace = moved (
        riding.pelvis, along (outer, .36f * u::m) - along (up, .065f * u::m));
      const auto lift = step (.30f, .57f) * step (.91f, .62f);
      h.pelvis = moved (mix (mix (walking.pelvis, brace, step (.01f, .37f)),
                             riding.pelvis,
                             seated),
                        along (up, .18f * lift * u::m) +
                          along (way, .075f * lift * u::m));
      h.lean = mix (lean (walking), lean (riding), step (.015f, .42f)) +
               (.19f * dip + .14f * lift) * u::rad;
    }

    const auto right =
      normalized (cross (direction_value (h.up), direction_value (h.facing)));
    const auto forward = direction_value (h.facing);
    if (!cab) {
      // When the near pedal is at bottom dead centre the knee is
      // already nearly straight. Limit the rise of the hips instead
      // of letting IK pull the support boot off the pedal.
      using namespace avatar_size;
      const auto near_hip =
        moved (h.pelvis, along (unit_direction (right), side * hip_width));
      const auto reach = near_hip - riding.ankle[side > 0 ? 1 : 0];
      const auto excess = reach.magnitude () - .998f * (thigh + shin);
      if (excess > meters_t {})
        h.pelvis =
          moved (h.pelvis,
                 along (direction_of (reach),
                        -excess * step (.28f, .40f) * step (.985f, .90f)));
    }
    for (int i = 0; i < 2; ++i) {
      const auto sign = i ? 1 : -1;
      const bool near = side == sign;
      const auto reach =
        near ? step (.01f, cab ? .15f : .30f) : step (.17f, .50f);
      const auto grip =
        cab ? (near ? step (.65f, .87f) : step (.52f, .79f)) : reach;
      auto hand = walking.wrist[i];
      if (cab) {
        const auto swing = door_swing (step);
        // Trade the outer pull for the inner door card. The forearm
        // stays in the cab by the time the window passes the seat.
        const auto lever = .78f - .34f * step (.35f, .66f);
        const auto handle =
          position (out * (.80f + lever * libm::sin (swing)) + rise * .59f +
                    ahead * (.875f - lever * libm::cos (swing)));
        const auto post = position (out * .68f + rise * .75f + ahead * .47f);
        hand = mix (hand, near ? handle : post, reach);
        if (!near && luggage) {
          const auto strap =
            moved (luggage->centre, along (luggage->up, .195f * u::m));
          hand = mix (hand, strap, step (.23f, .37f) * step (.78f, .57f));
        }
      }
      h.wrist[i] = moved (mix (hand, riding.wrist[i], grip),
                          along (up, (cab ? .06f : .13f) * arc (grip) * u::m));
      if (walking.full_face_helmet) {
        // Peel each hand forward off the chin guard. A straight line
        // to the nearest bar would fold the forearm into the biceps.
        const auto release = near ? step (0.f, .30f) : step (.08f, .50f);
        h.wrist[i] =
          moved (h.wrist[i], along (h.facing, .16f * arc (release) * u::m));
      }
      h.relax[i] = mix (walking.relax[i], riding.relax[i], reach);
      h.elbow_pole[i] = mix (mix (elbow_axis (walking, i),
                                  right * sign - rise * .5f - forward * .51f,
                                  release),
                             elbow_axis (riding, i),
                             settle);

      auto knee = forward + right * (.34f * sign);
      if (cab) {
        // Lead with the inside foot. The other heel is the last
        // contact with the ground, until the seat carries the body.
        const auto cross = near ? step (.48f, .78f) : step (.26f, .66f);
        const auto sill = position (out * .77f + rise * .31f + ahead * .42f);
        h.ankle[i] = mix (mix (walking.ankle[i], riding.ankle[i], cross),
                          sill,
                          .80f * arc (cross));
        knee += rise * (.71f * cross);
        h.foot_pitch[i] = .42f * cross * u::rad;
      } else if (near) {
        const auto plant = step (.085f, .40f);
        h.ankle[i] = moved (mix (walking.ankle[i], riding.ankle[i], plant),
                            along (up, .135f * arc (plant) * u::m));
        h.foot_pitch[i] = -.28f * arc (plant) * u::rad;
      } else {
        const auto swing = step (.29f, .55f) * step (.91f, .64f);
        h.ankle[i] =
          swing_over (riding, outer, walking.ankle[i], riding.ankle[i], step);
        // The knee follows the side the boot is on. Pointing it at
        // the far side too early makes the pole parallel to the shin,
        // flipping the entire bend plane in a single frame.
        const auto across = libm::cos (PI * step (.34f, .84f) * u::rad);
        knee = mix (
          knee, forward * .62f + rise * .74f + out * (.86f * across), swing);
        h.foot_pitch[i] = -.64f * swing * u::rad;
      }
      h.knee_pole[i] = mix (mix (knee_axis (walking, i), knee, release),
                            knee_axis (riding, i),
                            settle);
    }

    auto k = pose_holding (h);
    k.loose_pack = luggage;
    k.full_face_helmet = walking.full_face_helmet;
    k.pack_roll = mix (walking.pack_roll, riding.pack_roll, seated) -
                  side * .11f * dip * u::rad;
    k.pack_lift = mix (walking.pack_lift, riding.pack_lift, seated) +
                  .027f * arc (seated) * u::m;
    k.strap_swing = mix (walking.strap_swing, riding.strap_swing, seated);
    k.scarf_pitch = mix (walking.scarf_pitch, riding.scarf_pitch, seated);
    k.scarf_sway = mix (walking.scarf_sway, riding.scarf_sway, seated);
    k.focus = mix (walking.focus, riding.focus, seated);

    const auto start = step (.14f, 0.f);
    for (int i = 0; i < 2; ++i) {
      if (riding.hand[i]) {
        const auto grip = (side == (i ? 1 : -1))
                            ? (cab ? step (.75f, .95f) : step (.12f, .33f))
                            : (cab ? step (.52f, .76f) : step (.30f, .53f));
        k.hand[i] =
          HandPose { blend (walking.hand[i]
                              ? walking.hand[i]->fingers
                              : direction_of (k.wrist[i] - k.elbow[i]),
                            riding.hand[i]->fingers,
                            grip),
                     blend (walking.hand[i] ? walking.hand[i]->knuckles
                                            : (i ? k.right : -k.right),
                            riding.hand[i]->knuckles,
                            grip) };
      }
      // Preserve the actual pitch of each sole on uneven ground
      // and the independent crank angles of the two pedals.
      for (auto pair : { &AvatarSkeleton::heel, &AvatarSkeleton::toe }) {
        auto& dst = (k.*pair)[i];
        dst = mix (mix (dst, (walking.*pair)[i], start),
                   (riding.*pair)[i],
                   step (.88f, 1.f));
      }
    }
    return k;
  }

  AvatarSkeleton BoardingFigure::for_shadow () const {
    auto result = local;
    boarding::joints (result,
                      [&] (position_t& p) { p += origin.delta_from_zero (); });
    return result;
  }

  namespace boarding {
    bool supported (Machine machine) {
      return machine == Machine::bike || machine == Machine::mountain_bike ||
             machine == Machine::long_john || machine == Machine::caddy;
    }

    AvatarSkeleton
    seat (const FleetPoses& fleet, Machine machine, seconds_t time) {
      switch (machine) {
      case Machine::mountain_bike:
        return mountain_bike_rider (fleet.mountain_bike);
      case Machine::long_john:
        return long_john_rider (fleet.long_john);
      case Machine::caddy:
        return driver (fleet.caddy);
      default:
        return motocross_rider (fleet.bike, time);
      }
    }

    position_t beside (const AvatarSkeleton& k, int side, bool cab) {
      const auto offset = along (k.right, side * (cab ? 1.28f : .52f) * u::m) -
                          along (k.forward, (cab ? .04f : .06f) * u::m);
      return moved (cab ? position_t {} : k.pelvis, offset);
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
      walker.heading =
        unit (yawed (direction_value (walker.heading), yaw * steer));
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

  void BoardingMotion::update (FrameActors& actors,
                               play_time_t now,
                               const WorldGround* ground,
                               bool basket) {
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
    const auto riding = seat (actors.fleet, machine, time);
    const auto gear = machine == Machine::bike ? .68f * u::s : seconds_t {};
    const auto duration = (cab ? 1.18f : .94f) * u::s;
    const auto total = duration + gear;
    auto walker = *m_walker;

    if (prior != m_machine) {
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
      m_elapsed = mounting ? seconds_t {} : total + m_approach;
    } else {
      const auto moved = meters_value ((origin - m_origin).magnitude ());
      const auto hurry =
        mounting
          ? smoothstep (.05f, .97f, moved)
          : smoothstep (.18f, 3.2f, length (velocity_value (walker.velocity)));
      m_elapsed += (mounting ? dt : -dt) * (1.f + 1.95f * hurry);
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
    if (cab)
      actors.fleet.caddy.door = m_side * door_swing (Gesture { progress });

    // Keep the walk small even at 70 km. After pressing the gas, carry
    // the local pose with the accelerating bike, not a trailing arm
    // stretched between a stationary body and receding handlebars.
    const auto anchor = mounting ? m_origin : origin;
    auto footing = ground ? walker_footing (*ground, walker) : Footing {};
    footing.origin = anchor;
    walker.position -= anchor.delta_from_zero ();
    if (walker.rod)
      walker.rod->water -= anchor.delta_from_zero ();
    if (walker.rope_end)
      *walker.rope_end -= anchor.delta_from_zero ();
    if (m_approach > seconds_t {}) {
      auto target = beside (riding, m_side, cab);
      auto floor = y_of (walker.position);
      if (ground) {
        const auto point = anchor + target.delta_from_zero ();
        floor = y_of (ground->on_ground (plan (point))) - y_of (anchor);
      }
      target = at_height (plan (target), floor);
      approach (walker, target, m_elapsed, m_approach, mounting);
    }
    auto walking = pose_avatar (walker, time, basket, footing);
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
    figure = BoardingFigure { machine, origin, pose, shell };
  }
}
