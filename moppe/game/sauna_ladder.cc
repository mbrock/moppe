#include <moppe/game/sauna_ladder.hh>

#include <moppe/game/avatar.hh>
#include <moppe/game/sauna_performance.hh>

namespace moppe::game::sauna_ladder {
  namespace {
    constexpr auto mm = .001f * u::m;
    const auto up = unit_direction (Vec3 (0, 1, 0));

    auto shift (displacement_t d) {
      return quantity_cast<isq::position_vector> (d);
    }

    auto dir (Vec3 v) {
      return unit_direction (normalized (v));
    }

    struct Climb {
      const AvatarSkeleton& rest;
      direction_t x, z;
      displacement_t root;
      position_t feet;
      seconds_t clock;

      auto offset (displacement_t d) const {
        return shift (along (x, x_of (d)) + along (up, y_of (d)) +
                      along (z, z_of (d)));
      }

      auto world (displacement_t local) const {
        return feet + offset (local - root);
      }

      auto ease (seconds_t from, seconds_t to) const {
        return smoothstep (0, 1, scalar_value ((clock - from) / (to - from)));
      }

      auto stage (int from, int to) const {
        return ease (from * .001f * u::s, to * .001f * u::s);
      }

      // Never pull a toe straight through the next rung. Lift clear
      // behind the ladder, then lay the arch across the narrow tread.
      void boot (HoldPose& h, int side) const {
        const auto sign = side ? 1 : -1;
        auto ankle = rest.ankle[side] + offset (bottom - root);
        auto pitch = radians_t {};
        const auto end = rest.ankle[side] + offset (top - root);
        for (int j = side + 1; j <= count; j += 2) {
          const auto start = boot_lift (j);
          if (clock < start)
            break;
          const auto aim = world (
            tread (j) + displacement (119 * mm, 80 * mm, sign * 137 * mm));
          if (clock >= start + step) {
            ankle = aim;
            continue;
          }
          const auto rise = ease (start + .012f * u::s, start + .31f * u::s);
          const auto advance = ease (start + .14f * u::s, start + .39f * u::s);
          const auto arc = ease (start, start + .17f * u::s) -
                           ease (start + .215f * u::s, start + .393f * u::s);
          const auto delta = aim - ankle;
          const auto pull = (j > 2 ? 181 : 32) * mm;
          ankle +=
            delta * advance +
            shift (along (up, y_of (delta) * (rise - advance) + 77 * mm * arc) +
                   along (x, pull * arc) + along (z, sign * 26 * mm * arc));
          pitch = -.134f * arc * u::rad;
          break;
        }
        // The last tread is flush with the loft. Push off it with the
        // right boot, then gather the left under the hips before rising.
        const auto walk =
          [&] (position_t target, int start, int finish, meters_t high) {
            const auto level = stage (start, finish);
            const auto arc = libm::sin (level * 180.f * u::deg);
            ankle += (target - ankle) * level + shift (along (up, high * arc));
            pitch += arc * .102f * u::rad;
          };
        if (side == 0) {
          const auto land =
            world (displacement (2110 * mm, loft + 80 * mm, line - 130 * mm));
          const auto transfer = stage (4580, 4940);
          const auto to = land - ankle;
          const auto arc = stage (4460, 4630) - stage (4670, 4890);
          const auto lift = stage (4460, 4660) - stage (4660, 4940);
          ankle += to * transfer +
                   shift (along (x, 147 * mm * arc) +
                          along (up,
                                 y_of (to) * (stage (4480, 4750) - transfer) +
                                   96 * mm * lift));
          pitch -= .095f * arc * u::rad;
          walk (end, 5430, 5790, 67 * mm);
        } else {
          walk (end, 4940, 5430, 110 * mm);
        }
        h.ankle[side] = ankle;
        h.foot_pitch[side] = pitch;
      }

      // One palm bears weight while the other slides up the inclined
      // rail. Just before the top, both transfer to the upright handles.
      void hand (HoldPose& h, int side) const {
        const auto sign = side ? 1 : -1;
        const auto start = stage (side ? 118 : 0, side ? 524 : 414);
        const auto release = stage (side ? 4540 : 4190, side ? 5030 : 4750);
        const auto grip = (1.f - release) * start;
        auto height = (1040 + side * 246) * mm;
        auto open = 0.f;
        for (int j = side + 2; j <= 9; j += 2) {
          const auto from = .66f * u::s + (j - 2) * step;
          const auto p = ease (from, from + .391f * u::s);
          const auto target = std::min (3140 * mm, (1040 + j * 246) * mm);
          height += (target - height) * p;
          open += libm::sin (p * 180.f * u::deg);
        }
        // The tall inclined rail is 136 mm deep. Brace on its outer
        // arris, then curl the fingers around the slimmer upright.
        const auto rail = 3331 * mm - 785 * mm * scalar_value (height / loft);
        const auto gate = smoothstep (2.515f, 2.758f, meters_value (height));
        const auto clear = 221 * mm * gate * (1.f - gate);
        const auto grip_at =
          world (displacement (rail + (2386 * mm - rail) * gate,
                               height + clear,
                               line + sign * 362 * mm));
        const auto& X = direction_value (x);
        const auto& Z = direction_value (z);
        const auto& Y = direction_value (up);
        const auto hand = HandPose { dir (-X + Z * (sign * .47f) + Y * .12f),
                                     dir (Z * float (sign) + Y * .75f) };
        // The leg solve has already placed the hips between two fixed
        // contacts. Use the same palm frames as the ladle and stove,
        // without borrowing any extra reach from the legs.
        const auto fixed = h.pelvis;
        sauna_cast::take (
          h, rest, side, grip_at, hand, grip * blend_weight[one]);
        h.pelvis = fixed;
        const auto arc = grip * (1.f - grip);
        const auto climb_out = stage (3950, 4520) - stage (4930, 5650);
        const auto past = climb_out * release;
        h.wrist[side] += shift (along (z, sign * (90 * arc - 53 * past) * mm) +
                                along (up, (-185 * arc - 297 * past) * mm) +
                                along (x, -428 * mm * past));
        const auto pole = X * (.69f + .65f * climb_out) +
                          Z * (sign * (.53f - 1.21f * climb_out)) -
                          Y * (.94f - .7f * climb_out);
        const auto base = position_value (rest.elbow[side]) -
                          position_value (rest.shoulder[side]);
        const auto brace = grip + (1.f - grip) * climb_out;
        h.elbow_pole[side] = base * (1.f - brace) + pole * (.21f * brace);
        h.relax[side] =
          rest.relax[side] * (1.f - grip) +
          ((.18f * (1.f - gate) + .27f * open) * grip) * blend_weight[one];
      }

      AvatarSkeleton solve () const {
        const auto cross = stage (0, 452) - stage (5260, 5850);
        if (cross <= 0.f)
          return rest;
        const auto weight = cross * blend_weight[one];
        const auto high = stage (3120, 4270) - stage (4820, 5625);
        const auto wave = libm::sin (
          scalar_value ((clock - start_step) / step) * 180.f * u::deg);
        const auto gait = stage (220, 580) - stage (4470, 5110);
        const auto weight_shift = wave * gait;
        const auto& X = direction_value (x);
        const auto& Z = direction_value (z);
        const auto& Y = direction_value (up);
        HoldPose h;
        h.body = rest.body;
        h.facing = dir (direction_value (rest.forward) * (1.f - cross) +
                        (-X + Z * (.036f * weight_shift)) * cross);
        const auto lift_handle = stage (2580, 2880) - stage (3090, 3500);
        h.lean = (.03f + cross * (.535f + .241f * high +
                                  (1.f - high) * gait *
                                    (.048f + .047f * lift_handle))) *
                 u::rad;
        h.gaze =
          direction_value (rest.head_forward) * (1.f - cross) +
          (-X + Y * (.27f - .86f * high) + Z * (.105f * weight_shift)) * cross;
        h.sole = h.facing;
        for (int i = 0; i < 2; ++i) {
          boot (h, i);
          h.knee_pole[i] = -X + Z * ((i ? 1.f : -1.f) * .40f * cross);
        }
        const auto press = stage (180, 570) - stage (570, 1240);
        const auto swing = (84 * gait - 116 * press - 5 * high) * mm;
        const auto lift = gait * (1.f - high) * (62.f - 41.f * wave * wave);
        auto target =
          feet + shift (along (x, swing) + along (z, 39 * mm * weight_shift) +
                        along (up, (822 - 174 * high - lift) * mm));
        h.pelvis = rest.pelvis + (target - rest.pelvis) * cross;
        for (int i = 0; i < 2; ++i) {
          const auto hip =
            h.pelvis + shift (along (z, (i ? 1 : -1) * 100 * mm));
          const auto span = hip - h.ankle[i];
          const auto y = y_of (span);
          const auto flat =
            displacement (x_of (span), {}, z_of (span)).magnitude ();
          const auto limit = sqrt (
            std::max (0.f * u::m2, (870 * mm) * (870 * mm) - flat * flat));
          if (y > limit)
            h.pelvis -= shift (along (up, (y - limit) * cross));
        }
        for (int i = 0; i < 2; ++i)
          hand (h, i);
        auto body = pose_holding (h);
        sauna_cast::from_walk (body, rest, weight);
        if (cross < 1.f)
          for (int i = 0; i < 2; ++i) {
            body.heel[i] += (rest.heel[i] - body.heel[i]) * (1.f - cross);
            body.toe[i] += (rest.toe[i] - body.toe[i]) * (1.f - cross);
          }
        body.eyes_closed = rest.eyes_closed;
        body.strap_swing = -.18f * weight_shift * u::rad;
        body.scarf_pitch = .21f * cross * u::rad;
        body.pack_roll = .045f * weight_shift * u::rad;
        return body;
      }
    };
  } // namespace

  AvatarSkeleton pose (const WalkerPose& walker,
                       direction_t lake,
                       proportion_t progress,
                       seconds_t time,
                       const SaunaPerformance* action) {
    const auto base = pose_on_ground (walker, time, false, nullptr);
    Climb ascent { base,
                   dir (cross (direction_value (up), direction_value (lake))),
                   lake,
                   at (progress),
                   walker.position,
                   progress.numerical_value_in (one) * duration };
    // A companion's feet interpolate between snapshots. During contact,
    // take the few remaining millimetres from the same clock as the hands.
    if (action && action->climb) {
      const auto plant = ascent.stage (0, 452) - ascent.stage (5260, 5850);
      ascent.feet += ascent.offset (ascent.root - action->feet) * plant;
    }
    auto body = ascent.solve ();
    if (const auto hook = sauna_hook (walker.position, action)) {
      body.wearing_pack = false;
      body.loose_pack = hook;
    }
    return body;
  }
} // namespace moppe::game::sauna_ladder
