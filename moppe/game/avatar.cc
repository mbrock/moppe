#include <moppe/game/avatar.hh>

#include <moppe/game/fishing.hh>
#include <moppe/game/walker.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace avatar_pose {
    template <Quantity Q>
    Q scaled (Q value, blend_weight_t w) {
      return value * w.numerical_value_in (one);
    }

    template <Quantity Q>
    Q scaled (Q value, proportion_t p) {
      return value * p.numerical_value_in (one);
    }

    template <Quantity Q, Quantity W1, Quantity W2, Quantity... Rest>
    Q scaled (Q value, W1 w1, W2 w2, Rest... rest) {
      return scaled (scaled (value, w1), w2, rest...);
    }

    blend_weight_t complement (blend_weight_t w) {
      return (1.0f - w.numerical_value_in (one)) * blend_weight[one];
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

    // `from` moved `by` along `way`.
    position_t
    moved (const position_t& from, const direction_t& way, meters_t by) {
      return from + quantity_cast<isq::position_vector> (along (way, by));
    }

    position_t moved (const position_t& from, const displacement_t& offset) {
      return from + quantity_cast<isq::position_vector> (offset);
    }

    direction_t flat_direction (const direction_t& way,
                                const direction_t& fallback) {
      const Vec3& v = direction_value (way);
      const Vec3 level (v[0], 0.0f, v[2]);
      return length2 (level) > 1e-6f ? unit_direction (normalized (level))
                                     : fallback;
    }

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
      return length2 (projected) > 1e-6f
               ? unit_direction (normalized (projected))
               : way;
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
      if (distance < 1e-5f * u::m) {
        reach = displacement (0.0f * u::m, -1.0f * u::m, 0.0f * u::m);
        distance = 1e-5f * u::m;
      }
      const direction_t axis = unit_direction (
        displacement_value (reach) * (1.0f / meters_value (distance)));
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
          s = Vec3 (0, 0, 1) - way * way[2];
        return unit_direction (normalized (s));
      }();
      return moved (moved (root, axis, along_bone), side, out);
    }
  }

  AvatarSkeleton pose_avatar (const WalkerPose& walker, seconds_t time) {
    using namespace avatar_pose;
    namespace size = avatar_size;
    AvatarSkeleton k;

    const direction_t up = unit_direction (Vec3 (0, 1, 0));
    const direction_t forward =
      flat_direction (walker.heading, unit_direction (Vec3 (0, 0, 1)));
    const direction_t right = cross_dir (up, forward);

    if (walker.swimming) {
      // Treading water, the hands scull beside the chest. Under way the
      // hips come up, the legs flutter and each hand reaches, pulls down
      // past the hip, then recovers out to the side with a high elbow.
      const blend_weight_t stroke =
        ease (0.0f * (u::m / u::s), 1.55f * (u::m / u::s), walker.stride_speed);
      const radians_t phase = scaled (PI2 * u::rad, walker.stride_phase);
      const speed_t vertical_speed = std::clamp (
        walker.vertical_speed, -1.4f * (u::m / u::s), 1.4f * (u::m / u::s));
      const radians_t tip = 0.25f * u::rad + scaled (1.0f * u::rad, stroke) -
                            0.38f * speed_value (vertical_speed) * u::rad;
      const direction_t spine = tilted (up, forward, tip);
      const direction_t belly = tilted (forward, up, -tip);
      const radians_t roll =
        scaled (0.33f * libm::sin (phase) * u::rad, stroke);
      HoldPose h;
      h.up = spine;
      h.facing = tilted (belly, right, roll);
      const position_t neck =
        moved (moved (walker.position, forward, scaled (0.5f * u::m, stroke)),
               up,
               (1.31f + 0.025f * libm::cos (2.0f * phase)) * u::m);
      h.pelvis = moved (neck, spine, -0.57f * u::m);
      h.gaze = direction_value (forward) +
               direction_value (belly) *
                 scaled (0.25f * one, stroke).numerical_value_in (one) +
               direction_value (right) * (0.22f * libm::sin (roll));
      h.head_up = direction_value (up);
      h.sole = unit_direction (normalized (-direction_value (spine) +
                                           direction_value (forward) * 0.15f));
      h.instep = unit_direction (-direction_value (h.facing));
      for (int i = 0; i < 2; ++i) {
        const int side = i == 0 ? -1 : 1;
        const radians_t beat = phase + i * PI * u::rad;
        const magnitude_t sweep = libm::sin (beat) * one;
        const magnitude_t reach = libm::cos (beat) * one;
        const displacement_t scull =
          along (forward, (0.14f + 0.13f * scalar_value (reach)) * u::m) +
          along (right, side * (0.26f + 0.12f * scalar_value (sweep)) * u::m) -
          along (up, 0.18f * u::m);
        const displacement_t crawl =
          along (forward, 0.49f * u::m * scalar_value (reach)) -
          along (up, 0.32f * u::m * scalar_value (sweep)) +
          along (right,
                 side * (0.10f + 0.15f * std::abs (scalar_value (sweep))) *
                   u::m);
        h.wrist[i] = moved (held_shoulder (h, i), mix (scull, crawl, stroke));
        h.elbow_pole[i] = direction_value (right) * side +
                          direction_value (up) * (0.5f - scalar_value (sweep));
        const radians_t kick = 3.0f * phase + i * PI * u::rad;
        h.ankle[i] =
          moved (h.pelvis,
                 along (spine, (-0.76f - 0.06f * libm::sin (kick)) * u::m) +
                   along (right, side * 0.14f * u::m) +
                   along (belly, 0.19f * u::m * libm::sin (kick)));
        h.knee_pole[i] = direction_value (belly);
      }
      return pose_holding (h);
    }

    // Gait weights: how much the body moves at all, how much of that is a
    // run, how much it steps round on the spot, and how far into the air
    // it is. The stride speed holds its last value through the air, so a
    // jump folds the legs out of the gait they left the ground in.
    constexpr auto part = proportion[one];
    const speed_t speed = walker.stride_speed;
    const radians_per_second_t turn = walker.turn_speed;
    const blend_weight_t moving =
      ease (0.05f * (u::m / u::s), 0.9f * (u::m / u::s), speed);
    const blend_weight_t running =
      ease (4.2f * (u::m / u::s), 7.0f * (u::m / u::s), speed);
    const blend_weight_t stepping =
      scaled (ease (0.1f * (u::rad / u::s), 0.9f * (u::rad / u::s), abs (turn)),
              complement (moving));
    const blend_weight_t gait = std::max (moving, stepping);
    const blend_weight_t air =
      walker.grounded ? 0.0f * blend_weight[one]
                      : ease (0.0f * u::s, 0.15f * u::s, walker.airborne);
    const proportion_t phase = walker.stride_phase;
    const magnitude_t breath = libm::sin (time * (1.7f * u::rad / u::s)) * one;
    const magnitude_t sway = libm::sin (time * (0.6f * u::rad / u::s)) * one;

    // A walk keeps a foot down most of the cycle; a run touches down for
    // under a quarter of it and is in flight between. Each foot is planted for
    // duty times the ground and the turn a cycle covers -- exactly what
    // the stride phase counts while it is down -- so it stays put.
    const proportion_t walk_duty =
      (0.62f - 0.03f * speed_value (std::min (speed, 3.2f * (u::m / u::s)))) *
      part;
    const proportion_t duty = mix (walk_duty, 0.23f * part, running);
    const per_second_t rate = gait_rate (speed, turn);
    const seconds_t per_cycle = rate > 1e-4f / u::s ? 1.0f / rate : 0.0f * u::s;
    const meters_t stance = scaled (speed * per_cycle, duty, moving);
    const radians_t stance_turn = scaled (turn * per_cycle, duty, gait);
    // A runner lands under the hips and pushes off well behind them.
    const meters_t back = scaled (0.09f * u::m, running, moving);
    const meters_t lift =
      scaled (mix (0.085f * u::m, 0.37f * u::m, running), moving) +
      scaled (0.07f * u::m, stepping);
    const meters_t track = mix (0.105f * u::m, 0.068f * u::m, moving);
    const direction_t travel = [&] {
      const Vec3& v = velocity_value (walker.velocity);
      const Vec3 level (v[0], 0.0f, v[2]);
      return length2 (level) > 0.04f ? unit_direction (normalized (level))
                                     : forward;
    }();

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

    // Feet: a planted foot moves backward under the body at ground speed
    // and turns against the body as it turns; a swinging foot arcs
    // forward and lands toe-up on its heel. A runner's foot kicks up
    // behind, comes through under a high knee, and reaches out to land.
    radians_t pitch[2];
    direction_t sole_way[2];
    // How much each foot hangs from its shin rather than keeping to the
    // ground: a runner's through the swing.
    blend_weight_t hang[2];
    for (int i = 0; i < 2; ++i) {
      const int side = i == 0 ? -1 : 1;
      const proportion_t t =
        std::fmod (phase.numerical_value_in (one) + (i == 0 ? 0.0f : 0.5f),
                   1.0f) *
        part;
      meters_t along_stride {};
      radians_t yaw {};
      meters_t raise {};
      const radians_t strike =
        scaled (mix (0.22f * u::rad, 0.09f * u::rad, running), gait);
      const radians_t push =
        scaled (mix (0.65f * u::rad, 0.88f * u::rad, running), gait);
      hang[i] = 0.0f * blend_weight[one];
      if (t < duty) {
        const proportion_t u = (t / duty).numerical_value_in (one) * part;
        const proportion_t centered = 0.5f * part - u;
        along_stride = scaled (stance, centered) - back;
        yaw = scaled (stance_turn, centered);
        pitch[i] =
          scaled (strike, complement (ease (0.0f * part, 0.22f * part, u))) -
          scaled (push, ease (0.52f * part, 1.0f * part, u));
      } else {
        const proportion_t u =
          ((t - duty) / (1.0f * part - duty)).numerical_value_in (one) * part;
        const blend_weight_t swung = ease (0.0f * part, 1.0f * part, u);
        hang[i] = scaled (running,
                          moving,
                          ease (0.0f * part, 0.2f * part, u),
                          complement (ease (0.75f * part, 1.0f * part, u)));
        const proportion_t swung_mid =
          (swung.numerical_value_in (one) - 0.5f) * part;
        yaw = scaled (stance_turn, swung_mid);
        // Match the planted foot's backward velocity at both ends. The
        // heel folds up behind the knee early, then reaches low to land.
        const proportion_t sweep =
          scaled (1.0f * part - u, ease (0.75f * part, 1.0f * part, u)) -
          scaled (u, complement (ease (0.0f * part, 0.25f * part, u)));
        along_stride =
          scaled (stance,
                  swung_mid +
                    sweep *
                      ((1.0f * part - duty) / duty).numerical_value_in (one)) -
          back;
        const radians_t arc = scaled (PI * u::rad, u);
        raise = lift * libm::sin (arc) * libm::sin (arc) *
                (1.0f + 0.65f * libm::cos (arc));
        pitch[i] =
          scaled (strike, ease (0.60f * part, 0.94f * part, u)) -
          scaled (push, complement (ease (0.04f * part, 0.55f * part, u)));
      }
      const displacement_t foot_offset =
        yawed_disp (along (travel, along_stride) + along (right, side * track),
                    yaw) +
        along (forward, scaled (side * 0.035f * u::m, complement (gait)));
      const position_t base_plan = moved (walker.position, foot_offset);
      const position_t base = at_height (plan (base_plan), ground (base_plan));
      // Roll over the heel, then the toe, on the actual ground plane.
      // Clearance is measured along its normal, not world up.
      const radians_t roll = pitch[i];
      const meters_t pivot =
        roll > radians_t {} ? 0.085f * u::m : -0.20f * u::m;
      const meters_t clearance =
        size::ankle_height * libm::cos (roll) + pivot * libm::sin (roll);
      k.ankle[i] = moved (
        base, up, raise + clearance / direction_value (ground_normal)[1]);
      sole_way[i] =
        project_onto_plane (yawed_dir (forward, yaw), ground_normal);
    }

    // The pelvis turns forward on the side of the swinging leg, drops a
    // little on that side at a walk, and leans with the trunk. Into a
    // turn the whole body banks, as anything going round must.
    const radians_t cycle_angle = scaled (PI2 * u::rad, phase);
    const radians_t stance_angle = scaled (PI2 * u::rad, phase - duty * 0.5f);
    const radians_t hip_turn =
      scaled (mix (0.10f * u::rad, 0.08f * u::rad, running), moving) *
      libm::cos (cycle_angle);
    const grade_t hip_drop =
      -scaled (mix (0.06f * grade[one], 0.03f * grade[one], running), moving) *
      libm::cos (stance_angle);
    const grade_t hip_tilt =
      0.03f * grade[one] + scaled (0.10f * grade[one], running, moving);
    const radians_t bank =
      std::clamp (0.55f *
                    std::atan (((speed * turn) / (standard_gravity * u::rad))
                                 .numerical_value_in (one)) *
                    u::rad,
                  -0.3f * u::rad,
                  0.3f * u::rad) *
      (walker.grounded ? 1.0f : 0.5f);
    const direction_t hip_ahead = yawed_dir (forward, hip_turn);
    const direction_t hip_side = yawed_dir (right, hip_turn);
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
      ground (walker.position) + 0.94f * u::m - scaled (0.05f * u::m, running);
    height += scaled (0.024f * u::m, complement (running), gait) *
              -libm::cos (2.0f * cycle_angle);
    height +=
      scaled (0.06f * u::m, running, moving) * -libm::cos (2.0f * stance_angle);
    height +=
      scaled (0.004f * u::m * scalar_value (breath), complement (moving)) -
      walker.landing_dip;
    const meters_t shift =
      -scaled (0.036f * u::m, moving, complement (running)) *
        libm::cos (stance_angle) +
      scaled ((-0.019f + 0.009f * scalar_value (sway)) * u::m,
              complement (gait));
    const position_t pelvis_plan =
      moved (walker.position, right, shift + 0.48f * u::m * libm::sin (bank));

    // Never ask a planted leg for more than it has: the hips drop instead,
    // which is what a long stride does anyway.
    const meters_t leg = (size::thigh + size::shin) * 0.985f;
    for (int i = 0; i < 2; ++i) {
      const int side = i == 0 ? -1 : 1;
      const displacement_t out = along (body_right, side * size::hip_width);
      const plan_displacement_t gap =
        plan (k.ankle[i]) - plan (moved (pelvis_plan, out));
      const meters_t spread = length (gap);
      if (spread < leg)
        height = std::min (height,
                           y_of (k.ankle[i]) - y_of (out) +
                             sqrt (leg * leg - spread * spread));
    }
    // Leave the loaded leg smoothly. On the way down, open the legs back
    // into the stride that will take the landing, not a two-footed stop.
    const blend_weight_t falling =
      ease (0.0f * (u::m / u::s), -5.0f * (u::m / u::s), walker.vertical_speed);
    const blend_weight_t tuck = air - scaled (0.92f * air, falling);
    k.pelvis =
      at_height (plan (pelvis_plan),
                 mix (height, y_of (walker.position) + 0.94f * u::m, tuck));

    // Airborne legs: one knee drawn up and the other trailing on the way
    // up, both reaching for the ground on the way down.
    for (int i = 0; i < 2; ++i) {
      const int side = i == 0 ? -1 : 1;
      k.hip[i] = moved (k.pelvis, body_right, side * size::hip_width);
      if (air > 0.0f * blend_weight[one]) {
        const magnitude_t split = -side * libm::cos (cycle_angle) * one;
        const meters_t lead = (0.04f + 0.17f * scalar_value (split)) * u::m;
        const meters_t drop = (0.62f - 0.12f * scalar_value (split)) * u::m;
        const position_t tucked =
          moved (k.hip[i],
                 along (forward, mix (lead, lead * 0.3f, falling)) -
                   along (up, mix (drop, 0.84f * u::m, falling)) +
                   along (right, side * 0.03f * u::m));
        k.ankle[i] = mix (k.ankle[i], tucked, tuck);
        pitch[i] = mix (
          pitch[i], -0.45f * u::rad + scaled (0.3f * u::rad, falling), tuck);
      }
      const Vec3 pole = direction_value (sole_way[i]) +
                        direction_value (right) * (side * 0.15f);
      k.knee[i] = bend (k.hip[i], k.ankle[i], size::thigh, size::shin, pole);

      direction_t sole = tilted (sole_way[i], ground_normal, pitch[i]);
      direction_t instep = tilted (ground_normal, sole_way[i], -pitch[i]);
      if (hang[i] > 0.0f * blend_weight[one]) {
        // Square to the shin, toes pointed a little.
        const direction_t shin = direction_of (
          quantity_cast<isq::displacement> (k.ankle[i] - k.knee[i]));
        const direction_t square = cross_dir (shin, body_right);
        sole = blend_dir (sole, tilted (square, shin, 0.45f * u::rad), hang[i]);
        instep = cross_dir (sole, body_right);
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
    const radians_t lean =
      0.035f * u::rad +
      scaled (mix (0.06f * u::rad, 0.20f * u::rad, running), moving) +
      scaled (0.10f * u::rad, air) - scaled (0.03f * u::rad, air, falling);
    const radians_t head_aside =
      std::tanh (radians_value (walker.look_aside)) * u::rad;
    const radians_t chest_aside =
      0.5f * std::tanh (radians_value (walker.look_aside - head_aside) / 0.5f) *
      u::rad;
    const radians_t twist =
      -scaled (mix (0.12f * u::rad, 0.20f * u::rad, running), moving) *
        libm::cos (cycle_angle) +
      chest_aside;
    const direction_t turned = yawed_dir (forward, twist);
    const direction_t chest_up = unit_direction (normalized (
      direction_value (up) + direction_value (turned) * libm::tan (lean) +
      direction_value (yawed_dir (right, twist)) *
        (radians_value (bank) + 0.3f * hip_drop.numerical_value_in (one))));
    const direction_t chest_right = cross_dir (chest_up, turned);
    const direction_t chest_forward = cross_dir (chest_right, chest_up);
    const position_t waist = moved (k.pelvis, body_up, 0.10f * u::m);
    const position_t neck =
      moved (waist, chest_up, (0.47f + 0.003f * scalar_value (breath)) * u::m);
    k.chest_up = chest_up;
    k.chest_forward = chest_forward;
    k.waist = waist;
    k.chest =
      moved (waist, chest_up, (0.27f + 0.004f * scalar_value (breath)) * u::m);
    k.neck = neck;

    // The head keeps its eyes on the horizon through the lean and the
    // stride and follows the walker's gaze.
    const radians_t nod = std::clamp<radians_t> (walker.look_pitch * 0.6f,
                                                 -0.5f * u::rad,
                                                 0.45f * u::rad) -
                          lean * 0.24f;
    const direction_t gaze = yawed_dir (forward, head_aside + chest_aside);
    const direction_t head_forward = tilted (gaze, up, nod);
    const direction_t head_up = tilted (up, gaze, -nod);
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
      const position_t shoulder = moved (moved (neck, chest_up, -0.07f * u::m),
                                         chest_right,
                                         side * size::shoulder_width);
      k.shoulder[i] = shoulder;
      // The left hand steadies the basket beside the thigh. It doesn't
      // pump up to the chest in lockstep with the free arm.
      const bool carrying = i == 0;
      const magnitude_t beat =
        side * libm::cos (scaled (PI2 * u::rad, phase - 0.045f * part)) * one;
      const radians_t swing =
        scaled (mix (0.37f * u::rad, 0.72f * u::rad, running), moving) *
          scalar_value (beat) * (carrying ? 0.34f : 1.0f) -
        0.08f * u::rad +
        scaled (mix (0.42f * u::rad, 0.15f * u::rad, falling), air);
      const radians_t spread =
        (carrying ? 0.15f : 0.075f) * u::rad +
        scaled (0.012f * u::rad * scalar_value (breath), complement (moving)) +
        scaled (mix (0.21f * u::rad, 0.35f * u::rad, falling), air);
      const direction_t down = unit_direction (-direction_value (chest_up));
      const direction_t arm = tilted (
        tilted (down, chest_forward, swing), chest_right, side * spread);
      const position_t elbow = moved (shoulder, arm, size::upper_arm);
      k.elbow[i] = elbow;

      const radians_t fold =
        0.30f * u::rad +
        scaled (
          mix (0.18f * u::rad, (carrying ? 0.48f : 1.12f) * u::rad, running),
          moving) +
        scaled (0.32f * u::rad, air) + swing * (carrying ? 0.25f : 0.45f);
      const direction_t across = unit_direction (
        normalized (direction_value (chest_forward) -
                    direction_value (chest_right) *
                      scaled (side * 0.35f * one, running, moving)
                        .numerical_value_in (one)));
      const direction_t ahead = [&] {
        const Vec3& a = direction_value (arm);
        const Vec3& c = direction_value (across);
        const Vec3 p = c - a * dot (c, a);
        return length2 (p) > 1e-6f ? unit_direction (normalized (p))
                                   : chest_forward;
      }();
      const direction_t forearm = tilted (arm, ahead, fold);
      k.wrist[i] = moved (elbow, forearm, size::forearm);
    }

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

    // Fishing, the right hand holds the rod out before the body, or up
    // by the shoulder as it swings back to cast.
    if (walker.rod) {
      position_t hand = rod_hand (k, walker.rod->raise);
      k.elbow[1] = bend (k.shoulder[1],
                         hand,
                         size::upper_arm,
                         size::forearm,
                         direction_value (chest_right) * 0.6f -
                           direction_value (chest_up));
      k.wrist[1] = hand;
    }

    // Firefighting: two-handed braced stance holding the pistol-grip nozzle
    // out along the spray aim direction on the right side (index 0,
    // -chest_right) so the hose sweeps cleanly past the right hip without
    // clipping the torso.
    if (walker.hose) {
      const direction_t aim =
        unit_direction (normalized (direction_value (walker.hose->aim)));
      const meters_t buzz =
        walker.hose->spraying
          ? 0.004f * libm::sin (time * (52.0f * u::rad / u::s)) * u::m
          : 0.0f * u::m;
      const direction_t right_dir =
        unit_direction (-direction_value (chest_right));
      const position_t grip =
        moved (k.chest,
               along (aim, 0.42f * u::m) + along (right_dir, 0.25f * u::m) +
                 along (chest_up, -0.08f * u::m + buzz));
      const position_t fore =
        moved (grip,
               along (aim, 0.16f * u::m) + along (right_dir, -0.05f * u::m) +
                 along (chest_up, 0.04f * u::m));
      k.wrist[0] = grip;
      k.elbow[0] = bend (k.shoulder[0],
                         k.wrist[0],
                         size::upper_arm,
                         size::forearm,
                         -direction_value (chest_right) * 0.65f -
                           direction_value (chest_up) * 0.85f);
      k.wrist[1] = fore;
      k.elbow[1] = bend (k.shoulder[1],
                         k.wrist[1],
                         size::upper_arm,
                         size::forearm,
                         direction_value (chest_right) * 0.55f -
                           direction_value (chest_up) * 0.85f);
    }

    // Checking the smartphone: raise the right hand smoothly in front of the
    // upper chest and tilt the head gently down toward the glowing screen.
    if (walker.holding_phone && !walker.swimming && !walker.hose &&
        !walker.rod && !walker.rope_end) {
      position_t hand = moved (k.chest,
                               along (chest_forward, 0.37f * u::m) +
                                 along (chest_right, 0.04f * u::m) +
                                 along (chest_up, 0.13f * u::m));
      k.elbow[1] = bend (k.shoulder[1],
                         hand,
                         size::upper_arm,
                         size::forearm,
                         direction_value (chest_right) * 0.55f -
                           direction_value (chest_up) * 0.90f -
                           direction_value (chest_forward) * 0.25f);
      k.wrist[1] = hand;
      const radians_t phone_nod = -0.26f * u::rad;
      const direction_t look_fwd = tilted (chest_forward, chest_up, phone_nod);
      const direction_t look_up = tilted (chest_up, chest_forward, -phone_nod);
      k.head_forward = look_fwd;
      k.head_up = look_up;
      k.head =
        moved (moved (neck, look_up, 0.15f * u::m), look_fwd, 0.015f * u::m);
    }
    return k;
  }

  namespace {
    struct Trunk {
      direction_t right, chest_up, chest_forward, chest_right;
      position_t waist, chest, neck;
    };

    Trunk hold_trunk (const HoldPose& h) {
      const direction_t chest_up = avatar_pose::tilted (h.up, h.facing, h.lean);
      const direction_t chest_forward =
        avatar_pose::tilted (h.facing, h.up, -h.lean);
      const position_t waist =
        avatar_pose::moved (h.pelvis, h.up, 0.10f * u::m);
      return {
        .right = avatar_pose::cross_dir (h.up, h.facing),
        .chest_up = chest_up,
        .chest_forward = chest_forward,
        .chest_right = avatar_pose::cross_dir (chest_up, chest_forward),
        .waist = waist,
        .chest = avatar_pose::moved (waist, chest_up, 0.27f * u::m),
        .neck = avatar_pose::moved (waist, chest_up, 0.47f * u::m),
      };
    }

    position_t shoulder_of (const Trunk& t, int side) {
      return avatar_pose::moved (
        avatar_pose::moved (t.neck, t.chest_up, -0.07f * u::m),
        t.chest_right,
        (side == 0 ? -1 : 1) * avatar_size::shoulder_width);
    }
  }

  position_t held_shoulder (const HoldPose& hold, int side) {
    return shoulder_of (hold_trunk (hold), side);
  }

  AvatarSkeleton pose_holding (const HoldPose& h) {
    using avatar_pose::bend;
    using avatar_pose::moved;
    namespace size = avatar_size;
    const Trunk t = hold_trunk (h);
    AvatarSkeleton k;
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
      k.elbow[i] = bend (k.shoulder[i],
                         k.wrist[i],
                         size::upper_arm,
                         size::forearm,
                         h.elbow_pole[i]);

      k.hip[i] = moved (h.pelvis, t.right, side * size::hip_width);
      k.ankle[i] = h.ankle[i];
      k.knee[i] =
        bend (k.hip[i], k.ankle[i], size::thigh, size::shin, h.knee_pole[i]);
      k.heel[i] = moved (
        moved (k.ankle[i], h.sole, -0.07f * u::m), h.instep, -0.07f * u::m);
      k.toe[i] = moved (
        moved (k.ankle[i], h.sole, 0.19f * u::m), h.instep, -0.07f * u::m);
    }
    return k;
  }
}
