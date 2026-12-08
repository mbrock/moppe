#include <moppe/game/rescue.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    // Kept in a namespace of its own: the engine is a unity build.
    namespace rescue_rig {
      // How lively a meeting is: the share of the closing speed they part
      // with, and the least parting speed of any real knock.
      constexpr proportion_t restitution = 0.55f * proportion[one];
      constexpr speed_t least_rebound = 0.8f * u::m / u::s;
      // How fast overlap is undone, per second, and at most.
      constexpr per_second_t overlap_rate = 4.0f / u::s;
      constexpr speed_t overlap_speed = 2.5f * u::m / u::s;
      // Machines push each other about more than they lift each other.
      constexpr scale_factor_t level_bias = 0.3f * scale_factor[one];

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
    }
  }

  using namespace rescue_rig;

  position_t MachineBody::point (const displacement_t& local) const {
    const Vec3& l = displacement_value (local);
    const Vec3& u = direction_value (up);
    const Vec3& f = direction_value (forward);
    const Vec3 left = normalized (cross (u, f));
    return moppe::position (position_value (position) + left * l[0] + u * l[1] +
                            f * l[2]);
  }

  namespace {
    namespace rescue_rig {
      // A bumper in the world, and the weight behind it.
      struct Placed {
        position_t centre {};
        meters_t radius {};
        kilograms_t mass = 1.0f * u::kg;
      };

      struct PlacedBody {
        std::size_t begin = 0;
        std::size_t end = 0;
        meters_t reach {};
        bool finite = false;
      };

      bool vec_finite (const Vec3& v) noexcept {
        return std::isfinite (v[0]) && std::isfinite (v[1]) &&
               std::isfinite (v[2]);
      }

      // Appends a machine's bumpers (and any towed trailer's bumpers) into
      // `placed` once per call and computes a bounding sphere about
      // `body.position`, rejecting any body whose state has gone NaN.
      PlacedBody place_bumpers (const MachineBody& body,
                                std::vector<Placed>& placed) {
        PlacedBody out { .begin = placed.size (), .end = placed.size () };
        if (!vec_finite (position_value (body.position)) ||
            !vec_finite (velocity_value (body.velocity)) ||
            !vec_finite (direction_value (body.forward)) ||
            !vec_finite (direction_value (body.up)))
          return out;

        const MachineKind& shape = machine_kind (body.machine);
        const auto add = [&] (const position_t& centre,
                              meters_t radius,
                              kilograms_t mass) -> bool {
          if (!vec_finite (position_value (centre)) ||
              !std::isfinite (meters_value (radius)))
            return false;
          const meters_t extent =
            quantity_cast<isq::displacement> (centre - body.position)
              .magnitude () +
            radius;
          if (!std::isfinite (meters_value (extent)))
            return false;
          out.reach = std::max (out.reach, extent);
          placed.push_back ({ centre, radius, mass });
          return true;
        };

        for (const Bumper& p :
             body.bumpers.empty () ? shape.bumpers : body.bumpers)
          if (!add (body.point (p.centre), p.radius, body.mass)) {
            placed.resize (out.begin);
            return out;
          }

        if (body.towing) {
          if (!vec_finite (position_value (body.towed_position)) ||
              !vec_finite (direction_value (body.towed_forward)) ||
              !vec_finite (direction_value (body.towed_up))) {
            placed.resize (out.begin);
            return out;
          }
          const direction_t left = unit_direction (
            normalized (cross (direction_value (body.towed_up),
                               direction_value (body.towed_forward))));
          for (const Bumper& p : shape.towed_bumpers) {
            const position_t centre =
              body.towed_position +
              quantity_cast<isq::position_vector> (
                along (left, x_of (p.centre)) +
                along (body.towed_up, y_of (p.centre)) +
                along (body.towed_forward, z_of (p.centre)));
            if (!add (centre, p.radius, body.towed_mass)) {
              placed.resize (out.begin);
              return out;
            }
          }
        }

        out.end = placed.size ();
        out.finite = true;
        return out;
      }
    }
  }

  std::vector<Bump> find_bumps (std::span<const MachineBody> bodies) {
    std::vector<Bump> found;
    const std::size_t count = bodies.size ();
    std::vector<Placed> placed;
    placed.reserve (count * 4u);
    std::vector<PlacedBody> slices;
    slices.reserve (count);
    for (const MachineBody& body : bodies)
      slices.push_back (place_bumpers (body, placed));

    for (std::size_t i = 0; i < count; ++i) {
      const PlacedBody& sa = slices[i];
      if (!sa.finite)
        continue;
      const MachineBody& a = bodies[i];
      for (std::size_t j = i + 1; j < count; ++j) {
        const PlacedBody& sb = slices[j];
        if (!sb.finite)
          continue;
        const MachineBody& b = bodies[j];
        if (!a.ours && !b.ours)
          continue;
        const meters_t sum = sa.reach + sb.reach;
        const displacement_t span =
          quantity_cast<isq::displacement> (a.position - b.position);
        if (!(dot (span, span) <= sum * sum))
          continue;
        // The deepest overlap of any two of their spheres.
        meters_t deepest {};
        kilograms_t mass_a = a.mass, mass_b = b.mass;
        direction_t normal = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        position_t at {};
        for (std::size_t pi = sa.begin; pi < sa.end; ++pi) {
          const Placed& p = placed[pi];
          for (std::size_t qi = sb.begin; qi < sb.end; ++qi) {
            const Placed& q = placed[qi];
            const displacement_t apart =
              quantity_cast<isq::displacement> (p.centre - q.centre);
            const meters_t distance =
              length (displacement_value (apart)) * u::m;
            const meters_t overlap = p.radius + q.radius - distance;
            if (overlap <= deepest)
              continue;
            deepest = overlap;
            mass_a = p.mass;
            mass_b = q.mass;
            normal = distance > 1e-4f * u::m
                       ? unit_direction (displacement_value (apart) *
                                         (1.0f / meters_value (distance)))
                       : unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
            at = q.centre + quantity_cast<isq::position_vector> (
                              along (normal, q.radius - 0.5f * overlap));
          }
        }
        if (deepest <= 0.0f * u::m)
          continue;
        const displacement_t biased = displacement (
          direction_value (normal)[0] * u::m,
          (direction_value (normal)[1] * level_bias.numerical_value_in (one)) *
            u::m,
          direction_value (normal)[2] * u::m);
        normal = length2 (displacement_value (biased)) < 1e-6f
                   ? unit_direction (Vec3 (0.0f, 0.0f, 1.0f))
                   : unit_direction (normalized (displacement_value (biased)));

        const speed_t closing = dot (velocity_value (a.velocity - b.velocity),
                                     direction_value (normal)) *
                                u::m / u::s;
        speed_t parting =
          std::min<speed_t> (deepest * overlap_rate, overlap_speed);
        if (closing < 0.0f * u::m / u::s)
          parting = std::max (parting,
                              std::max<speed_t> (quantity_cast<isq::speed> (
                                                   -closing * restitution),
                                                 least_rebound));
        if (closing >= parting || mass_a <= 0.0f * u::kg ||
            mass_b <= 0.0f * u::kg ||
            !std::isfinite (kilograms_value (mass_a)) ||
            !std::isfinite (kilograms_value (mass_b)))
          continue;
        const kilograms_t reduced = mass_a * mass_b / (mass_a + mass_b);
        // The momentum each takes, newton-seconds along the normal.
        const quantity<u::N * u::s, float> blow = reduced * (parting - closing);
        found.push_back (
          { .a = static_cast<int> (i),
            .b = static_cast<int> (j),
            .at = at,
            .impulse = impulse (direction_value (normal) *
                                blow.numerical_value_in (u::N * u::s)),
            .speed = std::max (0.0f * u::m / u::s, -closing) });
      }
    }
    return found;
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
