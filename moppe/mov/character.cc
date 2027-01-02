#include <moppe/mov/character.hh>

#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/live_rules.hh>
#include <moppe/spatial/finite.hh>

#include <algorithm>
#include <cfloat>
#include <cmath>

#include <box3d/box3d.h>

namespace moppe::mov {
  namespace {
    // Toward the wish, with no input, and in the air: weighted human
    // push-off and planted-foot deceleration rather than arcade snapping.
    constexpr metres_per_second_squared_t ground_acceleration =
      14.5f * u::m / pow<2> (u::s);
    constexpr metres_per_second_squared_t ground_braking =
      15.5f * u::m / pow<2> (u::s);
    // Plant against the run until the feet change direction. From a
    // sprint, aim to turn back within one stride (about a quarter second).
    constexpr metres_per_second_squared_t counter_braking =
      22.0f * u::m / pow<2> (u::s);
    constexpr metres_per_second_squared_t air_acceleration =
      7.0f * u::m / pow<2> (u::s);
    constexpr metres_per_second_squared_t swim_acceleration =
      9.0f * u::m / pow<2> (u::s);
    constexpr auto steering_speed_squared = 1e-4f * pow<2> (u::m / u::s);
    constexpr seconds_t coyote_time = 0.12f * u::s;
    constexpr seconds_t jump_buffer_time = 0.14f * u::s;
    // A grounded body follows ground falling away by this much per step
    // instead of launching off every crest.
    constexpr meters_t snap_reach = 0.35f * u::m;
    // A ski can follow ripples, but not a lip falling away faster
    // than the legs can extend. Measure against the incoming tangent.
    constexpr speed_t ski_extension = 1.6f * u::m / u::s;
    // Feet that rise or fall this much more than the ground's slope
    // predicts stepped onto or off something; the slope itself needs no
    // easing.
    constexpr meters_t step_snap = 0.04f * u::m;
    constexpr damping_t step_ease = 12.0f / u::s;

    // Climbing costs speed in proportion to the uphill component of travel.
    constexpr proportion_t uphill_loss = 0.45f * proportion[one];
    constexpr proportion_t full_loss_incline = 0.77f * proportion[one];

    // In low gravity only part of the launch speed scales with gravity.
    constexpr scale_factor_t min_gravity = 0.05f * scale_factor[one];
    constexpr scale_factor_t max_gravity = 4.0f * scale_factor[one];
    constexpr scale_factor_t full_jump_gravity = 0.99f * scale_factor[one];
    constexpr scale_factor_t base_jump_scale = 0.76f * scale_factor[one];
    constexpr proportion_t gravity_share = 0.24f * proportion[one];

    // Ignore shallow contacts and limit how far a bank pushes sideways.
    constexpr meters_t plane_margin = 0.05f * u::m;
    constexpr proportion_t min_wall_component = 0.05f * proportion[one];
    constexpr proportion_t depth_divisor_floor = 0.25f * proportion[one];
    constexpr meters_t steep_rise_tolerance = 0.01f * u::m;
    constexpr proportion_t min_normal_y = 0.1f * proportion[one];

    // The capsule's hemisphere centres above the feet.
    const displacement_t capsule_low = displacement (Vec3 (
      0.0f, meters_value (Character::step_height + Character::radius), 0.0f));
    const displacement_t capsule_high = displacement (
      Vec3 (0.0f, meters_value (Character::height - Character::radius), 0.0f));

    // How fast a body climbs.
    speed_t climb_of (const velocity_t& v) {
      return velocity_value (v)[1] * (u::m / u::s);
    }

    // The heightfield's own slope, by central differences over a span a
    // little under a foot, so the plane agrees with the heights the feet
    // are set on rather than with the smoothed shading normals.
    direction_t terrain_slope_normal (const WalkingGround& surface,
                                      const plan_position_t& at) {
      constexpr meters_t half_span = 0.25f * u::m;
      const plan_displacement_t east =
        plan_displacement (half_span, 0.0f * u::m);
      const plan_displacement_t south =
        plan_displacement (0.0f * u::m, half_span);
      const meters_t dx =
        surface.height (at + east) - surface.height (at - east);
      const meters_t dz =
        surface.height (at + south) - surface.height (at - south);
      return direction_of (displacement (Vec3 (-meters_value (dx),
                                               meters_value (2.0f * half_span),
                                               -meters_value (dz))));
    }

    // `v` without its vertical part.
    Vec3 horizontal (const Vec3& v) {
      return Vec3 (v[0], 0.0f, v[2]);
    }
    template <class Q>
    Q horizontal (const Q& v) {
      const Vec3 value = v.numerical_value_in (v.unit);
      return Vec3 (value[0], 0.0f, value[2]) * Q::reference;
    }

    // Moves `v` toward `target` by at most `amount`.
    velocity_t
    approach (const velocity_t& v, const velocity_t& target, speed_t amount) {
      if (!spatial::finite (target) || !std::isfinite (speed_value (amount)) ||
          !(amount >= 0.0f * (u::m / u::s)))
        return v;
      const velocity_t gap = target - v;
      const speed_t distance = gap.magnitude ();
      if (!std::isfinite (speed_value (distance)) || distance <= amount ||
          distance <= 0.0f * (u::m / u::s))
        return target;
      return v + gap * (amount / distance);
    }

  }

  void Character::spawn (position_t feet) {
    m_state = State {};
    if (spatial::finite (feet))
      m_state.position = feet;
    m_state.velocity = moppe::velocity (Vec3 ());
  }

  void Character::spawn (position_t feet, velocity_t velocity) {
    spawn (feet);
    if (spatial::finite (velocity))
      m_state.velocity = velocity;
    m_state.grounded = false;
  }

  Character::Support Character::probe (const position_t& feet,
                                       meters_t reach_down,
                                       const WalkingGround& surface,
                                       const MoverScene* obstacles,
                                       meters_t foot,
                                       meters_t step) {
    Support support;
    const meters_t ground = surface.height (plan (feet));
    if (ground <= height_of (feet) + step &&
        ground >= height_of (feet) - reach_down) {
      support.found = true;
      support.height = ground;
      support.normal = terrain_slope_normal (surface, plan (feet));
    }
    return probe_objects (feet, reach_down, obstacles, foot, support, step);
  }

  Character::Support Character::probe_objects (const position_t& feet,
                                               meters_t reach_down,
                                               const MoverScene* obstacles,
                                               meters_t foot,
                                               Support support,
                                               meters_t step) {
    if (!obstacles)
      return support;

    // A rock's top is found by a narrow sphere dropped from step height:
    // narrower than the capsule, so a body is not held up by a flank it is
    // merely brushing.
    const position_t from =
      feet + quantity_cast<isq::position_vector> (
               displacement (Vec3 (0.0f, meters_value (step + foot), 0.0f)));
    const GroundHit hit = obstacles->cast_down (from, foot, step + reach_down);
    if (hit.hit && walkable (hit.normal) &&
        (!support.found || height_of (hit.point) > support.height)) {
      support.found = true;
      support.height = height_of (hit.point);
      support.normal = hit.normal;
    }
    return support;
  }

  void Character::slide (position_t& feet,
                         const displacement_t& delta,
                         bool grounded,
                         const WalkingGround& surface,
                         const MoverScene* obstacles) {
    const auto size = m_size.numerical_value_in (one);
    const auto width = radius * size;
    const auto low_end = capsule_low * size;
    const auto high_end =
      (capsule_high -
       displacement (meters_t {}, m_state.crouch_drop, meters_t {})) *
      size;
    // Box3D's mover loop: gather the planes the capsule touches, solve the
    // displacement that honours them, sweep it so nothing tunnels, repeat
    // from where it stopped.
    // At 77 km the smallest step in a coordinate is almost 8 mm. A
    // slightly diagonal walk can lose its sideways component every tick
    // and miss a doorway. Compensate only for rounding the target, never
    // for motion that a wall, terrain or the contact solver rejects.
    const displacement_t request = delta + m_state.travel_remainder;
    const position_t target =
      feet + quantity_cast<isq::position_vector> (request);
    const displacement_t rounded = target - feet;
    m_state.travel_remainder = horizontal (request - rounded);
    const meters_t reach = rounded.magnitude () + plane_margin;
    CollisionPlaneBuffer planes;
    for (int iteration = 0; iteration < 4; ++iteration) {
      m_planes.clear ();
      if (obstacles)
        obstacles->collide_mover (feet, low_end, high_end, width, m_planes);

      // The heightfield is not a Box3D shape; its planes come from the
      // ground under and around the capsule's lower hemisphere. On ground
      // that can be walked the hemisphere floats clear of them, so only a
      // bank too steep to climb ever pushes back.
      const position_t low =
        feet + quantity_cast<isq::position_vector> (low_end);
      for (int k = 0; k < 7; ++k) {
        position_t at = low;
        if (k > 0) {
          const radians_t angle =
            static_cast<float> (k - 1) * (PI2 / 6.0f) * u::rad;
          const direction_t way =
            unit_direction (Vec3 (libm::cos (angle), 0.0f, libm::sin (angle)));
          at += quantity_cast<isq::position_vector> (along (way, width));
        }
        const direction_t normal = terrain_slope_normal (surface, plan (at));
        const position_t ground =
          at_height (plan (at), surface.height (plan (at)));
        const meters_t depth =
          width - dot (direction_value (normal),
                       (low - ground).numerical_value_in (si::metre)) *
                    u::m;
        if (depth > -reach)
          m_planes.push_back ({ normal, depth });
      }

      planes.clear ();
      for (const MoverPlane& plane : m_planes) {
        direction_t normal = plane.normal;
        meters_t depth = plane.depth;
        if (grounded) {
          // Standing, every contact is a wall: the probe, not the solver,
          // decides the height of the feet, so a push up a rock's flank
          // must not become a climb.
          const proportion_t flat =
            length (plan (direction_value (normal))) * proportion[one];
          if (flat < min_wall_component)
            continue;
          normal = unit_direction (horizontal (direction_value (normal)) *
                                   (1.0f / flat.numerical_value_in (one)));
          depth /=
            std::max (flat, depth_divisor_floor).numerical_value_in (one);
        }
        planes.push_back (
          { { to_b3 (direction_value (normal)), meters_value (depth) },
            FLT_MAX,
            0.0f,
            true });
      }

      const b3PlaneSolverResult solved =
        b3SolvePlanes (to_b3 ((target - feet).numerical_value_in (si::metre)),
                       planes.data (),
                       static_cast<int> (planes.size ()));
      displacement_t move = displacement (from_b3 (solved.delta));
      if (grounded)
        move = horizontal (move);
      const proportion_t fraction =
        obstacles ? obstacles->cast_mover (feet, low_end, high_end, width, move)
                  : 1.0f * proportion[one];
      const displacement_t moved = move * fraction.numerical_value_in (one);
      feet += quantity_cast<isq::position_vector> (moved);
      if (length2 (displacement_value (moved)) < 1e-8f)
        break;
    }

    velocity_t& v = m_state.velocity;
    v = moppe::velocity (
      from_b3 (b3ClipVector (to_b3 (velocity_value (v)),
                             planes.data (),
                             static_cast<int> (planes.size ()))));
  }

  speed_t Character::slope_speed (velocity_t v, direction_t normal) {
    if (!walkable (normal))
      return {};
    const auto& n = direction_value (normal);
    const auto& travel = velocity_value (v);
    return -(travel[0] * n[0] + travel[2] * n[2]) / n[1] * u::m / u::s;
  }

  void Character::step (seconds_t dt,
                        const CharacterIntent& intent,
                        const WalkingGround& surface,
                        const MoverScene* obstacles,
                        scale_factor_t gravity_scale) {
    if (!std::isfinite (seconds_value (dt)) || dt <= 0.0f * u::s)
      return;
    State& s = m_state;
    position_t& feet = s.position;
    velocity_t& v = s.velocity;
    constexpr speed_t still = 0.0f * (u::m / u::s);

    const int conditions = (s.grounded                  ? live::grounded
                            : velocity_value (v)[1] > 0 ? live::rising
                                                        : live::falling) |
                           (intent.crouching ? live::crouching : 0);
    s.jump_buffer =
      intent.jump
        ? jump_buffer_time *
            live::scale (live::buffer, conditions).numerical_value_in (one)
        : std::max (0.0f * u::s, s.jump_buffer - dt);
    if (!s.grounded) {
      s.coyote = std::max (0.0f * u::s, s.coyote - dt);
      s.airborne_time += dt;
    }
    s.since_landing += dt;
    s.step_offset =
      quantity_cast<isq::length> (s.step_offset * decay (step_ease, dt));

    const velocity_t safe_wish = spatial::finite (intent.wish_velocity)
                                   ? intent.wish_velocity
                                   : moppe::velocity (Vec3 ());
    const auto size = m_size.numerical_value_in (one);
    const auto change = 2.6f * u::m / u::s * dt;
    if (intent.crouching)
      s.crouch_drop = std::min (crouch_depth, s.crouch_drop + change);
    else if (s.crouch_drop > meters_t {}) {
      // Sweep the top of the capsule before standing under a low roof.
      auto rise = std::min (change, s.crouch_drop);
      if (obstacles) {
        const auto top =
          (capsule_high -
           displacement (meters_t {}, s.crouch_drop, meters_t {})) *
          size;
        rise *=
          obstacles
            ->cast_mover (feet,
                          top,
                          top,
                          radius * size,
                          displacement (meters_t {}, rise * size, meters_t {}))
            .numerical_value_in (one);
      }
      s.crouch_drop -= rise;
    }
    // Similar jumps under the same gravity take sqrt(size) as long.
    const auto pace = std::sqrt (size);
    velocity_t wish = horizontal (safe_wish);
    if (!intent.sliding)
      wish *=
        pace * live::scale (live::pace, conditions).numerical_value_in (one);
    if (intent.swimming) {
      // The water carries the body in all three axes. Keep the same
      // sweep and support probe below, including contact with the bed.
      s.grounded = false;
      s.jump_buffer = s.coyote = s.airborne_time = 0.0f * u::s;
      s.step_offset = 0.0f * u::m;
      v = approach (
        v,
        safe_wish *
          live::scale (live::swim, conditions).numerical_value_in (one),
        swim_acceleration * dt);
    } else if (s.grounded) {
      // Climbing costs pace: up a slope at the walkable limit a body makes
      // a little over half its level speed.
      const direction_t downhill = horizontal (s.ground_normal);
      const speed_t uphill =
        -dot (velocity_value (wish), direction_value (downhill)) *
        (u::m / u::s);
      if (!intent.sliding && uphill > still &&
          length2 (velocity_value (wish)) > 0.0f) {
        const proportion_t incline =
          quantity_cast<proportion> (uphill / wish.magnitude ());
        wish *=
          1.0f - uphill_loss.numerical_value_in (one) *
                   std::min (1.0f, scalar_value (incline / full_loss_incline));
      }
      const bool steering =
        length2 (velocity_value (wish)) * pow<2> (u::m / u::s) >
        steering_speed_squared;
      const bool opposing = dot (velocity_value (v), velocity_value (wish)) < 0;
      const bool counter = opposing && !intent.sliding;
      const metres_per_second_squared_t push = !steering ? ground_braking
                                               : counter ? counter_braking
                                                         : ground_acceleration;
      const auto rule =
        !steering || counter ? live::braking : live::acceleration;
      v = approach (horizontal (v),
                    wish,
                    push * dt *
                      live::scale (rule, conditions).numerical_value_in (one));
    } else {
      // A little air control: enough to aim a jump, never to fly.
      if (length2 (velocity_value (wish)) * pow<2> (u::m / u::s) >
          steering_speed_squared) {
        const velocity_t flat = horizontal (v);
        // Keep momentum along the requested line. Easing the stick
        // shouldn't brake harder than centring it. A turn still sheds
        // sideways speed and pulling back still shortens the jump.
        const speed_t carried =
          dot (velocity_value (flat), normalized (velocity_value (wish))) *
          (u::m / u::s);
        if (carried > wish.magnitude ())
          wish *= scalar_value (carried / wish.magnitude ());
        const velocity_t steered = approach (
          flat,
          wish,
          air_acceleration * dt *
            live::scale (live::steering, conditions).numerical_value_in (one));
        v = moppe::velocity (x_of (steered), y_of (v), z_of (steered));
      }
      const scale_factor_t g_scale =
        std::clamp (gravity_scale, min_gravity, max_gravity);
      velocity_value (v)[1] -=
        speed_value (gravity * dt) * g_scale.numerical_value_in (one) *
        live::scale (live::gravity, conditions).numerical_value_in (one);
    }

    bool jumped = false;
    if (s.jump_buffer > 0.0f * u::s && (s.grounded || s.coyote > 0.0f * u::s)) {
      const scale_factor_t g_scale =
        std::clamp (gravity_scale, min_gravity, max_gravity);
      const scale_factor_t jump_scale =
        g_scale < full_jump_gravity
          ? (base_jump_scale + gravity_share.numerical_value_in (one) * g_scale)
          : 1.0f * scale_factor[one];
      // Sliding stores horizontal velocity on the ground. Restore
      // the missing tangent component when the skis leave the plane.
      // Otherwise the same hop grows to several metres downhill.
      const speed_t takeoff =
        intent.sliding ? slope_speed (v, s.ground_normal) : speed_t {};
      velocity_value (v)[1] = speed_value (
        takeoff +
        jump_speed * pace * jump_scale.numerical_value_in (one) *
          live::scale (live::jump, conditions).numerical_value_in (one));
      s.grounded = false;
      s.coyote = 0.0f * u::s;
      s.jump_buffer = 0.0f * u::s;
      // This substep already travels at the launch velocity.
      s.airborne_time = dt;
      jumped = true;
    }

    const bool was_grounded = s.grounded;
    if (was_grounded) {
      // A refined tile or a newly graded terrace may lift the ground
      // between spawning and the first contact. Raise an embedded body
      // vertically before solving wall planes. Projecting that penetration
      // onto a shallow bank's horizontal normal can throw the walker metres
      // sideways. Only recover at the old footprint, never ahead of a step.
      const meters_t floor = surface.height (plan (feet));
      if (floor > height_of (feet) + step_height * size)
        position_value (feet)[1] = meters_value (floor);
    }
    const position_t before = feet;
    slide (feet, v * dt, was_grounded, surface, obstacles);

    const auto support_at = [&] (meters_t reach) {
      return probe (feet,
                    reach * size,
                    surface,
                    obstacles,
                    .18f * size * u::m,
                    step_height * size);
    };
    Support support = support_at (was_grounded ? snap_reach : meters_t {});
    if (was_grounded && support.found && too_steep (support.normal) &&
        support.height > height_of (before) + steep_rise_tolerance) {
      // Walking into a bank too steep to stand on: it acts as a wall, so
      // the body slides along its foot instead of hopping up and falling
      // back. The bank's downhill direction is the wall's normal.
      Vec3 wall = horizontal (direction_value (support.normal));
      if (length2 (wall) > 1e-8f) {
        normalize (wall);
        displacement_t moved = horizontal (feet - before);
        moved -= displacement (
          wall * std::min (0.0f, dot (displacement_value (moved), wall)));
        const Vec3& start = position_value (before);
        feet =
          moppe::position (Vec3 (start[0] + displacement_value (moved)[0],
                                 position_value (feet)[1],
                                 start[2] + displacement_value (moved)[2]));
        v -= moppe::velocity (wall *
                              std::min (0.0f, dot (velocity_value (v), wall)));
        support = support_at (snap_reach);
        if (support.found && too_steep (support.normal) &&
            support.height > height_of (before) + steep_rise_tolerance) {
          feet = before;
          v = moppe::velocity (Vec3 ());
          support = support_at (snap_reach);
        }
      }
    }

    const bool walkable = support.found && Character::walkable (support.normal);
    if (was_grounded) {
      const speed_t launch =
        intent.sliding ? slope_speed (v, s.ground_normal) : still;
      const auto tangent = height_of (before) + launch * dt;
      const bool crest = intent.sliding && walkable &&
                         tangent - support.height > ski_extension * dt;
      if (walkable && !crest) {
        const Vec3& n = direction_value (s.ground_normal);
        const displacement_t moved = feet - before;
        const meters_t predicted =
          -(n[0] * displacement_value (moved)[0] +
            n[2] * displacement_value (moved)[2]) /
          std::max (static_cast<float> (n[1]),
                    min_normal_y.numerical_value_in (one)) *
          u::m;
        const meters_t rise = support.height - height_of (feet);
        if (abs (rise - predicted) > step_snap)
          s.step_offset -= rise - predicted;
        position_value (feet)[1] = meters_value (support.height);
        s.ground_normal = support.normal;
      } else {
        // Off an edge, or onto ground too steep to stand on.
        s.grounded = false;
        s.coyote =
          coyote_time *
          live::scale (live::coyote, conditions).numerical_value_in (one);
        s.airborne_time = 0.0f * u::s;
        if (intent.sliding) {
          position_value (feet)[1] = meters_value (tangent);
          velocity_value (v)[1] = speed_value (launch);
        } else {
          velocity_value (v)[1] = std::min<float> (velocity_value (v)[1], 0.0f);
        }
      }
    } else if (!jumped && climb_of (v) <= still && walkable &&
               support.height >= height_of (feet) - 1e-4f * u::m) {
      const speed_t slope =
        intent.sliding ? slope_speed (v, support.normal) : speed_t {};
      s.landing_speed = std::max (still, slope - climb_of (v));
      s.since_landing = 0.0f * u::s;
      s.grounded = true;
      s.ground_normal = support.normal;
      position_value (feet)[1] = meters_value (support.height);
      velocity_value (v)[1] = 0.0f;
    }

    // Nothing passes below the heightfield. On a bank too steep to stand on
    // this is what turns a fall into a slide: the velocity loses its
    // component into the slope and keeps the rest.
    if (!s.grounded) {
      const meters_t ground = surface.height (plan (feet));
      if (height_of (feet) < ground) {
        position_value (feet)[1] = meters_value (ground);
        const direction_t normal = terrain_slope_normal (surface, plan (feet));
        const speed_t falling = std::max (still, -climb_of (v));
        v -= moppe::velocity (
          direction_value (normal) *
          std::min (0.0f, dot (velocity_value (v), direction_value (normal))));
        s.ground_normal = normal;
        if (!jumped && Character::walkable (normal)) {
          s.landing_speed = falling;
          s.since_landing = 0.0f * u::s;
          s.grounded = true;
          velocity_value (v)[1] = 0.0f;
        }
      }
    }
    if (s.grounded) {
      s.coyote = 0.0f * u::s;
      s.airborne_time = 0.0f * u::s;
    }
  }
}
