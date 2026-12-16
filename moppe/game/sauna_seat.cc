#include <moppe/game/sauna_seat.hh>

#include <moppe/game/avatar.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_site.hh>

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

  bool show_place_rest (const PlaceRest& rest, proportion_t load) {
    return rest.kind != PlaceRest::Kind::none &&
           load > (rest.stepped ? 0.f : .5f) * proportion[one];
  }

  AvatarSkeleton pose_place_visit (const PlaceRest& rest,
                                   const WalkerPose& walker,
                                   proportion_t load,
                                   radians_t gaze_yaw,
                                   inclination_t gaze_pitch,
                                   seconds_t time) {
    if (!rest.stepped || rest.kind != PlaceRest::Kind::bench)
      return pose_place_rest (rest, gaze_yaw, gaze_pitch, time);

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
    const auto sitting = pose_place_rest (spot, gaze_yaw, gaze_pitch, time);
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
    return body;
  }
}
