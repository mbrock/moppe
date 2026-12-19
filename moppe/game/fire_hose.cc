#include <moppe/game/fire_hose.hh>

#include <moppe/game/world_ground.hh>
#include <moppe/spatial/finite.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace fire_hose_parts {
      using spatial::moved;

      direction_t safe_unit (const Vec3& v, const Vec3& fallback) {
        return unit_direction (length2 (v) > 1e-6f ? normalized (v) : fallback);
      }
    }
  }

  void FireHose::reset_chain (const position_t& reel_anchor,
                              const position_t& nozzle_tail,
                              const WorldGround& ground) {
    using namespace fire_hose_parts;
    if (!spatial::finite (reel_anchor) || !spatial::finite (nozzle_tail)) {
      m_active = false;
      return;
    }
    const displacement_t span =
      quantity_cast<isq::displacement> (nozzle_tail - reel_anchor);
    const meters_t dist = span.magnitude ();
    m_paid_out = std::clamp (
      dist * 1.08f + 1.2f * u::m, 2.5f * u::m, max_length + 2.0f * u::m);
    const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    const meters_t sag = std::min (0.85f * u::m, 0.16f * dist);
    for (std::size_t i = 0; i < node_count; ++i) {
      const proportion_t t =
        (static_cast<float> (i) / static_cast<float> (node_count - 1)) *
        proportion[one];
      position_t p = moved (reel_anchor, span * t.numerical_value_in (one));
      const proportion_t arch = (4.0f * t.numerical_value_in (one) *
                                 (1.0f - t.numerical_value_in (one))) *
                                proportion[one];
      p = moved (p, along (up, -sag * arch.numerical_value_in (one)));
      if (i > 0 && i + 1 < node_count) {
        const meters_t floor_y =
          terrain::surface_elevation_value (ground.elevation (plan (p))) *
            u::m +
          radius;
        const Vec3 v = position_value (p);
        if (v[1] * u::m < floor_y)
          p = position (Vec3 (v[0], meters_value (floor_y), v[2]));
      }
      m_nodes[i] = p;
      m_prev[i] = p;
    }
    m_active = true;
  }

  void FireHose::step (seconds_t dt,
                       const position_t& reel_anchor,
                       const position_t& nozzle_tail,
                       const direction_t& aim,
                       bool spraying,
                       const WorldGround& ground) {
    using namespace fire_hose_parts;
    if (!spatial::finite (reel_anchor) || !spatial::finite (nozzle_tail) ||
        !spatial::finite (aim))
      return;
    if (!m_active) {
      reset_chain (reel_anchor, nozzle_tail, ground);
      return;
    }
    if (!(dt > 0.0f * u::s) || !std::isfinite (seconds_value (dt)))
      return;
    const seconds_t step_dt = std::clamp (dt, 0.001f * u::s, 0.033f * u::s);
    const scale_factor_t dt_s = seconds_value (step_dt) * scale_factor[one];

    // If the firefighter jumped across the torus or teleported, re-seed.
    const displacement_t end_jump =
      quantity_cast<isq::displacement> (nozzle_tail - m_nodes.back ());
    const displacement_t anchor_jump =
      quantity_cast<isq::displacement> (reel_anchor - m_nodes.front ());
    if (!(end_jump.magnitude () <= 12.0f * u::m) ||
        !(anchor_jump.magnitude () <= 12.0f * u::m)) {
      reset_chain (reel_anchor, nozzle_tail, ground);
      return;
    }

    const displacement_t straight =
      quantity_cast<isq::displacement> (nozzle_tail - reel_anchor);
    const meters_t dist = straight.magnitude ();
    const meters_t target_len = std::clamp (
      dist * 1.07f + 0.9f * u::m, 2.2f * u::m, max_length + 3.0f * u::m);
    if (target_len > m_paid_out) {
      // Unspools immediately off the reel as you walk or bounce out.
      m_paid_out = target_len;
    } else {
      // Gently reels excess slack back in as you walk toward the truck.
      const meters_t takeup = 4.5f * (u::m / u::s) * step_dt;
      m_paid_out = std::max (target_len, m_paid_out - takeup);
    }

    const meters_t seg_len = m_paid_out / static_cast<float> (node_count - 1);
    const proportion_t damping = (spraying ? 0.90f : 0.86f) * proportion[one];
    const metres_per_second_squared_t grav =
      (spraying ? 7.8f : 9.81f) * (u::m / (u::s * u::s));
    const meters_t grav_step = 0.5f * grav * step_dt * step_dt;

    // Verlet integration for interior nodes.
    const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    const direction_t hose_right =
      safe_unit (cross (direction_value (world_up), direction_value (aim)),
                 Vec3 (1.0f, 0.0f, 0.0f));
    for (std::size_t i = 1; i + 1 < node_count; ++i) {
      const position_t cur = m_nodes[i];
      const displacement_t vel =
        quantity_cast<isq::displacement> (cur - m_prev[i]) *
        damping.numerical_value_in (one);
      position_t next = moved (cur, vel);
      next = moved (next, along (world_up, -grav_step));
      // Near the nozzle, gently route the hose downward and outward beside
      // the firefighter's right hip so it never clips through the torso or
      // kinks sharply at the coupling.
      if (i + 4 >= node_count) {
        const std::size_t steps_back = node_count - 1 - i;
        const scale_factor_t step_f =
          static_cast<float> (steps_back) * scale_factor[one];
        const meters_t back_dist = seg_len * step_f.numerical_value_in (one);
        const meters_t hip_out = std::min (
          0.32f * u::m, 0.14f * u::m * step_f.numerical_value_in (one));
        const meters_t drop = std::min (
          0.75f * u::m, 0.26f * u::m * step_f.numerical_value_in (one));
        const position_t guide =
          moved (nozzle_tail,
                 along (-aim, back_dist * 0.72f) +
                   along (-hose_right, hip_out) + along (world_up, -drop));
        const proportion_t stiff =
          ((spraying ? 0.16f : 0.09f) / static_cast<float> (steps_back)) *
          proportion[one];
        const displacement_t pull =
          quantity_cast<isq::displacement> (guide - next) *
          (stiff.numerical_value_in (one) *
           std::min (1.0f, dt_s.numerical_value_in (one) * 32.0f));
        next = moved (next, pull);
      }
      m_prev[i] = cur;
      m_nodes[i] = next;
    }

    m_nodes.front () = reel_anchor;
    m_prev.front () = reel_anchor;
    m_nodes.back () = nozzle_tail;
    m_prev.back () = nozzle_tail;

    // Distance constraints + terrain floor resting.
    constexpr int iterations = 10;
    for (int iter = 0; iter < iterations; ++iter) {
      m_nodes.front () = reel_anchor;
      m_nodes.back () = nozzle_tail;
      for (std::size_t i = 0; i + 1 < node_count; ++i) {
        const displacement_t delta =
          quantity_cast<isq::displacement> (m_nodes[i + 1] - m_nodes[i]);
        const meters_t d = delta.magnitude ();
        if (d < 1e-5f * u::m)
          continue;
        const meters_t err = d - seg_len;
        const displacement_t corr = along (direction_of (delta), err);
        const bool pin_a = (i == 0);
        const bool pin_b = (i + 1 == node_count - 1);
        if (pin_a && !pin_b) {
          m_nodes[i + 1] = moved (m_nodes[i + 1], -corr);
        } else if (!pin_a && pin_b) {
          m_nodes[i] = moved (m_nodes[i], corr);
        } else if (!pin_a && !pin_b) {
          m_nodes[i] = moved (m_nodes[i], corr * 0.5f);
          m_nodes[i + 1] = moved (m_nodes[i + 1], -corr * 0.5f);
        }
      }
      // Keep interior nodes resting cleanly on top of the terrain.
      for (std::size_t i = 1; i + 1 < node_count; ++i) {
        const Vec3 v = position_value (m_nodes[i]);
        const meters_t floor_y = terrain::surface_elevation_value (
                                   ground.elevation (plan (m_nodes[i]))) *
                                   u::m +
                                 radius;
        if (v[1] * u::m < floor_y) {
          m_nodes[i] = position (Vec3 (v[0], meters_value (floor_y), v[2]));
          // Ground friction prevents sliding sideways like wet spaghetti.
          const Vec3 pv = position_value (m_prev[i]);
          m_prev[i] = position (Vec3 (v[0] + (pv[0] - v[0]) * 0.65f,
                                      meters_value (floor_y),
                                      v[2] + (pv[2] - v[2]) * 0.65f));
        }
      }
    }
    m_nodes.front () = reel_anchor;
    m_nodes.back () = nozzle_tail;
  }

  HandNozzle hand_nozzle (const position_t& grip, const direction_t& aim) {
    using namespace fire_hose_parts;
    const direction_t forward =
      safe_unit (direction_value (aim), Vec3 (0, 0, 1));
    const auto& f = direction_value (forward);
    auto side = cross (f, Vec3 (0, 1, 0));
    if (length2 (side) < 1e-5f)
      side = cross (f, Vec3 (1, 0, 0));
    auto right = unit_direction (normalized (side));
    auto up = unit_direction (cross (f, direction_value (right)));
    // Keep the pistol grip below the barrel.
    if (direction_value (up)[1] < 0.f) {
      up = -up;
      right = -right;
    }
    const auto axis = moved (grip, up, .085f * u::m);
    return { axis,
             moved (axis, forward, -.14f * u::m),
             right,
             up,
             { moved (axis, forward, .36f * u::m), forward } };
  }
}
