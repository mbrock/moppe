#include <moppe/game/boarding.hh>

#include <moppe/game/bike_model.hh>
#include <moppe/game/caddy_model.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/figure.hh>
#include <moppe/game/garments.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/walker_render.hh>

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

    position_t board_move (position_t p, displacement_t step) {
      return p + quantity_cast<isq::position_vector> (step);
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
      return unit_direction (normalized (cross (side, n) * libm::cos (angle) +
                                         side * libm::sin (angle)));
    }

    direction_t blend (direction_t a, direction_t b, auto t) {
      const auto v = mix (direction_value (a), direction_value (b), t);
      return length2 (v) > 1e-8f ? unit_direction (normalized (v)) : b;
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
        v = unit_direction (
          normalized (frame.transform_vector (direction_value (v))));
      });
      return pose;
    }

    // A safe verge can be across the cab. Give the weight transfer
    // between seats its own time, keeping the opening gesture intact.
    constexpr auto doorway = 2.06f * u::s;
    constexpr auto across_cab = 3.f * u::s;

    Gesture door_step (proportion_t progress, bool passenger) {
      return { passenger
                 ? std::min (full,
                             progress * scalar_value (across_cab / doorway))
                 : progress };
    }

    radians_t door_swing (Gesture step) {
      return 1.14f * step (.13f, .37f) * step (.83f, .55f) * u::rad;
    }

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
