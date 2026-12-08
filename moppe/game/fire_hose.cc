#include <moppe/game/fire_hose.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace fire_hose_parts {
      position_t shift (const position_t& p, const displacement_t& d) {
        return p + quantity_cast<isq::position_vector> (d);
      }

      direction_t safe_unit (const Vec3& v, const Vec3& fallback) {
        return unit_direction (length2 (v) > 1e-6f ? normalized (v) : fallback);
      }

      void build_frame (const direction_t& axis,
                        direction_t& side,
                        direction_t& over) {
        const direction_t up_axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const direction_t x_axis = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
        const Vec3 a = direction_value (axis);
        Vec3 u = cross (a, direction_value (up_axis));
        if (length2 (u) < 1e-5f)
          u = cross (a, direction_value (x_axis));
        side = unit_direction (normalized (u));
        over = unit_direction (cross (a, direction_value (side)));
      }

      // Draws a closed faceted cylinder between world points `a` and `b`.
      void draw_tube_segment (render::DrawList& dl,
                              const position_t& a,
                              const position_t& b,
                              meters_t rad_a,
                              meters_t rad_b,
                              int sides,
                              bool cap_a,
                              bool cap_b) {
        const displacement_t span_vec =
          quantity_cast<isq::displacement> (b - a);
        const meters_t len = span_vec.magnitude ();
        if (sides < 3 || !(len >= 1e-5f * u::m) ||
            !std::isfinite (meters_value (len)))
          return;
        const direction_t axis = direction_of (span_vec);
        direction_t u = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
        direction_t v = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        build_frame (axis, u, v);
        const radians_t step = (PI2 / static_cast<float> (sides)) * u::rad;
        for (int s = 0; s < sides; ++s) {
          const radians_t t0 = step * static_cast<float> (s);
          const radians_t t1 = step * static_cast<float> (s + 1);
          const direction_t n0 =
            unit_direction (direction_value (u) * libm::cos (t0) +
                            direction_value (v) * libm::sin (t0));
          const direction_t n1 =
            unit_direction (direction_value (u) * libm::cos (t1) +
                            direction_value (v) * libm::sin (t1));
          const position_t a0 = shift (a, along (n0, rad_a));
          const position_t a1 = shift (a, along (n1, rad_a));
          const position_t b0 = shift (b, along (n0, rad_b));
          const position_t b1 = shift (b, along (n1, rad_b));
          dl.normal (n0);
          dl.vertex (a0);
          dl.vertex (b0);
          dl.normal (n1);
          dl.vertex (b1);
          dl.normal (n0);
          dl.vertex (a0);
          dl.normal (n1);
          dl.vertex (b1);
          dl.vertex (a1);
          if (cap_a) {
            dl.normal (-axis);
            dl.vertex (a);
            dl.vertex (a1);
            dl.vertex (a0);
          }
          if (cap_b) {
            dl.normal (axis);
            dl.vertex (b);
            dl.vertex (b0);
            dl.vertex (b1);
          }
        }
      }
    }
  }

  void FireHose::reset_chain (const position_t& reel_anchor,
                              const position_t& nozzle_tail,
                              const WorldGround& ground) {
    using namespace fire_hose_parts;
    if (!std::isfinite (position_value (reel_anchor)[0]) ||
        !std::isfinite (position_value (reel_anchor)[1]) ||
        !std::isfinite (position_value (reel_anchor)[2]) ||
        !std::isfinite (position_value (nozzle_tail)[0]) ||
        !std::isfinite (position_value (nozzle_tail)[1]) ||
        !std::isfinite (position_value (nozzle_tail)[2])) {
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
      position_t p = shift (reel_anchor, span * t.numerical_value_in (one));
      const proportion_t arch = (4.0f * t.numerical_value_in (one) *
                                 (1.0f - t.numerical_value_in (one))) *
                                proportion[one];
      p = shift (p, along (up, -sag * arch.numerical_value_in (one)));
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
    if (!std::isfinite (position_value (reel_anchor)[0]) ||
        !std::isfinite (position_value (reel_anchor)[1]) ||
        !std::isfinite (position_value (reel_anchor)[2]) ||
        !std::isfinite (position_value (nozzle_tail)[0]) ||
        !std::isfinite (position_value (nozzle_tail)[1]) ||
        !std::isfinite (position_value (nozzle_tail)[2]) ||
        !std::isfinite (direction_value (aim)[0]) ||
        !std::isfinite (direction_value (aim)[1]) ||
        !std::isfinite (direction_value (aim)[2]))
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
      position_t next = shift (cur, vel);
      next = shift (next, along (world_up, -grav_step));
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
          shift (nozzle_tail,
                 along (-aim, back_dist * 0.72f) +
                   along (-hose_right, hip_out) + along (world_up, -drop));
        const proportion_t stiff =
          ((spraying ? 0.16f : 0.09f) / static_cast<float> (steps_back)) *
          proportion[one];
        const displacement_t pull =
          quantity_cast<isq::displacement> (guide - next) *
          (stiff.numerical_value_in (one) *
           std::min (1.0f, dt_s.numerical_value_in (one) * 32.0f));
        next = shift (next, pull);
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
          m_nodes[i + 1] = shift (m_nodes[i + 1], -corr);
        } else if (!pin_a && pin_b) {
          m_nodes[i] = shift (m_nodes[i], corr);
        } else if (!pin_a && !pin_b) {
          m_nodes[i] = shift (m_nodes[i], corr * 0.5f);
          m_nodes[i + 1] = shift (m_nodes[i + 1], -corr * 0.5f);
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

  void FireHose::draw (render::DrawList& dl, bool spraying) const {
    using namespace fire_hose_parts;
    if (!m_active)
      return;
    // Slightly fuller diameter under water pressure.
    const meters_t hose_r = spraying ? 0.042f * u::m : radius;
    // Hi-vis Nordic forestry attack hose (vivid yellow jacket) with gleaming
    // brass Storz couplings at reel, mid-span, and nozzle end.
    const DisplayColor hose_yellow (0.95f, 0.78f, 0.10f);
    const DisplayColor brass (0.86f, 0.68f, 0.24f);

    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);
    dl.material (0.05f * proportion[one],
                 0.62f * proportion[one],
                 0.12f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (hose_yellow);

    constexpr int sides = 8;
    const radians_t step = (PI2 / static_cast<float> (sides)) * u::rad;

    // Gentle Laplacian smoothing on a render copy eliminates polygonal elbows
    // while keeping both endpoints pinned cleanly to the reel and nozzle.
    std::array<position_t, node_count> smooth = m_nodes;
    for (int pass = 0; pass < 2; ++pass) {
      std::array<position_t, node_count> next_s = smooth;
      for (std::size_t i = 1; i + 1 < node_count; ++i) {
        const displacement_t avg =
          quantity_cast<isq::displacement> (smooth[i - 1] - smooth[i]) * 0.25f +
          quantity_cast<isq::displacement> (smooth[i + 1] - smooth[i]) * 0.25f;
        next_s[i] = shift (smooth[i], avg);
      }
      smooth = next_s;
    }

    // Parallel-transported cross-section frame along the hose polyline.
    std::array<direction_t, node_count> tangents {};
    for (std::size_t i = 0; i < node_count; ++i) {
      const position_t& a = smooth[i > 0 ? i - 1 : 0];
      const position_t& b = smooth[i + 1 < node_count ? i + 1 : node_count - 1];
      tangents[i] = safe_unit (
        displacement_value (quantity_cast<isq::displacement> (b - a)),
        Vec3 (0.0f, 0.0f, 1.0f));
    }

    std::array<direction_t, node_count> u_ring {};
    std::array<direction_t, node_count> v_ring {};
    build_frame (tangents[0], u_ring[0], v_ring[0]);
    for (std::size_t i = 1; i < node_count; ++i) {
      const Vec3 t = direction_value (tangents[i]);
      const Vec3 prev_u = direction_value (u_ring[i - 1]);
      const Vec3 proj = prev_u - t * dot (prev_u, t);
      if (length2 (proj) < 1e-5f) {
        build_frame (tangents[i], u_ring[i], v_ring[i]);
      } else {
        u_ring[i] = unit_direction (normalized (proj));
        v_ring[i] = unit_direction (cross (t, direction_value (u_ring[i])));
      }
    }

    std::array<scale_factor_t, sides> cos_ring {};
    std::array<scale_factor_t, sides> sin_ring {};
    for (int s = 0; s < sides; ++s) {
      const radians_t a = step * static_cast<float> (s);
      cos_ring[static_cast<std::size_t> (s)] =
        libm::cos (a) * scale_factor[one];
      sin_ring[static_cast<std::size_t> (s)] =
        libm::sin (a) * scale_factor[one];
    }

    std::array<direction_t, sides> prev_n {};
    std::array<position_t, sides> prev_v {};
    std::array<direction_t, sides> cur_n {};
    std::array<position_t, sides> cur_v {};
    const auto fill_ring = [&] (std::size_t node,
                                std::array<direction_t, sides>& normals,
                                std::array<position_t, sides>& verts) {
      const position_t& center = smooth[node];
      const direction_t& u_axis = u_ring[node];
      const direction_t& v_axis = v_ring[node];
      for (int s = 0; s < sides; ++s) {
        const std::size_t idx = static_cast<std::size_t> (s);
        const direction_t n = unit_direction (
          direction_value (u_axis) * cos_ring[idx].numerical_value_in (one) +
          direction_value (v_axis) * sin_ring[idx].numerical_value_in (one));
        normals[idx] = n;
        verts[idx] = shift (center, along (n, hose_r));
      }
    };

    fill_ring (0, prev_n, prev_v);
    for (std::size_t i = 0; i + 1 < node_count; ++i) {
      fill_ring (i + 1, cur_n, cur_v);
      for (int s = 0; s < sides; ++s) {
        const std::size_t s0 = static_cast<std::size_t> (s);
        const std::size_t s1 = static_cast<std::size_t> ((s + 1) % sides);

        dl.normal (prev_n[s0]);
        dl.vertex (prev_v[s0]);
        dl.normal (cur_n[s0]);
        dl.vertex (cur_v[s0]);
        dl.normal (cur_n[s1]);
        dl.vertex (cur_v[s1]);

        dl.normal (prev_n[s0]);
        dl.vertex (prev_v[s0]);
        dl.normal (cur_n[s1]);
        dl.vertex (cur_v[s1]);
        dl.normal (prev_n[s1]);
        dl.vertex (prev_v[s1]);
      }
      prev_n = cur_n;
      prev_v = cur_v;
    }
    dl.end ();

    // Brass Storz couplings at the reel, middle splice, and nozzle tail.
    dl.material (0.90f * proportion[one],
                 0.26f * proportion[one],
                 0.35f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (brass);
    const std::size_t mid = node_count / 2;
    for (const std::size_t idx : { std::size_t { 0 }, mid, node_count - 1 }) {
      const position_t c = smooth[idx];
      const direction_t t = tangents[idx];
      draw_tube_segment (dl,
                         shift (c, along (t, -0.07f * u::m)),
                         shift (c, along (t, 0.07f * u::m)),
                         hose_r * 1.38f,
                         hose_r * 1.38f,
                         10,
                         true,
                         true);
    }
    dl.end ();
    dl.plain ();
    dl.state (render::DrawState ());
  }

  NozzlePose fire_nozzle_tip (const position_t& grip, const direction_t& aim) {
    using namespace fire_hose_parts;
    const direction_t fwd =
      safe_unit (direction_value (aim), Vec3 (0.0f, 0.0f, 1.0f));
    direction_t right = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    build_frame (fwd, right, up);
    if (direction_value (up)[1] < 0.0f)
      up = -up;
    const position_t barrel_axis = shift (grip, along (up, 0.085f * u::m));
    return { .origin = shift (barrel_axis, along (fwd, 0.36f * u::m)),
             .direction = fwd };
  }

  position_t fire_nozzle_tail (const position_t& grip, const direction_t& aim) {
    using namespace fire_hose_parts;
    const direction_t fwd =
      safe_unit (direction_value (aim), Vec3 (0.0f, 0.0f, 1.0f));
    direction_t right = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    build_frame (fwd, right, up);
    if (direction_value (up)[1] < 0.0f)
      up = -up;
    const position_t barrel_axis = shift (grip, along (up, 0.085f * u::m));
    return shift (barrel_axis, along (fwd, -0.14f * u::m));
  }

  void draw_fire_nozzle (render::DrawList& dl,
                         const position_t& grip,
                         const direction_t& aim,
                         bool spraying) {
    using namespace fire_hose_parts;
    const direction_t fwd =
      safe_unit (direction_value (aim), Vec3 (0.0f, 0.0f, 1.0f));
    direction_t right = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    build_frame (fwd, right, up);
    // Keep `up` pointing generally skyward so the pistol grip hangs downward.
    if (direction_value (up)[1] < 0.0f) {
      up = -up;
      right = -right;
    }

    const position_t barrel_axis = shift (grip, along (up, 0.085f * u::m));
    const position_t tail = shift (barrel_axis, along (fwd, -0.14f * u::m));
    const position_t body_mid = shift (barrel_axis, along (fwd, 0.14f * u::m));
    const position_t bumper_start =
      shift (barrel_axis, along (fwd, 0.24f * u::m));
    const position_t tip = shift (barrel_axis, along (fwd, 0.36f * u::m));

    const DisplayColor brass (0.88f, 0.70f, 0.24f);
    const DisplayColor dark_metal (0.16f, 0.18f, 0.21f);
    const DisplayColor red_bumper (0.86f, 0.14f, 0.10f);
    const DisplayColor chrome (0.86f, 0.88f, 0.92f);

    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);

    // 1. Gleaming brass Storz inlet coupling behind the hand.
    dl.material (0.90f * proportion[one],
                 0.24f * proportion[one],
                 0.35f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (brass);
    draw_tube_segment (dl,
                       shift (tail, along (fwd, -0.04f * u::m)),
                       shift (tail, along (fwd, 0.05f * u::m)),
                       0.052f * u::m,
                       0.050f * u::m,
                       10,
                       true,
                       true);
    dl.end ();

    // 2. Dark anodized aluminum branchpipe body + ergonomic pistol grip.
    dl.material (0.65f * proportion[one],
                 0.36f * proportion[one],
                 0.25f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (dark_metal);
    draw_tube_segment (
      dl, tail, body_mid, 0.044f * u::m, 0.048f * u::m, 10, false, true);
    draw_tube_segment (dl,
                       body_mid,
                       bumper_start,
                       0.048f * u::m,
                       0.058f * u::m,
                       10,
                       false,
                       false);
    // Pistol grip extending down through the right hand.
    draw_tube_segment (
      dl,
      shift (barrel_axis, along (fwd, 0.01f * u::m)),
      shift (grip, along (up, -0.07f * u::m) + along (fwd, -0.02f * u::m)),
      0.024f * u::m,
      0.021f * u::m,
      8,
      true,
      true);
    dl.end ();

    // 3. Flared red rubber protective nozzle bumper & jet ring.
    dl.material (0.05f * proportion[one],
                 0.60f * proportion[one],
                 0.18f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (red_bumper);
    draw_tube_segment (
      dl, bumper_start, tip, 0.062f * u::m, 0.072f * u::m, 12, true, true);
    dl.end ();

    // 4. Chrome top shut-off bail lever (pulled back open when spraying).
    dl.material (0.92f * proportion[one],
                 0.18f * proportion[one],
                 0.40f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (chrome);
    const position_t pivot = shift (
      barrel_axis, along (up, 0.055f * u::m) + along (fwd, 0.04f * u::m));
    const position_t lever_end =
      spraying
        ? shift (pivot, along (up, 0.055f * u::m) + along (fwd, -0.09f * u::m))
        : shift (pivot, along (up, 0.035f * u::m) + along (fwd, 0.09f * u::m));
    for (const scale_factor_t side_s :
         { -1.0f * scale_factor[one], 1.0f * scale_factor[one] }) {
      const displacement_t lat =
        along (right, side_s.numerical_value_in (one) * 0.044f * u::m);
      draw_tube_segment (dl,
                         shift (pivot, lat),
                         shift (lever_end, lat),
                         0.008f * u::m,
                         0.008f * u::m,
                         6,
                         true,
                         true);
    }
    draw_tube_segment (dl,
                       shift (lever_end, along (right, -0.048f * u::m)),
                       shift (lever_end, along (right, 0.048f * u::m)),
                       0.011f * u::m,
                       0.011f * u::m,
                       6,
                       true,
                       true);
    dl.end ();

    dl.plain ();
    dl.state (render::DrawState ());
  }
}
