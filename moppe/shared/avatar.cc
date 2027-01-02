#include <moppe/shared/avatar.hh>

#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/hand_over.hh>
#include <moppe/shared/supper.hh>
#include <moppe/shared/walker.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  magnitude_t breathing_wave (const BodyPose& body, seconds_t time) {
    if (!body.active)
      return libm::sin (time * (1.7f * u::rad / u::s)) * one;
    // Keep the chest where the swimmer held it. The first intake
    // begins at this volume as well, even though its phase restarts.
    const auto volume = body.breath.numerical_value_in (one);
    const auto depth = body.depth.numerical_value_in (one);
    return (2.f * std::clamp (volume / std::max (.08f, depth), 0.f, 1.f) -
            1.f) *
           one;
  }

  namespace avatar_pose {
    template <Quantity Q>
    Q scaled (Q value, blend_weight_t w) {
      return value * w.numerical_value_in (one);
    }

    template <Quantity Q>
    Q scaled (Q value, proportion_t p) {
      return value * p.numerical_value_in (one);
    }

    template <Quantity Q>
    Q scaled (Q value, control_signal_t p) {
      return value * p.numerical_value_in (one);
    }

    template <Quantity Q, Quantity W1, Quantity W2, Quantity... Rest>
    Q scaled (Q value, W1 w1, W2 w2, Rest... rest) {
      return scaled (scaled (value, w1), w2, rest...);
    }

    blend_weight_t complement (blend_weight_t w) {
      return (1.0f - w.numerical_value_in (one)) * blend_weight[one];
    }

    // A small excursion in quiet breathing and a deeper one after
    // exertion. The pelvis compensates in the ground solve below.
    meters_t rib_lift (const BodyPose& body, seconds_t time) {
      if (!body.active)
        return .003f * u::m * scalar_value (breathing_wave (body, time));
      return scaled (.027f * u::m, body.breath - .42f * body.depth);
    }

    // Hermite ease of x from e0 to e1 (either order) into [0, 1].
    template <Quantity Q>
    blend_weight_t ease (Q e0, Q e1, Q x) {
      const float t = std::clamp (
        ((x - e0) / (e1 - e0)).numerical_value_in (one), 0.0f, 1.0f);
      return t * t * (3.0f - 2.0f * t) * blend_weight[one];
    }

    template <Quantity Q>
    Q mix (Q a, Q b, blend_weight_t t) {
      return a + scaled (b - a, t);
    }

    position_t
    mix (const position_t& a, const position_t& b, blend_weight_t t) {
      return a + quantity_cast<isq::position_vector> (scaled (b - a, t));
    }

    using spatial::level_dir;
    using spatial::moved;

    direction_t yawed_dir (const direction_t& way, radians_t angle) {
      return unit_direction (yawed (direction_value (way), angle));
    }

    displacement_t yawed_disp (const displacement_t& offset, radians_t angle) {
      return displacement (yawed (displacement_value (offset), angle));
    }

    direction_t
    tilted (const direction_t& a, const direction_t& b, radians_t angle) {
      return unit_direction (direction_value (a) * libm::cos (angle) +
                             direction_value (b) * libm::sin (angle));
    }

    direction_t cross_dir (const direction_t& a, const direction_t& b) {
      return unit_direction (
        normalized (cross (direction_value (a), direction_value (b))));
    }

    direction_t
    blend_dir (const direction_t& a, const direction_t& b, blend_weight_t t) {
      const Vec3& va = direction_value (a);
      const Vec3& vb = direction_value (b);
      return unit_direction (
        normalized (va + (vb - va) * t.numerical_value_in (one)));
    }

    direction_t project_onto_plane (const direction_t& way,
                                    const direction_t& normal) {
      const Vec3& v = direction_value (way);
      const Vec3& n = direction_value (normal);
      const Vec3 projected = v - n * dot (n, v);
      if (length2 (projected) > 1e-6f)
        return unit_direction (normalized (projected));
      const Vec3 axis = std::abs (n[1]) < .9f ? Vec3 (0, 1, 0) : Vec3 (1, 0, 0);
      return unit_direction (normalized (cross (n, axis)));
    }

    // Two-bone inverse kinematics: the middle joint of a limb of lengths
    // `a` and `b` reaching from `root` toward `target`, bent toward `pole`.
    // An out-of-reach target is pulled in to what the limb can touch.
    position_t bend (const position_t& root,
                     position_t& target,
                     meters_t a,
                     meters_t b,
                     const Vec3& pole) {
      displacement_t reach = quantity_cast<isq::displacement> (target - root);
      meters_t distance = length (displacement_value (reach)) * u::m;
      const meters_t longest = (a + b) * 0.999f;
      const meters_t shortest = abs (a - b) + 0.01f * u::m;
      const direction_t axis = distance < 1e-5f * u::m
                                 ? unit_direction (Vec3 (0, -1, 0))
                                 : direction_of (reach);
      distance = std::clamp (distance, shortest, longest);
      target = moved (root, axis, distance);
      const meters_t along_bone =
        (a * a + distance * distance - b * b) / (2.0f * distance);
      const meters_t out =
        sqrt (std::max (0.0f * u::m2, a * a - along_bone * along_bone));
      const direction_t side = [&] {
        const Vec3& way = direction_value (axis);
        Vec3 s = pole - way * dot (pole, way);
        if (length2 (s) < 1e-8f)
          s = std::abs (way[0]) < 0.8f ? cross (way, Vec3 (1, 0, 0))
                                       : cross (way, Vec3 (0, 1, 0));
        return unit_direction (normalized (s));
      }();
      return moved (moved (root, axis, along_bone), side, out);
    }

    // The same anchor on the hand drives both directions of the solve:
    // wrist to prop for a free reach and handle to wrist for a fixed grip.
    displacement_t palm (const HandPose& hand) {
      return along (hand.fingers, .091f * u::m) -
             along (hand.knuckles, .028f * u::m);
    }

    HandPose free_hand (const AvatarSkeleton& k, int i) {
      const auto forearm =
        quantity_cast<isq::displacement> (k.wrist[i] - k.elbow[i]);
      const auto along_arm = length2 (displacement_value (forearm)) > 1e-8f
                               ? direction_of (forearm)
                               : -k.chest_up;
      const auto side = cross_dir (k.chest_up, k.chest_forward);
      return { along_arm, project_onto_plane (i ? side : -side, along_arm) };
    }

    HandPose close_hand (const AvatarSkeleton& k,
                         int i,
                         const HandPose& hand,
                         blend_weight_t weight) {
      if (weight >= 1.f * blend_weight[one])
        return hand;
      const auto free = k.hand[i] ? *k.hand[i] : free_hand (k, i);
      const auto along = blend_dir (free.fingers, hand.fingers, weight);
      const auto out = blend_dir (free.knuckles, hand.knuckles, weight);
      return { along, project_onto_plane (out, along) };
    }

    void grasp (AvatarSkeleton& k,
                int i,
                position_t grip,
                const HandPose& hand,
                const Vec3& pole,
                blend_weight_t weight = 1.f * blend_weight[one]) {
      // Blend the target and elbow pole before IK, so the two arm
      // lengths stay fixed as the hand reaches for a prop.
      k.hand[i] = close_hand (k, i, hand, weight);
      Vec3 hint = pole;
      if (weight < 1.f * blend_weight[one]) {
        const auto elbow =
          position_value (k.elbow[i]) - position_value (k.shoulder[i]);
        hint = elbow + (pole - elbow) * weight.numerical_value_in (one);
      }
      k.relax[i] = scaled (k.relax[i], complement (weight));
      k.wrist[i] = mix (k.wrist[i], moved (grip, -palm (hand)), weight);
      k.elbow[i] = bend (k.shoulder[i],
                         k.wrist[i],
                         avatar_size::upper_arm,
                         avatar_size::forearm,
                         hint);
    }

    // The rendered chest runs to the base of the neck. Use that bone
    // including the shoulder tilt, even as the head nods over the buckle.
    struct StrapFrame {
      direction_t up, out, side;
      explicit StrapFrame (const AvatarSkeleton& k)
          : up (direction_of (k.neck - k.chest)),
            out (project_onto_plane (k.chest_forward, up)),
            side (cross_dir (up, out)) {}

      displacement_t place (const displacement_t& offset) const {
        return along (side, x_of (offset)) + along (up, y_of (offset)) +
               along (out, z_of (offset));
      }
    };

    void hold_canteen (AvatarSkeleton& k, const CanteenPose& pose) {
      const auto& up = k.chest_up;
      const auto& ahead = k.chest_forward;
      const auto side = cross_dir (up, ahead);
      const auto belt = [&] (int i) {
        return moved (k.pelvis,
                      along (side, (i ? .195f : -.195f) * u::m) +
                        along (ahead, .105f * u::m) - along (up, .088f * u::m));
      };
      k.canteen = CanteenFrame { .base = belt (1), .axis = up, .front = ahead };
      if (pose.mode == CanteenPose::Mode::carrying)
        return;

      // A filter lasts longer than a sip. Use the same short reach at
      // both ends and spend the remaining time holding the prop still.
      constexpr auto part = proportion[one];
      const bool drinking = pose.mode == CanteenPose::Mode::drinking;
      const auto distance =
        std::min (pose.progress, 1.f * part - pose.progress);
      const auto t = drinking ? distance : 1.75f * distance;
      const auto reach = ease (0.f * part, .12f * part, t);
      const auto lift = ease (.095f * part, .32f * part, t);
      const auto sip =
        drinking ? ease (.15f * part, .40f * part, t) : 0.f * blend_weight[one];
      k.mouth_open =
        .48f * ease (.58f * blend_weight[one], .94f * blend_weight[one], sip);

      // The mouth is a point in the animated head frame. Lead with the
      // spout on the way up, then tilt both head and bottle around it.
      const radians_t nod = mix (-.22f * u::rad, .23f * u::rad, sip);
      k.head_forward =
        blend_dir (k.head_forward, tilted (ahead, up, nod), reach);
      k.head_up = project_onto_plane (
        blend_dir (k.head_up, tilted (up, ahead, -nod), reach), k.head_forward);
      k.head = moved (k.neck,
                      along (k.head_up, .15f * u::m) +
                        along (k.head_forward, .015f * u::m));
      k.eyes_aside = scaled (k.eyes_aside, complement (reach));
      const radians_t angle = scaled (1.72f * u::rad, sip);
      const auto axis = tilted (up, ahead, -angle);
      const auto front = tilted (ahead, up, angle);
      const auto mouth = moved (k.neck,
                                along (k.head_up, .098f * u::m) +
                                  along (k.head_forward, .145f * u::m));
      const auto raised =
        moved (k.chest,
               along (ahead, .34f * u::m) - along (up, .14f * u::m) +
                 along (side, drinking ? .18f * u::m : 0.f * u::m));
      auto& frame = *k.canteen;
      frame.base = mix (mix (frame.base, raised, lift),
                        moved (mouth, axis, -CanteenFrame::spout),
                        sip);
      frame.axis = axis;
      frame.front = front;
      const auto take =
        [&] (int i, const position_t& base, meters_t h, meters_t radius) {
          // Come around the bottle with the hand open. Roll the
          // filter out as the elbow rises to pour, keeping the
          // forearm behind the knuckles instead of folding the wrist.
          const auto outside = i ? side : -side;
          const auto roll = i ? radians_t {} : scaled (1.12f * u::rad, lift);
          const auto out = tilted (outside, front, roll);
          const auto fingers = tilted (front, outside, -roll);
          const auto t = reach.numerical_value_in (one);
          const auto arc = (i ? .16f : .14f) * u::m * (4.f * t * (1.f - t));
          const auto grip =
            moved (base, along (axis, h) + along (out, radius + arc));
          const auto raise = i ? 0.f : .73f * lift.numerical_value_in (one);
          grasp (k,
                 i,
                 grip,
                 { fingers, out },
                 direction_value (outside) * .85f -
                   direction_value (up) * (1.f - raise) -
                   direction_value (ahead) * (i ? 0.f : .35f),
                 reach);
          // Leave a wider arc around the canteen than the narrow
          // filter cartridge. Their centres stay on the same axis.
          const auto curl = (i ? .45f : .25f) * blend_weight[one];
          k.relax[i] += scaled (curl, reach);
        };
      take (1, frame.base, .085f * u::m, .051f * u::m);
      if (!drinking) {
        frame.cartridge =
          mix (belt (0), moved (raised, up, CanteenFrame::filter), lift);
        frame.flowing = lift == 1.f * blend_weight[one];
        take (0, *frame.cartridge, .066f * u::m, .032f * u::m);
      }
    }

    AvatarSkeleton swim (const WalkerPose& walker,
                         direction_t up,
                         direction_t forward,
                         direction_t right,
                         meters_t immersion) {
      // Treading water, the hands scull beside the chest. Under way the
      // hips come up, the legs flutter and each hand reaches, pulls down
      // past the hip, then recovers out to the side with a high elbow.
      const blend_weight_t stroke =
        ease (0.0f * (u::m / u::s), 1.55f * (u::m / u::s), walker.stride_speed);
      const radians_t phase = scaled (PI2 * u::rad, walker.stride_phase);
      const speed_t vertical_speed = std::clamp (
        walker.vertical_speed, -1.4f * (u::m / u::s), 1.4f * (u::m / u::s));
      // Use water above the shoulders, not the dive button. The stroke
      // changes continuously when surfacing or coasting at depth.
      const auto dive = ease (1.39f * u::m, 1.94f * u::m, immersion);
      const auto lift = speed_value (vertical_speed) * .32f * u::rad;
      const auto tip =
        .22f * u::rad +
        scaled (1.12f * u::rad + scaled (.15f * u::rad, dive), stroke) - lift;
      const direction_t spine = tilted (up, forward, tip);
      const direction_t belly = tilted (forward, up, -tip);
      const auto roll = scaled (libm::sin (phase + .16f * u::rad) *
                                  mix (.47f * u::rad, .18f * u::rad, dive),
                                stroke);
      const auto breath =
        ease (.18f * one, .98f * one, libm::sin (phase - .16f * u::rad) * one);
      const auto air = scaled (breath, stroke, complement (dive));
      HoldPose h;
      h.body = walker.body;
      h.up = spine;
      h.facing = tilted (belly, right, roll);
      const position_t neck =
        moved (moved (walker.position, forward, scaled (0.5f * u::m, stroke)),
               up,
               (1.31f + .014f * libm::cos (2.f * phase)) * u::m +
                 scaled (.042f * u::m, air));
      h.pelvis = moved (neck, spine, -0.57f * u::m);
      const auto sight = tilted (forward,
                                 up,
                                 .8f * lift - scaled (.41f * u::rad, stroke) +
                                   scaled (.43f * u::rad, air));
      h.gaze = direction_value (
        tilted (sight, right, scaled (.91f * u::rad, air) + .17f * roll));
      h.head_up = direction_value (tilted (up, right, -.60f * roll));
      h.sole = -spine;
      h.instep = -h.facing;
      const auto across = cross_dir (spine, h.facing);
      const auto lane = tilted (forward, up, lift);
      const auto down = tilted (-up, forward, lift);
      for (int i = 0; i < 2; ++i) {
        const int side = i == 0 ? -1 : 1;
        const radians_t beat = phase + i * PI * u::rad;
        const auto outside = i ? right : -right;
        const auto sweep = libm::sin (beat);
        const auto reach = libm::cos (beat);
        const displacement_t scull =
          along (forward, (.14f + .13f * reach) * u::m) +
          along (outside, (.26f + .12f * sweep) * u::m) -
          along (up, 0.18f * u::m);
        // Catch with a long arm, pull deep under the shoulder, and
        // let the elbow lead a much shorter folded return. Below the
        // surface the palm feathers back along the ribs instead.
        const auto over = ease (.0f * one, -.88f * one, sweep * one);
        const auto trail = scaled (.094f * u::m, over);
        const auto depth =
          mix (.416f * u::m, mix (.105f * u::m, -.14f * u::m, dive), over);
        const displacement_t crawl =
          along (lane, (.016f + .512f * reach) * u::m - trail) +
          along (down, sweep * depth + (.054f - .024f * reach) * u::m) +
          along (outside,
                 (.032f - .069f * sweep) * u::m +
                   scaled (mix (.136f * u::m, .046f * u::m, dive), over));
        h.wrist[i] = moved (held_shoulder (h, i), mix (scull, crawl, stroke));
        h.elbow_pole[i] = direction_value (outside) * (.8f + .4f * sweep) -
                          direction_value (down) * (.85f - .53f * sweep) -
                          direction_value (lane) * (.41f + .25f * sweep);
        // Six beats per cycle. The ankle follows the thigh through the
        // downbeat. Keep the two kicks equal instead of folding one leg.
        const radians_t kick = 3.0f * phase + i * PI * u::rad;
        const auto bend = .5f + .5f * libm::cos (kick + .21f * u::rad);
        const auto hip =
          moved (h.pelvis, across, side * avatar_size::hip_width);
        h.ankle[i] = moved (
          hip,
          along (spine,
                 mix ((-.66f + .112f * bend) * u::m,
                      (-.845f + .043f * bend) * u::m,
                      stroke)) +
            along (across, side * mix (.095f * u::m, .018f * u::m, stroke)) +
            along (belly, .148f * u::m * libm::sin (kick)));
        h.foot_pitch[i] =
          (.19f - .15f * libm::sin (kick - .4f * u::rad)) * u::rad;
        h.knee_pole[i] = direction_value (h.facing);
      }
      auto swimming = pose_holding (h);
      swimming.relax[0] = swimming.relax[1] = 1.0f * blend_weight[one];
      swimming.focus = stroke;
      return swimming;
    }

    // At the start of the cast the rod is nearly level by the thigh.
    // Derive the take-up from its inclination so a remote walker uses
    // precisely the same motion and needs no extra animation clock.
    blend_weight_t rod_grip (const RodPose& rod) {
      return ease<radians_t> (0.f * u::rad, .29f * u::rad, rod.raise);
    }

    // Apply the hand constraints last. Each gesture starts from the
    // same walking or jumping pose with the shoulders already placed.
    void hold_equipment (AvatarSkeleton& k,
                         const WalkerPose& walker,
                         direction_t chest_right,
                         seconds_t time,
                         bool basket) {
      namespace size = avatar_size;
      const auto& chest_up = k.chest_up;
      const auto& chest_forward = k.chest_forward;
      // Hauling, the right hand holds the rope out toward where it is tied.
      if (walker.rope_end) {
        const displacement_t toward =
          quantity_cast<isq::displacement> (*walker.rope_end - k.shoulder[1]);
        const meters_t distance = length (displacement_value (toward)) * u::m;
        const meters_t reach = 0.95f * (size::upper_arm + size::forearm);
        if (distance > 1e-3f * u::m) {
          position_t hand = moved (
            k.shoulder[1],
            toward *
              (std::min (distance, reach) / distance).numerical_value_in (one));
          k.elbow[1] = bend (k.shoulder[1],
                             hand,
                             size::upper_arm,
                             size::forearm,
                             direction_value (chest_right) * 0.5f -
                               direction_value (chest_up));
          k.wrist[1] = hand;
        }
      }

      // Bring the cork grip in toward the navel between casts. The rod
      // leads the right elbow up past the shoulder on the backswing.
      if (walker.rod) {
        const auto& rod = *walker.rod;
        const auto grip = rod_grip (rod);
        const auto back =
          ease<radians_t> (.94f * u::rad, 1.91f * u::rad, rod.raise);
        const auto lift =
          ease<radians_t> (.55f * u::rad, 1.12f * u::rad, rod.raise);
        const auto rest = complement (back);
        const auto breath = scalar_value (breathing_wave (walker.body, time));
        // The elbow hangs against the ribs until the line loads up.
        const auto slack =
          scaled (rest,
                  complement (lift),
                  complement (ease (
                    .0f * proportion[one], .6f * proportion[one], rod.tight)));
        k.relax[1] = mix (k.relax[1], .038f * slack, grip);
        // Send the grip out before the reel hand catches up. The lure
        // moves away from the rod as the elbow opens, then the wrist
        // comes back toward the sternum as the line settles.
        const auto send = scaled (
          ease (.0f * proportion[one], .285f * proportion[one], rod.out),
          ease (.85f * proportion[one], .285f * proportion[one], rod.out),
          ease<radians_t> (.68f * u::rad, .34f * u::rad, rod.raise));
        const auto target = moved (
          rod_hand (k, rod.raise),
          along (chest_forward,
                 scaled (-.075f * u::m, rest) + scaled (.181f * u::m, send)) -
            along (chest_right, scaled (.174f * u::m, rest)) +
            along (chest_up,
                   scaled ((.026f + .014f * breath) * u::m, rest) +
                     scaled (.112f * u::m, lift, rest) +
                     scaled (.077f * u::m, send)));
        auto hand = mix (k.wrist[1], target, grip);
        const auto pole = direction_value (chest_right) * .33f -
                          direction_value (chest_up) -
                          direction_value (chest_forward) *
                            (.38f * slack.numerical_value_in (one));
        const auto relaxed =
          position_value (k.elbow[1]) - position_value (k.shoulder[1]);
        k.elbow[1] =
          bend (k.shoulder[1],
                hand,
                size::upper_arm,
                size::forearm,
                relaxed + (pole - relaxed) * grip.numerical_value_in (one));
        k.wrist[1] = hand;
        const auto hands = rod_grips (k, rod);
        k.hand[1] = close_hand (k, 1, hands.cork, grip);
        // The basket and canteen already occupy the free hand. Otherwise
        // brace against the spool and wind in, releasing to lift the rod.
        if (!basket && !walker.canteen && !walker.hose) {
          const auto reach = scaled (
            ease<radians_t> (1.65f * u::rad, 1.11f * u::rad, rod.raise),
            ease (.03f * proportion[one], .84f * proportion[one], rod.out));
          if (reach > blend_weight_t {})
            grasp (k,
                   0,
                   reel_handle (k, rod, time),
                   hands.crank,
                   -direction_value (chest_right) * .41f -
                     direction_value (chest_up),
                   reach);
        }
      }

      // Hold the nozzle to one side so the hose clears the hip.
      if (walker.hose) {
        const direction_t aim =
          unit_direction (normalized (direction_value (walker.hose->aim)));
        const meters_t buzz =
          walker.hose->spraying
            ? 0.004f * libm::sin (time * (52.0f * u::rad / u::s)) * u::m
            : 0.0f * u::m;
        const auto across = project_onto_plane (chest_right, aim);
        const auto grip = moved (k.chest,
                                 along (chest_forward, .28f * u::m) +
                                   along (aim, .056f * u::m) -
                                   along (chest_right, .145f * u::m) +
                                   along (chest_up, -.046f * u::m + buzz));
        grasp (k,
               0,
               grip,
               { aim, -across },
               -direction_value (chest_right) * .65f -
                 direction_value (chest_up));

        // Cradle the tube ahead of the vertical handle, palm underneath.
        const auto high = cross_dir (aim, across);
        const auto tube =
          moved (hand_grip (k, 0),
                 along (aim, .115f * u::m) + along (high, .085f * u::m) +
                   along (across, .032f * u::m));
        grasp (k,
               1,
               tube,
               { high, across },
               direction_value (chest_right) * .55f -
                 direction_value (chest_up));
        k.relax[1] = .20f * blend_weight[one];
      }

      if (walker.canteen && !walker.hose &&
          (walker.canteen->mode == CanteenPose::Mode::carrying ||
           (!walker.rope_end && !walker.rod && !walker.holding_phone)))
        hold_canteen (k, *walker.canteen);

      // Checking the smartphone: raise the right hand smoothly in front of the
      // upper chest and tilt the head gently down toward the glowing screen.
      if (walker.holding_phone && !walker.hose && !walker.rod &&
          !walker.rope_end) {
        const position_t grip = moved (k.chest,
                                       along (chest_forward, .40f * u::m) +
                                         along (chest_right, .074f * u::m) +
                                         along (chest_up, .13f * u::m));
        grasp (k,
               1,
               grip,
               { tilted (chest_forward, chest_up, .62f * u::rad), chest_right },
               direction_value (chest_right) * .55f -
                 direction_value (chest_up) * .90f -
                 direction_value (chest_forward) * .25f);
        k.relax[1] = .18f * blend_weight[one];
        const radians_t phone_nod = -0.26f * u::rad;
        const direction_t look_fwd =
          tilted (chest_forward, chest_up, phone_nod);
        const direction_t look_up =
          tilted (chest_up, chest_forward, -phone_nod);
        k.head_forward = look_fwd;
        k.head_up = look_up;
        k.head = moved (
          moved (k.neck, look_up, 0.15f * u::m), look_fwd, 0.015f * u::m);
      }

      // Waves and points share the reach envelope and free-hand rules.
      for (int i = 0; i < 2; ++i) {
        if (walker.point_hand[i] <= proportion_t {})
          continue;
        const bool canteen_busy =
          walker.canteen &&
          walker.canteen->mode != CanteenPose::Mode::carrying &&
          (i == 1 || walker.canteen->mode == CanteenPose::Mode::filtering);
        const bool rod_busy =
          walker.rod && (i == 1 || walker.rod->out > .03f * proportion[one]);
        const bool hand_busy =
          walker.hose || k.ski_pole[i].has_value () || canteen_busy ||
          rod_busy || walker.tending > proportion_t {} || (i == 0 && basket) ||
          (i == 1 && (walker.rope_end || walker.holding_phone ||
                      walker.bite > proportion_t {} ||
                      walker.pick_age < WalkerPose::pick_time));
        if (hand_busy)
          continue;
        const blend_weight_t weight =
          std::clamp (walker.point_hand[i].numerical_value_in (one), 0.f, 1.f) *
          blend_weight[one];
        const int side = i == 0 ? -1 : 1;
        if (walker.waving[i]) {
          if (i == 1)
            k.wave = weight;
          // The elbow stays wide while the open palm rocks above the ear.
          const auto outward = i ? chest_right : -chest_right;
          const auto beat =
            time * (11.f * u::rad / u::s) + side * .32f * u::rad;
          const auto swing = .52f * libm::sin (beat) * u::rad;
          const auto fingers = tilted (chest_up, outward, swing);
          const auto wrist =
            moved (k.shoulder[i],
                   along (outward, (.264f + .124f * libm::sin (beat)) * u::m) +
                     along (chest_up, .354f * u::m) +
                     along (chest_forward, .13f * u::m));
          const HandPose palm_out { fingers, -chest_forward };
          grasp (k,
                 i,
                 moved (wrist, palm (palm_out)),
                 palm_out,
                 direction_value (outward) - direction_value (chest_up),
                 weight);
          k.relax[i] += weight;
          continue;
        }
        const direction_t aim_raw = [&] {
          if (walker.point_dir[i])
            return *walker.point_dir[i];
          const direction_t flat_gaze =
            yawed_dir (k.forward, walker.look_aside);
          const radians_t pitch = std::clamp<radians_t> (
            radians_t (walker.look_pitch), -1.15f * u::rad, 1.25f * u::rad);
          return tilted (flat_gaze, k.up, pitch);
        }();
        const auto raw = direction_value (aim_raw);
        const auto fwd = dot (raw, direction_value (chest_forward)) * one;
        const auto out = dot (raw, direction_value (chest_right)) * side * one;
        const auto up_c = dot (raw, direction_value (chest_up)) * one;
        const auto horiz =
          std::hypot (scalar_value (fwd), scalar_value (out)) * one;
        // Keep the arm clear of the chest while allowing wide outward points.
        const radians_t yaw =
          (horiz > 1e-4f * one
             ? std::clamp (std::atan2 (scalar_value (out), scalar_value (fwd)),
                           -.66f,
                           1.75f)
             : 0.f) *
          u::rad;
        const radians_t pitch =
          std::clamp (std::atan2 (scalar_value (up_c), scalar_value (horiz)),
                      -1.15f,
                      1.30f) *
          u::rad;
        const auto cp = libm::cos (pitch) * one;
        const direction_t aim = unit_direction (
          normalized (direction_value (chest_forward) *
                        (scalar_value (cp) * libm::cos (yaw)) +
                      direction_value (chest_right) *
                        (side * scalar_value (cp) * libm::sin (yaw)) +
                      direction_value (chest_up) * libm::sin (pitch)));
        k.shoulder[i] =
          moved (k.shoulder[i],
                 along (chest_forward, scaled (.016f * u::m, weight)) +
                   along (chest_up, scaled (.008f * u::m, weight)));
        const direction_t ref_up =
          std::abs (dot (direction_value (aim), direction_value (k.up))) < .94f
            ? k.up
            : -chest_forward;
        const direction_t aim_up = project_onto_plane (ref_up, aim);
        const direction_t aim_right = cross_dir (aim_up, aim);
        const direction_t aim_out = i ? aim_right : -aim_right;
        // Pronate naturally so the back of the hand faces mostly up and out,
        // tucking the curled fingers beneath the extended index finger.
        const direction_t knuckles = tilted (aim_out, aim_up, .88f * u::rad);
        const meters_t reach = .95f * (size::upper_arm + size::forearm);
        const position_t target_wrist =
          moved (k.shoulder[i],
                 along (aim, reach) - along (aim_out, .04f * u::m) +
                   along (aim_up, .035f * u::m));
        const auto pole = direction_value (aim_out) * .45f -
                          direction_value (aim_up) * .85f -
                          direction_value (aim) * .15f;
        const auto relaxed =
          position_value (k.elbow[i]) - position_value (k.shoulder[i]);
        k.wrist[i] = mix (k.wrist[i], target_wrist, weight);
        k.elbow[i] =
          bend (k.shoulder[i],
                k.wrist[i],
                size::upper_arm,
                size::forearm,
                relaxed + (pole - relaxed) * weight.numerical_value_in (one));
        k.hand[i] = close_hand (k, i, { aim, knuckles }, weight);
        k.point[i] = weight;
      }
    }

    // Weight rides over one edge, then transfers to the returning foot.
    // The pressure peak at .38 of a stroke matches Walker::skate_velocity.
    // Sample the runners separately from IK so the cuts in the ice follow
    // the same edges at simulation rate, including during a hockey stop.
    struct Stroke {
      direction_t up, forward, right;
      blend_weight_t push, brake, speed, air;
      control_signal_t edge;
      radians_t cycle;
    };

    Stroke stroke (const WalkerPose& w) {
      const auto up = unit_direction (Vec3 (0, 1, 0));
      const auto forward =
        level_dir (w.heading, unit_direction (Vec3 (0, 0, 1)));
      const auto relative =
        w.runners.skiing ()
          ? w.vertical_speed -
              mov::Character::slope_speed (w.velocity, w.ground_normal)
          : w.vertical_speed;
      const auto air =
        scaled (ease (seconds_t {}, .17f * u::s, w.airborne),
                ease (-5.f * u::m / u::s, -1.3f * u::m / u::s, relative));
      const auto speed = ease (speed_t {}, 9.5f * u::m / u::s, w.stride_speed);
      const auto brake = scaled (
        ease (0.f * proportion[one], 1.f * proportion[one], w.runners.brake),
        complement (air));
      const auto push = scaled (
        ease (0.f * proportion[one], 1.f * proportion[one], w.runners.push),
        complement (air),
        complement (brake),
        ease (speed_t {}, 1.2f * u::m / u::s, w.stride_speed));
      return { up,
               forward,
               cross_dir (up, forward),
               push,
               brake,
               speed,
               air,
               scaled (skate_edge (w.stride_speed, w.turn_speed),
                       complement (air),
                       complement (brake)),
               scaled (PI2 * u::rad, w.stride_phase) };
    }

    RunnerContacts blades (const WalkerPose& w, const Stroke& s) {
      constexpr auto part = proportion[one];
      const auto edge = s.edge.numerical_value_in (one);
      const auto stop = w.runners.stop_side ();
      RunnerContacts result;
      for (int i = 0; i != 2; ++i) {
        const int side = i ? 1 : -1;
        const auto phase = fmod (w.stride_phase + i * .5f * part, 1.f * part);
        const auto sweep = ease (.16f * part, .56f * part, phase) -
                           ease (.57f * part, .93f * part, phase);
        const auto recover = ease (.55f * part, .73f * part, phase) -
                             ease (.73f * part, .97f * part, phase);
        const auto stroke = s.push * (1.f - .39f * std::abs (edge));
        const auto drive = scaled (sweep, stroke);
        const auto curl = scaled (recover, stroke);
        const auto edge_angle =
          scaled (.43f * u::rad, drive) - scaled (.24f * u::rad, curl);
        const auto v = mix (.17f * u::rad, .012f * u::rad, s.speed);
        const radians_t yaw =
          mix (side * (scaled (v, complement (stroke)) + edge_angle) +
                 edge * .12f * u::rad,
               (stop * 1.22f + side * .06f) * u::rad,
               s.brake);
        const radians_t roll = edge * .31f * u::rad -
                               side * scaled (.16f * u::rad, drive) +
                               scaled (stop * .21f * u::rad, s.brake);
        const radians_t pitch = -scaled (.63f * u::rad, curl) -
                                scaled ((i ? .13f : .45f) * u::rad, s.air);
        const auto level = yawed_dir (s.forward, yaw);
        const auto normal = tilted (s.up, yawed_dir (s.right, yaw), roll);
        // Keep the steel in the ice during the entire outward push. Then
        // curl the heel up and sweep inward under the hip to recover.
        auto out = mix (.142f * u::m, .107f * u::m, s.speed) -
                   scaled (.036f * u::m, stroke) +
                   scaled (.424f * u::m, drive) - scaled (.083f * u::m, curl);
        auto ahead =
          side * scaled (.104f * u::m, s.speed) + side * edge * .13f * u::m;
        // The free foot comes in behind the heel before passing it.
        // Using the outward curve for both axes made the foot retrace
        // its push in reverse, with its toe still pointing out.
        ahead = mix (ahead, .139f * u::m, stroke) -
                scaled (.455f * u::m, drive) - scaled (.178f * u::m, curl);
        const auto height = scaled (.177f * u::m, curl) +
                            scaled ((i ? .12f : .23f) * u::m, s.air);
        out = mix (out, .126f * u::m, s.brake);
        ahead = mix (ahead, (.14f - side * stop * .176f) * u::m, s.brake);
        ahead += side * scaled (.18f * u::m, s.air);
        result[i] = { .contact = moved (w.position,
                                        along (s.right, side * out) +
                                          along (s.forward, ahead) +
                                          along (s.up, height)),
                      .sole = tilted (level, normal, pitch),
                      .instep = tilted (normal, level, -pitch),
                      .down = w.grounded && height < .002f * u::m };
      }
      return result;
    }

    // The free arm swings from the shoulder. A fixed world-space IK pole
    // can cross the wrist on the back swing, turning the elbow inside out.
    // Instead rotate the elbow hinge with the upper arm. Roll it inward
    // only on the forward reach, where the fist crosses the chest.
    void skate_arm (AvatarSkeleton& k,
                    const Stroke& s,
                    int i,
                    bool carrying,
                    magnitude_t swing) {
      const auto outside = i ? s.right : -s.right;
      const int side = i ? 1 : -1;
      const auto edge = s.edge.numerical_value_in (one);
      const auto open = std::max (
        { s.air, s.brake, ease (0.f * one, 1.f * one, std::abs (edge) * one) });
      const auto pump = side * scalar_value (swing);
      // The wrist trails the elbow by a fraction of a stroke. Straighten
      // almost to full reach behind the hip and fold on the way through.
      const auto lag = side * libm::cos (s.cycle - .71f * u::rad);
      // On an edge keep the inside hand back. Ease the trailing elbow
      // open while the opposite forearm reaches across the body.
      const auto inside_edge = side * edge;
      const auto forward = ease (.02f * one, 1.f * one, pump * one);
      const auto pitch =
        carrying ? -.24f * u::rad
                 : mix ((-.21f + .72f * pump) * u::rad +
                          scaled ((-.16f + .24f * pump) * u::rad, s.speed) +
                          scaled (.205f * u::rad, forward, s.speed),
                        (-.18f - .65f * inside_edge + .14f * pump) * u::rad,
                        open);
      const auto width = carrying ? .46f * u::rad
                                  : mix ((.17f - .14f * pump) * u::rad +
                                           scaled (.14f * u::rad, s.speed),
                                         (.92f + .19f * inside_edge) * u::rad,
                                         open);
      const auto fold =
        carrying
          ? .55f * u::rad
          : mix (.54f * u::rad + scaled ((.29f + .55f * lag) * u::rad, s.push),
                 (.55f - .24f * inside_edge) * u::rad,
                 open);
      const auto roll =
        carrying
          ? radians_t {}
          : .10f * u::rad + scaled (.68f * u::rad, forward, complement (open));

      const auto swing_dir = tilted (-s.up, s.forward, pitch);
      const auto upper = tilted (swing_dir, outside, width);
      const auto tangent = tilted (s.forward, s.up, pitch);
      const auto inside = tilted (-outside, swing_dir, width);
      const auto lower = tilted (upper, tilted (tangent, inside, roll), fold);
      k.elbow[i] = moved (k.shoulder[i], upper, avatar_size::upper_arm);
      k.wrist[i] = moved (k.elbow[i], lower, avatar_size::forearm);
      if (!carrying)
        k.relax[i] =
          mix (.31f * blend_weight[one], .69f * blend_weight[one], open);
    }

    // The ski and its groove use the same contact frame. Roll about
    // the loaded edge, opening the tails into a wedge on the brakes.
    Stroke skiing_stroke (const WalkerPose& w) {
      auto s = stroke (w);
      const auto normal =
        direction_value (w.ground_normal)[1] > .50f ? w.ground_normal : s.up;
      s.up = blend_dir (normal, s.up, s.air);
      s.forward = project_onto_plane (s.forward, s.up);
      s.right = cross_dir (s.up, s.forward);
      // Alternate the kick and pole plant on flats. Both skis settle
      // parallel as the slope takes over and the arms fold into a tuck.
      s.push = scaled (
        s.push, ease (8.5f * u::m / u::s, 4.f * u::m / u::s, w.stride_speed));
      return s;
    }

    RunnerContacts ski_edges (const WalkerPose& w, const Stroke& s) {
      RunnerContacts feet;
      const auto edge = s.edge.numerical_value_in (one);
      for (int i = 0; i < 2; ++i) {
        const int side = i ? 1 : -1;
        const auto sweep = side * libm::cos (s.cycle);
        const auto kick = scaled (.225f * u::m, s.push) * sweep;
        const auto lead = .093f * edge * side * u::m;
        const auto width = .138f * u::m + .051f * std::abs (edge) * u::m +
                           scaled (.177f * u::m, s.brake) +
                           scaled (.057f * u::m, s.air);
        const auto yaw = side * (scaled (-.196f * u::rad, s.brake) +
                                 scaled (.066f * u::rad, s.push) +
                                 scaled (.045f * u::rad, s.air));
        const auto roll =
          .41f * edge * u::rad - side * scaled (.23f * u::rad, s.brake);
        const auto sole = tilted (s.forward, s.right, yaw);
        const auto across = cross_dir (s.up, sole);
        const auto rise = .051f * std::abs (libm::sin (roll)) * u::m;
        const auto tip = scaled ((.118f + .038f * side) * u::rad, s.air);
        feet[i] = { moved (w.position,
                           along (s.right, side * width) +
                             along (s.forward, lead + kick) +
                             along (s.up, rise)),
                    tilted (sole, s.up, tip),
                    tilted (tilted (s.up, sole, -tip), across, roll),
                    w.grounded };
      }
      return feet;
    }

    void ski_arm (AvatarSkeleton& k,
                  const WalkerPose& w,
                  const Stroke& s,
                  int i,
                  blend_weight_t tuck,
                  bool carrying) {
      const auto side = i ? 1 : -1;
      const auto outside = i ? s.right : -s.right;
      const auto edge = s.edge.numerical_value_in (one) * side;
      const auto open =
        std::max ({ s.air,
                    s.brake,
                    ease (.03f * one, 1.f * one, std::abs (edge) * one) });
      const auto swing = -side * libm::cos (s.cycle - .22f * u::rad);
      const auto retrieve = -side * libm::sin (s.cycle - .22f * u::rad);
      const auto stroke = scaled (s.push, complement (open));
      // Hands come together just below the chin in the tuck. In a
      // carve the inside arm reaches into the turn for balance.
      const auto width = .115f * u::m - scaled (.207f * u::m, tuck) +
                         scaled (.19f * u::m, open) + .064f * edge * u::m;
      const auto reach = .295f * u::m + scaled (.303f * u::m, stroke) * swing -
                         scaled (.10f * u::m, open) - .075f * edge * u::m;
      const auto drop =
        .365f * u::m - scaled (.252f * u::m, tuck) -
        scaled (.133f * u::m, stroke) * (swing - .53f * retrieve) -
        scaled (.133f * u::m, open) + .114f * edge * u::m;
      const auto goal = moved (
        k.shoulder[i],
        carrying ? along (outside, .194f * u::m) - along (s.up, .56f * u::m)
                 : along (outside, width) + along (s.forward, reach) -
                     along (s.up, drop));
      const auto grip = tilted (s.forward, s.up, -.16f * u::rad);
      grasp (k,
             i,
             goal,
             { grip, outside },
             direction_value (outside) *
                 (.8f - .43f * tuck.numerical_value_in (one)) -
               direction_value (s.up) - direction_value (s.forward) * .68f);
      if (carrying || w.hose || w.canteen ||
          (i && (w.rod || w.holding_phone || w.rope_end)))
        return;

      // A fixed-length pole. At the plant, place the tip on the local
      // snow plane. During the return sweep lift the basket clear.
      const auto high =
        dot (position_value (hand_grip (k, i)) - position_value (w.position),
             direction_value (s.up)) *
        u::m;
      const auto plant =
        scaled (stroke, ease (-.34f * one, .64f * one, retrieve * one));
      const auto trail = .83f * u::rad + scaled (.48f * u::rad, tuck) +
                         scaled (.28f * u::rad, s.air) -
                         scaled (.45f * u::rad, stroke) * swing;
      const auto room =
        std::clamp (scalar_value (high / pole_reach), .08f, 1.f);
      const radians_t touch = std::acos (room) * u::rad;
      const auto angle = mix (std::max (touch, trail), touch, plant);
      const auto outward = .124f * u::rad + scaled (.215f * u::rad, open) +
                           scaled (.188f * u::rad, tuck);
      k.ski_pole[i] =
        tilted (-s.up, tilted (-s.forward, outside, outward), angle);
    }

    AvatarSkeleton skiing (const WalkerPose& w, seconds_t time, bool basket) {
      namespace size = avatar_size;
      const auto s = skiing_stroke (w);
      const auto feet = ski_edges (w, s);
      const auto edge = s.edge.numerical_value_in (one);
      const auto banking = ease (.06f * one, 1.f * one, std::abs (edge) * one);
      const auto tuck =
        scaled (ease (proportion_t {}, 1.f * proportion[one], w.runners.tuck),
                complement (.72f * banking),
                complement (s.brake),
                complement (s.air));
      const auto swing = libm::cos (s.cycle);
      const auto load = libm::sin (2.f * s.cycle);
      const auto bank = .254f * edge * u::rad;
      const auto lean = .16f * u::rad + scaled (.25f * u::rad, s.speed) +
                        scaled (.64f * u::rad, tuck) +
                        scaled (.23f * u::rad, s.air) -
                        scaled (.18f * u::rad, s.brake) +
                        scaled ((.115f + .075f * load) * u::rad, s.push);
      const auto hips = moved (
        w.position,
        along (s.right,
               .225f * edge * u::m + scaled (.051f * u::m, s.push) * swing) -
          along (s.forward,
                 .053f * u::m + scaled (.071f * u::m, s.speed) +
                   scaled (.086f * u::m, tuck) +
                   scaled (.072f * u::m, s.brake)));
      auto rise =
        .933f * u::m - scaled (.136f * u::m, s.speed) -
        scaled (.152f * u::m, tuck) - scaled (.107f * u::m, banking) -
        scaled (.087f * u::m, s.brake) - scaled (.142f * u::m, s.air) -
        scaled ((.046f + .023f * load) * u::m, s.push) - w.landing_dip;

      AvatarSkeleton k;
      k.body = w.body;
      k.skis = true;
      k.up = tilted (s.up, s.right, .43f * bank);
      k.right = cross_dir (k.up, s.forward);
      k.forward = cross_dir (k.right, k.up);
      // Lower the hips on the support normal before bending either leg.
      for (int i = 0; i < 2; ++i) {
        k.ankle[i] = moved (
          feet[i].contact, feet[i].instep, size::ankle_height + ski_base);
        const auto at = moved (hips, k.right, (i ? 1 : -1) * size::hip_width);
        const auto delta = k.ankle[i] - at;
        const auto high =
          dot (displacement_value (delta), direction_value (s.up)) * u::m;
        const auto span =
          (delta - quantity_cast<isq::position_vector> (along (s.up, high)))
            .magnitude ();
        constexpr meters_t reach = .974f * (size::thigh + size::shin);
        rise = std::min (
          rise,
          high + sqrt (std::max (0.f * u::m2, reach * reach - span * span)));
      }
      k.pelvis = moved (hips, s.up, rise);
      // Edge with the knees, counter with the shoulders. The skier
      // keeps the outside hand downhill as the skis carve underneath.
      const auto twist =
        scaled (.18f * u::rad, s.push) * swing - .18f * edge * u::rad;
      const auto face = tilted (s.forward, s.right, twist);
      const auto plumb = blend_dir (
        s.up, unit_direction (Vec3 (0, 1, 0)), .55f * blend_weight[one]);
      const auto front = project_onto_plane (face, plumb);
      k.chest_up =
        tilted (tilted (plumb, cross_dir (plumb, front), bank), front, lean);
      const auto across = cross_dir (k.chest_up, face);
      k.chest_forward = cross_dir (across, k.chest_up);
      k.waist = moved (k.pelvis, k.up, .10f * u::m);
      k.chest =
        moved (k.waist, k.chest_up, .27f * u::m + rib_lift (w.body, time));
      k.neck = moved (k.chest,
                      blend_dir (k.chest_up, plumb, .19f * blend_weight[one]),
                      .215f * u::m);
      const auto gaze =
        tilted (s.forward,
                s.right,
                .21f * edge * u::rad +
                  .83f * std::tanh (radians_value (w.look_aside)) * u::rad);
      const auto nod = std::clamp<radians_t> (
                         w.look_pitch * .6f, -.40f * u::rad, .40f * u::rad) -
                       .092f * lean;
      k.head_forward = tilted (gaze, s.up, nod);
      k.head_up = project_onto_plane (tilted (plumb, s.right, .33f * bank),
                                      k.head_forward);
      k.head = moved (
        moved (k.neck, k.head_up, .15f * u::m), k.head_forward, .013f * u::m);
      k.scarf_pitch = std::max (
        radians_t {}, w.cloth_pitch + scaled (.82f * u::rad, s.speed));
      k.scarf_sway = w.cloth_sway - .6f * bank;
      k.pack_roll = -.29f * bank;
      k.pack_lift = scaled ((.015f - .009f * load) * u::m, s.push);
      k.strap_swing = std::max (
        radians_t {}, -.59f * w.cloth_pitch + scaled (.32f * u::rad, s.speed));
      k.focus = .75f * s.speed;
      for (int i = 0; i < 2; ++i) {
        const int side = i ? 1 : -1;
        k.hip[i] = moved (k.pelvis, k.right, side * size::hip_width);
        k.knee[i] =
          bend (k.hip[i],
                k.ankle[i],
                size::thigh,
                size::shin,
                direction_value (feet[i].sole) +
                  direction_value (s.right) * (.18f * side + .64f * edge));
        const auto mid =
          moved (k.ankle[i], feet[i].instep, -size::ankle_height);
        k.heel[i] = moved (mid, feet[i].sole, -.07f * u::m);
        k.toe[i] = moved (mid, feet[i].sole, .19f * u::m);
        k.shoulder[i] = moved (moved (k.neck, k.chest_up, -.07f * u::m),
                               across,
                               side * size::shoulder_width);
        ski_arm (k, w, s, i, tuck, basket && !i);
      }
      hold_equipment (k, w, across, time, basket);
      return k;
    }

    AvatarSkeleton boarding (const WalkerPose& w, seconds_t time, bool basket) {
      namespace size = avatar_size;
      auto s = stroke (w);
      const auto edge = s.edge.numerical_value_in (one);
      const auto normal =
        direction_value (w.ground_normal)[1] > .50f ? w.ground_normal : s.up;
      const auto up = blend_dir (normal, s.up, s.air);
      const auto nose = project_onto_plane (s.forward, up);
      const auto across = cross_dir (up, nose);
      const auto deck = moved (w.position, up, .10f * u::m);
      AvatarSkeleton k;
      k.body = w.body;
      k.board = AvatarSkeleton::Board { deck, nose, up };

      // Left foot over the front truck. Open the shoulders toward the
      // nose but keep the hips across the deck and the eyes on the line.
      k.forward = across;
      k.right = -nose;
      k.up = up;
      const auto crouch = scaled (.08f * u::m, s.speed) +
                          scaled (.11f * u::m, s.brake) +
                          scaled (.16f * u::m, s.air) + w.landing_dip +
                          scaled (.025f * u::m, s.push) * libm::cos (s.cycle);
      k.pelvis = moved (deck,
                        along (up, .82f * u::m - crouch) +
                          along (across, (.17f * edge - .11f) * u::m) -
                          along (nose, scaled (.09f * u::m, s.brake)));
      const auto chest = yawed_dir (s.forward, (.83f + .18f * edge) * u::rad);
      k.chest_up =
        tilted (tilted (s.up, s.right, (.26f + .32f * edge) * u::rad),
                s.forward,
                .12f * u::rad + scaled (.22f * u::rad, s.air));
      const auto shoulders = cross_dir (k.chest_up, chest);
      k.chest_forward = cross_dir (shoulders, k.chest_up);
      k.waist = moved (k.pelvis, up, .10f * u::m);
      k.chest =
        moved (k.waist, k.chest_up, .27f * u::m + rib_lift (w.body, time));
      k.neck = moved (k.chest, k.chest_up, .215f * u::m);
      const auto gaze =
        yawed_dir (s.forward, .24f * edge * u::rad + .5f * w.look_aside);
      k.head_forward = tilted (gaze, s.up, .65f * w.look_pitch);
      k.head_up = project_onto_plane (s.up, k.head_forward);
      k.head = moved (k.neck, k.head_up, .15f * u::m);
      k.scarf_pitch = w.cloth_pitch + scaled (.65f * u::rad, s.speed);
      k.scarf_sway = w.cloth_sway;

      // Spread both arms for balance as the board banks or leaves the ground.
      s.forward = chest;
      s.right = cross_dir (s.up, chest);
      s.push = {};
      s.air = std::max (s.air, .48f * blend_weight[one]);
      for (int i = 0; i != 2; ++i) {
        const int side = i ? 1 : -1;
        const auto boot = tilted (across, nose, (i ? -.10f : .48f) * u::rad);
        const auto sole = moved (
          deck, along (nose, -side * .225f * u::m) - along (boot, .06f * u::m));
        k.heel[i] = moved (sole, boot, -.07f * u::m);
        k.toe[i] = moved (sole, boot, .19f * u::m);
        k.ankle[i] = moved (sole, up, size::ankle_height);
        k.hip[i] = moved (k.pelvis, k.right, side * size::hip_width);
        k.knee[i] = bend (k.hip[i],
                          k.ankle[i],
                          size::thigh,
                          size::shin,
                          direction_value (boot));
        k.shoulder[i] = moved (moved (k.neck, k.chest_up, -.07f * u::m),
                               shoulders,
                               side * size::shoulder_width);
        skate_arm (k, s, i, basket && !i, magnitude_t {});
      }
      hold_equipment (k, w, shoulders, time, basket);
      return k;
    }

    AvatarSkeleton skating (const WalkerPose& w, seconds_t time, bool basket) {
      namespace size = avatar_size;
      const auto s = stroke (w);
      const auto feet = blades (w, s);
      const auto edge = s.edge.numerical_value_in (one);
      const auto stop = w.runners.stop_side ();
      const auto drift =
        scaled (libm::sin (s.cycle + .78f * u::rad) * one, s.push);
      const auto swing =
        scaled (libm::cos (s.cycle - .25f * u::rad) * one, s.push);
      const auto lean = .072f * u::rad + scaled (.37f * u::rad, s.speed) +
                        scaled (.21f * u::rad, s.push) -
                        scaled (.19f * u::rad, s.brake, s.speed) +
                        scaled (.29f * u::rad, s.air) - .14f * w.cloth_pitch;
      const auto bank = (.37f * edge - .106f * scalar_value (drift)) * u::rad;
      const auto yaw = -.236f * u::rad * scalar_value (swing) +
                       scaled (stop * .55f * u::rad, s.brake) +
                       .14f * edge * u::rad;
      const auto rotated = yawed_dir (s.forward, yaw);
      // Sink onto the gliding skate. Rise into the transfer just as
      // the other leg finishes extending, not after it has left the ice.
      const auto transfer = -libm::cos (2.f * s.cycle - .52f * u::rad);
      AvatarSkeleton k;
      k.body = w.body;
      k.skates = true;
      k.forward = yawed_dir (s.forward,
                             .15f * u::rad * scalar_value (swing) +
                               scaled (stop * .80f * u::rad, s.brake));
      k.up = tilted (s.up, s.right, bank * .46f);
      k.right = cross_dir (k.up, k.forward);
      k.forward = cross_dir (k.right, k.up);
      const auto hips = moved (
        w.position,
        along (s.right, (.225f * edge - .129f * scalar_value (drift)) * u::m) -
          along (s.forward,
                 .026f * u::m + scaled (.092f * u::m, s.speed) +
                   scaled (.095f * u::m, s.brake)));
      auto rise = .987f * u::m - scaled (.104f * u::m, s.speed) -
                  scaled ((.058f + .033f * transfer) * u::m, s.push) -
                  scaled (.135f * u::m, s.brake) -
                  .082f * std::abs (edge) * u::m - w.landing_dip;
      // Lower the hips before the IK solve. Even at full extension the
      // supporting edge must stay planted and the knee must keep its bend.
      for (int i = 0; i != 2; ++i) {
        k.ankle[i] = moved (
          feet[i].contact, feet[i].instep, size::ankle_height + skate_runner);
        const auto hip = moved (hips, k.right, (i ? 1 : -1) * size::hip_width);
        const auto delta = k.ankle[i] - hip;
        const auto span = length (plan (delta));
        constexpr meters_t reach = .975f * (size::thigh + size::shin);
        rise = std::min (
          rise,
          y_of (delta) +
            sqrt (std::max (0.f * u::m2, reach * reach - span * span)));
      }
      k.pelvis = moved (hips, s.up, rise);
      k.chest_up =
        tilted (tilted (s.up, yawed_dir (s.right, yaw), bank), rotated, lean);
      const auto across = cross_dir (k.chest_up, rotated);
      k.chest_forward = cross_dir (across, k.chest_up);
      k.waist = moved (k.pelvis, k.up, .10f * u::m);
      k.chest =
        moved (k.waist, k.chest_up, .27f * u::m + rib_lift (w.body, time));
      k.neck = moved (k.chest,
                      blend_dir (k.chest_up, s.up, .24f * blend_weight[one]),
                      .215f * u::m);
      const auto gaze =
        yawed_dir (s.forward,
                   edge * .24f * u::rad +
                     std::tanh (radians_value (w.look_aside)) * u::rad);
      const auto nod = std::clamp<radians_t> (
                         w.look_pitch * .65f, -.45f * u::rad, .48f * u::rad) -
                       lean * .18f;
      k.head_forward = tilted (gaze, s.up, nod);
      k.head_up = project_onto_plane (tilted (s.up, s.right, .36f * bank),
                                      k.head_forward);
      k.head = moved (
        moved (k.neck, k.head_up, .15f * u::m), k.head_forward, .015f * u::m);
      k.scarf_pitch = std::max (
        radians_t {}, w.cloth_pitch + scaled (.64f * u::rad, s.speed));
      k.strap_swing = std::max (
        radians_t {}, -.7f * w.cloth_pitch + scaled (.29f * u::rad, s.speed));
      k.pack_roll = -.33f * bank;
      k.scarf_sway = w.cloth_sway - .66f * bank;
      k.pack_lift = scaled ((.014f - .011f * transfer) * u::m, s.push);
      k.focus = .65f * std::max (s.brake, s.speed);

      for (int i = 0; i != 2; ++i) {
        const int side = i ? 1 : -1;
        k.hip[i] = moved (k.pelvis, k.right, side * size::hip_width);
        k.knee[i] =
          bend (k.hip[i],
                k.ankle[i],
                size::thigh,
                size::shin,
                direction_value (feet[i].sole) +
                  direction_value (s.right) * (.135f * side + .54f * edge));
        const auto sole =
          moved (k.ankle[i], feet[i].instep, -size::ankle_height);
        k.heel[i] = moved (sole, feet[i].sole, -.07f * u::m);
        k.toe[i] = moved (sole, feet[i].sole, .19f * u::m);

        k.shoulder[i] = moved (moved (k.neck, k.chest_up, -.07f * u::m),
                               across,
                               side * size::shoulder_width);
        skate_arm (k, s, i, basket && !i, swing);
      }
      hold_equipment (k, w, across, time, basket);
      return k;
    }
  }

  RunnerContacts ski_contacts (const WalkerPose& walker) {
    return avatar_pose::ski_edges (walker, avatar_pose::skiing_stroke (walker));
  }

  RunnerContacts skate_blades (const WalkerPose& walker) {
    return avatar_pose::blades (walker, avatar_pose::stroke (walker));
  }

  blend_weight_t eye_blink (seconds_t time, blend_weight_t fatigue) {
    using avatar_pose::ease;
    const seconds_t blink_at = fmod (time, 13.7f * u::s);
    const auto open =
      .138f * u::s + avatar_pose::scaled (.100f * u::s, fatigue);
    const auto blink = [blink_at, open] (seconds_t at) {
      // Rapid closure, contact for a complete film frame, slower lift.
      const auto t = blink_at - at;
      return t < seconds_t {} ? ease (-.078f * u::s, -.017f * u::s, t)
                              : ease (open, .020f * u::s, t);
    };
    return std::max ({ blink (3.28f * u::s),
                       blink (7.77f * u::s),
                       blink (8.02f * u::s),
                       blink (11.f * u::s) });
  }

  void fit_strap_grip (AvatarSkeleton& k, const displacement_t& offset) {
    using namespace avatar_pose;
    const auto pole = displacement_value (k.elbow[1] - k.shoulder[1]);
    k.wrist[1] =
      moved (k.wrist[1], StrapFrame (k).place (scaled (offset, k.strap_hold)));
    k.elbow[1] = bend (k.shoulder[1],
                       k.wrist[1],
                       avatar_size::upper_arm,
                       avatar_size::forearm,
                       pole);
  }

  position_t hand_grip (const AvatarSkeleton& k, int i) {
    using namespace avatar_pose;
    return moved (k.wrist[i], palm (k.hand[i] ? *k.hand[i] : free_hand (k, i)));
  }

  bool high_five (AvatarSkeleton& a,
                  scale_factor_t size_a,
                  AvatarSkeleton& b,
                  scale_factor_t size_b,
                  displacement_t to_b) {
    using namespace avatar_pose;
    const auto weight = ease (.25f * blend_weight[one],
                              .85f * blend_weight[one],
                              std::min (a.wave, b.wave));
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const auto flat = to_b - along (up, y_of (to_b));
    if (weight <= blend_weight_t {} || flat.magnitude () < .01f * u::m)
      return false;
    const auto across = direction_of (flat);
    if (dot (direction_value (a.forward), direction_value (across)) < .35f ||
        dot (direction_value (b.forward), direction_value (across)) > -.35f)
      return false;

    // Shift each shoulder by its wrist-to-palm offset. Split the horizontal
    // span in proportion to arm length, then take the lower reach ceiling.
    // Work relative to A's feet, never adding a hand to large map coordinates.
    const HandPose hand_a { up, -across }, hand_b { up, across };
    // The open palm's pad, not the empty centre of a closed grip. See
    // the .050 m ring of the hand loft in tools/figure/build.py.
    const auto pad = [] (HandPose hand) {
      return along (hand.fingers, .050f * u::m) -
             along (hand.knuckles, .024f * u::m);
    };
    const auto sa = size_a.numerical_value_in (one);
    const auto sb = size_b.numerical_value_in (one);
    const displacement_t root_a =
      (a.shoulder[1] - position_t {} + pad (hand_a)) * sa;
    const displacement_t root_b =
      to_b + (b.shoulder[1] - position_t {} + pad (hand_b)) * sb;
    const auto span = root_b - root_a;
    const auto level = span - along (up, y_of (span));
    const auto run = level.magnitude () / (sa + sb);
    constexpr auto reach =
      .99f * (avatar_size::upper_arm + avatar_size::forearm);
    if (run >= reach)
      return false;
    const auto rise = std::min (.32f * u::m, sqrt (reach * reach - run * run));
    const auto height =
      std::min (y_of (root_a) + rise * sa, y_of (root_b) + rise * sb);
    if (height < std::max (y_of (root_a) + .065f * u::m * sa,
                           y_of (root_b) + .065f * u::m * sb))
      return false;
    const auto contact =
      root_a + level * (sa / (sa + sb)) + along (up, height - y_of (root_a));
    const auto meet =
      [weight, pad] (AvatarSkeleton& k, displacement_t target, HandPose hand) {
        k.strap_hold = {};
        grasp (k,
               1,
               moved ({}, target - pad (hand) + palm (hand)),
               hand,
               direction_value (k.right) - direction_value (k.up),
               weight);
        k.relax[1] += weight;
      };
    meet (a, contact / sa, hand_a);
    meet (b, (contact - to_b) / sb, hand_b);
    return true;
  }

  void take_handle (AvatarSkeleton& k,
                    int hand,
                    displacement_t offset,
                    blend_weight_t weight) {
    if (weight <= blend_weight_t {})
      return;
    using namespace avatar_pose;
    const auto target = moved (position (Vec3 ()), offset);
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const auto out = hand ? k.right : -k.right;
    const auto down = ease (1.23f * u::m, .9f * u::m, y_of (target));
    const auto tilt = mix (-.22f * u::rad, -1.35f * u::rad, down);
    grasp (k,
           hand,
           target,
           { tilted (k.forward, up, tilt), out },
           direction_value (out) * .46f - direction_value (up) -
             direction_value (k.forward) * .49f,
           weight);
  }

  position_t bowl_in_hand (const AvatarSkeleton& k) {
    using namespace avatar_pose;
    return moved (hand_grip (k, 0),
                  along (k.right, .094f * u::m) +
                    displacement ({}, -.04f * u::m, {}));
  }

  void eat_from_bowl (AvatarSkeleton& k, Spoonful meal) {
    if (!meal.lifted ())
      return;
    using namespace avatar_pose;
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    const auto t = meal.age;
    const auto weight =
      scaled (ease (seconds_t {}, .76f * s, t), ease (8.53f * s, 7.64f * s, t));
    const auto stroke = [=] (seconds_t at) {
      return scaled (ease (at, at + .85f * s, t),
                     ease (at + 2.37f * s, at + 1.26f * s, t));
    };
    const auto bite = std::max (stroke (1.09f * s), stroke (4.72f * s));
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const auto& right = k.right;
    const auto& front = k.forward;
    const auto left =
      moved (k.chest,
             along (front, .295f * m) - along (right, .166f * m) -
               along (up, mix (.139f * m, .091f * m, bite)));
    grasp (k,
           0,
           left,
           { tilted (front, up, .37f * u::rad), -right },
           -direction_value (right) * .46f - direction_value (up),
           weight);
    const auto mouth = moved (
      k.neck, along (k.head_forward, .154f * m) + along (k.head_up, .093f * m));
    const auto soup = moved (bowl_in_hand (k), up, .057f * m);
    const auto arc = scaled (.211f * m, bite, complement (bite));
    const auto aim = moved (mix (soup, mouth, bite), front, arc);
    const auto axis = tilted (
      tilted (-right, front, mix (.41f * u::rad, -1.13f * u::rad, bite)),
      up,
      mix (-.44f * u::rad, .24f * u::rad, bite));
    const auto hand = project_onto_plane (
      tilted (front, up, mix (.16f * u::rad, .97f * u::rad, bite)), axis);
    grasp (k,
           1,
           moved (aim, -axis, SpoonFrame::reach),
           { hand, cross_dir (axis, hand) },
           direction_value (right) * .36f - direction_value (up) -
             direction_value (front) * .26f,
           weight);
    k.spoon = SpoonFrame { axis };
    k.mouth_open =
      ease (.71f * blend_weight[one], .96f * blend_weight[one], bite);
    k.focus = std::max (k.focus, .88f * bite);
    k.eyes_aside = scaled (k.eyes_aside, complement (bite));
    k.eyes_closed = std::max (
      k.eyes_closed,
      .92f * ease (.86f * blend_weight[one], 1.f * blend_weight[one], bite));
  }

  AvatarSkeleton pose_on_ground (const WalkerPose& source,
                                 seconds_t time,
                                 bool carrying_basket,
                                 const mov::WalkingGround* terrain,
                                 position_t origin,
                                 const mov::TrunkField* obstacles,
                                 meters_t immersion,
                                 scale_factor_t stature) {
    using namespace avatar_pose;
    namespace size = avatar_size;
    AvatarSkeleton k;
    k.body = source.body;
    auto walker = source;
    const auto scale = stature.numerical_value_in (one);
    const auto cycle = std::sqrt (scale);
    walker.velocity /= cycle;
    walker.vertical_speed /= cycle;
    walker.airborne /= cycle;
    walker.turn_speed *= cycle;

    const direction_t up = unit_direction (Vec3 (0, 1, 0));
    const direction_t forward =
      level_dir (walker.heading, unit_direction (Vec3 (0, 0, 1)));
    if (walker.carry.carried_by) {
      // Sit across the forearms, knees bent and arms out for balance.
      HoldPose h;
      h.facing = h.sole = forward;
      h.gaze = direction_value (forward);
      h.body = walker.body;
      h.pelvis = moved (walker.position, up, .83f * u::m);
      h.lean = -.33f * u::rad;
      for (int i : { 0, 1 }) {
        const auto side =
          i ? cross_dir (up, forward) : -cross_dir (up, forward);
        h.ankle[i] =
          moved (h.pelvis,
                 along (forward, .39f * u::m) + along (side, .14f * u::m) -
                   along (up, (.39f + .08f * i) * u::m));
        h.wrist[i] = moved (h.pelvis,
                            along (side, .53f * u::m) + along (up, .6f * u::m) +
                              along (forward, .12f * u::m));
        h.elbow_pole[i] = direction_value (side) - direction_value (up);
        h.knee_pole[i] = direction_value (forward) + direction_value (up);
      }
      return pose_holding (h);
    }
    const direction_t right = cross_dir (up, forward);

    if (walker.swimming)
      return swim (walker, up, forward, right, immersion / scale);
    if (walker.runners.skating ())
      return skating (walker, time, carrying_basket);

    // The capsule follows the continuous field. A rendered triangle
    // can bridge a dip or cut through a crest by more than a boot's
    // reach. Carry the whole pose to the mesh before solving the legs.
    // Preserve step easing, let go smoothly in flight and never pull
    // someone standing on a rock down into the rock.
    if (terrain) {
      const auto world = origin + walker.position.delta_from_zero () * scale;
      const meters_t land = terrain->height (plan (world));
      const meters_t gap = y_of (world) - land;
      const auto contact = terrain->contact (plan (world));
      meters_t rise = contact.height - land;
      if (walker.runners.skiing () &&
          direction_value (contact.normal)[1] > .55f) {
        // A rigid ski bridges a dip. Fit a chord through the front and
        // rear running surfaces, supporting the binding over a crest.
        const auto axis = project_onto_plane (forward, contact.normal);
        constexpr meters_t span = .68f * u::m;
        const auto tip = [&] (int end) {
          const auto at = plan (moved (world, axis, end * span));
          return terrain->contact (at).height;
        };
        const meters_t front = tip (1), rear = tip (-1);
        const meters_t dip = (front + rear) * .5f - contact.height;
        rise += std::clamp (dip, meters_t {}, .12f * u::m);
        const auto dy = (front - rear) / (2 * span);
        const auto axis_y = direction_value (axis)[1];
        const auto pitch =
          std::clamp (dy.numerical_value_in (one) - axis_y, -.20f, .20f);
        walker.ground_normal = tilted (contact.normal, axis, -pitch * u::rad);
      }
      const auto follow = walker.grounded
                            ? ease (.15f * u::m, .01f * u::m, gap / scale)
                            : ease (1.5f * u::m, .05f * u::m, gap / scale);
      // During a pause a tile can rise before the next capsule step.
      // Beyond step height neither boot could recover on its own.
      const meters_t lift = gap < -mov::Character::step_height * scale
                              ? rise - gap
                              : std::max (scaled (rise, follow),
                                          rise - std::max (gap, meters_t {}));
      walker.position = moved (walker.position, up, lift / scale);
    }

    if (walker.runners.skiing ())
      return skiing (walker, time, carrying_basket);
    if (walker.runners.boarding ())
      return boarding (walker, time, carrying_basket);

    // Gait weights: how much the body moves at all, how much of that is a
    // run, how much it steps round on the spot, and how far into the air
    // it is. The stride speed holds its last value through the air, so a
    // jump folds the legs out of the gait they left the ground in.
    constexpr auto part = proportion[one];
    const speed_t speed = walker.stride_speed;
    const radians_per_second_t turn = walker.turn_speed;
    // The smoothed stride still has energy when braking reaches zero.
    // Close the stance before the velocity loses its direction, also
    // when a reversal passes through zero in a single frame.
    const speed_t pace =
      libm::hypot (x_of (walker.velocity), z_of (walker.velocity));
    const blend_weight_t moving =
      ease (.045f * u::m / u::s, 1.40f * u::m / u::s, std::min (pace, speed));
    const auto shifting =
      ease (.015f * u::m / u::s, .46f * u::m / u::s, std::min (pace, speed));
    const blend_weight_t running = ease (
      Walker::walk_speed + .2f * u::m / u::s, .86f * Walker::run_speed, speed);
    const blend_weight_t stepping =
      scaled (ease (0.1f * (u::rad / u::s), 2.2f * (u::rad / u::s), abs (turn)),
              complement (moving));
    const blend_weight_t gait = std::max (moving, stepping);
    const blend_weight_t air =
      walker.grounded ? 0.0f * blend_weight[one]
                      : ease (0.0f * u::s,
                              mix (.205f * u::s, .15f * u::s, moving),
                              walker.airborne);
    const blend_weight_t falling =
      ease (0.0f * (u::m / u::s), -5.0f * (u::m / u::s), walker.vertical_speed);
    const blend_weight_t tuck = scaled (air, complement (falling));
    const blend_weight_t rise = ease (
      0.0f * (u::m / u::s), mov::Character::jump_speed, walker.vertical_speed);
    const blend_weight_t push_off =
      walker.grounded
        ? blend_weight_t {}
        : scaled (
            rise,
            ease (0.f * u::s, .065f * u::s, walker.airborne),
            complement (ease (.065f * u::s, .16f * u::s, walker.airborne)));
    const blend_weight_t resting =
      scaled (complement (gait), complement (tuck));
    // Settle into a squat with both soles still planted. On the run
    // the same reach shortens to a passing stoop.
    const seconds_t reach_age =
      walker.lift ? walker.lift->age : walker.pick_age;
    const auto picking = !walker.hose && !walker.rod && !walker.rope_end &&
                         !walker.holding_phone && !walker.canteen &&
                         reach_age < WalkerPose::pick_time;
    const auto reach =
      picking ? scaled (ease (0.f * u::s, .30f * u::s, reach_age),
                        ease (WalkerPose::pick_time, .54f * u::s, reach_age),
                        complement (air))
              : blend_weight_t {};
    const bool free = !picking && !walker.hose && !walker.rod &&
                      !walker.rope_end && !walker.holding_phone &&
                      !walker.canteen;
    const auto tend = free
                        ? scaled (ease (0.f * part, 1.f * part, walker.tending),
                                  complement (moving),
                                  complement (air))
                        : blend_weight_t {};
    const auto bite =
      free ? scaled (walker.bite.numerical_value_in (one) * blend_weight[one],
                     complement (air))
           : blend_weight_t {};
    // A long load fixes both hand heights. Sink the hips as it comes
    // down, through the whole transfer, even at the end of a stride.
    const auto crouch =
      ease (meters_t {}, mov::Character::crouch_depth, walker.crouch_drop);
    const blend_weight_t stoop =
      walker.lift
        ? std::clamp (
            scalar_value ((1.035f * u::m - y_of (walker.lift->centre)) /
                          (.79f * u::m)),
            0.f,
            1.f) *
            blend_weight[one]
        : std::max (tend,
                    scaled (reach,
                            ease (.68f * u::s, .35f * u::s, reach_age),
                            complement (.69f * moving)));
    const auto adjust =
      !free || tend > blend_weight_t {} || bite > blend_weight_t {}
        ? proportion_t {}
        : walker.adjusting_pack;
    // Slow both ends of a relaxed reach. At the top the fist stays
    // closed while the webbing loads, and the neck follows the shrug.
    const auto settle = [adjust] (proportion_t start, proportion_t end) {
      const auto x =
        std::clamp (scalar_value ((adjust - start) / (end - start)), 0.f, 1.f);
      return x * x * x * (10.f + x * (6.f * x - 15.f)) * blend_weight[one];
    };
    const auto take_strap = settle (0.f * part, .76f * part);
    const auto hoist = settle (.65f * part, 1.f * part);
    // A clip may lead into its first strike from a negative phase.
    // Wrap it here too, before either half of the two-foot solve.
    const proportion_t phase =
      walker.stride_phase -
      std::floor (walker.stride_phase.numerical_value_in (one)) * part;
    const magnitude_t breath = breathing_wave (k.body, time);
    const auto lift_ribs = rib_lift (k.body, time);

    // Let the angler settle onto one leg. A taut line rocks the weight
    // back toward the heels. Keep this in the ground solve so neither
    // boot slides when the shoulders turn or the rod lifts.
    const auto fishing =
      walker.rod ? scaled (resting, complement (air), rod_grip (*walker.rod))
                 : blend_weight_t {};
    const magnitude_t sway =
      walker.rod ? libm::sin (time * (0.6f * u::rad / u::s)) * one : 0.f * one;
    // Foot contact braces the body immediately. Residual effort,
    // a close pass or a cold swim can keep it alert at a standstill.
    const auto tension =
      std::max (k.body.tension,
                walker.tension.numerical_value_in (one) * blend_weight[one]);
    const auto stand = scaled (
      resting, complement (air), complement (stoop), complement (fishing));
    const auto& posture = k.body.posture;
    // Pressure shifts between the feet without changing either
    // footprint. In a preview without a live body, breathe into
    // the same support instead of simulating a transfer on draw.
    const auto pressure =
      k.body.active
        ? posture.support
        : (.56f + .11f * scalar_value (breath)) * control_signal[one];
    const auto balance = scaled (pressure, stand);
    const auto fore = scaled (posture.fore, stand);
    const auto redistributing = scaled (posture.adjustment, stand);
    const auto loose = scaled (stand, complement (tension));
    const auto ready = scaled (stand, tension);
    const auto tired = scaled (k.body.fatigue, loose);
    const auto winded = scaled (
      ease (.31f * blend_weight[one], .80f * blend_weight[one], k.body.depth),
      stand,
      complement (bite),
      complement (take_strap));
    // A cast is a short transfer from heel to forefoot. The sustained
    // counterweight belongs to a hooked fish. Keeping these separate
    // prevents the entire torso from snapping through with the rod tip.
    const auto pull = [&] {
      if (!walker.rod)
        return blend_weight_t {};
      const auto& rod = *walker.rod;
      const auto brace =
        ease<radians_t> (.57f * u::rad, 1.14f * u::rad, rod.raise);
      if (rod.fish_on)
        return scaled (fishing, brace);
      const auto windup =
        .65f * ease<radians_t> (.38f * u::rad, 1.90f * u::rad, rod.raise);
      return scaled (
        fishing, mix (windup, brace, ease (.03f * part, .32f * part, rod.out)));
    }();

    const GaitTiming timing =
      gait_timing (speed, turn, forward, walker.velocity, walker.ground_normal);
    const auto hill = scaled (timing.hill, moving);
    const auto uphill = std::max (0.f * one, timing.incline);
    const direction_t travel = timing.travel;
    const magnitude_t alignment =
      dot (direction_value (travel), direction_value (forward)) * one;
    const magnitude_t sideways =
      dot (direction_value (travel), direction_value (right)) * one;
    const blend_weight_t drive = ease (.15f * one, .85f * one, alignment);
    const blend_weight_t reverse = ease (-.15f * one, -.85f * one, alignment);

    // Open the hips to walk on the diagonal, leaving the gaze free.
    // Backing diagonally reverses that twist. Straight across, switch
    // to short, wide shuffling steps so the boots can pass one another.
    const radians_t open = scaled (1.23f * u::rad * scalar_value (sideways) *
                                     scalar_value (alignment),
                                   moving);
    const direction_t leg_way = yawed_dir (forward, open);
    const direction_t leg_side = yawed_dir (right, open);
    // During a pivot the velocity can reverse in a frame. A tiny
    // residual sideways velocity should not replace a planted step
    // with an airborne shuffle.
    const blend_weight_t lateral =
      scaled (ease (.08f * one,
                    .95f * one,
                    std::abs (dot (direction_value (leg_side),
                                   direction_value (travel))) *
                      one),
              complement (stepping));
    const proportion_t walk_duty =
      (0.62f - 0.03f * speed_value (std::min (speed, 3.2f * (u::m / u::s)))) *
      part;
    const proportion_t duty = mix (mix (mix (walk_duty, .50f * part, hill),
                                        mix (.275f * part, .21f * part, hill),
                                        running),
                                   mix (.275f * part, .153f * part, running),
                                   lateral);
    const seconds_t per_cycle =
      timing.rate > 1e-4f / u::s ? 1.0f / timing.rate : 0.0f * u::s;
    // Finish closing the stance with zero relative velocity. During
    // braking the filtered cadence can still be high enough to swing
    // a trailing foot past the standing one in the last frame.
    const auto braking = ease (speed_t {},
                               std::max (.84f * speed, .20f * u::m / u::s),
                               std::min (speed, pace));
    const meters_t stride = scaled (speed * per_cycle, braking);
    // Shift the interval uphill. The low foot can push off before
    // reaching the limit of the leg, even on a steep climb.
    const meters_t climb =
      scaled (.18f * u::m * scalar_value (timing.incline), moving);

    // A sharp cut needs a wider base. The heading can also turn
    // faster than the path bends, so limit the predicted arc under
    // way. In a pivot the boots still counter the entire turn.
    const auto corner =
      ease (2.4f * u::rad / u::s, 4.5f * u::rad / u::s, abs (turn));
    const radians_t arc_turn = scaled (
      turn * per_cycle, gait, complement (.64f * scaled (corner, moving)));
    // A runner lands under the hips and pushes off behind them.
    const meters_t back =
      scaled (mix (.090f * u::m, .148f * u::m, running), moving, drive);
    const meters_t lift =
      scaled (.026f * u::m, shifting) +
      scaled (mix (.053f * u::m, .363f * u::m, running), moving) +
      scaled (0.065f * u::m, stepping);
    // Take the rod in the existing stance. Widening the track here
    // slides both planted soles sideways during the pickup.
    const meters_t track =
      mix (.124f * u::m, mix (.075f * u::m, .282f * u::m, lateral), moving) +
      scaled (.040f * u::m, corner);

    // Heights on the ground plane the walker stands on.
    const direction_t ground_normal =
      direction_value (walker.ground_normal)[1] < 0.5f ? up
                                                       : walker.ground_normal;
    const auto ground = [&] (const position_t& at) -> meters_t {
      const Vec3& n = direction_value (ground_normal);
      return y_of (walker.position) -
             (n[0] * (x_of (at) - x_of (walker.position)) +
              n[2] * (z_of (at) - z_of (walker.position))) /
               n[1];
    };

    // A loaded heel accelerates off the ground. Keep that angular
    // velocity as the toe leaves the floor, or the knee folds twice.
    const auto heel_roll = [&] (proportion_t t) -> magnitude_t {
      const auto load = scaled (duty, mix (.48f * part, .36f * part, running));
      const magnitude_t shape = scaled (.77f * one, running);
      const magnitude_t x = (t - duty) / load;
      if (t <= duty) {
        const auto rock = std::max (0.f * one, 1.f * one + x);
        return rock * rock * (1.f * one - shape * x);
      }
      // The slope of the rocker at release is 2 - shape. Let it coast
      // for a fraction of the swing while the ankle starts to unfold.
      const magnitude_t u = (t - duty) / (1.f * part - duty);
      const auto release = mix (.55f * one, .31f * one, running);
      const auto settle = std::max (0.f * one, 1.f * one - u / release);
      return scaled (1.f * one, ease (.55f * one, 0.f * one, u)) +
             (2.f * one - shape) * x * settle * settle;
    };

    // Feet: a planted foot moves backward under the body at ground speed
    // and turns against the body as it turns; a swinging foot arcs
    // forward and lands toe-up on its heel. A runner's foot kicks up
    // behind, comes through under a high knee, and reaches out to land.
    radians_t pitch[2];
    direction_t sole_way[2], sole_up[2];
    // How much each foot hangs from its shin rather than keeping to the
    // ground: a runner's through the swing.
    blend_weight_t hang[2];
    blend_weight_t free_foot[2] {};
    for (int i = 0; i < 2; ++i) {
      const int side = i == 0 ? -1 : 1;
      const proportion_t t =
        std::fmod (phase.numerical_value_in (one) + (i == 0 ? 0.0f : 0.5f),
                   1.0f) *
        part;
      proportion_t offset {};
      meters_t raise {};
      const blend_weight_t roll_weight =
        scaled (std::max (moving, .30f * shifting), complement (.9f * lateral));
      const radians_t strike =
        scaled (mix (mix (.22f * u::rad, .095f * u::rad, running),
                     -.39f * u::rad,
                     reverse),
                roll_weight);
      const radians_t push =
        scaled (mix (mix (.633f * u::rad, .77f * u::rad, running),
                     -.17f * u::rad,
                     reverse),
                roll_weight);
      hang[i] = 0.0f * blend_weight[one];
      if (t < duty) {
        const proportion_t u = (t / duty).numerical_value_in (one) * part;
        offset = duty * .5f - t;
        pitch[i] = scaled (strike, ease (.22f * part, 0.f * part, u));
      } else {
        const proportion_t u =
          ((t - duty) / (1.0f * part - duty)).numerical_value_in (one) * part;
        const blend_weight_t swung = ease (0.0f * part, 1.0f * part, u);
        free_foot[i] =
          scaled (std::max (shifting, gait),
                  ease (0.0f * part, mix (.18f * part, .11f * part, hill), u),
                  complement (ease (
                    mix (.70f * part, .862f * part, running), 1.0f * part, u)));
        const proportion_t recover = .22f * scalar_value (uphill) * part;
        hang[i] = scaled (
          running,
          moving,
          drive,
          ease (0.f * part, .23f * part, u),
          complement (ease (.70f * part - recover, .975f * part - recover, u)));
        const proportion_t swung_mid =
          (swung.numerical_value_in (one) - 0.5f) * part;
        // Match the planted foot's backward velocity at both ends. The
        // heel folds up behind the knee early, then reaches low to land.
        // Cubic Hermite interpolation with equal endpoint tangents.
        // The extra sweep peaks outside the support interval, leaving
        // time for a high knee and for the foot to retract before impact.
        const proportion_t sweep = u * (1.0f - u.numerical_value_in (one)) *
                                   (2.0f * u.numerical_value_in (one) - 1.0f);
        // Retract the reaching heel before contact. On hills and in
        // shuffles limit the trailing excursion the same way.
        const magnitude_t edge =
          (2.0f * u.numerical_value_in (one) - 1.0f) * one;
        const proportion_t tangent = mix (
          sweep,
          sweep * scalar_value (edge) * scalar_value (edge),
          std::max ({ lateral, hill, ease (.52f * part, .86f * part, u) }));
        offset =
          scaled (duty, swung_mid) + scaled (1.0f * part - duty, tangent);
        const radians_t arc = scaled (PI * u::rad, u);
        // After the high-knee pass keep enough clearance for the
        // reaching heel. It should not drag the pelvis down in flight.
        const magnitude_t late = u.numerical_value_in (one) * one;
        const auto reach = scaled (2.85f * pow<8> (late), running);
        raise = lift * libm::sin (arc) * libm::sin (arc) *
                (1.f + .74f * libm::cos (arc) + scalar_value (reach));
        raise -= scaled (.61f * raise, running, complement (drive));
        // Let the recovering heel descend with the compressed pelvis
        // after a jump instead of folding through the back of the thigh.
        raise -= scaled (.19f * raise,
                         running,
                         ease (0.f * u::m, .14f * u::m, walker.landing_dip));
        pitch[i] = scaled (strike, ease (.60f * part, .94f * part, u));
      }
      pitch[i] -= push * scalar_value (heel_roll (t));
      // Travel on a chord through the stance arc. The lateral offset
      // follows the whole yaw, the displacement to mid-stance half of it.
      // As the boot rolls the ankle circles a fixed heel or toe.
      pitch[i] -= scaled (.36f * u::rad, push_off, complement (moving));
      const radians_t roll = pitch[i];
      const meters_t pivot =
        roll > radians_t {} ? 0.085f * u::m : -0.20f * u::m;
      const meters_t rock = pivot * (libm::cos (roll) - 1.0f) -
                            size::ankle_height * libm::sin (roll);
      const radians_t yaw = scaled (arc_turn, offset);
      const radians_t half = yaw * .5f;
      const scale_factor_t chord =
        (abs (half) < .001f * u::rad
           ? 1.0f
           : libm::sin (half) / radians_value (half)) *
        scale_factor[one];
      const meters_t along_stride =
        scaled (stride, offset) * chord.numerical_value_in (one);
      const displacement_t foot_offset =
        yawed_disp (along (travel, along_stride), half) +
        yawed_disp (along (leg_side, side * track) + along (leg_way, -back) +
                      along (travel, climb),
                    yaw) +
        along (forward, scaled (-side * .052f * u::m, complement (gait)));
      const position_t base_plan = moved (walker.position, foot_offset);
      meters_t floor = ground (base_plan);
      sole_up[i] = ground_normal;
      if (terrain && walker.grounded) {
        // Probe the neutral sole centre, not the rolling ankle. Its
        // contact plane stays put through heel strike and toe-off.
        const auto world = origin + base_plan.delta_from_zero () * scale;
        const auto mesh = terrain->contact (plan (world));
        const meters_t reach = .34f * u::m * scale;
        const auto step = mov::Character::step_height * scale;
        const meters_t gap = y_of (world) - mesh.height;
        const auto support = mov::Character::probe_objects (
          world,
          reach,
          obstacles,
          .09f * u::m * scale,
          { gap <= reach && gap >= -step, mesh.height, mesh.normal },
          step);
        if (support.found && mov::Character::walkable (support.normal)) {
          // Follow the step with the planted boot while the pelvis
          // eases up. A swinging boot only needs to clear the lip.
          const meters_t contact = (support.height - y_of (origin)) / scale;
          floor += scaled (contact - floor, complement (free_foot[i]));
          floor = std::max (floor, contact - raise);
          sole_up[i] = blend_dir (support.normal, ground_normal, free_foot[i]);
        }
      }
      const position_t base = at_height (plan (base_plan), floor);
      const radians_t turnout = scaled (side * .117f * u::rad, resting);
      sole_way[i] =
        project_onto_plane (yawed_dir (leg_way, yaw + turnout), sole_up[i]);
      const meters_t clearance =
        size::ankle_height * libm::cos (roll) + pivot * libm::sin (roll);
      k.ankle[i] = moved (base,
                          along (up, raise) + along (sole_way[i], rock) +
                            along (sole_up[i], clearance));
      if (terrain && walker.grounded) {
        // The boot can span several triangles. Its centre plane alone
        // lets the toe cut into the next uphill face, especially at 10x.
        // Keep the roll, but clear both ends before fitting the pelvis.
        const auto sole = tilted (sole_way[i], sole_up[i], roll);
        const auto instep = tilted (sole_up[i], sole_way[i], -roll);
        const auto bottom = moved (k.ankle[i], instep, -size::ankle_height);
        meters_t lift {};
        for (const auto end : { -.07f * u::m, .19f * u::m }) {
          const auto point = moved (bottom, sole, end);
          const auto world = origin + point.delta_from_zero () * scale;
          const auto h = terrain->contact (plan (world)).height;
          const meters_t rise = (h - y_of (world)) / scale;
          if (rise <= mov::Character::step_height)
            lift = std::max (lift, rise);
        }
        k.ankle[i] = moved (k.ankle[i], up, lift);
      }
    }

    // The pelvis turns forward on the side of the swinging leg, drops a
    // little on that side at a walk, and leans with the trunk. Into a
    // turn the whole body banks, as anything going round must.
    const radians_t cycle_angle = scaled (PI2 * u::rad, phase);
    const radians_t stance_angle = scaled (PI2 * u::rad, phase - duty * 0.5f);
    const radians_t hip_turn =
      open + scaled (.05f * u::rad, resting - stand) +
      scaled (.091f * u::rad, balance) +
      scaled (mix (.12f * u::rad, .18f * u::rad, running), moving) *
        scalar_value (alignment) * libm::cos (cycle_angle);
    const grade_t hip_tilt =
      0.015f * grade[one] + scaled (0.13f * grade[one], running, moving, drive);
    // Ease into a bank under lateral acceleration. A flick of the
    // mouse can demand a full turn in a frame. The first fraction of
    // that turn should barely disturb the shoulders.
    const magnitude_t lateral_g =
      ((speed * turn) / (standard_gravity * u::rad)).numerical_value_in (one) *
      one;
    const magnitude_t curve =
      (lateral_g * abs (lateral_g)) / (1.0f * one + lateral_g * lateral_g);
    // The straps already carry the decaying lateral impulse of a
    // change in direction. Let the rib cage counter that swing, so
    // the body commits to a corner a beat after the head turns.
    const radians_t bank =
      (.107f * u::rad * scalar_value (curve) - .27f * walker.cloth_sway) *
      (1.f - .5f * tuck.numerical_value_in (one));
    const direction_t hip_ahead = yawed_dir (forward, hip_turn);
    const direction_t hip_side = yawed_dir (right, hip_turn);
    const meters_t shift =
      -scaled (mix (.031f * u::m, .009f * u::m, running), gait) *
        libm::cos (stance_angle) -
      scaled (.031f * u::m, complement (gait) - stand) +
      scaled ((.068f + .064f * scalar_value (sway)) * u::m, fishing) +
      scaled (.105f * u::m, balance) - scaled (.09f * u::m, pull);
    const position_t pelvis_plan = moved (
      walker.position,
      along (right, shift + .33f * u::m * libm::sin (bank)) +
        along (forward,
               scaled (.030f * u::m, stand) + scaled (.026f * u::m, fore) -
                 scaled (.023f * u::m, balance) - scaled (.055f * u::m, pull)));
    // A staggered stance puts the two boots at quite different
    // distances from the hip sockets. Account for the vertical reach
    // spent on that horizontal gap before applying a pelvic tilt, or
    // the loaded knee can buckle on the transfer to the forward foot.
    const auto reach_cost = [&] (int i) {
      const auto socket =
        moved (pelvis_plan, hip_side, (i == 0 ? -1 : 1) * size::hip_width);
      const auto gap = plan (k.ankle[i] - socket);
      return dot (gap, gap) / (2.f * (size::thigh + size::shin));
    };
    const auto crossfall =
      std::clamp (scalar_value ((y_of (k.ankle[1]) - y_of (k.ankle[0]) +
                                 reach_cost (0) - reach_cost (1)) /
                                (2.f * size::hip_width)),
                  -.105f,
                  .105f);
    const grade_t hip_drop =
      scaled ((.039f - .016f * scalar_value (sway)) * grade[one],
              resting - stand) +
      scaled (crossfall * grade[one], stand) +
      scaled (.051f * grade[one], balance) -
      scaled (mix (0.06f * grade[one], 0.03f * grade[one], running), moving) *
        libm::cos (stance_angle);
    const direction_t body_up = unit_direction (normalized (
      direction_value (up) +
      direction_value (hip_ahead) * hip_tilt.numerical_value_in (one) +
      direction_value (hip_side) *
        (radians_value (bank) - hip_drop.numerical_value_in (one))));
    const direction_t body_right = cross_dir (body_up, hip_ahead);
    k.up = body_up;
    k.right = body_right;
    k.forward = cross_dir (body_right, body_up);

    // Pelvis height: dips as each foot strikes at a walk and at
    // mid-stance at a run, rides high through a run's flight, shifts over
    // the standing foot, and sinks into a landing.
    meters_t height =
      ground (walker.position) + 0.94f * u::m + scaled (.012f * u::m, resting) +
      scaled (.014f * u::m, stand) -
      scaled (mix (.014f * u::m, .044f * u::m, running), moving) -
      scaled (.092f * u::m, hill);
    const meters_t compression =
      scaled (.024f * u::m, complement (running), gait) *
        libm::cos (2.f * cycle_angle - .41f * u::rad) +
      scaled (.042f * u::m, running, moving) *
        libm::cos (2.f * stance_angle + .22f * u::rad);
    height -= compression;
    height -= scaled (walker.landing_dip, complement (.29f * running));
    // Slack in the straps lets the pack keep rising for a fraction of
    // a beat after the shoulders have started down.
    k.pack_lift = scaled (mix (.008f * u::m, .021f * u::m, running),
                          gait,
                          complement (tuck)) *
                    -libm::sin (2.0f * stance_angle - .44f * u::rad) +
                  scaled (.022f * u::m, tuck, complement (rise)) +
                  .12f * walker.landing_dip + scaled (.037f * u::m, hoist);
    // The loaded pack rocks once per pair of steps, but the free
    // ends of the webbing flick out after each impact. Phase-locking
    // both keeps their motion continuous across network snapshots.
    k.pack_roll = scaled (mix (.027f * u::rad, .060f * u::rad, running),
                          gait,
                          complement (tuck)) *
                    libm::sin (stance_angle - .71f * u::rad) -
                  bank * .19f + scaled (.05f * u::rad, hoist);
    k.strap_swing =
      scaled (
        mix (.105f * u::rad, .31f * u::rad, running), gait, complement (tuck)) *
        (1.0f + libm::sin (2.0f * stance_angle - .84f * u::rad)) +
      scaled (.38f * u::rad, tuck) + scaled (.28f * u::rad, hoist) +
      scaled (.72f * u::rad,
              ease (0.0f * u::m, .18f * u::m, walker.landing_dip));
    k.focus = std::max (
      { .53f * tension,
        .64f * k.body.arousal,
        scaled (.76f * blend_weight[one], moving, running),
        scaled (.64f * blend_weight[one], tuck),
        ease (0.0f * u::m, .18f * u::m, walker.landing_dip),
        scaled ((.21f - .17f * scalar_value (breath)) * blend_weight[one],
                resting) });
    height -= scaled (.027f * u::m, fishing) + scaled (.05f * u::m, pull);

    // Never ask a planted leg for more than it has: the hips drop instead,
    // which is what a long stride does anyway.
    // A near-straight knee is very sensitive to a hard reach clamp.
    // Share the correction smoothly: compress a supporting leg's
    // pelvis, but let the recovering boot clear the ground instead.
    const meters_t leg = (size::thigh + size::shin) *
                         (.992f + .0068f * stand.numerical_value_in (one));
    // A broad transition absorbs a hard footfall. At rest it would
    // compress both knees into a crouch even on level ground.
    const meters_t feather =
      mix (.036f * u::m, .016f * u::m, resting) - scaled (.012f * u::m, stand);
    for (int i = 0; i < 2; ++i) {
      const int side = i == 0 ? -1 : 1;
      const displacement_t out = along (body_right, side * size::hip_width);
      const plan_displacement_t gap =
        plan (k.ankle[i]) - plan (moved (pelvis_plan, out));
      const meters_t spread = length (gap);
      if (spread < leg) {
        const meters_t ceiling =
          y_of (k.ankle[i]) - y_of (out) + sqrt (leg * leg - spread * spread);
        const meters_t excess = height - ceiling;
        const meters_t soft = std::max (feather - abs (excess), 0.0f * u::m);
        const meters_t correction =
          std::max (0.0f * u::m, excess) + soft * soft / (4.0f * feather);
        height -= scaled (correction, complement (free_foot[i]));
        k.ankle[i] = moved (k.ankle[i], up, scaled (correction, free_foot[i]));
      }
    }
    // Leave the loaded leg smoothly. On the way down, open the legs back
    // into the stride that will take the landing, not a two-footed stop.
    const magnitude_t lead_leg =
      std::tanh (3.0f * libm::cos (cycle_angle)) * one;
    height -= scaled (.0026f * u::m, redistributing, redistributing);
    k.pelvis =
      at_height (plan (pelvis_plan),
                 mix (height, y_of (walker.position) + 0.94f * u::m, tuck));

    k.pelvis =
      moved (k.pelvis,
             along (up,
                    scaled ((walker.lift ? -.51f : -.37f) * u::m, stoop) -
                      scaled (.114f * u::m, tend) -
                      scaled (.39f * u::m, crouch, complement (stoop))) +
               along (forward,
                      scaled ((walker.lift ? -.065f : -.14f) * u::m, stoop) +
                        scaled (.09f * u::m, tend) -
                        scaled (.12f * u::m, crouch, complement (stoop))));

    const auto sit = ease (0.f * part, 1.f * part, walker.sitting);
    if (sit > blend_weight_t {})
      k.pelvis = mix (k.pelvis, moved (walker.position, up, .127f * u::m), sit);

    // Keep moving through the apex. How far the leg comes forward
    // follows the travel direction, so a backward takeoff doesn't
    // have to swap the two knees in mid-air.
    const auto crest = std::tanh (speed_value (walker.vertical_speed) / 2.8f);
    const auto split_stride =
      lead_leg * mix (.36f * one, alignment, moving).numerical_value_in (one);

    // Airborne legs: one knee drawn up and the other trailing on the way
    // up, both reaching for the ground on the way down.
    for (int i = 0; i < 2; ++i) {
      const int side = i == 0 ? -1 : 1;
      k.hip[i] = moved (k.pelvis, body_right, side * size::hip_width);
      if (air > 0.0f * blend_weight[one]) {
        const magnitude_t split = -side * split_stride;
        // Don't straighten the trailing leg completely. A little
        // bend left at the knee lets the heel fold up continuously.
        const meters_t lead =
          (-.056f + .342f * scalar_value (split) - .069f * crest) * u::m;
        const meters_t drop =
          (.508f - .117f * scalar_value (split) - .038f * crest) * u::m +
          scaled (.16f * u::m, rise);
        const position_t tucked =
          moved (k.hip[i],
                 along (forward, lead) - along (up, drop) +
                   along (right, side * 0.03f * u::m));
        k.ankle[i] = mix (k.ankle[i], tucked, tuck);
        pitch[i] =
          mix (pitch[i], (-0.52f + .29f * scalar_value (split)) * u::rad, tuck);
      }
      // A planted foot counter-rotates through a turn. Keep the knee
      // closer to the direction of the hip so the knees don't
      // sweep across one another when the boots point inwards.
      Vec3 pole = direction_value (leg_way) * .75f +
                  direction_value (sole_way[i]) * .25f +
                  direction_value (leg_side) *
                    (side * (.15f + .62f * tend.numerical_value_in (one)));
      if (sit > blend_weight_t {}) {
        // Slide the heels out along the slope and rest on them, toes up.
        const auto boot = moved (walker.position,
                                 along (right, side * .17f * u::m) +
                                   along (forward, (i ? .68f : .52f) * u::m));
        k.ankle[i] = mix (k.ankle[i],
                          at_height (plan (boot), ground (boot) + .117f * u::m),
                          sit);
        pitch[i] = mix (pitch[i], .91f * u::rad, sit);
        pole += direction_value (up) * (2.f * sit.numerical_value_in (one));
      }
      k.knee[i] = bend (k.hip[i], k.ankle[i], size::thigh, size::shin, pole);

      direction_t sole = tilted (sole_way[i], sole_up[i], pitch[i]);
      direction_t instep = tilted (sole_up[i], sole_way[i], -pitch[i]);
      hang[i] = scaled (hang[i], complement (tuck));
      if (hang[i] > 0.0f * blend_weight[one]) {
        // Square to the shin, toes pointed a little.
        const direction_t shin = direction_of (
          quantity_cast<isq::displacement> (k.ankle[i] - k.knee[i]));
        const direction_t square = cross_dir (shin, body_right);
        sole = blend_dir (sole, tilted (square, shin, 0.27f * u::rad), hang[i]);
        instep = project_onto_plane (
          blend_dir (instep, cross_dir (sole, body_right), hang[i]), sole);
      }
      k.heel[i] =
        moved (moved (k.ankle[i], sole, -0.07f * u::m), instep, -0.07f * u::m);
      k.toe[i] =
        moved (moved (k.ankle[i], sole, 0.19f * u::m), instep, -0.07f * u::m);
    }

    // Spine: a runner leans into the pace, the shoulders counter-rotate
    // against the hips and keep level over the dropping hip, and the
    // chest rises with each breath. A look aside turns the head first
    // and then the chest, each as far as it goes.
    // The hands and the free ends of the cloth trail the same impulse.
    // The chest counters it to balance the pack over the standing leg.
    const auto inertia = scaled (walker.cloth_pitch, complement (air));
    const auto pivot = scaled (
      .18f * u::rad * std::tanh (turn.numerical_value_in (u::rad / u::s)),
      stepping);
    const radians_t lean =
      0.036f * u::rad - .17f * inertia + scaled (.075f * u::rad, hoist) +
      scaled (.023f * u::rad, fore) + scaled (.017f * u::rad, redistributing) +
      scaled (-.074f * u::rad, stand) + scaled (.052f * u::rad, ready) +
      scaled (.071f * u::rad, tired) + scaled (.107f * u::rad, winded) +
      scaled ((.11f + .041f * scalar_value (breath)) * u::rad, fishing) -
      scaled (.29f * u::rad, pull) + scaled (.098f * u::rad, bite) +
      scaled ((walker.lift ? 1.33f : .94f) * u::rad, stoop) +
      scaled (.47f * u::rad, crouch, complement (stoop)) +
      scaled (.11f * u::rad, tend) +
      scaled (mix (0.056f * u::rad, 0.215f * u::rad, running), moving, drive) +
      scaled (.138f * u::rad * scalar_value (timing.incline), moving, drive) +
      scaled (.15f * u::rad, tuck, complement (rise)) +
      scaled (0.23f * u::rad,
              ease (0.0f * u::m, .20f * u::m, walker.landing_dip)) +
      scaled (-.007f * u::rad * scalar_value (breath), complement (gait));
    // The shirt stops the scarf swinging inward. The webbing on
    // the back of the pack is free to move in the opposite direction.
    k.scarf_pitch = std::max (
      radians_t {}, walker.cloth_pitch + .48f * k.strap_swing + .16f * lean);
    k.scarf_sway = walker.cloth_sway + 1.8f * k.pack_roll;
    k.strap_swing =
      std::max (radians_t {}, k.strap_swing - .7f * walker.cloth_pitch);
    const radians_t head_aside =
      std::tanh (radians_value (walker.look_aside)) * u::rad;
    const radians_t chest_aside =
      0.5f * std::tanh (radians_value (walker.look_aside - head_aside) / 0.5f) *
      u::rad;
    // Let deliberate looks and close work take priority. Preserve
    // the eyes' response to a passing vehicle even at full alert.
    const auto free_gaze =
      walker.hose || walker.rope_end || walker.holding_phone || walker.canteen
        ? blend_weight_t {}
        : scaled (stand,
                  complement (.65f * tired),
                  complement (.65f * winded),
                  complement (take_strap),
                  complement (bite),
                  complement (reach),
                  ease (.35f * u::rad, .025f * u::rad, abs (walker.look_aside)),
                  ease<radians_t> (
                    .61f * u::rad, .28f * u::rad, abs (walker.look_pitch)));
    const auto follow = scaled (posture.head_turn, free_gaze);
    const radians_t twist =
      open * .34f - .43f * pivot - scaled (.081f * u::rad, take_strap) -
      scaled ((.165f - .064f * scalar_value (sway)) * u::rad, fishing) +
      scaled (.29f * u::rad, pull) - scaled (.043f * u::rad, resting - stand) -
      scaled (.081f * u::rad, balance) +
      scaled (posture.chest_turn, free_gaze) -
      scaled (mix (.13f * u::rad, .21f * u::rad, running), moving) *
        scalar_value (alignment) * libm::cos (cycle_angle + .11f * u::rad) +
      chest_aside;
    const direction_t turned = yawed_dir (forward, twist);
    // Counterbalance the loaded hip and let the rod shoulder settle.
    const auto list = scaled ((.073f + .037f * scalar_value (sway)) * u::rad,
                              fishing,
                              complement (pull));
    const direction_t chest_up = unit_direction (normalized (
      direction_value (up) + direction_value (turned) * libm::tan (lean) +
      direction_value (yawed_dir (right, twist)) *
        (radians_value (bank - list + scaled (.031f * u::rad, balance)) +
         0.3f * hip_drop.numerical_value_in (one))));
    const direction_t chest_right = cross_dir (chest_up, turned);
    const direction_t chest_forward = cross_dir (chest_right, chest_up);
    // Let the abdomen settle forward and the ribs sit over the hips.
    // Carry the head on the curve of the neck, not by canting the
    // whole upper body toward the toes.
    const position_t waist =
      moved (k.pelvis,
             along (body_up, .10f * u::m) +
               along (forward, scaled (.004f * u::m, stand)));
    // Let the crown reach forward and up while the shoulders hang.
    // The collar moves with the rib cage. The neck counterbalances
    // the rolling hips so the eyes take a quieter path through a step.
    const auto carriage = scaled (complement (stoop), complement (fishing));
    const position_t collar = moved (waist, chest_up, .47f * u::m + lift_ribs);
    const auto float_up = scaled (.22f * compression, complement (tuck));
    // In a relaxed profile the occiput is almost above the back of
    // the shorts. Reach forward again to run, tend the fire or peer
    // into the water. As the chest rises, let the head follow less.
    const position_t neck = moved (
      collar,
      along (up,
             scaled (.018f * u::m + float_up, carriage) -
               scaled (.017f * u::m, stand) - .36f * lift_ribs -
               scaled (.007f * u::m, tired)) +
        along (chest_right,
               .023f * u::m * libm::sin (follow) -
                 scaled (.014f * u::m, balance)) +
        along (chest_forward,
               scaled (.009f * u::m, carriage) - scaled (.011f * u::m, stand) +
                 scaled (.014f * u::m, ready)));
    k.chest_up = chest_up;
    k.chest_forward = chest_forward;
    k.waist = waist;
    k.chest = moved (waist, chest_up, .27f * u::m + .74f * lift_ribs);
    k.neck = neck;

    // The head keeps its eyes on the horizon through the lean and the
    // stride and follows the walker's gaze.
    const radians_t nod =
      std::clamp<radians_t> (
        walker.look_pitch * 0.6f, -0.5f * u::rad, 0.45f * u::rad) -
      lean * 0.24f - scaled (.195f * u::rad, take_strap) -
      scaled (.36f * u::rad, reach) - scaled (.44f * u::rad, tend) -
      scaled (.145f * u::rad, bite) + scaled (posture.head_pitch, free_gaze) +
      scaled ((.011f + .018f * scalar_value (breath)) * u::rad, resting) -
      scaled (.037f * u::rad, loose) - scaled (.095f * u::rad, ready) -
      scaled (.132f * u::rad, tired) - scaled (.092f * u::rad, winded) +
      scaled (.024f * u::rad * libm::sin (2.f * stance_angle - .4f * u::rad),
              gait,
              complement (tuck));
    // As the head turns, the eyes turn back in their sockets to keep
    // that same point in view. Limit excursions behind the eyelids.
    const auto residual =
      std::clamp<radians_t> (scaled (posture.attention, free_gaze) - follow,
                             -.217f * u::rad,
                             .217f * u::rad);
    k.eyes_aside =
      scaled (.002f * u::m, take_strap) +
      .004f * u::m * std::tanh (radians_value (walker.look_aside) * 2.f) +
      .020f * u::m * libm::tan (residual);
    const radians_t glance =
      scaled (.12f * u::rad, take_strap) + follow +
      scaled (.032f * u::rad * libm::cos (cycle_angle + .24f * u::rad),
              moving,
              complement (tuck));
    const direction_t gaze =
      yawed_dir (forward, head_aside + chest_aside + glance);
    auto head_forward = tilted (gaze, up, nod);
    // Stay level in a bank, with a little motion left in the neck.
    const auto cant = .17f * bank + scaled (.021f * u::rad, balance) -
                      .071f * follow +
                      scaled (.017f * u::rad * libm::cos (stance_angle), gait);
    auto head_up = tilted (tilted (up, gaze, -nod), cross_dir (up, gaze), cant);
    if (walker.rod && fishing > blend_weight_t {}) {
      // Watch the float, then follow the catch up out of the water.
      // A deliberate look aside still takes precedence.
      const auto& rod = *walker.rod;
      const auto to_float = rod.water - neck;
      const auto across = to_float.magnitude () > .01f * u::m
                            ? level_dir (direction_of (to_float), forward)
                            : forward;
      const auto azimuth = std::clamp<radians_t> (
        yaw_between (forward, across), -.85f * u::rad, .85f * u::rad);
      const auto dip =
        std::atan2 (meters_value (y_of (to_float)) - .15f,
                    meters_value (length (plan (rod.water) - plan (neck)))) *
        u::rad;
      const auto pitch =
        mix (.095f * u::rad,
             std::clamp<radians_t> (dip, -.54f * u::rad, .16f * u::rad),
             rod.out.numerical_value_in (one) * blend_weight[one]);
      const auto watch = scaled (
        fishing, ease (.85f * u::rad, .09f * u::rad, abs (walker.look_aside)));
      head_forward = blend_dir (
        head_forward,
        tilted (yawed_dir (forward, azimuth + .7f * glance), up, pitch),
        .85f * watch);
      head_up = project_onto_plane (up, head_forward);
      k.focus = std::max (k.focus, .5f * watch + .35f * pull);
    }
    k.head_forward = head_forward;
    k.head_up = head_up;
    k.head =
      moved (moved (neck, head_up, 0.15f * u::m), head_forward, 0.015f * u::m);

    // Arms swing against the legs -- the right arm forward as the left
    // foot strikes, a beat behind it at a walk -- loosely, nearly
    // straight. A runner's arms are bent near square and pump, the hands
    // coming up and across in front and back past the hips.
    for (int i = 0; i < 2; ++i) {
      const int side = i == 0 ? -1 : 1;
      const auto blade =
        scaled (side * libm::sin (cycle_angle + .29f * u::rad) *
                  mix (.007f * u::m, .013f * u::m, running),
                moving,
                complement (tuck));
      // Let the collarbone on the loaded side release as that hip
      // rises. The other elbow opens away from the pack for clearance.
      const auto bearing = side * balance;
      const position_t shoulder = moved (
        collar,
        along (chest_up,
               -.07f * u::m + scaled (blade - .007f * u::m, carriage) +
                 scaled (.020f * u::m, ready) - scaled (.006f * u::m, loose) -
                 scaled (.016f * u::m, tired) - scaled (.003f * u::m, bearing) +
                 scaled (.011f * u::m, k.body.inhale, winded)) +
          along (chest_forward,
                 scaled (.006f * u::m, stand) + scaled (.018f * u::m, tired) +
                   scaled (.003f * u::m, bearing)) +
          along (chest_right, side * size::shoulder_width));
      k.shoulder[i] = shoulder;
      // The left hand steadies the basket beside the thigh. It doesn't
      // pump up to the chest in lockstep with the free arm.
      const bool carrying = i == 0 && carrying_basket;
      const radians_t lag = mix (.19f * u::rad, -.20f * u::rad, running);
      const magnitude_t beat = side * libm::cos (cycle_angle - lag) * one;
      const radians_t pump =
        scaled (mix (.425f * u::rad, .745f * u::rad, running), moving) *
        scalar_value (alignment) * scalar_value (beat);
      // Drive the arms up together from rest. Running, keep the arm
      // opposite the leading knee forward, then open out for balance.
      const radians_t ground_swing =
        (carrying ? .27f : 1.0f) * (pump + side * pivot + .26f * inertia) -
        .079f * u::rad + scaled (.10f * u::rad, running, drive) +
        scaled ((-.103f + side * .018f * scalar_value (breath)) * u::rad,
                resting) +
        scaled (side * .044f * u::rad, resting - stand) +
        scaled (.054f * u::rad, bearing) - scaled (.068f * u::rad, fore);
      const radians_t reach =
        mix (.75f * u::rad, .17f * u::rad, moving) +
        (side * .68f * scalar_value (split_stride) + .21f * crest) * u::rad +
        scaled (mix (.20f * u::rad, .52f * u::rad, moving), rise);
      const radians_t swing = mix (ground_swing,
                                   std::min (reach, 1.13f * u::rad),
                                   carrying ? .28f * tuck : tuck);
      const radians_t spread =
        (carrying ? .36f : .127f) * u::rad +
        scaled ((carrying ? 0.f : .035f) * u::rad, loose) +
        scaled (.039f * u::rad, ready) +
        scaled (.058f * u::rad, redistributing) +
        scaled (.017f * u::rad, bearing) +
        scaled (.18f * u::rad, lateral, moving) +
        scaled (.12f * u::rad, stepping) +
        scaled (.11f * u::rad, reverse, running) +
        scaled (.014f * u::rad * scalar_value (breath), complement (moving)) +
        scaled ((.52f - .14f * crest) * u::rad, tuck, complement (rise)) +
        scaled (.20f * u::rad,
                ease (0.0f * u::m, .16f * u::m, walker.landing_dip));
      const direction_t down = unit_direction (-direction_value (chest_up));
      const direction_t arm = tilted (
        tilted (down, chest_forward, swing), chest_right, side * spread);
      const position_t elbow = moved (shoulder, arm, size::upper_arm);
      k.elbow[i] = elbow;

      // A loose forearm lags the shoulder. The hand is still rising
      // as the elbow reverses, then drops through on the return.
      const radians_t follow =
        scaled (side * libm::sin (cycle_angle - lag) *
                  scalar_value (alignment) * (carrying ? .0f : .155f) * u::rad,
                moving,
                complement (tuck));
      const radians_t fold =
        .34f * u::rad + follow +
        scaled (
          mix (.24f * u::rad, (carrying ? .29f : 1.24f) * u::rad, running),
          moving) +
        scaled (.16f * u::rad, tuck) +
        scaled ((carrying ? .0f : .70f) * u::rad, tuck, complement (moving)) +
        scaled (.088f * u::rad, resting) -
        scaled (side * .070f * u::rad, resting - stand) -
        scaled (.165f * u::rad, bearing) + scaled (.115f * u::rad, loose) +
        scaled (.077f * u::rad, redistributing) +
        scaled (.177f * u::rad, ready) +
        scaled (.052f * u::rad, winded, k.body.inhale) -
        scaled (.076f * u::rad, tired) -
        scaled (.78f * u::rad, tuck, running, complement (rise)) +
        swing * (carrying ? .14f : .30f);
      // Bring the fist towards the midline only once the elbow
      // passes the hip. Folding in throughout the swing drives the
      // trailing hand through the shirt and into the backpack.
      const auto cross_body = ease (-.48f * u::rad, .34f * u::rad, swing);
      const auto inward =
        scaled (side * (carrying ? 0.f : .094f) * one, stand) +
        scaled (
          side * (carrying ? 0.f : .33f) * one,
          mix (.39f * blend_weight[one], 1.f * blend_weight[one], running),
          moving,
          cross_body);
      const direction_t across = unit_direction (normalized (
        direction_value (chest_forward) -
        direction_value (chest_right) * inward.numerical_value_in (one)));
      const direction_t ahead = [&] {
        const Vec3& a = direction_value (arm);
        const Vec3& c = direction_value (across);
        const Vec3 p = c - a * dot (c, a);
        return length2 (p) > 1e-6f ? unit_direction (normalized (p))
                                   : chest_forward;
      }();
      // Drive the forearms up off a standing jump, then widen to
      // catch the landing. The fold stays in the elbow's swing plane.
      const direction_t tangent = tilted (chest_forward, chest_up, swing);
      const direction_t bend_way =
        blend_dir (ahead, tangent, scaled (tuck, complement (moving)));
      const direction_t forearm = tilted (arm, bend_way, fold);
      k.wrist[i] = moved (elbow, forearm, size::forearm);
      const bool occupied =
        walker.hose || carrying ||
        (i == 1 && (walker.rope_end || walker.holding_phone));
      if (!occupied) {
        k.relax[i] =
          mix (.78f * blend_weight[one], .28f * blend_weight[one], running) +
          scaled (.14f * blend_weight[one], tuck) - .29f * ready -
          .153f * stand + .052f * loose - .093f * redistributing +
          scaled (.026f * blend_weight[one], bearing) +
          scaled (.062f * blend_weight[one], k.body.exhale, loose);
        // A hanging hand takes a little weight out of the wrist
        // and rolls the thumb in. Blend from here into actual grips.
        if (stand > blend_weight_t {} && !walker.canteen) {
          const auto hanging = blend_dir (forearm, -up, .30f * loose);
          const auto roll = scaled (.58f * u::rad, stand) -
                            scaled (.14f * u::rad, bearing) +
                            scaled (.085f * u::rad, redistributing);
          const auto outward = i == 0 ? -chest_right : chest_right;
          const auto back =
            project_onto_plane (tilted (outward, chest_forward, roll), hanging);
          const auto flex =
            scaled (.076f * u::rad, loose) - scaled (.042f * u::rad, bearing);
          k.hand[i] = HandPose { tilted (hanging, -back, flex),
                                 tilted (back, hanging, flex) };
        }
      }
    }

    if (adjust > 0.f * part) {
      // Land thumb and fingertips on opposite sides of the rolled leather.
      // Let the wrist turn as the webbing bows. The thumb presses the face
      // while the middle fingers close around the inside edge.
      k.strap_pull = scaled (.027f * u::m, hoist);
      k.strap_hold = settle (.28f * part, .70f * part);
      const StrapFrame strap (k);
      const auto fingers = tilted (
        tilted (
          -strap.side, strap.up, mix (.565f * u::rad, .302f * u::rad, hoist)),
        strap.out,
        mix (.248f * u::rad, .144f * u::rad, hoist));
      const auto knuckles = project_onto_plane (
        tilted (tilted (strap.out,
                        strap.side,
                        mix (.269f * u::rad, .023f * u::rad, hoist)),
                strap.up,
                mix (.155f * u::rad, .057f * u::rad, hoist)),
        fingers);
      const auto grip =
        displacement (mix (.157f * u::m, .146f * u::m, hoist),
                      mix (.071f * u::m, .094f * u::m, hoist),
                      mix (.131f * u::m, .126f * u::m, hoist) +
                        scaled (.40f * u::m, complement (take_strap)));
      grasp (k,
             1,
             moved (k.chest, strap.place (grip + k.strap_travel ())),
             { fingers, knuckles },
             direction_value (chest_right) * .46f - direction_value (chest_up),
             take_strap);
      const auto close = settle (.43f * part, .735f * part);
      const auto wrap =
        mix (.685f * blend_weight[one], .554f * blend_weight[one], hoist);
      k.relax[1] +=
        scaled (mix (.96f * blend_weight[one], wrap, close), take_strap);
    }

    if (tend > blend_weight_t {}) {
      grasp (k,
             1,
             moved (source.position, walker.pan_grip),
             { tilted (-up, forward, .49f * u::rad), right },
             direction_value (right) - direction_value (forward) * .63f,
             tend);
      // The free hand braces outside the left knee.
      grasp (
        k,
        0,
        moved (k.knee[0], along (up, .13f * u::m) - along (right, .12f * u::m)),
        { -up, -right },
        -direction_value (right) - direction_value (forward),
        tend);
    } else if (bite > blend_weight_t {}) {
      // The bowl meets the lips, leaving room between fist and nose.
      // Bring the spoon forward as it rises so it clears the shirt.
      const auto mouth = moved (k.neck,
                                along (k.head_forward, .154f * u::m) +
                                  along (k.head_up, .093f * u::m));
      const auto toward =
        tilted (-right, forward, mix (.72f * u::rad, -1.13f * u::rad, bite));
      const auto axis = tilted (toward, up, .24f * u::rad);
      // Roll the grip forward through the middle of the stroke. Turning
      // directly from hanging down to straight up folds the wrist back.
      const auto curl = mix (.57f * u::rad, .97f * u::rad, bite);
      const auto fingers =
        project_onto_plane (tilted (forward, up, curl), axis);
      const auto grip = moved (mouth, -axis, SpoonFrame::reach);
      const auto arc = scaled (.42f * u::m, complement (bite));
      grasp (k,
             1,
             moved (grip, forward, arc),
             { fingers, cross_dir (axis, fingers) },
             direction_value (right) * .21f - direction_value (up) -
               direction_value (forward) * .26f,
             bite);
      k.spoon = SpoonFrame { axis };
      k.mouth_open =
        ease (.71f * blend_weight[one], .96f * blend_weight[one], bite);
      k.focus = std::max (k.focus, .88f * bite);
      k.eyes_aside = scaled (k.eyes_aside, complement (bite));
      k.eyes_closed =
        .93f * ease (.84f * blend_weight[one], 1.f * blend_weight[one], bite);
    }
    if (!walker.lift && reach > blend_weight_t {}) {
      const auto lift = ease (.34f * u::s, .62f * u::s, walker.pick_age);
      // Reach past the knee, then draw the cap across the chest.
      const auto grip =
        moved (k.shoulder[1],
               along (forward, mix (.24f * u::m, .36f * u::m, lift)) +
                 along (right, mix (.09f * u::m, -.34f * u::m, lift)) -
                 along (up, mix (.55f * u::m, .24f * u::m, lift)));
      grasp (k,
             1,
             grip,
             { tilted (-up, forward, .45f * u::rad), right },
             direction_value (right) - direction_value (forward) * .6f,
             reach);
      // The basket stays level and above the moss.
      const auto handle =
        moved (k.shoulder[0],
               along (forward, .11f * u::m) - along (right, .19f * u::m) -
                 along (up, .32f * u::m));
      grasp (k,
             0,
             handle,
             { -up, -right },
             -direction_value (right) - direction_value (forward),
             stoop);
    }
    if (sit > blend_weight_t {}) {
      for (int i : { 0, 1 }) {
        const auto out = i ? right : -right;
        grasp (k,
               i,
               moved (k.knee[i],
                      along (up, .081f * u::m) + along (out, .064f * u::m)),
               { forward, up },
               direction_value (out) - direction_value (forward),
               sit);
        k.relax[i] += .85f * sit;
      }
    }
    hold_equipment (k, walker, chest_right, time, carrying_basket);
    if (walker.lift || walker.carry.load != Load::none) {
      const meters_t span = walker.lift         ? walker.lift->span
                            : walker.carry.peer ? .26f * u::m
                                                : .14f * u::m;
      // The loose load reports a world-space offset from the body,
      // before the mesh correction. A scripted lift is already local.
      const auto centre =
        walker.lift ? moved (walker.position, walker.lift->centre)
                    : moved (source.position, walker.carry.centre / scale);
      for (int i : { 0, 1 }) {
        const auto out = i ? right : -right;
        grasp (k,
               i,
               moved (centre, out, span),
               { walker.lift
                   ? tilted (forward, -up, scaled (1.11f * u::rad, stoop))
                   : forward,
                 out },
               direction_value (out) - direction_value (up));
      }
    }
    return k;
  }

  namespace {
    constexpr meters_t waist_rise = 0.10f * u::m;
    meters_t held_lift (const HoldPose& h) {
      return h.body.active ? avatar_pose::rib_lift (h.body, {}) : meters_t {};
    }

    struct Trunk {
      direction_t right, chest_up, chest_forward, chest_right;
      position_t waist, chest, neck;
      meters_t shoulder_rise;
    };

    Trunk hold_trunk (const HoldPose& h) {
      const direction_t chest_up = avatar_pose::tilted (h.up, h.facing, h.lean);
      const direction_t chest_forward =
        avatar_pose::tilted (h.facing, h.up, -h.lean);
      const position_t waist = avatar_pose::moved (h.pelvis, h.up, waist_rise);
      const auto lift = held_lift (h);
      return {
        .right = avatar_pose::cross_dir (h.up, h.facing),
        .chest_up = chest_up,
        .chest_forward = chest_forward,
        .chest_right = avatar_pose::cross_dir (chest_up, chest_forward),
        .waist = waist,
        .chest =
          avatar_pose::moved (waist, chest_up, .27f * u::m + .74f * lift),
        .neck = avatar_pose::moved (waist, chest_up, .47f * u::m + .64f * lift),
        .shoulder_rise = .40f * u::m + lift,
      };
    }

    position_t shoulder_of (const Trunk& t, int side) {
      return avatar_pose::moved (
        avatar_pose::moved (t.waist, t.chest_up, t.shoulder_rise),
        t.chest_right,
        (side == 0 ? -1 : 1) * avatar_size::shoulder_width);
    }

    void lean_to_reach (HoldPose& h) {
      using namespace avatar_pose;
      const direction_t right = cross_dir (h.up, h.facing);
      // The shoulder sweeps a circle about the waist. Intersect it with
      // the sphere of arm reach about each wrist. The outboard distance
      // consumes some reach but does not contribute to the projected arc.
      constexpr meters_t reach =
        0.83f * (avatar_size::upper_arm + avatar_size::forearm);
      const position_t waist = moved (h.pelvis, h.up, waist_rise);
      const auto shoulder_rise = .40f * u::m + held_lift (h);

      for (int i = 0; i < 2; ++i) {
        const position_t pivot =
          moved (waist, right, (i ? 1 : -1) * avatar_size::shoulder_width);
        const displacement_t d = h.wrist[i] - pivot;
        const meters_t f = quantity_cast<isq::length> (dot (d, h.facing));
        const meters_t v = quantity_cast<isq::length> (dot (d, h.up));
        const meters_t radius = libm::hypot (f, v);
        if (radius < 0.001f * u::m)
          continue;
        const auto cosine =
          (dot (d, d) + shoulder_rise * shoulder_rise - reach * reach) /
          (2.0f * shoulder_rise * radius);
        const radians_t half_arc =
          std::acos (
            std::clamp (cosine.numerical_value_in (one), -1.0f, 1.0f)) *
          u::rad;
        h.lean = std::max (h.lean, libm::atan2 (f, v) - half_arc);
      }
      h.lean = std::min (h.lean, 1.30f * u::rad);
    }
  }

  position_t held_shoulder (const HoldPose& hold, int side) {
    return shoulder_of (hold_trunk (hold), side);
  }

  void HoldPose::grasp (int i, position_t grip, HandPose pose) {
    pose.knuckles =
      avatar_pose::project_onto_plane (pose.knuckles, pose.fingers);
    hand[i] = pose;
    wrist[i] = avatar_pose::moved (grip, -avatar_pose::palm (pose));
    relax[i] = {};
  }

  void hold_handlebars (HoldPose& h,
                        const position_t (&grip)[2],
                        radians_t min_lean) {
    using namespace avatar_pose;
    const displacement_t span = grip[1] - grip[0];
    const Vec3 across =
      cross (displacement_value (span), direction_value (h.up));
    const direction_t ahead = length2 (across) > 1e-8f
                                ? unit_direction (normalized (across))
                                : h.facing;
    const direction_t high =
      length2 (across) > 1e-8f ? cross_dir (ahead, direction_of (span)) : h.up;
    const HandPose hand { .fingers = tilted (ahead, high, -0.20f * u::rad),
                          .knuckles = tilted (high, ahead, 0.20f * u::rad) };

    h.lean = min_lean;
    for (int i = 0; i < 2; ++i)
      h.grasp (i, grip[i], hand);
    lean_to_reach (h);
  }

  void hold_steering_wheel (HoldPose& h,
                            position_t hub,
                            direction_t column,
                            meters_t radius,
                            radians_t turn) {
    using namespace avatar_pose;
    const direction_t right = cross_dir (h.up, h.facing);
    // Start just above nine and three. Let the rim slip through the
    // fingers at larger wheel angles, before a wrist reaches a thigh.
    const radians_t reach =
      .68f * std::tanh (radians_value (turn) / .68f) * u::rad;
    const auto top = cross_dir (column, right);
    for (int i = 0; i < 2; ++i) {
      const auto outward =
        tilted (i ? right : -right, top, .26f * u::rad + (i ? reach : -reach));
      // Start the grip from the resting elbow height. At the top
      // of the rim a wrist aligned to the column would fold back
      // against the forearm. Keep the knuckles on the outside.
      const auto grip = moved (hub, outward, radius);
      const auto span = grip - h.pelvis;
      const auto rise =
        quantity_cast<isq::length> (dot (span, h.up)) - .29f * u::m;
      const auto ahead = quantity_cast<isq::length> (dot (span, h.facing));
      const auto pitch =
        std::clamp (libm::atan2 (rise, ahead), -.24f * u::rad, .56f * u::rad);
      h.grasp (
        i,
        grip,
        { .fingers = tilted (h.facing, h.up, pitch), .knuckles = outward });
    }
    lean_to_reach (h);
  }

  radians_t pedal_pitch (radians_t crank, int side) {
    // Drop the toes through the bottom of the stroke, then bring the
    // heel back under the thigh on the recovery.
    return (-0.12f -
            side * (0.14f * libm::cos (crank) + 0.11f * libm::sin (crank))) *
           u::rad;
  }

  void foot_on_pedal (HoldPose& h, int i, position_t pedal, radians_t crank) {
    using namespace avatar_pose;
    const radians_t pitch = pedal_pitch (crank, i ? 1 : -1);
    h.foot_pitch[i] = pitch;
    const direction_t sole = tilted (h.sole, h.instep, pitch);
    const direction_t instep = tilted (h.instep, h.sole, -pitch);
    h.ankle[i] =
      moved (pedal,
             along (instep, avatar_size::ankle_height + 0.008f * u::m) -
               along (sole, 0.09f * u::m));
  }

  // At rest the chest can twist independently of the pelvis and
  // the collar drops on the loaded side. Ease out of that exact
  // posture as the hands leave the pockets. Interpolate the arm
  // directions so the elbows keep their lengths during the handoff.
  void release_shoulders (AvatarSkeleton& k,
                          const AvatarSkeleton& free,
                          proportion_t share) {
    using namespace avatar_pose;
    const auto remaining = share.numerical_value_in (one) * blend_weight[one];
    if (remaining <= blend_weight_t {})
      return;
    k.chest = mix (k.chest, free.chest, remaining);
    k.chest_up = blend_dir (k.chest_up, free.chest_up, remaining);
    k.chest_forward =
      blend_dir (k.chest_forward, free.chest_forward, remaining);
    k.neck = mix (k.neck, free.neck, remaining);
    k.head = mix (k.head, free.head, remaining);
    for (int i = 0; i < 2; ++i) {
      const auto upper =
        blend_dir (direction_of (k.elbow[i] - k.shoulder[i]),
                   direction_of (free.elbow[i] - free.shoulder[i]),
                   remaining);
      const auto lower =
        blend_dir (direction_of (k.wrist[i] - k.elbow[i]),
                   direction_of (free.wrist[i] - free.elbow[i]),
                   remaining);
      k.shoulder[i] = mix (k.shoulder[i], free.shoulder[i], remaining);
      k.elbow[i] = moved (k.shoulder[i], along (upper, avatar_size::upper_arm));
      k.wrist[i] = moved (k.elbow[i], along (lower, avatar_size::forearm));
    }
  }

  AvatarSkeleton pose_holding (const HoldPose& h) {
    using avatar_pose::bend;
    using avatar_pose::moved;
    namespace size = avatar_size;
    const Trunk t = hold_trunk (h);
    AvatarSkeleton k;
    k.body = h.body;
    k.wearing_pack = h.wearing_pack;
    k.focus = .37f * blend_weight[one];
    k.forward = h.facing;
    k.right = t.right;
    k.up = h.up;
    k.chest_up = t.chest_up;
    k.chest_forward = t.chest_forward;
    k.pelvis = h.pelvis;
    k.waist = t.waist;
    k.chest = t.chest;
    k.neck = t.neck;

    k.head_forward = unit_direction (normalized (h.gaze));
    k.head_up = [&] {
      const Vec3& g = direction_value (k.head_forward);
      const Vec3 up_proj = h.head_up - g * dot (h.head_up, g);
      return length2 (up_proj) > 1e-6f ? unit_direction (normalized (up_proj))
                                       : t.chest_up;
    }();
    k.head = moved (
      moved (k.neck, k.head_up, 0.15f * u::m), k.head_forward, 0.015f * u::m);

    for (int i = 0; i < 2; ++i) {
      const int side = i == 0 ? -1 : 1;
      k.shoulder[i] = shoulder_of (t, i);
      k.wrist[i] = h.wrist[i];
      k.hand[i] = h.hand[i];
      k.relax[i] = h.relax[i];
      k.elbow[i] = bend (k.shoulder[i],
                         k.wrist[i],
                         size::upper_arm,
                         size::forearm,
                         h.elbow_pole[i]);

      k.hip[i] = moved (h.pelvis, t.right, side * size::hip_width);
      k.ankle[i] = h.ankle[i];
      k.knee[i] =
        bend (k.hip[i], k.ankle[i], size::thigh, size::shin, h.knee_pole[i]);
      const direction_t sole =
        avatar_pose::tilted (h.sole, h.instep, h.foot_pitch[i]);
      const direction_t instep =
        avatar_pose::tilted (h.instep, h.sole, -h.foot_pitch[i]);
      k.heel[i] = moved (
        moved (k.ankle[i], sole, -0.07f * u::m), instep, -size::ankle_height);
      k.toe[i] = moved (
        moved (k.ankle[i], sole, 0.19f * u::m), instep, -size::ankle_height);
    }
    return k;
  }
}
