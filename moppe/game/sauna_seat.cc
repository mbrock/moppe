#include <moppe/game/sauna_seat.hh>

#include <moppe/game/bastu_loft_model.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure.hh>

namespace moppe::game {
  bool on_sauna_bench (const PlaceRest& rest,
                       const SaunaSite& hut,
                       plan_extent_t period) {
    if (rest.kind != PlaceRest::Kind::bench)
      return false;
    const auto p = hut.local (rest.seat, period);
    return abs (z_of (p) - z_of (sauna_layout::bench)) < .10f * u::m &&
           abs (y_of (p) - sauna_layout::step_height) < .10f * u::m &&
           x_of (p) > -2.20f * u::m && x_of (p) < .82f * u::m;
  }

  PlaceRest::Transfer sauna_transfer (const PlaceRest& rest,
                                      const SaunaSite& hut,
                                      plan_extent_t period) {
    using enum PlaceRest::Transfer;
    if (rest.kind == PlaceRest::Kind::none)
      return ordinary;
    const auto p = hut.local (rest.seat, period);
    if (rest.kind == PlaceRest::Kind::shelter) {
      for (const auto& bed :
           { bastu_loft_model::left_bed, bastu_loft_model::right_bed })
        if ((p - displacement (bed)).magnitude () < .10f * u::m)
          return futon;
      return ordinary;
    }
    if (on_sauna_bench (rest, hut, period))
      return ledge;
    for (unsigned i = 0; i < sauna_chairs ().size (); ++i) {
      const auto pad = sauna_chairs ()[i].cushion;
      if ((p - displacement (x_of (pad), meters_t {}, z_of (pad)))
            .magnitude () < .10f * u::m)
        return i ? right_chair : left_chair;
    }
    return ordinary;
  }

  namespace {
    // The feet remain at the return point in the mover. Work in a local
    // frame from the first transfer of weight to the last breath in bed.
    AvatarSkeleton settle_by_lake (const PlaceRest& rest,
                                   const WalkerPose& walker,
                                   proportion_t load,
                                   radians_t yaw,
                                   inclination_t pitch,
                                   seconds_t time,
                                   const SaunaPerformance* action) {
      constexpr auto mm = .001f * u::m;
      const auto stage = [load] (int start, int end) {
        constexpr auto tick = .001f * proportion[one];
        return smoothstep (
          0, 1, scalar_value ((load - start * tick) / ((end - start) * tick)));
      };
      const auto arc = [stage] (int a, int mid, int b) {
        return stage (a, mid) - stage (mid, b);
      };
      const bool bed = rest.transfer == PlaceRest::Transfer::futon;
      const auto standing = pose_on_ground (walker, time, false, nullptr);
      if (load <= proportion_t {})
        return standing;
      const auto f = rest.forward;
      const auto up = unit_direction (Vec3 (0, 1, 0));
      const auto right = unit_direction (
        normalized (cross (direction_value (up), direction_value (f))));
      const auto offset = [&] (meters_t x, meters_t y, meters_t z) {
        return quantity_cast<isq::position_vector> (
          along (right, x) + along (up, y) + along (f, z));
      };
      const auto move = [] (position_t a, position_t b, auto t) {
        return a + (b - a) * t;
      };
      const auto align = stage (0, 180);
      const auto sit = bed ? stage (85, 422) : stage (100, 858);
      const auto reach = bed ? arc (30, 260, 483) : arc (0, 522, 902);
      const auto brace = bed ? arc (174, 393, 718) : arc (246, 641, 956);
      const auto slide = bed ? stage (392, 773) : 0.f;
      const auto recline = bed ? stage (488, 943) : 0.f;
      const auto sleep = bed ? stage (837, 1000) : 0.f;
      const auto carry = bed ? stage (0, 390) : stage (0, 595);
      const auto breath = scalar_value (breathing_wave (walker.body, time));
      const auto tilt = 1.485f * recline * u::rad;
      const auto cosine = libm::cos (tilt), sine = libm::sin (tilt);
      const auto seated = pose_place_rest (rest, yaw, pitch, time, walker.body);
      const auto side =
        rest.transfer == PlaceRest::Transfer::left_chair ? -1 : 1;
      const auto hook = sauna_hook (walker.position, action);
      const bool backpack = figure::ScopedAvatar::has_backpack ();
      HoldPose h;
      h.body = walker.body;
      h.sole = f;
      h.facing = unit_direction (normalized (direction_value (f) * cosine +
                                             direction_value (up) * sine));
      h.up = unit_direction (normalized (direction_value (up) * cosine -
                                         direction_value (f) * sine));
      h.head_up = direction_value (h.up);
      h.lean =
        (.405f * reach + .16f * brace - (bed ? 0.f : .06f * sit)) * u::rad;
      // The hips reach the foot of the futon first. Push on the palms
      // while edging towards the pillow, then lower the shoulders last.
      auto target = seated.pelvis;
      if (bed)
        target =
          rest.seat + offset (0 * mm,
                              (121 - 9 * slide + 2 * breath * sleep) * mm,
                              (729 - 689 * slide) * mm);
      const auto duck = bed ? arc (0, 153, 435) : arc (0, 274, 751);
      h.pelvis = move (standing.pelvis, target, sit) +
                 offset ((42 * duck - 33 * brace) * mm,
                         -74 * mm * duck,
                         (bed ? 39 : 74) * mm * reach);
      const auto head = bed ? direction_value (h.facing) -
                                direction_value (h.up) * (.22f * brace) +
                                direction_value (right) * (.157f * sleep)
                            : direction_value (seated.head_forward);
      h.gaze = direction_value (standing.head_forward) * (1.f - align) +
               head * align - direction_value (up) * (.57f * reach);
      const auto pack_at = rest.seat + offset (side * (bed ? 660 : 615) * mm,
                                               (bed ? 148 : 288) * mm,
                                               (bed ? 828 : 275) * mm);
      const auto bag =
        move (h.pelvis + offset (0 * mm, 323 * mm, -193 * mm), pack_at, carry) +
        offset (side * 239 * mm, 154 * mm, 116 * mm) *
          (4.f * carry * (1.f - carry));
      for (int i = 0; i < 2; ++i) {
        const auto sign = i ? 1 : -1;
        const auto step = bed ? (i ? stage (190, 363) : stage (21, 183))
                              : (i ? stage (263, 514) : stage (14, 262));
        const auto heel =
          bed ? rest.seat + offset (sign * 139 * mm, -60 * mm, 1237 * mm)
              : seated.ankle[i];
        const auto plant = move (standing.ankle[i], heel, step) +
                           offset (0 * mm, (i ? 84 : 73) * mm, 0 * mm) *
                             (4.f * step * (1.f - step));
        const auto tuck = bed ? (i ? stage (480, 752) : stage (388, 644)) : 0.f;
        const auto lift = 4.f * tuck * (1.f - tuck);
        const auto ankle =
          rest.seat + offset (sign * 115 * mm, 100 * mm, (i ? 913 : 914) * mm);
        h.ankle[i] = move (plant, ankle, tuck) +
                     offset (sign * 28 * mm, 161 * mm, 84 * mm) * lift;
        const auto hip =
          h.pelvis + offset (sign * avatar_size::hip_width, 0 * mm, 0 * mm);
        const auto span = h.ankle[i] - hip;
        const auto leg = span.magnitude ();
        if (leg > 878 * mm)
          h.ankle[i] = hip + span * scalar_value ((878 * mm) / leg);
        h.foot_pitch[i] = (1.54f * tuck - .54f * lift) * u::rad;
        h.knee_pole[i] = direction_value (f) * (1.f - .76f * slide) +
                         direction_value (up) * (.42f + .58f * slide) +
                         direction_value (right) * (sign * .13f);

        // A hand follows the strap to the floor if it isn't already
        // hanging downstairs. The free hand bears on the cushion.
        const auto palm =
          h.pelvis + offset (sign * 295 * mm, (bed ? -66 : -28) * mm, -45 * mm);
        const auto fold =
          bed ? stage (602 + 37 * i, 920 + 38 * i) : stage (610, 1000);
        const auto hand = bed ? h.pelvis + offset (sign * 106 * mm,
                                                   (170 + 4 * breath) * mm,
                                                   (-176 + 69 * i) * mm)
                              : seated.wrist[i];
        const auto loose = move (standing.wrist[i], palm, brace);
        auto wrist =
          move (loose, hand, fold) +
          offset (0 * mm, 111 * mm, 86 * mm) * (4.f * fold * (1.f - fold));
        if (backpack && !hook && sign == side)
          wrist = move (wrist,
                        bag + offset (0 * mm, 231 * mm, 20 * mm),
                        bed ? arc (0, 160, 472) : arc (0, 288, 756));
        const auto shoulder = held_shoulder (h, i);
        const auto arm = (wrist - shoulder).magnitude ();
        h.wrist[i] = arm > 547 * mm
                       ? move (shoulder, wrist, scalar_value ((547 * mm) / arm))
                       : wrist;
        h.elbow_pole[i] = direction_value (right) * (sign * .78f) -
                          direction_value (h.facing) * .67f -
                          direction_value (h.up) * .11f;
        h.relax[i] = (.63f - .43f * brace + .24f * fold) * blend_weight[one];
      }
      auto body = pose_holding (h);
      // Once the elbows settle, turn the hands in across the chest.
      // Continuing the forearms would push fingers up through the quilt.
      if (bed && recline > 0.f) {
        for (int i = 0; i < 2; ++i) {
          const auto fold = stage (644 + 37 * i, 920 + 38 * i);
          const auto arm = direction_of (
            quantity_cast<isq::displacement> (body.wrist[i] - body.elbow[i]));
          const auto side = i ? right : -right;
          const auto across =
            normalized (direction_value (f) * .24f - direction_value (side));
          const auto fingers =
            normalized (direction_value (arm) * (1.f - fold) + across * fold);
          const auto back =
            direction_value (side) * (1.f - fold) + direction_value (up) * fold;
          const auto flat = back - fingers * dot (back, fingers);
          if (length2 (flat) > 1e-8f)
            body.hand[i] = HandPose { unit_direction (fingers),
                                      unit_direction (normalized (flat)) };
        }
      }
      sauna_cast::from_walk (body, standing, align * blend_weight[one]);
      body.eyes_closed =
        eye_blink (time) * (1.f - sleep) + sleep * blend_weight[one];
      body.wearing_pack = false;
      if (backpack)
        body.loose_pack = hook ? *hook : AvatarSkeleton::Pack { bag, f, up };
      return body;
    }
  }

  AvatarSkeleton pose_place_visit (const PlaceRest& rest,
                                   const WalkerPose& walker,
                                   proportion_t load,
                                   radians_t gaze_yaw,
                                   inclination_t gaze_pitch,
                                   seconds_t time,
                                   const SaunaPerformance* action) {
    if (!rest.animated ())
      return pose_place_rest (rest, gaze_yaw, gaze_pitch, time, walker.body);
    if (rest.transfer != PlaceRest::Transfer::ledge)
      return settle_by_lake (
        rest, walker, load, gaze_yaw, gaze_pitch, time, action);

    // From the first glance back to resting on the upper seat, played
    // backwards when rising. All positions are relative to the ledge
    // beneath the seat, on the same side of any world seam as the feet.
    const auto t = load.numerical_value_in (one);
    // Mark the lift and contact phases in thousandths of the stride.
    const auto stage = [load] (int start, int end) {
      constexpr auto tick = .001f * proportion[one];
      const auto fraction = (load - start * tick) / ((end - start) * tick);
      return smoothstep (0, 1, scalar_value (fraction));
    };
    const auto lift = [stage] (int a, int mid, int b) {
      return stage (a, mid) - stage (mid, b);
    };
    constexpr auto mm = .001f * u::m;
    const auto f = rest.forward;
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const auto right = unit_direction (
      normalized (cross (direction_value (up), direction_value (f))));
    const auto offset = [&] (meters_t x, meters_t y, meters_t z) {
      return quantity_cast<isq::position_vector> (along (right, x) +
                                                  along (up, y) + along (f, z));
    };
    auto spot = rest;
    // Leave room between the sleeping roll and the slatted backrest.
    spot.seat += offset (0 * mm, 0 * mm, 112 * mm);
    const auto sitting =
      pose_place_rest (spot, gaze_yaw, gaze_pitch, time, walker.body);
    const auto base =
      t >= 1.f ? sitting : pose_on_ground (walker, time, false, nullptr);
    if (t <= 0.f)
      return base;
    const auto shift = stage (25, 920);
    const auto stoop = lift (35, 348, 615);
    const auto push = lift (495, 650, 865);
    const auto check = lift (0, 260, 760);
    const auto down = stage (680, 970);
    HoldPose h;
    h.body = walker.body;
    const auto plant = stage (0, 230);
    const auto square = direction_value (f) * plant +
                        direction_value (base.forward) * (1.f - plant);
    const auto level =
      length2 (square) < 1e-8f ? f : unit_direction (normalized (square));
    h.facing = unit_direction (normalized (
      direction_value (level) + direction_value (right) * (.28f * check)));
    h.sole = level;
    h.lean = (.035f + .27f * stoop + .19f * push - .095f * down) * u::rad;
    h.pelvis =
      base.pelvis + (sitting.pelvis - base.pelvis) * shift +
      offset ((-61 * stoop + 76 * push) * mm,
              (-156 * stoop + 145 * push - 33 * lift (0, 140, 290)) * mm,
              0 * mm);
    const auto glance = direction_value (f) * (.98f - .74f * check) +
                        direction_value (right) * (.94f * check) -
                        direction_value (up) * (.69f * check + .36f * push);
    h.gaze =
      (direction_value (base.head_forward) * (1.f - plant) + glance * plant) *
        (1.f - down) +
      direction_value (sitting.head_forward) * down;
    for (int i = 0; i < 2; ++i) {
      const auto s = i ? 1.f : -1.f;
      // Back the left boot up to the step. The right clears the nosing
      // before reaching back. The trailing foot follows under load.
      const auto before = base.ankle[i];
      const auto first = i ? stage (173, 320) : stage (10, 173);
      const auto near = rest.seat + offset (s * 137 * mm,
                                            avatar_size::ankle_height -
                                              sauna_layout::step_height,
                                            1100 * mm);
      const auto heel = before + (near - before) * first;
      const auto rise = i ? stage (173, 333) : stage (457, 625);
      const auto cross = i ? stage (311, 457) : stage (610, 800);
      const auto tuck = i ? lift (173, 348, 457) : lift (457, 640, 800);
      const auto step = sitting.ankle[i] - heel;
      h.ankle[i] =
        heel + step * cross +
        offset (0 * mm,
                y_of (step) * (rise - cross) +
                  ((i ? 32 * lift (800, 860, 938) : 95 * lift (10, 96, 173)) +
                   (i ? 66 : 71) * tuck) *
                    mm,
                i ? 186 * mm * (cross - stage (800, 938)) : 0 * mm);
      h.foot_pitch[i] = -.21f * tuck * u::rad;
      h.knee_pole[i] =
        direction_value (f) + direction_value (right) * (.18f * s);

      // Reach past the hip with the leading hand. Its fingers bear on
      // the edge while the hips drop, then lift away onto the thighs.
      const auto hand = h.pelvis + offset (s * 248 * mm,
                                           (i ? 31 : 123 + 163 * stoop) * mm,
                                           (i ? -43 : 311 + 125 * stoop) * mm);
      const auto brace = i ? stage (570, 783) : 0.f;
      const auto edge = rest.seat + offset (245 * mm, 578 * mm, 214 * mm);
      const auto release = i ? stage (823, 1000) : stage (618, 900);
      const auto loose = stage (0, i ? 325 : 372);
      const auto reach = base.wrist[i] + (hand - base.wrist[i]) * loose;
      const auto wrist = reach + (edge - reach) * brace;
      h.wrist[i] =
        wrist + (sitting.wrist[i] - wrist) * release +
        offset (0 * mm,
                (i ? 118 : 38) * mm * 4.f * release * (1.f - release),
                0 * mm);
      const auto span = h.wrist[i] - held_shoulder (h, i);
      if (span.magnitude () > 545 * mm)
        h.wrist[i] -= span * scalar_value ((span.magnitude () - 545 * mm) /
                                           span.magnitude ());
      const auto elbow =
        position_value (base.elbow[i]) - position_value (base.shoulder[i]);
      // Tuck the elbows in for the next person on a crowded bench.
      const auto pole = direction_value (right) * (.21f * s) -
                        direction_value (f) * .85f -
                        direction_value (up) * .38f;
      h.elbow_pole[i] = elbow * (1.f - loose) + pole * (.23f * loose);
      h.relax[i] = base.relax[i] + (sitting.relax[i] - base.relax[i]) * loose;
    }
    auto body = pose_holding (h);
    sauna_cast::from_walk (body, base, plant * blend_weight[one]);
    body.scarf_pitch = .21f * (stoop + push) * u::rad;
    body.strap_swing = -.10f * (stoop - push) * u::rad;
    body.eyes_closed = eye_blink (time);
    if (const auto hook = sauna_hook (walker.position, action)) {
      body.wearing_pack = false;
      body.loose_pack = hook;
    }
    return body;
  }
}
