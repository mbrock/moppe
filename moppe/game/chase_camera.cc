#include <moppe/game/chase_camera.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/spatial/finite.hh>

#include <algorithm>
#include <cmath>

namespace moppe {
  namespace game {
    namespace {
      // The camera's follow spring: lightly underdamped, enough inertia
      // to feel physical through turns and jumps without becoming seasick.
      constexpr frequency_t FOLLOW_HZ = 0.95f * u::Hz;
      constexpr damping_ratio_t FOLLOW_DAMPING = 0.74f * damping_ratio[one];
      // Seconds of speed along the boom the camera falls back by (or
      // runs out ahead by, looking back), so going fast is felt.
      constexpr seconds_t SPEED_REACH = 0.06f * u::s;

      // damping_ratio is the dimensionless zeta of the second-order
      // system, not a rate: 1 is critical, below rings, above crawls. It
      // damps against `reference`, the velocity the value should keep
      // when it has arrived: a spring that moves with the subject does
      // not trail behind it in proportion to its speed.
      void spring (displacement_t& value,
                   velocity_t& velocity,
                   displacement_t target,
                   velocity_t reference,
                   frequency_t frequency,
                   damping_ratio_t zeta,
                   seconds_t dt) {
        const frequency_t omega = PI2 * frequency;
        const displacement_t error = target - value;
        const acceleration_t acceleration = quantity_cast<isq::acceleration> (
          error * omega * omega -
          (velocity - reference) *
            (2.0f * zeta.numerical_value_in (one) * omega));
        velocity += quantity_cast<isq::velocity> (acceleration * dt);
        value += quantity_cast<isq::displacement> (velocity * dt);
      }

      // How high a camera at `camera` must stand to be `at_camera`
      // above the ground and to see `toward` over it, the clearance
      // tapering to `at_subject` there. Twelve taps catch narrow ridges
      // that four could step straight across.
      meters_t lift_needed (const auto& floor,
                            const position_t& camera,
                            const position_t& toward,
                            meters_t camera_clearance,
                            meters_t subject_clearance) {
        meters_t needed = camera_clearance + floor (camera);
        const displacement_t span =
          quantity_cast<isq::displacement> (toward - camera);
        for (int i = 1; i <= 10; ++i) {
          const proportion_t t = (i / 12.0f) * proportion[one];
          const proportion_t keep = 1.0f * proportion[one] - t;
          const position_t tap = camera + quantity_cast<isq::position_vector> (
                                            span * t.numerical_value_in (one));
          const meters_t clearance =
            subject_clearance + (camera_clearance - subject_clearance) *
                                  keep.numerical_value_in (one);
          const meters_t g = clearance + floor (tap);
          needed = std::max (needed,
                             (g - y_of (toward) * t.numerical_value_in (one)) /
                               keep.numerical_value_in (one));
        }
        return needed;
      }
    }

    // Keeps the look point out of the slope as look-ahead carries it
    // across rolling terrain.
    void ChaseCamera::floor_target (meters_t height) {
      const meters_t floor =
        0.35f * u::m * m_clearance.numerical_value_in (one) + height -
        y_of (m_pivot);
      if (y_of (m_target) < floor) {
        m_target = displacement (x_of (m_target), floor, z_of (m_target));
        if (y_of (m_target_velocity) < 0.0f * (u::m / u::s))
          m_target_velocity = moppe::velocity (x_of (m_target_velocity),
                                               0.0f * (u::m / u::s),
                                               z_of (m_target_velocity));
      }
    }

    void ChaseCamera::turn (radians_t yaw, radians_t pitch) {
      if (!std::isfinite (radians_value (yaw)) ||
          !std::isfinite (radians_value (pitch)))
        return;
      // The camera swings at once and keeps its velocity: the springs
      // damp toward the subject's own motion, which the swing does not
      // change.
      const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      if (yaw != 0.0f * u::rad) {
        // Turning right is a negative rotation about up, as the walker's.
        const radians_t angle = -yaw;
        m_avg_orientation = unit_direction (Quaternion::rotate (
          direction_value (m_avg_orientation), direction_value (up), angle));
        if (m_is_uninitialized)
          return;
        const displacement_t offset = m_position - m_target;
        m_position =
          m_target +
          displacement (Quaternion::rotate (
            displacement_value (offset), direction_value (up), angle));
      }
      if (pitch != 0.0f * u::rad && !m_is_uninitialized) {
        const displacement_t offset = m_position - m_target;
        // The same right axis update() raises the camera about.
        const displacement_t back_flat =
          displacement (-x_of (offset), 0.0f * u::m, -z_of (offset));
        const Vec3 right_raw =
          cross (direction_value (up), displacement_value (back_flat));
        if (length2 (right_raw) < 1e-6f)
          return;
        const direction_t right = unit_direction (normalized (right_raw));
        m_position =
          m_target +
          displacement (Quaternion::rotate (
            displacement_value (offset), direction_value (right), pitch));
      }
    }

    void ChaseCamera::aim (radians_t yaw, radians_t pitch) {
      if (!std::isfinite (radians_value (yaw)) ||
          !std::isfinite (radians_value (pitch)))
        return;
      const radians_t turn_yaw = yaw - m_orbit_yaw;
      const radians_t turn_pitch = pitch - m_orbit_pitch;
      m_orbit_yaw = yaw;
      m_orbit_pitch = pitch;
      // turn() would also swing the carried heading, which aim's offset is
      // measured from; swing the camera alone.
      const direction_t heading = m_avg_orientation;
      turn (turn_yaw, turn_pitch);
      m_avg_orientation = heading;
    }

    void ChaseCamera::update (position_t position,
                              direction_t orientation,
                              velocity_t velocity,
                              seconds_t dt) {
      if (!std::isfinite (seconds_value (dt)) || dt < 0.0f * u::s ||
          !spatial::finite (position) || !spatial::finite (orientation) ||
          !spatial::finite (velocity))
        return;
      // dt-correct smoothing (3.1/s reproduces the old 0.05 @ 60Hz)
      blend_weight_t alpha = smoothing_alpha (3.1f / u::s, dt);
      blend_weight_t fast = smoothing_alpha (12.0f / u::s, dt);

      const bool reset = m_is_uninitialized;
      if (reset) {
        alpha = fast = 1.0f * blend_weight[one];
        m_ahead = displacement (Vec3 ());
      }

      m_avg_orientation = unit_direction (normalized (
        linear_vector_interpolate (direction_value (m_avg_orientation),
                                   direction_value (orientation),
                                   alpha)));
      // Rebase both springs without moving their world positions. Their
      // velocities stay in world space, as do the damping references.
      if (!reset) {
        const displacement_t travel = local (position);
        m_position -= travel;
        m_target -= travel;
      }
      m_pivot = position;

      // Sit behind the heading, tilted up from the horizon by the pitch
      // offset around a well-defined horizontal right axis. A subject
      // heading downhill lifts the camera by its slope, to see down over
      // it; one climbing does not lower it under itself.
      const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t swung =
        unit_direction (Quaternion::rotate (direction_value (m_avg_orientation),
                                            direction_value (up),
                                            -m_orbit_yaw));
      const Vec3& sv = direction_value (swung);
      const direction_t level_o =
        sv[0] * sv[0] + sv[2] * sv[2] >= 1e-6f
          ? unit_direction (normalized (Vec3 (sv[0], 0.0f, sv[2])))
          : unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
      const direction_t right = unit_direction (
        cross (direction_value (up), direction_value (level_o)));
      const radians_t descent =
        std::max (0.0f * u::rad,
                  -std::atan2 (static_cast<float> (sv[1]),
                               std::sqrt (sv[0] * sv[0] + sv[2] * sv[2])) *
                    u::rad);

      const radians_t elevation = m_pitch_offset + m_orbit_pitch;
      const direction_t dir = unit_direction (
        normalized (Quaternion::rotate (-direction_value (level_o),
                                        direction_value (right),
                                        elevation + descent)));

      // Look a little ahead of the motion so corners open up; the
      // look-ahead is low-passed because velocity is discontinuous. The
      // target keeps up with the subject's level motion by itself (below),
      // so only rising and falling need leading much.
      const velocity_t level = moppe::velocity (
        x_of (velocity), 0.0f * (u::m / u::s), z_of (velocity));
      displacement_t ahead = displacement (x_of (velocity) * (0.03f * u::s),
                                           y_of (velocity) * (0.15f * u::s),
                                           z_of (velocity) * (0.03f * u::s));
      const meters_t ahead_len = magnitude (ahead);
      if (ahead_len > 8.0f * u::m)
        ahead *= (8.0f * u::m / ahead_len).numerical_value_in (one);
      m_ahead += displacement_t ((ahead - m_ahead) * fast);

      // Looking up from low down, the look point rises over the subject,
      // which sinks in the frame and leaves the sky above it.
      const meters_t lift =
        0.3f * m_distance * smoothstep (0.0f, 0.7f, -radians_value (elevation));
      const displacement_t want_target =
        m_ahead + displacement (0.0f * u::m, lift, 0.0f * u::m);
      const displacement_t want_position = along (dir, m_distance);
      if (reset) {
        m_target = want_target;
        m_position = want_position;
        m_target_velocity = moppe::velocity (Vec3 ());
        m_position_velocity = moppe::velocity (Vec3 ());
        m_is_uninitialized = false;
        m_snap = true;
      } else {
        // Both springs are damped against the subject's level motion, so
        // the camera keeps its place about a moving subject -- beside it
        // when the player looks aside -- instead of trailing behind it.
        // Speed only stretches the boom: the camera stands out along it
        // by SPEED_REACH seconds of the speed it has along it.
        velocity_t reach = level;
        const Vec3& dv = direction_value (dir);
        if (dv[0] * dv[0] + dv[2] * dv[2] > 1e-6f) {
          const direction_t outward =
            unit_direction (normalized (Vec3 (dv[0], 0.0f, dv[2])));
          const frequency_t rate =
            PI2 * FOLLOW_HZ / (2.0f * FOLLOW_DAMPING.numerical_value_in (one));
          const speed_t along_out =
            std::abs (dot (velocity_value (level), direction_value (outward))) *
            (u::m / u::s);
          reach +=
            moppe::velocity (direction_value (outward) *
                             ((SPEED_REACH * rate).numerical_value_in (one) *
                              speed_value (along_out)));
        }
        spring (m_target,
                m_target_velocity,
                want_target,
                level,
                2.4f * u::Hz,
                0.92f * damping_ratio[one],
                dt);
        spring (m_position,
                m_position_velocity,
                want_position,
                reach,
                FOLLOW_HZ,
                FOLLOW_DAMPING,
                dt);
        // A step up a bank can exceed the whole boom at grass height.
        // Carry the springs over the excess before testing sight lines.
        if (m_clearance < .5f * scale_factor[one]) {
          const auto bound = [this] (displacement_t offset) {
            const auto span = magnitude (offset);
            const auto limit = .18f * m_distance;
            return span > limit ? offset * scalar_value (limit / span) : offset;
          };
          m_target = bound (m_target);
          m_position = want_position + bound (m_position - want_position);
        }
      }

      // Clamp the HORIZONTAL trail only, against a smoothed speed so
      // collisions can't shrink the window in one frame.
      m_speed += speed_t ((magnitude (velocity) - m_speed) *
                          smoothing_alpha (6.0f / u::s, dt));

      const plan_displacement_t horiz_offset = plan (m_position);
      const meters_t horiz = hypot (x_of (horiz_offset), z_of (horiz_offset));
      const meters_t max_len = m_distance + SPEED_REACH * m_speed;
      if (horiz > max_len) {
        const proportion_t scale =
          (max_len / horiz).numerical_value_in (one) * proportion[one];
        m_position =
          displacement (x_of (m_position) * scale.numerical_value_in (one),
                        y_of (m_position),
                        z_of (m_position) * scale.numerical_value_in (one));
        // Moving away from the subject, not merely moving, is stopped.
        const direction_t outward = unit_direction (
          Vec3 ((x_of (horiz_offset) / horiz).numerical_value_in (one),
                0.0f,
                (z_of (horiz_offset) / horiz).numerical_value_in (one)));
        const speed_t outward_speed =
          dot (velocity_value (m_position_velocity - level),
               direction_value (outward)) *
          (u::m / u::s);
        if (outward_speed > 0.0f * (u::m / u::s))
          m_position_velocity -= moppe::velocity (direction_value (outward) *
                                                  speed_value (outward_speed));
      }
      m_view = m_position;
    }

    void ChaseCamera::limit_ground (const auto& floor_at, seconds_t dt) {
      const seconds_t safe_dt =
        std::isfinite (seconds_value (dt)) && dt >= 0.0f * u::s ? dt
                                                                : 0.0f * u::s;
      floor_target (floor_at (world (m_target)));

      const displacement_t boom = m_position;
      const meters_t span = magnitude (boom);
      if (!(span >= 1e-4f * u::m) || !std::isfinite (meters_value (span))) {
        m_view = m_position;
        return;
      }

      // March out from the pivot to where the ground first comes within
      // a margin of the boom: a hand's breadth at the subject (or what it
      // has itself), half a metre at the camera.
      const meters_t pivot_clearance = y_of (m_pivot) - floor_at (m_pivot);
      const auto eye_margin = .5f * u::m * m_clearance.numerical_value_in (one);
      const meters_t pivot_margin =
        std::min (.5f * eye_margin, pivot_clearance);
      meters_t clear = span;
      meters_t before = pivot_clearance - pivot_margin;
      constexpr int taps = 16;
      for (int i = 1; i <= taps; ++i) {
        const proportion_t t =
          (static_cast<float> (i) / taps) * proportion[one];
        const position_t tap = world (boom * t.numerical_value_in (one));
        const meters_t margin = pivot_margin + (eye_margin - pivot_margin) *
                                                 t.numerical_value_in (one);
        const meters_t above = y_of (tap) - floor_at (tap) - margin;
        if (above < 0.0f * u::m) {
          const proportion_t last =
            (static_cast<float> (i - 1) / taps) * proportion[one];
          const proportion_t share =
            before > 0.0f * u::m
              ? (before / (before - above)).numerical_value_in (one) *
                  proportion[one]
              : 0.0f * proportion[one];
          clear = span * (last + (t - last) * share.numerical_value_in (one))
                           .numerical_value_in (one);
          break;
        }
        before = above;
      }
      clear = std::max (clear, std::min (span, m_nearest));

      // The ground takes the boom in at once; it lets out over a second
      // or so, so a hump passed over does not pump the view in and out.
      meters_t boom_length = m_boom;
      if (m_snap || clear < boom_length)
        boom_length = clear;
      else
        boom_length +=
          (clear - boom_length) *
          smoothing_alpha (2.0f / u::s, safe_dt).numerical_value_in (one);
      boom_length = std::min (boom_length, span);
      m_boom = boom_length;
      m_snap = false;

      // Drawn in as near as it may come and still in the ground, or with
      // a ridge in the way, the camera lifts clear.
      m_view = boom * (boom_length / span).numerical_value_in (one);
      const meters_t floor =
        lift_needed (
          floor_at, position (), m_pivot, eye_margin, .5f * eye_margin) -
        y_of (m_pivot);
      if (y_of (m_view) < floor)
        m_view = displacement (x_of (m_view), floor, z_of (m_view));
    }

    void ChaseCamera::limit (const mov::WalkingGround& ground, seconds_t dt) {
      limit_ground ([&] (position_t at) { return ground.height (plan (at)); },
                    dt);
    }

    void ChaseCamera::limit (const map::SurfaceGeometry& surface,
                             seconds_t dt) {
      limit_ground (
        [&] (position_t at) {
          return mov::terrain_floor (surface, plan (at), y_of (m_pivot));
        },
        dt);

      // Inside a rock tunnel bore, keep the chase camera cleanly beneath the
      // curved granite arch and tucked inside the narrow crown profile so long
      // trains and curved bores never clip the vault wall.
      if (const auto* roads = mov::attached_roads (surface);
          roads && roads->has_tunnels ()) {
        const position_t cam_pos = position ();
        auto bore = roads->inside_tunnel (cam_pos);
        const displacement_t measured_at = bore ? m_view : displacement_t {};
        if (!bore)
          bore = roads->inside_tunnel (m_pivot);
        if (bore) {
          // Pull long vehicle booms (such as a 4-car express train) in close
          // enough to follow the bore smoothly around bends.
          const plan_displacement_t h = plan (m_view);
          const meters_t hlen = hypot (x_of (h), z_of (h));
          if (hlen > 14.0f * u::m) {
            const scale_factor_t shrink =
              (14.0f * u::m / hlen).numerical_value_in (one) *
              scale_factor[one];
            m_view =
              displacement (x_of (m_view) * shrink.numerical_value_in (one),
                            y_of (m_view),
                            z_of (m_view) * shrink.numerical_value_in (one));
          }
          // Pull laterally inside the arch crown clearance before clamping y
          // so the camera sits inside the curved ribs of the vault.
          const meters_t max_side =
            std::clamp (bore->half_width * 0.38f, 0.45f * u::m, 1.30f * u::m);
          // Project from the point inside the bore. When only the pivot
          // has entered, the eye can be a whole carriage outside the door.
          const auto& dir = plan_value (bore->direction);
          const displacement_t delta = m_view - measured_at;
          const meters_t across =
            bore->across + dir.x () * z_of (delta) - dir.z () * x_of (delta);
          if (abs (across) > max_side) {
            const meters_t pull =
              across - std::clamp (across, -max_side, max_side);
            m_view = displacement (x_of (m_view) + dir.z () * pull,
                                   y_of (m_view),
                                   z_of (m_view) - dir.x () * pull);
          }
          if (position () != cam_pos) {
            if (const auto adjusted = roads->inside_tunnel (position ()))
              bore = adjusted;
          }
          const meters_t ceil_rel =
            meters_t (bore->ceiling.delta_from_zero ()) - 1.25f * u::m -
            y_of (m_pivot);
          const meters_t floor_rel = meters_t (bore->floor.delta_from_zero ()) +
                                     0.55f * u::m - y_of (m_pivot);
          meters_t vy = y_of (m_view);
          if (vy > ceil_rel)
            vy = std::max (floor_rel, ceil_rel);
          if (vy < floor_rel)
            vy = floor_rel;
          m_view = displacement (x_of (m_view), vy, z_of (m_view));
        }
      }
    }

    void ChaseCamera::keep_clear (const mov::TrunkField& obstacles) {
      // A trunk sweeping between the rider and a held pointer mustn't
      // move the ground under it. The canopy window opens in the forest
      // shader. Solid obstacles still shorten the boom.
      const auto margin = .85f * u::m * m_clearance.numerical_value_in (one);
      const displacement_t boom = m_view;
      const auto span = magnitude (boom);
      // A giant's preferred minimum can put the eye beyond a whole wall.
      const auto nearest = std::min (m_nearest, margin);
      if (span <= nearest)
        return;
      const auto free = obstacles.cast_mover (
        m_pivot, {}, {}, margin, boom, mov::TrunkField::Sweep::lens);
      if (free >= 1.f * proportion[one])
        return;
      m_boom = std::max (nearest, span * free.numerical_value_in (one));
      m_view = boom * scalar_value (m_boom / span);
    }

    void ChaseCamera::confine (const IndoorRoom& room) {
      const direction_t z = unit_direction (
        cross (direction_value (room.x), Vec3 (0.0f, 1.0f, 0.0f)));
      const auto room_axes = [&] (displacement_t d) {
        return displacement (
          dot (displacement_value (d), direction_value (room.x)) * u::m,
          y_of (d),
          dot (displacement_value (d), direction_value (z)) * u::m);
      };
      const displacement_t pivot = room_axes (-local (room.centre));
      if (abs (x_of (pivot)) > room.half_x ||
          abs (z_of (pivot)) > room.half_z ||
          y_of (pivot) < room.floor - 0.5f * u::m ||
          y_of (pivot) > room.ceiling)
        return;
      // Along the boom from the subject to the first wall, a hand's
      // breadth short of it.
      const displacement_t boom = room_axes (m_view);
      const displacement_t view = pivot + boom;
      constexpr meters_t margin = 0.15f * u::m;
      proportion_t t = 1.0f * proportion[one];
      const auto stop = [&] (meters_t from, meters_t step, meters_t bound) {
        if (step > 1e-5f * u::m && from + step > bound)
          t = std::min (
            t,
            std::max (0.0f * proportion[one],
                      ((bound - from) / step).numerical_value_in (one) *
                        proportion[one]));
        if (step < -1e-5f * u::m && from + step < -bound)
          t = std::min (
            t,
            std::max (0.0f * proportion[one],
                      ((-bound - from) / step).numerical_value_in (one) *
                        proportion[one]));
      };
      stop (x_of (pivot), x_of (boom), room.half_x - margin);
      stop (z_of (pivot), z_of (boom), room.half_z - margin);
      if (y_of (boom) > 1e-5f * u::m && y_of (view) > room.ceiling - margin)
        t = std::min (
          t,
          std::max (0.0f * proportion[one],
                    ((room.ceiling - margin - y_of (pivot)) / y_of (boom))
                        .numerical_value_in (one) *
                      proportion[one]));
      if (t >= 1.0f * proportion[one])
        return;
      m_view *= t.numerical_value_in (one);
      m_boom = magnitude (boom) * t.numerical_value_in (one);
    }

    void ChaseCamera::keep_above (const map::SurfaceGeometry& surface) {
      floor_target (
        mov::terrain_floor (surface, plan (world (m_target)), y_of (m_pivot)));
      const auto floor_at = [&] (position_t at) {
        return mov::terrain_floor (surface, plan (at), y_of (world (m_target)));
      };
      const meters_t floor =
        lift_needed (
          floor_at, position (), world (m_target), 2.2f * u::m, 0.3f * u::m) -
        y_of (m_pivot);
      if (y_of (m_view) < floor)
        m_view = displacement (x_of (m_view), floor, z_of (m_view));
      m_position = m_view;
    }
  }
}
