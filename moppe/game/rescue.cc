#include <moppe/game/rescue.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    // Kept in a namespace of its own: the engine is a unity build.
    namespace rescue_rig {
      // A machine stuck: how long the throttle may be open without getting
      // three metres on before it is stuck, and how often it heaves.
      constexpr meters_t free_distance = 3.0f * u::m;
      constexpr seconds_t stuck_after = 3.0f * u::s;
      constexpr seconds_t heave_every = 1.5f * u::s;

      // The rope: how hard it pulls (or holds off) for how far it is from
      // its length, how it is damped, and the most it gives, and how much
      // of the machine's weight it lifts while it pulls, as accelerations
      // of the machine. A generous helper, much stronger than any walker.
      constexpr quantity<one / pow<2> (u::s), float> rope_rate =
        22.0f / pow<2> (u::s);
      constexpr per_second_t rope_damping = 2.5f / u::s;
      constexpr metres_per_second_squared_t rope_most =
        7.0f * u::m / pow<2> (u::s);
      constexpr metres_per_second_squared_t rope_lift = 0.3f * standard_gravity;
      // The stretch over which the rope comes taut.
      constexpr meters_t rope_taking_up = 0.15f * u::m;

      bool vec_finite (const Vec3& v) noexcept {
        return std::isfinite (v[0]) && std::isfinite (v[1]) &&
               std::isfinite (v[2]);
      }

      displacement_t
      body_offset (direction_t up, direction_t forward, displacement_t local) {
        const auto left = unit_direction (
          normalized (cross (direction_value (up), direction_value (forward))));
        return along (left, x_of (local)) + along (up, y_of (local)) +
               along (forward, z_of (local));
      }
    }
  }

  using namespace rescue_rig;

  position_t MachineBody::point (const displacement_t& local) const {
    return position + quantity_cast<isq::position_vector> (
                        body_offset (up, forward, local));
  }

  bool strain (Trouble& trouble,
               position_t position,
               control_signal_t throttle,
               seconds_t dt) {
    if (!vec_finite (position_value (position)) ||
        !std::isfinite (seconds_value (dt)) || dt < 0.0f * u::s ||
        !std::isfinite (throttle.numerical_value_in (one)))
      return false;
    const displacement_t moved =
      quantity_cast<isq::displacement> (position - trouble.anchor);
    if (dot (moved, moved) > free_distance * free_distance) {
      trouble = { .anchor = position };
      return false;
    }
    const bool trying = abs (throttle) > 0.4f * control_signal[one];
    if (!trying) {
      // Let off, the next try heaves at once if it is still stuck; one
      // not yet stuck starts its count again, so the throttle's bursts
      // of a turn on the spot do not add up to being stuck.
      trouble.heave_wait = {};
      if (!trouble.stuck)
        trouble.strain = {};
      return false;
    }
    trouble.strain += dt;
    if (trouble.strain < stuck_after)
      return false;
    trouble.stuck = true;
    trouble.heave_wait -= dt;
    if (trouble.heave_wait > 0.0f * u::s)
      return false;
    trouble.heave_wait = heave_every;
    return true;
  }

  velocity_t heave (const Trouble& trouble,
                    direction_t forward,
                    control_signal_t throttle) {
    const plan_displacement_t flat = plan_displacement (
      direction_value (forward)[0] * u::m, direction_value (forward)[2] * u::m);
    const direction_t ahead =
      hypot (flat) > 1e-3f * u::m
        ? unit_direction (normalized (Vec3 (
            direction_value (forward)[0], 0.0f, direction_value (forward)[2])))
        : unit_direction (Vec3 (0, 0, 1));
    const scale_factor_t n =
      static_cast<float> (trouble.heaves) * scale_factor[one];
    const speed_t along = std::min<speed_t> (
      2.0f * u::m / u::s + 0.6f * u::m / u::s * n.numerical_value_in (one),
      5.5f * u::m / u::s);
    const speed_t lift = std::min<speed_t> (
      1.8f * u::m / u::s + 0.4f * u::m / u::s * n.numerical_value_in (one),
      4.0f * u::m / u::s);
    const speed_t signed_along =
      throttle < 0.0f * control_signal[one] ? -along : along;
    return velocity (direction_value (ahead) * speed_value (signed_along) +
                     Vec3 (0.0f, speed_value (lift), 0.0f));
  }

  HaulForce haul_force (const Haul& haul,
                        const MachineBody& body,
                        position_t feet,
                        velocity_t walker_velocity) {
    if (!vec_finite (position_value (body.position)) ||
        !vec_finite (velocity_value (body.velocity)) ||
        !vec_finite (direction_value (body.forward)) ||
        !vec_finite (direction_value (body.up)) ||
        !vec_finite (position_value (feet)) ||
        !vec_finite (velocity_value (walker_velocity)) ||
        !std::isfinite (meters_value (haul.rope)) ||
        !std::isfinite (kilograms_value (body.mass)) ||
        body.mass <= 0.0f * u::kg)
      return {};
    const position_t tie = body.point (haul.tie);
    const plan_displacement_t flat = plan (feet) - plan (tie);
    const meters_t distance = hypot (flat);
    if (distance < 1e-4f * u::m)
      return {};
    const direction_t out =
      unit_direction (Vec3 ((x_of (flat) / distance).numerical_value_in (one),
                            0.0f,
                            (z_of (flat) / distance).numerical_value_in (one)));
    // Held short, the rope keeps the machine at its length: it pulls it
    // after a walker going away, and holds it off one coming nearer or
    // standing in its way, so that it never rolls over them.
    const meters_t stretch = distance - haul.rope;
    const speed_t closing =
      dot (velocity_value (body.velocity - walker_velocity),
           direction_value (out)) *
      u::m / u::s;
    const metres_per_second_squared_t pull =
      std::clamp<metres_per_second_squared_t> (
        rope_rate * stretch - rope_damping * closing, -rope_most, rope_most);
    const proportion_t taut =
      std::clamp (
        (stretch / rope_taking_up).numerical_value_in (one), 0.0f, 1.0f) *
      proportion[one];
    // The rope's rates are accelerations; the machine's weight makes them
    // forces.
    return { .pull =
               force (direction_value (out) * newtons_value (pull * body.mass)),
             .lift = force (Vec3 (0.0f,
                                  newtons_value (quantity_cast<isq::force> (
                                    rope_lift * taut * body.mass)),
                                  0.0f)) };
  }
}
