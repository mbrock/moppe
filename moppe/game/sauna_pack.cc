#include <moppe/game/sauna_pack.hh>

#include <moppe/game/figure.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <array>

namespace moppe::game {
  bool SaunaPack::hang (int index) {
    if (assigned () || index < 0 || index >= count)
      return false;
    peg = index;
    age = {};
    returning = false;
    return true;
  }

  bool SaunaPack::take () {
    if (!hanging ())
      return false;
    returning = true;
    return true;
  }

  void SaunaPack::advance (seconds_t dt) {
    if (!moving () || dt <= seconds_t {})
      return;
    if (returning && dt >= age)
      *this = {};
    else
      age = std::min (age + (returning ? -dt : dt), duration);
  }

  displacement_t SaunaPack::hook (int index) {
    constexpr std::array<meters_t, count> z {
      1.01f * u::m, 1.48f * u::m, .54f * u::m, .07f * u::m
    };
    return displacement (sauna_layout::vestibule_width + 2.12f * u::m,
                         1.61f * u::m,
                         z[std::clamp (index, 0, count - 1)]);
  }

  displacement_t SaunaPack::stance (int index) {
    // Let the elbow and bedroll swing past the front jamb.
    const auto x = x_of (hook (index)) - .67f * u::m;
    const auto z = std::min (1.01f * u::m, z_of (hook (index)) - .20f * u::m);
    return displacement (x, meters_t {}, z);
  }

  namespace cloakroom {
    constexpr auto mm = .001f * u::m;
    const auto up = unit_direction (Vec3 (0, 1, 0));

    auto shift (displacement_t d) {
      return quantity_cast<isq::position_vector> (d);
    }

    AvatarSkeleton::Pack hanging_at (position_t feet,
                                     const SaunaPerformance& a) {
      const auto hook = SaunaPack::hook (a.pack.peg);
      const SaunaSite hut { .at = feet, .forward = a.lake };
      const auto centre = hook - displacement (110 * mm, 294 * mm, 0 * mm);
      const auto face =
        unit_direction (cross (direction_value (up), direction_value (a.lake)));
      return { hut.world (centre - a.feet), face, up };
    }
  }

  std::optional<AvatarSkeleton::Pack>
  sauna_hook (position_t feet, const SaunaPerformance* action) {
    if (!action || !action->pack.hanging () ||
        !figure::ScopedAvatar::has_backpack ())
      return {};
    return cloakroom::hanging_at (feet, *action);
  }

  AvatarSkeleton pose_sauna_pack (const WalkerPose& walker,
                                  seconds_t time,
                                  const SaunaPerformance& a) {
    using namespace cloakroom;
    auto base = pose_on_ground (walker, time, false, nullptr);
    if (!figure::ScopedAvatar::has_backpack ()) {
      base.wearing_pack = false;
      return base;
    }
    const auto t = scalar_value (a.pack.age / SaunaPack::duration);
    const auto ease = [t] (int from, int to) {
      return smoothstep (from * .001f, to * .001f, t);
    };
    const auto strap = ease (0, 229) * (1.f - ease (775, 1000));
    if (strap == 0.f) {
      auto body = base;
      if (t >= 1.f) {
        body.wearing_pack = false;
        body.loose_pack = hanging_at (walker.position, a);
      }
      return body;
    }

    const auto slip = ease (150, 275) - ease (275, 502);
    const auto clearance =
      smoothstep (.605f,
                  .755f,
                  meters_value (x_of (SaunaPack::hook (a.pack.peg) - a.feet)));
    const auto hoist = ease (542, 720) - ease (720, 818);
    const auto tug = ease (0, 239) - ease (239, 480);
    const auto sweep = ease (195, 785);
    const auto reach = ease (455, 718) - ease (795, 1000);
    const auto arc = libm::sin (sweep * 180.f * u::deg);
    const auto hook = hanging_at (walker.position, a);
    const auto front = hook.forward;
    const auto z = a.lake;
    const auto offset = [&] (meters_t x, meters_t y, meters_t side) {
      return shift (along (front, x) + along (up, y) + along (z, side));
    };
    const auto dir = [] (const Vec3& v) {
      return unit_direction (normalized (v));
    };
    const auto& X = direction_value (front);
    const auto& Y = direction_value (up);
    const auto& Z = direction_value (z);
    HoldPose h;
    h.body = base.body;
    h.facing = dir (direction_value (base.forward) * (1.f - strap) +
                    (X + Z * (.14f * reach - .25f * tug)) * strap);
    h.lean =
      (.035f + .17f * tug - .13f * arc + (.135f + .17f * clearance) * reach) *
      u::rad;
    h.pelvis =
      base.pelvis + offset (((18 + 30 * clearance) * reach - 24 * tug) * mm,
                            (-48 * tug - 49 * arc - 17 * reach) * mm,
                            (-17 * reach - 71 * arc) * mm);
    h.sole = base.forward;
    h.gaze = direction_value (base.head_forward) * (1.f - strap) +
             (X + Z * (.53f * arc - .38f * tug + .27f * reach) -
              Y * (.24f * tug + .71f * arc + .1f * reach - .17f * hoist)) *
               strap;
    for (int i = 0; i < 2; ++i) {
      const auto s = i ? -1.f : 1.f;
      h.ankle[i] = base.ankle[i];
      h.knee_pole[i] = X + Z * (.28f * s);
      h.wrist[i] = base.wrist[i];
      const auto pole =
        i ? -Z * .76f - X * .57f - Y * .63f
          : Z * 1.95f - X * (.15f * reach) - Y * (.55f + reach * .45f);
      const auto elbow =
        position_value (base.elbow[i]) - position_value (base.shoulder[i]);
      const auto rise = i ? strap : smoothstep (0, .8f, strap);
      h.elbow_pole[i] = elbow * (1.f - rise) + pole * (.22f * rise);
    }
    const auto torso = pose_holding (h);

    // Keep the actual sleeping roll and tabs. Their bind centre is
    // 93mm below the chest bone. Swing the weight around the left elbow,
    // then lift the loop clear of the peg and let it drop into tension.
    const auto worn =
      torso.chest - shift (along (torso.chest_up, 93 * mm) +
                           along (torso.chest_forward, 260 * mm));
    const auto corner = a.pack.peg == 1;
    const auto side = (corner ? 146 : 330) * mm;
    const auto tuck = corner ? ease (465, 630) - ease (630, 744) : 0.f;
    auto centre = worn + (hook.centre - worn) * sweep +
                  offset ((-126 * slip - 101 * arc - 123 * tuck) * mm,
                          (49 * slip - 163 * arc + 89 * hoist) * mm,
                          side * arc);
    // At the last hook turn the bedroll upright first. It slips into
    // the narrow space between the previous pack and the front jamb.
    const auto settle = corner ? ease (520, 636) : 0.f;
    if (corner) {
      const auto gap = quantity_cast<isq::displacement> (hook.centre - centre);
      const auto shift_z = dot (displacement_value (gap), Z) * u::m;
      centre += shift (along (z, shift_z * settle));
    }
    const auto yaw = -arc * 69.f * (1.f - settle) * u::deg;
    const auto roll =
      (.16f * tug - .17f * arc + .041f * hoist) * (1.f - settle) * u::rad;
    const auto around = X * libm::cos (yaw) + Z * libm::sin (yaw);
    const auto sway = Z * libm::cos (yaw) - X * libm::sin (yaw);
    const auto top = Y * libm::cos (roll) + sway * libm::sin (roll);
    const auto blend = ease (164, 368);
    const auto facing = dir (
      direction_value (torso.chest_forward) * (1.f - blend) + around * blend);
    const auto tilt =
      direction_value (torso.chest_up) * (1.f - blend) + top * blend;
    const auto vertical = dir (tilt - direction_value (facing) *
                                        dot (tilt, direction_value (facing)));

    // The wrist follows the loop until it clears the hook. The other
    // hand first slips the breast buckle free, then counterbalances.
    const auto grip =
      centre + shift (along (vertical, 282 * mm)) +
      offset ((81 - 43 * sweep) * mm, 0 * mm, 141 * mm * (1.f - sweep));
    const auto fingers =
      dir (X * (2 * sweep - 1.f) - Z * (.23f + .45f * arc) + Y * .12f);
    const auto back =
      dir (Y - direction_value (fingers) * dot (Y, direction_value (fingers)));
    sauna_cast::take (
      h, base, 0, grip, { fingers, back }, strap * blend_weight[one]);
    const auto release = strap * (1.f - strap);
    h.wrist[0] +=
      offset ((310 - 535 * reach) * mm * release, 0 * mm, 200 * mm * release);
    const auto buckle = torso.chest + offset (189 * mm, 41 * mm, -75 * mm);
    const auto loose = torso.pelvis + offset (96 * mm, 43 * mm, -331 * mm);
    const auto other = buckle + (loose - buckle) * ease (218, 503);
    h.wrist[1] = base.wrist[1] + (other - base.wrist[1]) * strap;
    h.relax[1] =
      base.relax[1] + (.67f * blend_weight[one] - base.relax[1]) * strap;
    auto body = pose_holding (h);
    body.eyes_closed = base.eyes_closed;
    body.wearing_pack = t < .235f;
    if (t >= .095f)
      body.loose_pack = AvatarSkeleton::Pack { centre, facing, vertical };
    body.strap_swing = -.28f * arc * u::rad;
    body.scarf_pitch = .10f * tug * u::rad;
    for (int i = 0; i < 2; ++i) {
      body.heel[i] = base.heel[i];
      body.toe[i] = base.toe[i];
    }
    sauna_cast::from_walk (body, base, strap * blend_weight[one]);
    body.wrist[0] = h.wrist[0];
    return body;
  }
}
