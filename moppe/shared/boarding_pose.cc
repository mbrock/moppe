#include <algorithm>
#include <cmath>
#include <moppe/shared/boarding_gesture.hh>
#include <moppe/shared/caddy_model.hh>

namespace moppe::game {
  namespace boarding {
    // Follow the outer handle, slip round the trailing edge and pull
    // the inner grip from the seat. Both handles rotate with the door
    // about the exported hinge (tools/figure/caddy.py).
    void grasp_door (HoldPose& h,
                     int i,
                     direction_t outer,
                     const AvatarSkeleton& riding,
                     Gesture step) {
      const auto swing = door_swing (step);
      const auto trade = step (.195f, .419f);
      const auto roll = trade * PI * u::rad;
      const auto& ahead = direction_value (riding.forward);
      const auto& out = direction_value (outer);
      const auto skin =
        unit_direction (out * libm::cos (swing) + ahead * libm::sin (swing));
      const auto trail =
        unit_direction (out * libm::sin (swing) - ahead * libm::cos (swing));
      const auto pivot = displacement (caddy_model::hinge_left);
      const auto lever = (.782f - .247f * trade + .34f * arc (trade)) * u::m;
      const auto high = (.584f - .134f * trade + .09f * arc (trade)) * u::m;
      const auto pull = board_move (
        {},
        along (outer, x_of (pivot)) + along (riding.forward, z_of (pivot)) +
          along (skin, (.024f - .189f * trade) * u::m) + along (trail, lever) +
          along (riding.up, high));
      const auto knuckles =
        unit_direction (direction_value (skin) * libm::cos (roll) +
                        direction_value (trail) * libm::sin (roll));
      // Curl over the exterior latch, then turn the wrist under the
      // inner pull. Keeping the fingers pointed down through the swing
      // would bend the hand back past a right angle to the forearm.
      const auto under = 1.38f * step (.345f, .456f) * u::rad;
      const auto round = .35f * arc (trade) * u::rad;
      const auto tangent = skin * libm::sin (roll) - trail * libm::cos (roll);
      const auto curl =
        -riding.up * libm::cos (under) - knuckles * libm::sin (under);
      h.grasp (
        i,
        pull,
        { curl * libm::cos (round) + tangent * libm::sin (round),
          knuckles * libm::cos (under) - riding.up * libm::sin (under) });
    }

    // One palm on the seat, the other on the nearest spoke. The
    // pressing hand comes off the pad only once the foot can push.
    position_t brace_across (HoldPose& h,
                             int i,
                             const AvatarSkeleton& riding,
                             Gesture shift) {
      const auto& right = riding.right;
      const auto& up = riding.up;
      const auto& way = riding.forward;
      if (!riding.hand[i])
        return riding.wrist[i];
      const auto& wheel = *riding.hand[i];
      if (i == 1) {
        // Keep this palm on the rim while it slides over the top.
        const auto hub = displacement (caddy_model::steering_hub);
        const auto radius =
          (displacement (caddy_model::grip_left) - hub).magnitude ();
        const auto centre =
          board_move ({},
                      along (right, x_of (hub)) + along (up, y_of (hub)) +
                        along (way, z_of (hub)));
        const auto column = displacement (caddy_model::steering_column) - hub;
        const auto axis =
          direction_of (along (up, y_of (column)) + along (way, z_of (column)));
        const auto top =
          cross (direction_value (axis), direction_value (right));
        const auto palm =
          direction_value (direction_of (hand_grip (riding, i) - centre));
        const auto aim =
          std::atan2 (dot (palm, top), dot (palm, direction_value (right))) *
          u::rad;
        const auto theta = mix (2.90f * u::rad, aim, shift (.67f, .90f));
        const auto spoke =
          unit_direction (direction_value (right) * libm::cos (theta) +
                          top * libm::sin (theta));
        const auto reach = unit_direction (
          normalized (direction_value (way + right * .18f + up * .65f)));
        h.grasp (i,
                 board_move (centre, along (spoke, radius)),
                 { blend (reach, wheel.fingers, shift (.74f, .923f)), spoke });
        return h.wrist[i];
      }
      const auto pad = displacement (caddy_model::seat_passenger);
      h.grasp (i,
               board_move ({},
                           along (right, x_of (pad) - .191f * u::m) +
                             along (up, y_of (pad) + .043f * u::m) +
                             along (way, .20f * u::m)),
               { way, up });
      const auto release = shift (.70f, .955f);
      h.hand[i] =
        HandPose { blend (h.hand[i]->fingers, wheel.fingers, release),
                   blend (h.hand[i]->knuckles, wheel.knuckles, release) };
      return board_move (mix (h.wrist[i], riding.wrist[i], release),
                         along (up, .058f * arc (release) * u::m));
    }

    // A bend pole reconstructed from a solved limb, to keep the knee
    // and elbow planes continuous as soon as the grip takes weight.
    direction_t pole (position_t root, position_t joint, position_t end) {
      const auto line = end - root;
      const auto bend = joint - root;
      const auto fallback = unit_direction (Vec3 (0, 0, 1));
      if (line.magnitude () < .0003f * u::m ||
          bend.magnitude () < .0001f * u::m)
        return fallback;
      const auto axis = direction_of (line);
      const auto axial =
        dot (direction_value (axis), direction_value (direction_of (bend)));
      const auto out = bend - along (axis, bend.magnitude () * axial);
      return out.magnitude () > .0001f * u::m ? direction_of (out) : fallback;
    }

    radians_t lean (const AvatarSkeleton& k) {
      const auto chest = direction_value (k.chest_up);
      return std::atan2 (dot (chest, direction_value (k.forward)),
                         dot (chest, direction_value (k.up))) *
             u::rad;
    }

    // The high point of a mount can consume the elbow room left by
    // the riding pose, especially at full steering lock. Fold at the
    // waist and yield at the loaded knee before reaching with the arms.
    // Account for both the shoulder's arc and the drop of the pelvis.
    void load_bars (HoldPose& h, Gesture step) {
      const auto weight = step (.39f, .50f) * step (.98f, .87f);
      if (weight <= 0.f)
        return;
      constexpr auto reach =
        .993f * (avatar_size::upper_arm + avatar_size::forearm);
      constexpr auto drop = .16f * u::m;
      for (int pass = 0; pass < 2; ++pass) {
        const auto chest =
          unit_direction (direction_value (h.facing) * libm::cos (h.lean) -
                          direction_value (h.up) * libm::sin (h.lean));
        const auto slope = along (chest, .40f * u::m) - along (h.up, drop);
        radians_t lean_more {};
        for (int i = 0; i < 2; ++i) {
          const auto arm = h.wrist[i] - held_shoulder (h, i);
          const auto gap = arm.magnitude () - reach;
          if (gap <= meters_t {})
            continue;
          const meters_t rate =
            quantity_cast<isq::length> (dot (slope, direction_of (arm)));
          if (rate > .04f * u::m)
            lean_more = std::max (lean_more, libm::atan2 (gap, rate));
        }
        if (lean_more == radians_t {})
          break;
        const auto fold = weight * std::min (lean_more, .14f * u::rad);
        h.lean += fold;
        h.pelvis =
          board_move (h.pelvis, along (h.up, -drop * radians_value (fold)));
      }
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
        board_move (riding.pelvis,
                    along (outer, .53f * libm::cos (theta) * u::m) +
                      along (riding.up, .145f * u::m) -
                      along (riding.forward, behind * u::m));
      return mix (mix (ground, peg, sweep), through, height);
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

    const bool passenger = cab && side < 0;
    const Gesture shift { progress };
    const auto step = door_step (progress, passenger);
    const auto transfer = passenger ? shift (.635f, .93f) : 1.f;
    const auto lift_across = arc (transfer);
    const auto press =
      passenger ? shift (.46f, .65f) * shift (.98f, .825f) : 0.f;
    const auto span = passenger
                        ? x_of (displacement (caddy_model::seat_driver)) -
                            x_of (displacement (caddy_model::seat_passenger))
                        : meters_t {};
    const auto& way = riding.forward;
    const auto& up = riding.up;
    const auto outer = side > 0 ? riding.right : -riding.right;
    const auto ahead = direction_value (way);
    const auto out = direction_value (outer);
    const auto rise = direction_value (up);
    const auto turn_in = step (0.f, cab ? .165f : .30f);
    const auto square = cab ? step (.30f, .72f) : step (.24f, .64f);
    const auto seated = cab ? step (.39f, .78f) : step (.32f, .83f);
    const auto approach = unit_direction (
      normalized (ahead * (cab ? .35f : .89f) - out * (cab ? .94f : .46f)));
    const auto settle = shift (.74f, .985f);
    HoldPose h;
    h.body = walking.body.active ? walking.body : riding.body;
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
      // Bend at the knees to reach the handle. Step back to clear
      // the swinging panel, then duck through onto the nearest seat.
      const auto edge = position (out * .91f + rise * .28f + ahead * .075f);
      const auto back = step (.095f, .26f) * step (.455f, .30f);
      const auto duck = step (.22f, .47f) * step (.856f, .50f);
      const auto crouch = step (.005f, .125f) * step (.43f, .28f);
      // The first reach must meet the handle even if the arriving
      // walker is closer to the front of the door. Take the slack
      // at the hips and keep the support sole on the ground.
      const auto from = walking.pelvis.delta_from_zero ();
      const meters_t x = quantity_cast<isq::length> (dot (from, outer));
      const meters_t z = quantity_cast<isq::length> (dot (from, way));
      const auto stance = board_move (
        walking.pelvis,
        (along (outer, 1.31f * u::m - x) - along (way, .125f * u::m + z)) *
          step (0.f, .15f));
      const auto threshold = mix (stance, edge, step (.25f, .53f));
      // The cushion gives a little on landing. Let the crown
      // pass below the visor before straightening the back.
      const auto land = step (.41f, .72f) * step (.97f, .75f);
      const auto seat =
        board_move (riding.pelvis, along (outer, span * (1.f - transfer)));
      h.pelvis =
        board_move (mix (threshold, seat, seated),
                    along (way, -.14f * back * u::m) +
                      along (up,
                             (-.125f * crouch - .063f * duck - .015f * land +
                              .05f * lift_across) *
                               u::m) +
                      along (outer, (.167f * back - .074f * crouch) * u::m));
      h.lean = mix (lean (walking), lean (riding), seated) +
               (.23f * dip + .633f * duck + .19f * crouch + .496f * press +
                .054f * lift_across) *
                 u::rad;
      // Spot the wheel before lifting the hips. The head leads
      // the transfer and the trailing boot follows it across.
      if (passenger) {
        const auto spot = shift (.31f, .59f) * shift (.96f, .71f);
        h.gaze -= (out * .74f + rise * .58f) * spot;
        h.head_up -= out * (.215f * press);
        h.facing = unit_direction (
          normalized (direction_value (h.facing) - out * (.37f * press)));
      }
      // Slip one shoulder clear and swing the roll into the footwell
      // before ducking through the door. Keep it visible until the
      // panel closes over the floor, then the seated pose takes over.
      h.wearing_pack = walking.wearing_pack && step.progress < .23f * full;
      if (walking.wearing_pack && !h.wearing_pack &&
          step.progress < .94f * full) {
        const auto lift = step (.23f, .52f);
        const auto stow = step (.42f, .79f);
        const auto tip = .28f * arc (lift) * u::rad;
        const auto chest =
          unit_direction (direction_value (h.up) * libm::cos (h.lean) +
                          direction_value (h.facing) * libm::sin (h.lean));
        const auto face =
          unit_direction (direction_value (h.facing) * libm::cos (h.lean) -
                          direction_value (h.up) * libm::sin (h.lean));
        const auto upper =
          blend (chest,
                 unit_direction (normalized (rise * libm::cos (tip) +
                                             ahead * libm::sin (tip))),
                 lift);
        // Bring the loop across the fingers as that arm comes
        // forward. Stowing it lengthwise leaves room for the boot.
        const auto across = turn (face, way, upper, step (.23f, .37f));
        const auto bag =
          board_move (h.pelvis,
                      along (h.up, .10f * u::m) + along (chest, .177f * u::m) -
                        along (face, .224f * u::m));
        const auto pass = position (out * .90f + rise * .452f + ahead * .345f);
        const auto floor = position (ahead * .53f + rise * .34f -
                                     direction_value (riding.right) * .28f);
        const auto load = board_move (mix (mix (bag, pass, lift), floor, stow),
                                      along (way, -.29f * arc (lift) * u::m) +
                                        along (up, .053f * arc (stow) * u::m));
        luggage = AvatarSkeleton::Pack { load, across, upper };
      }
    } else {
      // Load the inside step, push through the peg and lift the hips.
      // Let the shoulders lead, then settle the weight into the saddle.
      const auto brace = board_move (
        riding.pelvis, along (outer, .36f * u::m) - along (up, .065f * u::m));
      const auto lift = step (.30f, .57f) * step (.91f, .62f);
      h.pelvis = board_move (
        mix (mix (walking.pelvis, brace, step (.01f, .37f)),
             riding.pelvis,
             seated),
        along (up, .18f * lift * u::m) + along (way, .075f * lift * u::m));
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
        board_move (h.pelvis, along (unit_direction (right), side * hip_width));
      const auto reach = near_hip - riding.ankle[side > 0 ? 1 : 0];
      const auto excess = reach.magnitude () - .998f * (thigh + shin);
      if (excess > meters_t {})
        h.pelvis =
          board_move (h.pelvis,
                      along (direction_of (reach),
                             -excess * step (.28f, .40f) * step (.985f, .90f)));
    }
    for (int i = 0; i < 2; ++i) {
      const auto sign = i ? 1 : -1;
      const bool near = side == sign;
      const auto reach =
        near ? step (.01f, cab ? .15f : .30f) : step (.17f, .50f);
      const auto grip =
        cab ? (near ? step (.74f, .95f) : step (.54f, .80f)) : reach;
      auto hand = walking.wrist[i];
      auto target = riding.wrist[i];
      if (cab) {
        if (near) {
          grasp_door (h, i, outer, riding, step);
          hand = mix (hand, h.wrist[i], reach);
        } else {
          const auto post = position (out * .68f + rise * .75f + ahead * .47f);
          hand = mix (hand, post, reach);
          if (luggage) {
            const auto strap = luggage->handle ();
            constexpr auto roll = .76f * u::rad;
            const auto carry = luggage->forward * libm::cos (roll) +
                               luggage->up * libm::sin (roll);
            h.grasp (i, strap, { carry, luggage->up });
            hand =
              mix (hand, h.wrist[i], step (.23f, .37f) * step (.78f, .57f));
          }
        }
        const auto pull = h.hand[i];
        if (passenger)
          target = brace_across (h, i, riding, shift);
        if (pull && riding.hand[i]) {
          const auto goal = passenger ? *h.hand[i] : *riding.hand[i];
          h.hand[i] = HandPose { blend (pull->fingers, goal.fingers, grip),
                                 blend (pull->knuckles, goal.knuckles, grip) };
        }
      }
      h.wrist[i] =
        board_move (mix (hand, target, grip),
                    along (up, (cab ? .06f : .13f) * arc (grip) * u::m));
      if (!cab && !walking.full_face_helmet) {
        h.wrist[i] =
          board_move (h.wrist[i], along (h.facing, .145f * arc (reach) * u::m));
      }
      if (walking.full_face_helmet) {
        // Peel each hand forward off the chin guard. A straight line
        // to the nearest bar would fold the forearm into the biceps.
        const auto release = near ? step (0.f, .30f) : step (.08f, .50f);
        h.wrist[i] = board_move (h.wrist[i],
                                 along (h.facing, .16f * arc (release) * u::m));
      }
      h.relax[i] = mix (walking.relax[i], riding.relax[i], reach);
      const auto tuck = step (.18f, .39f);
      h.elbow_pole[i] =
        mix (mix (direction_value (pole (
                    walking.shoulder[i], walking.elbow[i], walking.wrist[i])),
                  cab ? right * ((1.f - .54f * tuck) * sign) -
                          rise * (.5f + .44f * tuck) - forward * .55f
                      : right * sign - rise * .5f - forward * .51f,
                  release),
             direction_value (
               pole (riding.shoulder[i], riding.elbow[i], riding.wrist[i])),
             settle);

      // Lead with the elbow behind the door, then bring it out to
      // the side for the push. Neither pole follows the forearm.
      if (cab && near)
        h.elbow_pole[i] = mix (h.elbow_pole[i],
                               out * .15f - ahead * .95f - rise * .72f,
                               step (.125f, .205f) * step (.93f, .68f));
      if (passenger && near)
        h.elbow_pole[i] = mix (h.elbow_pole[i],
                               out * .25f - ahead * .69f - rise * .50f,
                               shift (.54f, .65f) * shift (.93f, .82f));
      if (cab && !near)
        h.elbow_pole[i] = mix (h.elbow_pole[i],
                               -rise + right * (.125f * sign) + forward * .125f,
                               step (.35f, .54f) * step (.84f, .68f));
      auto knee = forward + right * (.34f * sign);
      if (cab) {
        // Lead with the inside foot. The other heel is the last
        // contact with the ground, until the seat carries the body.
        const auto cross = near ? step (.48f, .78f) : step (.23f, .65f);
        const auto climb = near ? step (.476f, .679f) : step (.255f, .493f);
        const auto lead = near ? step (.47f, .75f) : step (.185f, .60f);
        auto foot = riding.ankle[i];
        if (passenger) {
          const auto move = near ? shift (.73f, .966f) : shift (.55f, .81f);
          foot = board_move (
            foot,
            along (outer, span * (1.f - move)) +
              along (up, .089f * arc (move) * u::m) +
              along (way, (.02f * (1.f - move) - .06f * arc (move)) * u::m));
        }
        // A wide stance would pin the outer boot too far from the
        // sill. Take up slack with a small step while opening the
        // door. The inside foot still supports the turn.
        auto start = walking.ankle[i];
        if (near) {
          const auto offset = start.delta_from_zero ();
          const auto x = quantity_cast<isq::length> (dot (offset, outer));
          const auto z = quantity_cast<isq::length> (dot (offset, way));
          const auto stride =
            along (outer,
                   std::clamp<meters_t> (x, 1.28f * u::m, 1.404f * u::m) - x) +
            along (way,
                   std::clamp<meters_t> (z, -.17f * u::m, .005f * u::m) - z);
          const auto place = step (.025f, .223f);
          const auto lift = std::min (.081f * u::m, stride.magnitude () * .53f);
          start =
            board_move (start, stride * place + along (up, lift * arc (place)));
        }
        const auto swing = foot - start;
        const meters_t dz = quantity_cast<isq::length> (dot (swing, way));
        const meters_t dy = quantity_cast<isq::length> (dot (swing, up));
        h.ankle[i] = board_move (
          mix (start, foot, cross),
          along (up, dy * (climb - cross) + .11f * arc (climb) * u::m) +
            along (way, dz * (lead - cross)));
        knee += rise * (.71f * cross);
        h.foot_pitch[i] = .42f * cross * u::rad;
      } else if (near) {
        const auto plant = step (.085f, .40f);
        h.ankle[i] = board_move (mix (walking.ankle[i], riding.ankle[i], plant),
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
      h.knee_pole[i] = mix (
        mix (direction_value (
               pole (walking.hip[i], walking.knee[i], walking.ankle[i])),
             knee,
             release),
        direction_value (pole (riding.hip[i], riding.knee[i], riding.ankle[i])),
        settle);
    }

    if (!cab)
      load_bars (h, step);
    auto k = pose_holding (h);
    release_shoulders (k, walking, step (.11f, 0.f) * proportion[one]);
    k.loose_pack = luggage;
    k.full_face_helmet = walking.full_face_helmet;
    k.pack_roll = mix (walking.pack_roll, riding.pack_roll, seated) -
                  side * .11f * dip * u::rad;
    k.pack_lift = mix (walking.pack_lift, riding.pack_lift, seated) +
                  .027f * arc (seated) * u::m;
    k.strap_swing = mix (walking.strap_swing, riding.strap_swing, seated);
    k.strap_pull = mix (walking.strap_pull, riding.strap_pull, seated);
    k.strap_hold = mix (walking.strap_hold, riding.strap_hold, seated);
    k.scarf_pitch = mix (walking.scarf_pitch, riding.scarf_pitch, seated);
    k.scarf_sway = mix (walking.scarf_sway, riding.scarf_sway, seated);
    k.focus = mix (walking.focus, riding.focus, seated);
    k.eyes_aside = mix (walking.eyes_aside, riding.eyes_aside, release);
    k.eyes_closed = mix (walking.eyes_closed, riding.eyes_closed, release);
    k.mouth_open = mix (walking.mouth_open, riding.mouth_open, release);

    const auto start = step (.14f, 0.f);
    for (int i = 0; i < 2; ++i) {
      if (riding.hand[i]) {
        const bool near = side == (i ? 1 : -1);
        const auto grip =
          cab ? (near ? step (.01f, .15f)
                      : (luggage ? step (.23f, .37f) : step (.52f, .76f)))
              : (near ? step (.12f, .33f) : step (.30f, .53f));
        const auto goal = h.hand[i].value_or (*riding.hand[i]);
        k.hand[i] = walking.hand[i];
        if (grip > 0.f || walking.hand[i]) {
          k.hand[i] =
            HandPose { blend (walking.hand[i]
                                ? walking.hand[i]->fingers
                                : direction_of (k.wrist[i] - k.elbow[i]),
                              goal.fingers,
                              grip),
                       blend (walking.hand[i] ? walking.hand[i]->knuckles
                                              : (i ? k.right : -k.right),
                              goal.knuckles,
                              grip) };
          if (cab) {
            // Let the hand follow the forearm between contacts. The
            // rim, strap and latch each need their own grip angle.
            const auto travel = near ? step (.74f, .95f) : step (.54f, .80f);
            auto& hand = *k.hand[i];
            const auto forearm = direction_of (k.wrist[i] - k.elbow[i]);
            hand.fingers = blend (hand.fingers, forearm, .76f * arc (travel));
          }
        }
      }
      // Preserve the actual pitch of each sole on uneven ground
      // and the independent crank angles of the two pedals.
      for (auto pair : { &AvatarSkeleton::heel, &AvatarSkeleton::toe }) {
        auto& dst = (k.*pair)[i];
        dst = mix (mix (dst, (walking.*pair)[i], start),
                   (riding.*pair)[i],
                   shift (.88f, 1.f));
      }
    }
    return k;
  }
}
