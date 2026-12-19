#include <moppe/game/rescue_equipment_render.hh>

#include <moppe/game/fire_hose.hh>
#include <moppe/render/draw.hh>
#include <moppe/spatial/geometry.hh>

#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace hose_mesh {
      using spatial::moved;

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
          const position_t a0 = moved (a, along (n0, rad_a));
          const position_t a1 = moved (a, along (n1, rad_a));
          const position_t b0 = moved (b, along (n0, rad_b));
          const position_t b1 = moved (b, along (n1, rad_b));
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

  void
  draw_fire_hose (render::DrawList& dl, const FireHose& hose, bool spraying) {
    using namespace hose_mesh;
    constexpr auto node_count = FireHose::node_count;
    // Slightly fuller diameter under water pressure.
    const meters_t hose_r = spraying ? 0.042f * u::m : FireHose::radius;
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
    std::array<position_t, node_count> smooth = hose.nodes ();
    for (int pass = 0; pass < 2; ++pass) {
      std::array<position_t, node_count> next_s = smooth;
      for (std::size_t i = 1; i + 1 < node_count; ++i) {
        const displacement_t avg =
          quantity_cast<isq::displacement> (smooth[i - 1] - smooth[i]) * 0.25f +
          quantity_cast<isq::displacement> (smooth[i + 1] - smooth[i]) * 0.25f;
        next_s[i] = moved (smooth[i], avg);
      }
      smooth = next_s;
    }

    // Parallel-transported cross-section frame along the hose polyline.
    std::array<direction_t, node_count> tangents {};
    for (std::size_t i = 0; i < node_count; ++i) {
      const position_t& a = smooth[i > 0 ? i - 1 : 0];
      const position_t& b = smooth[i + 1 < node_count ? i + 1 : node_count - 1];
      const displacement_t delta = b - a;
      tangents[i] = delta.magnitude () > .001f * u::m
                      ? direction_of (delta)
                      : unit_direction (Vec3 (0, 0, 1));
    }

    std::array<direction_t, node_count> u_ring {};
    std::array<direction_t, node_count> v_ring {};
    build_frame (tangents[0], u_ring[0], v_ring[0]);
    for (std::size_t i = 1; i < node_count; ++i) {
      const auto& t = direction_value (tangents[i]);
      const auto& prev_u = direction_value (u_ring[i - 1]);
      const auto proj = prev_u - t * dot (prev_u, t);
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
        verts[idx] = moved (center, along (n, hose_r));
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
                         moved (c, along (t, -0.07f * u::m)),
                         moved (c, along (t, 0.07f * u::m)),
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

  void draw_fire_nozzle (render::DrawList& dl,
                         const position_t& grip,
                         const direction_t& aim,
                         bool spraying) {
    using namespace hose_mesh;
    const auto [barrel_axis, tail, right, up, nozzle] = hand_nozzle (grip, aim);
    const auto [tip, fwd] = nozzle;
    const position_t body_mid = moved (barrel_axis, along (fwd, 0.14f * u::m));
    const position_t bumper_start =
      moved (barrel_axis, along (fwd, 0.24f * u::m));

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
                       moved (tail, along (fwd, -0.04f * u::m)),
                       moved (tail, along (fwd, 0.05f * u::m)),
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
      moved (barrel_axis, along (fwd, 0.01f * u::m)),
      moved (grip, along (up, -0.07f * u::m) + along (fwd, -0.02f * u::m)),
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
    const position_t pivot = moved (
      barrel_axis, along (up, 0.055f * u::m) + along (fwd, 0.04f * u::m));
    const position_t lever_end =
      spraying
        ? moved (pivot, along (up, 0.055f * u::m) + along (fwd, -0.09f * u::m))
        : moved (pivot, along (up, 0.035f * u::m) + along (fwd, 0.09f * u::m));
    for (const scale_factor_t side_s :
         { -1.0f * scale_factor[one], 1.0f * scale_factor[one] }) {
      const displacement_t lat =
        along (right, side_s.numerical_value_in (one) * 0.044f * u::m);
      draw_tube_segment (dl,
                         moved (pivot, lat),
                         moved (lever_end, lat),
                         0.008f * u::m,
                         0.008f * u::m,
                         6,
                         true,
                         true);
    }
    draw_tube_segment (dl,
                       moved (lever_end, along (right, -0.048f * u::m)),
                       moved (lever_end, along (right, 0.048f * u::m)),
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
