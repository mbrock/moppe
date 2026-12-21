#include <moppe/game/tunnel_render.hh>

#include <moppe/correct_math.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace moppe::game {
  namespace {
    constexpr auto m = u::m;

    constexpr DisplayColor asphalt_dark { 0.135f, 0.138f, 0.145f };
    constexpr DisplayColor asphalt_track { 0.105f, 0.108f, 0.115f };
    constexpr DisplayColor curb_concrete { 0.46f, 0.45f, 0.43f };
    constexpr DisplayColor dado_concrete { 0.34f, 0.335f, 0.32f };
    constexpr DisplayColor road_stripe { 0.90f, 0.84f, 0.42f };
    constexpr DisplayColor edge_stripe { 0.86f, 0.86f, 0.84f };
    constexpr DisplayColor granite_base { 0.27f, 0.265f, 0.255f };
    constexpr DisplayColor granite_pale { 0.36f, 0.35f, 0.335f };
    constexpr DisplayColor granite_damp { 0.16f, 0.16f, 0.165f };
    constexpr DisplayColor portal_concrete { 0.44f, 0.435f, 0.42f };
    constexpr DisplayColor portal_trim { 0.34f, 0.335f, 0.325f };
    constexpr DisplayColor sign_blue { 0.05f, 0.24f, 0.48f };
    constexpr DisplayColor sign_border { 0.92f, 0.93f, 0.94f };
    constexpr DisplayColor lamp_hood { 0.15f, 0.16f, 0.17f };
    constexpr DisplayColor sodium_bulb { 1.0f, 0.76f, 0.34f };
    constexpr DisplayColor chevron_yellow { 0.92f, 0.72f, 0.12f };
    constexpr DisplayColor chevron_black { 0.08f, 0.08f, 0.09f };
    constexpr DisplayColor reflector_red { 0.95f, 0.22f, 0.14f };

    proportion_t hash_unit (std::uint32_t k) {
      k ^= k >> 16;
      k *= 0x7feb352dU;
      k ^= k >> 15;
      k *= 0x846ca68bU;
      k ^= k >> 16;
      return (static_cast<float> (k & 0xffffU) / 65535.0f) * proportion[one];
    }

    scale_factor_t rock_relief (std::uint32_t seed, int ring, int seg) {
      const proportion_t a =
        hash_unit (seed ^ static_cast<std::uint32_t> (ring * 73856093) ^
                   static_cast<std::uint32_t> (seg * 19349663));
      const proportion_t b = hash_unit (
        (seed + 131U) ^ static_cast<std::uint32_t> ((ring / 2) * 83492791) ^
        static_cast<std::uint32_t> (seg * 297121507));
      return ((0.62f * a.numerical_value_in (one) +
               0.38f * b.numerical_value_in (one) - 0.5f) *
              2.0f) *
             scale_factor[one];
    }

    plan_position_t wrap_into_period (plan_position_t at,
                                      plan_extent_t period) {
      const auto wrap = [] (meters_t x, meters_t length) {
        return length > meters_t {}
                 ? x - length * std::floor (scalar_value (x / length))
                 : x;
      };
      return plan_position (wrap (x_of (at), x_of (period)),
                            wrap (z_of (at), z_of (period)));
    }

    void emit_quad (render::DrawList& dl,
                    const displacement_t& p0,
                    const displacement_t& p1,
                    const displacement_t& p2,
                    const displacement_t& p3,
                    const direction_t& normal,
                    DisplayColor c0,
                    DisplayColor c1,
                    DisplayColor c2,
                    DisplayColor c3) {
      const bool flip =
        dot (cross (displacement_value (p1 - p0), displacement_value (p2 - p0)),
             direction_value (normal)) < 0.0f;
      dl.normal (normal);
      dl.begin (render::Prim::Quads);
      if (!flip) {
        dl.color (c0);
        dl.vertex (p0);
        dl.color (c1);
        dl.vertex (p1);
        dl.color (c2);
        dl.vertex (p2);
        dl.color (c3);
        dl.vertex (p3);
      } else {
        dl.color (c0);
        dl.vertex (p0);
        dl.color (c3);
        dl.vertex (p3);
        dl.color (c2);
        dl.vertex (p2);
        dl.color (c1);
        dl.vertex (p1);
      }
      dl.end ();
    }

    void emit_faceted_quad (render::DrawList& dl,
                            const displacement_t& p0,
                            const displacement_t& p1,
                            const displacement_t& p2,
                            const displacement_t& p3,
                            DisplayColor col,
                            const displacement_t& interior_ref,
                            bool face_inward = true) {
      const auto tri = [&] (const displacement_t& a,
                            const displacement_t& b,
                            const displacement_t& c) {
        const displacement_t raw_n = displacement (
          cross (displacement_value (b - a), displacement_value (c - a)));
        const meters_t len = raw_n.magnitude ();
        if (len < 1e-6f * m)
          return;
        direction_t n = direction_of (raw_n);
        const displacement_t mid = (a + b + c) * (1.0f / 3.0f);
        const meters_t s =
          dot (direction_value (n), displacement_value (interior_ref - mid)) *
          m;
        const bool flip = face_inward ? (s < 0.0f * m) : (s > 0.0f * m);
        if (flip)
          n = -n;
        dl.normal (n);
        dl.begin (render::Prim::Triangles);
        dl.color (col);
        dl.vertex (a);
        dl.vertex (flip ? c : b);
        dl.vertex (flip ? b : c);
        dl.end ();
      };
      tri (p0, p1, p2);
      tri (p0, p2, p3);
    }

    void emit_oriented_box (render::DrawList& dl,
                            const displacement_t& centre,
                            const direction_t& u,
                            const direction_t& v,
                            const direction_t& w,
                            meters_t hu,
                            meters_t hv,
                            meters_t hw,
                            DisplayColor colour) {
      const auto pt = [&] (int su, int sv, int sw) {
        return centre + along (u, static_cast<float> (su) * hu) +
               along (v, static_cast<float> (sv) * hv) +
               along (w, static_cast<float> (sw) * hw);
      };
      const auto face = [&] (const displacement_t& a,
                             const displacement_t& b,
                             const displacement_t& c,
                             const displacement_t& d,
                             const direction_t& n) {
        const bool flip =
          dot (cross (displacement_value (b - a), displacement_value (c - a)),
               direction_value (n)) < 0.0f;
        dl.normal (n);
        dl.begin (render::Prim::Quads);
        dl.color (colour);
        dl.vertex (a);
        dl.vertex (flip ? d : b);
        dl.vertex (c);
        dl.vertex (flip ? b : d);
        dl.end ();
      };
      face (pt (1, -1, -1), pt (1, 1, -1), pt (1, 1, 1), pt (1, -1, 1), u);
      face (pt (-1, -1, 1), pt (-1, 1, 1), pt (-1, 1, -1), pt (-1, -1, -1), -u);
      face (pt (-1, 1, -1), pt (-1, 1, 1), pt (1, 1, 1), pt (1, 1, -1), v);
      face (pt (-1, -1, 1), pt (-1, -1, -1), pt (1, -1, -1), pt (1, -1, 1), -v);
      face (pt (-1, -1, 1), pt (1, -1, 1), pt (1, 1, 1), pt (-1, 1, 1), w);
      face (pt (1, -1, -1), pt (-1, -1, -1), pt (-1, 1, -1), pt (1, 1, -1), -w);
    }

    struct Station {
      displacement_t centre {};
      direction_t forward = unit_direction (Vec3 (1, 0, 0));
      direction_t left = unit_direction (Vec3 (0, 0, 1));
      direction_t up = unit_direction (Vec3 (0, 1, 0));
      meters_t along {};
    };

    // Horseshoe vaulted profile: 20 segments from left curb (-half_w) up the
    // rock wall, across the parabolic arch crown, down the right rock wall
    // (+half_w).
    constexpr int arch_segments = 20;

    std::pair<meters_t, meters_t>
    arch_profile (int idx, meters_t half_w, meters_t wall_h, meters_t arch_h) {
      // Split into 4 lower wall steps on each side + 12 vault arch steps.
      constexpr int wall_steps = 4;
      constexpr int vault_steps = arch_segments - 2 * wall_steps;
      if (idx <= wall_steps) {
        const blend_weight_t t =
          (static_cast<float> (idx) / static_cast<float> (wall_steps)) *
          blend_weight[one];
        return { -half_w, wall_h * t.numerical_value_in (one) };
      }
      if (idx >= arch_segments - wall_steps) {
        const blend_weight_t t = (static_cast<float> (arch_segments - idx) /
                                  static_cast<float> (wall_steps)) *
                                 blend_weight[one];
        return { half_w, wall_h * t.numerical_value_in (one) };
      }
      const blend_weight_t v = (static_cast<float> (idx - wall_steps) /
                                static_cast<float> (vault_steps)) *
                               blend_weight[one];
      const scale_factor_t u_signed =
        (2.0f * v.numerical_value_in (one) - 1.0f) * scale_factor[one];
      const meters_t x = half_w * u_signed.numerical_value_in (one);
      const meters_t y =
        wall_h + arch_h * (1.0f - u_signed.numerical_value_in (one) *
                                    u_signed.numerical_value_in (one));
      return { x, y };
    }
  }

  void TunnelSurface::clear () {
    m_tunnels.clear ();
  }

  void TunnelSurface::rebuild (render::Renderer& renderer,
                               const map::SurfaceGeometry& surface,
                               const terrain::RoadNetwork& roads,
                               const render::Font* sign_font) {
    m_tunnels.clear ();
    m_period = plan_extent (surface.domain ().period_x (),
                            surface.domain ().period_z ());
    const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    const meters_t half_w = terrain::RoadSurface::tunnel_half_width;
    const meters_t wall_h = terrain::RoadSurface::tunnel_wall_height;
    const meters_t arch_h = terrain::RoadSurface::tunnel_arch_rise;
    const meters_t crown_h = terrain::RoadSurface::tunnel_crown_height;

    std::uint32_t tunnel_id = 0;
    for (const terrain::Road& road : roads.roads) {
      if (road.tunnels.empty () || road.heights.size () != road.points.size ())
        continue;
      for (const terrain::RoadTunnel& tunnel : road.tunnels) {
        if (tunnel.first >= tunnel.last || tunnel.last >= road.points.size ())
          continue;
        ++tunnel_id;
        // Gather the unwrapped polyline along [first..last] and resample at
        // ~4.0 m intervals so blasted rock ribs look tactile and angular.
        std::vector<position_t> poly;
        std::vector<meters_t> cum;
        poly.reserve (tunnel.last - tunnel.first + 1);
        cum.reserve (tunnel.last - tunnel.first + 1);
        meters_t total_len = 0.0f * m;
        for (std::size_t k = tunnel.first; k <= tunnel.last; ++k) {
          const position_t p =
            at_height (road.points[k],
                       terrain::surface_elevation_value (road.heights[k]) * m);
          if (!poly.empty ())
            total_len += hypot (plan (p - poly.back ()));
          poly.push_back (p);
          cum.push_back (total_len);
        }
        if (total_len < 12.0f * m)
          continue;

        const plan_position_t anchor_plan =
          wrap_into_period (plan (poly[poly.size () / 2]), m_period);
        const position_t anchor = at_height (anchor_plan, 0.0f * m);
        const plan_displacement_t shift =
          anchor_plan - plan (poly[poly.size () / 2]);

        const auto sample_poly = [&] (meters_t s) -> position_t {
          s = std::clamp (s, 0.0f * m, total_len);
          std::size_t idx = 0;
          while (idx + 1 < cum.size () && cum[idx + 1] < s)
            ++idx;
          const meters_t seg = cum[idx + 1] - cum[idx];
          const blend_weight_t t =
            (seg > 1e-4f * m ? ((s - cum[idx]) / seg).numerical_value_in (one)
                             : 0.0f) *
            blend_weight[one];
          const position_t raw = position (
            position_value (poly[idx]) +
            (position_value (poly[idx + 1]) - position_value (poly[idx])) *
              t.numerical_value_in (one));
          return at_height (plan (raw) + shift, y_of (raw));
        };

        const int ring_count = std::max (
          8, static_cast<int> (std::ceil (meters_value (total_len) / 2.8f)));
        std::vector<Station> stations;
        stations.reserve (static_cast<std::size_t> (ring_count) + 1);
        for (int r = 0; r <= ring_count; ++r) {
          const meters_t s = total_len * (static_cast<float> (r) /
                                          static_cast<float> (ring_count));
          const position_t p = sample_poly (s);
          const position_t p0 = sample_poly (std::max (0.0f * m, s - 2.0f * m));
          const position_t p1 =
            sample_poly (std::min (total_len, s + 2.0f * m));
          const displacement_t tang =
            quantity_cast<isq::displacement> (p1 - p0);
          const displacement_t flat_t =
            displacement (x_of (tang), 0.0f * m, z_of (tang));
          const direction_t fwd = flat_t.magnitude () > 1e-5f * m
                                    ? direction_of (flat_t)
                                    : unit_direction (Vec3 (1, 0, 0));
          const direction_t left = unit_direction (normalized (
            cross (direction_value (world_up), direction_value (fwd))));
          stations.push_back ({ quantity_cast<isq::displacement> (p - anchor),
                                fwd,
                                left,
                                world_up,
                                s });
        }

        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);

        // 1. Crowned asphalt roadway + chamfered concrete drainage curbs
        //    extending 2.4 m past both portals for a seamless wheel handoff.
        dl.material (0.0f, 0.86f, 0.0f);
        const meters_t road_hw = half_w - 0.55f * m;
        const auto emit_road_strip = [&] (const Station& a,
                                          const Station& b,
                                          meters_t ext_a,
                                          meters_t ext_b) {
          const displacement_t ca = a.centre - along (a.forward, ext_a);
          const displacement_t cb = b.centre + along (b.forward, ext_b);
          const auto deck_pt = [] (const displacement_t& c,
                                   const direction_t& l,
                                   meters_t x,
                                   meters_t y) {
            return c + along (l, x) + displacement ({}, y, {});
          };
          const meters_t crown_y = 0.04f * m;
          // Two crowned lanes meeting at centre.
          emit_quad (dl,
                     deck_pt (ca, a.left, -road_hw, 0.0f * m),
                     deck_pt (cb, b.left, -road_hw, 0.0f * m),
                     deck_pt (cb, b.left, 0.0f * m, crown_y),
                     deck_pt (ca, a.left, 0.0f * m, crown_y),
                     world_up,
                     asphalt_dark,
                     asphalt_dark,
                     asphalt_track,
                     asphalt_track);
          emit_quad (dl,
                     deck_pt (ca, a.left, 0.0f * m, crown_y),
                     deck_pt (cb, b.left, 0.0f * m, crown_y),
                     deck_pt (cb, b.left, road_hw, 0.0f * m),
                     deck_pt (ca, a.left, road_hw, 0.0f * m),
                     world_up,
                     asphalt_track,
                     asphalt_track,
                     asphalt_dark,
                     asphalt_dark);
          // Concrete curbs flanking both walls.
          for (const int side : { -1, 1 }) {
            const meters_t inner = static_cast<float> (side) * road_hw;
            const meters_t outer =
              static_cast<float> (side) * (half_w + 0.35f * m);
            const meters_t curb_h = 0.22f * m;
            // Top face of curb
            emit_quad (
              dl,
              deck_pt (ca, a.left, std::min (inner, outer), curb_h),
              deck_pt (cb, b.left, std::min (inner, outer), curb_h),
              deck_pt (cb, b.left, std::max (inner, outer), curb_h),
              deck_pt (ca, a.left, std::max (inner, outer), curb_h),
              world_up,
              curb_concrete,
              curb_concrete,
              scale_display (curb_concrete, 0.85f * scale_factor[one]),
              scale_display (curb_concrete, 0.85f * scale_factor[one]));
            // Inner vertical face of curb
            const direction_t face_n = side > 0.0f ? -a.left : a.left;
            emit_quad (dl,
                       deck_pt (ca, a.left, inner, 0.0f * m),
                       deck_pt (cb, b.left, inner, 0.0f * m),
                       deck_pt (cb, b.left, inner, curb_h),
                       deck_pt (ca, a.left, inner, curb_h),
                       face_n,
                       scale_display (curb_concrete, 0.78f * scale_factor[one]),
                       scale_display (curb_concrete, 0.78f * scale_factor[one]),
                       curb_concrete,
                       curb_concrete);
          }
        };
        for (std::size_t r = 0; r + 1 < stations.size (); ++r) {
          const meters_t ext_a = r == 0 ? 0.55f * m : 0.0f * m;
          const meters_t ext_b =
            r + 2 == stations.size () ? 0.55f * m : 0.0f * m;
          emit_road_strip (stations[r], stations[r + 1], ext_a, ext_b);
        }

        // Dashed reflective centerline stripes through the bore.
        dl.material (0.0f, 0.45f, 0.0f);
        for (meters_t s = 2.0f * m; s + 3.0f * m < total_len; s += 8.0f * m) {
          const position_t pa = sample_poly (s);
          const position_t pb = sample_poly (s + 3.0f * m);
          const displacement_t da =
            quantity_cast<isq::displacement> (pa - anchor);
          const displacement_t db =
            quantity_cast<isq::displacement> (pb - anchor);
          const displacement_t step = db - da;
          const displacement_t flat =
            displacement (x_of (step), 0.0f * m, z_of (step));
          if (flat.magnitude () < 1e-4f * m)
            continue;
          const direction_t fwd = direction_of (flat);
          const direction_t left = unit_direction (normalized (
            cross (direction_value (world_up), direction_value (fwd))));
          const meters_t sw = 0.09f * m;
          const meters_t sy = 0.055f * m;
          emit_quad (dl,
                     da - along (left, sw) + displacement ({}, sy, {}),
                     db - along (left, sw) + displacement ({}, sy, {}),
                     db + along (left, sw) + displacement ({}, sy, {}),
                     da + along (left, sw) + displacement ({}, sy, {}),
                     world_up,
                     road_stripe,
                     road_stripe,
                     road_stripe,
                     road_stripe);
        }

        // 2. Angular blasted Nordic granite rock bore vault + solid light-tight
        //    exterior backing shell (casts sun shadows onto the roadway
        //    inside).
        dl.material (0.0f, 0.90f, 0.0f);
        std::vector<std::array<displacement_t, arch_segments + 1>> rings (
          stations.size ());
        std::vector<std::array<displacement_t, arch_segments + 1>> outer_rings (
          stations.size ());
        const std::uint32_t seed = 0x9e3779b9U ^ (tunnel_id * 0x85ebca6bU) ^
                                   static_cast<std::uint32_t> (std::lround (
                                     meters_value (x_of (anchor_plan))));
        for (std::size_t r = 0; r < stations.size (); ++r) {
          const Station& st = stations[r];
          const bool end_ring = r == 0 || r + 1 == stations.size ();
          const scale_factor_t relief_scale =
            (end_ring ? 0.10f : 1.0f) * scale_factor[one];
          for (int k = 0; k <= arch_segments; ++k) {
            auto [px, py] = arch_profile (k, half_w, wall_h, arch_h);
            const meters_t rx = px;
            const meters_t ry = py - 2.2f * m;
            const meters_t rlen = hypot (plan_displacement (rx, ry));
            const scale_factor_t nx =
              (rlen > 0.05f * m ? (rx / rlen).numerical_value_in (one) : 0.0f) *
              scale_factor[one];
            const scale_factor_t ny =
              (rlen > 0.05f * m ? (ry / rlen).numerical_value_in (one) : 1.0f) *
              scale_factor[one];
            // Lower concrete safety dado stays clean; upper rock face gets
            // tactile blasted-granite relief.
            const bool dado = k <= 2 || k >= arch_segments - 2;
            const meters_t jitter_r =
              (dado ? 0.02f : 0.20f) *
              rock_relief (seed, static_cast<int> (r), k)
                .numerical_value_in (one) *
              relief_scale.numerical_value_in (one) * m;
            meters_t ix = px;
            meters_t iy = py;
            if (rlen > 0.05f * m && k > 0 && k < arch_segments) {
              ix += nx.numerical_value_in (one) * jitter_r;
              iy += ny.numerical_value_in (one) * jitter_r;
            }
            if (k == 0 || k == arch_segments)
              iy -= 0.25f * m;
            rings[r][static_cast<std::size_t> (k)] =
              st.centre + along (st.left, ix) + displacement ({}, iy, {});
            // Exterior backing shell 0.08 m outside the rock wall so zero
            // sunlight leaks through into the bore without poking through
            // shallow hillside overburden behind a portal.
            const meters_t ox = px + nx.numerical_value_in (one) * 0.08f * m;
            const meters_t oy =
              (k == 0 || k == arch_segments)
                ? -1.4f * m
                : py + ny.numerical_value_in (one) * 0.08f * m;
            outer_rings[r][static_cast<std::size_t> (k)] =
              st.centre + along (st.left, ox) + displacement ({}, oy, {});
          }
        }
        for (std::size_t r = 0; r + 1 < stations.size (); ++r) {
          const displacement_t ref =
            (stations[r].centre + stations[r + 1].centre) * 0.5f +
            displacement ({}, 2.2f * m, {});
          for (int k = 0; k < arch_segments; ++k) {
            const proportion_t h1 =
              hash_unit (seed ^ static_cast<std::uint32_t> (r * 97 + k * 31));
            const proportion_t h2 =
              hash_unit ((seed + 53U) ^ static_cast<std::uint32_t> (
                                          (r / 2) * 193 + (k / 2) * 59));
            const scale_factor_t shade =
              (0.86f + 0.14f * h1.numerical_value_in (one) +
               0.08f * h2.numerical_value_in (one)) *
              scale_factor[one];
            const bool dado = k <= 1 || k >= arch_segments - 2;
            const bool haunch = k == 2 || k == 3 || k == arch_segments - 4 ||
                                k == arch_segments - 3;
            DisplayColor base =
              dado ? dado_concrete
              : haunch
                ? granite_damp
                : (h2 > 0.62f * proportion[one] ? granite_pale : granite_base);
            base = scale_display (base, shade);
            emit_faceted_quad (dl,
                               rings[r][static_cast<std::size_t> (k)],
                               rings[r + 1][static_cast<std::size_t> (k)],
                               rings[r + 1][static_cast<std::size_t> (k + 1)],
                               rings[r][static_cast<std::size_t> (k + 1)],
                               base,
                               ref,
                               true);
            emit_faceted_quad (
              dl,
              outer_rings[r][static_cast<std::size_t> (k)],
              outer_rings[r + 1][static_cast<std::size_t> (k)],
              outer_rings[r + 1][static_cast<std::size_t> (k + 1)],
              outer_rings[r][static_cast<std::size_t> (k + 1)],
              portal_trim,
              ref,
              false);
          }
        }

        // Subtle retroreflective roadside delineators along both curbs every 18
        // m.
        dl.lit (false);
        for (meters_t s = 10.0f * m; s < total_len - 8.0f * m; s += 18.0f * m) {
          const position_t dp = sample_poly (s);
          const position_t dp0 =
            sample_poly (std::max (0.0f * m, s - 1.5f * m));
          const position_t dp1 =
            sample_poly (std::min (total_len, s + 1.5f * m));
          const displacement_t dt =
            quantity_cast<isq::displacement> (dp1 - dp0);
          const displacement_t flat =
            displacement (x_of (dt), 0.0f * m, z_of (dt));
          if (flat.magnitude () < 1e-4f * m)
            continue;
          const direction_t fwd = direction_of (flat);
          const direction_t left = unit_direction (normalized (
            cross (direction_value (world_up), direction_value (fwd))));
          const displacement_t dc =
            quantity_cast<isq::displacement> (dp - anchor);
          for (const int side : { -1, 1 }) {
            const displacement_t at =
              dc +
              along (left, static_cast<float> (side) * (half_w - 0.14f * m)) +
              displacement ({}, 0.85f * m, {});
            emit_oriented_box (dl,
                               at,
                               fwd,
                               world_up,
                               left,
                               0.05f * m,
                               0.14f * m,
                               0.04f * m,
                               side > 0 ? edge_stripe : reflector_red);
          }
        }
        dl.lit (true);

        // 3. Portal headwall collars, stepped granite wing-walls, Swedish blue
        //    BERGTUNNEL signboards, and Slug world text at BOTH portals.
        render::TextList sign_text;
        const int length_m =
          static_cast<int> (std::lround (meters_value (total_len) / 5.0f) * 5);
        const std::string label =
          "BERGTUNNEL " + std::to_string (length_m) + " m";
        Bore bore;
        bore.centre = anchor_plan;
        bore.reach = std::max (2200.0f * m, total_len + 1600.0f * m);

        const auto build_portal = [&] (const Station& st, bool is_start) {
          // Outward points away from the mountain, toward the open road.
          const direction_t outward = is_start ? -st.forward : st.forward;
          const direction_t side_r = unit_direction (normalized (
            cross (direction_value (outward), direction_value (world_up))));
          // Heavy monumental arched portal headwall + deep collar (4.2 m into
          // the hillside, buried 2.8 m below road level) sealing any slope.
          dl.material (0.0f, 0.85f, 0.0f);
          const meters_t collar_depth = 4.2f * m;
          const meters_t outer_w = half_w + 3.0f * m;
          const meters_t outer_h = crown_h + 2.35f * m;
          const meters_t footing_y = -2.8f * m;
          const displacement_t front_c = st.centre + along (outward, 0.8f * m);
          const displacement_t back_c = front_c - along (outward, collar_depth);

          // Surround face bridging the inner arch profile to the massive
          // concrete outer headwall rectangle (both front & back faces +
          // soffit).
          for (int k = 0; k < arch_segments; ++k) {
            auto [ix0, iy0] = arch_profile (k, half_w, wall_h, arch_h);
            auto [ix1, iy1] = arch_profile (k + 1, half_w, wall_h, arch_h);
            if (k == 0)
              iy0 = footing_y;
            if (k + 1 == arch_segments)
              iy1 = footing_y;
            const auto outer_pt = [&] (meters_t ix, meters_t iy) {
              if (iy < wall_h * 0.92f)
                return std::pair { ix < 0.0f * m ? -outer_w : outer_w,
                                   std::max (footing_y, iy) };
              const scale_factor_t u =
                std::clamp (
                  (ix / half_w).numerical_value_in (one), -1.0f, 1.0f) *
                scale_factor[one];
              return std::pair { u.numerical_value_in (one) * outer_w,
                                 outer_h };
            };
            auto [ox0, oy0] = outer_pt (ix0, iy0);
            auto [ox1, oy1] = outer_pt (ix1, iy1);
            const displacement_t fi0 =
              front_c + along (side_r, ix0) + displacement ({}, iy0, {});
            const displacement_t fi1 =
              front_c + along (side_r, ix1) + displacement ({}, iy1, {});
            const displacement_t fo0 =
              front_c + along (side_r, ox0) + displacement ({}, oy0, {});
            const displacement_t fo1 =
              front_c + along (side_r, ox1) + displacement ({}, oy1, {});
            const displacement_t bi0 =
              back_c + along (side_r, ix0) + displacement ({}, iy0, {});
            const displacement_t bi1 =
              back_c + along (side_r, ix1) + displacement ({}, iy1, {});
            const displacement_t bo0 =
              back_c + along (side_r, ox0) + displacement ({}, oy0, {});
            const displacement_t bo1 =
              back_c + along (side_r, ox1) + displacement ({}, oy1, {});
            const scale_factor_t shade =
              (0.92f + 0.10f * hash_unit (seed ^ static_cast<std::uint32_t> (
                                                   k * 53 + (is_start ? 1 : 9)))
                                 .numerical_value_in (one)) *
              scale_factor[one];
            const DisplayColor face_col =
              scale_display (portal_concrete, shade);
            // Front portal spandrel face (always outward-facing!)
            emit_quad (dl,
                       fi0,
                       fi1,
                       fo1,
                       fo0,
                       outward,
                       face_col,
                       face_col,
                       portal_trim,
                       portal_trim);
            // Back portal face sealing into the mountain
            emit_quad (dl,
                       bi0,
                       bi1,
                       bo1,
                       bo0,
                       -outward,
                       portal_trim,
                       portal_trim,
                       granite_damp,
                       granite_damp);
            // Outer perimeter rim (sides and top of concrete block)
            const direction_t rim_n =
              (oy0 >= outer_h - 0.05f * m && oy1 >= outer_h - 0.05f * m)
                ? world_up
                : (ox0 < 0.0f * m ? -side_r : side_r);
            emit_quad (dl,
                       fo0,
                       fo1,
                       bo1,
                       bo0,
                       rim_n,
                       portal_trim,
                       portal_trim,
                       granite_base,
                       granite_base);
            // Inner chamfered arch soffit connecting front face into rock bore
            const displacement_t ref =
              (front_c + back_c) * 0.5f + displacement ({}, 2.0f * m, {});
            emit_faceted_quad (
              dl,
              fi0,
              bi0,
              bi1,
              fi1,
              scale_display (portal_concrete, 0.74f * scale_factor[one]),
              ref,
              true);
          }
          // Heavy chamfered top granite coping / brow slab resting flush on the
          // concrete headwall parapet.
          emit_oriented_box (dl,
                             front_c - along (outward, 0.5f * collar_depth) +
                               displacement ({}, outer_h + 0.24f * m, {}),
                             outward,
                             world_up,
                             side_r,
                             0.5f * collar_depth + 0.28f * m,
                             0.28f * m,
                             outer_w + 0.28f * m,
                             portal_trim);
          // Subtle chamfered stringcourse molding directly under the coping.
          emit_oriented_box (dl,
                             front_c + along (outward, 0.06f * m) +
                               displacement ({}, outer_h - 0.14f * m, {}),
                             outward,
                             world_up,
                             side_r,
                             0.14f * m,
                             0.12f * m,
                             outer_w + 0.12f * m,
                             granite_pale);

          // Flaring stepped granite wing-walls cradling the approach road,
          // extending deeply below grade so hillside slopes never expose a gap.
          for (const int s : { -1, 1 }) {
            const displacement_t wing_base =
              front_c +
              along (side_r, static_cast<float> (s) * (half_w + 1.15f * m)) +
              along (outward, 2.0f * m);
            emit_oriented_box (dl,
                               wing_base + displacement ({}, 0.65f * m, {}),
                               outward,
                               world_up,
                               side_r,
                               2.4f * m,
                               2.85f * m,
                               0.95f * m,
                               granite_base);
            emit_oriented_box (
              dl,
              wing_base + along (outward, 2.5f * m) +
                along (side_r, static_cast<float> (s) * 0.55f * m) +
                displacement ({}, -0.15f * m, {}),
              outward,
              world_up,
              side_r,
              1.8f * m,
              1.95f * m,
              0.80f * m,
              granite_pale);
            // Yellow/black chevron clearance marker post right at portal jamb.
            for (int stripe = 0; stripe < 4; ++stripe) {
              emit_oriented_box (
                dl,
                front_c + along (outward, 0.16f * m) +
                  along (side_r,
                         static_cast<float> (s) * (half_w + 0.28f * m)) +
                  displacement ({}, (0.45f + stripe * 0.42f) * m, {}),
                outward,
                world_up,
                side_r,
                0.08f * m,
                0.20f * m,
                0.14f * m,
                (stripe % 2 == 0) ? chevron_yellow : chevron_black);
            }
          }

          // Swedish blue BERGTUNNEL signboard mounted flush on the concrete
          // spandrel directly above the arch crown, dynamically sized to fit.
          render::TextStyle style;
          style.size = 0.42f;
          style.red = 0.96f;
          style.green = 0.97f;
          style.blue = 0.98f;
          style.tracking = 0.04f;
          const meters_t measured_w =
            sign_font ? sign_font->measure (label, style) * m : 4.2f * m;
          const meters_t sign_hw =
            std::max (2.15f * m, 0.5f * measured_w + 0.45f * m);
          const displacement_t sign_c =
            front_c + along (outward, 0.12f * m) +
            displacement ({}, crown_h + 1.05f * m, {});
          emit_oriented_box (dl,
                             sign_c,
                             outward,
                             world_up,
                             side_r,
                             0.07f * m,
                             0.44f * m,
                             sign_hw + 0.08f * m,
                             sign_border);
          emit_oriented_box (dl,
                             sign_c + along (outward, 0.03f * m),
                             outward,
                             world_up,
                             side_r,
                             0.05f * m,
                             0.38f * m,
                             sign_hw,
                             sign_blue);
          if (sign_font) {
            const std::size_t first_quad = sign_text.quads ().size ();
            const meters_t cap = sign_font->cap_height (style.size) * m;
            sign_font->draw (sign_text,
                             0.0f,
                             0.5f * meters_value (cap),
                             label,
                             style,
                             render::TextAlign::Center);
            const displacement_t text_pos = sign_c + along (outward, 0.10f * m);
            sign_text.place_at (position_value (anchor),
                                displacement_value (text_pos),
                                -direction_value (side_r),
                                direction_value (world_up),
                                first_quad,
                                true);
          }

          // Portal clearance beacon lamp mounted right beneath the brow.
          const displacement_t beacon_c =
            front_c + along (outward, 0.22f * m) +
            displacement ({}, crown_h + 0.14f * m, {});
          bore.lamps.push_back (
            { anchor + quantity_cast<isq::position_vector> (beacon_c), true });
        };

        build_portal (stations.front (), true);
        build_portal (stations.back (), false);

        // 4. Rhythmic warm sodium/amber ceiling lamps spaced ~18 m along crown.
        const meters_t lamp_step = 18.0f * m;
        for (meters_t s = 9.0f * m; s <= total_len - 7.0f * m; s += lamp_step) {
          const position_t lp = sample_poly (s);
          const position_t lp0 =
            sample_poly (std::max (0.0f * m, s - 1.5f * m));
          const position_t lp1 =
            sample_poly (std::min (total_len, s + 1.5f * m));
          const displacement_t dt =
            quantity_cast<isq::displacement> (lp1 - lp0);
          const displacement_t flat =
            displacement (x_of (dt), 0.0f * m, z_of (dt));
          const direction_t fwd = flat.magnitude () > 1e-4f * m
                                    ? direction_of (flat)
                                    : unit_direction (Vec3 (1, 0, 0));
          const direction_t left = unit_direction (normalized (
            cross (direction_value (world_up), direction_value (fwd))));
          const displacement_t lc =
            quantity_cast<isq::displacement> (lp - anchor) +
            displacement ({}, crown_h - 0.18f * m, {});
          dl.material (0.0f, 0.55f, 0.0f);
          emit_oriented_box (dl,
                             lc + displacement ({}, 0.12f * m, {}),
                             fwd,
                             world_up,
                             left,
                             0.55f * m,
                             0.08f * m,
                             0.20f * m,
                             lamp_hood);
          dl.lit (false);
          emit_oriented_box (dl,
                             lc,
                             fwd,
                             world_up,
                             left,
                             0.48f * m,
                             0.05f * m,
                             0.14f * m,
                             sodium_bulb);
          dl.lit (true);
          bore.lamps.push_back (
            { anchor + quantity_cast<isq::position_vector> (
                         lc - displacement ({}, 0.12f * m, {})),
              false });
        }

        bore.mesh = renderer.create_mesh (dl);
        if (sign_font && !sign_text.empty ())
          bore.signs = renderer.create_world_text (sign_text);
        const position_t p_first =
          anchor +
          quantity_cast<isq::position_vector> (stations.front ().centre);
        const position_t p_last = anchor + quantity_cast<isq::position_vector> (
                                             stations.back ().centre);
        const direction_t p_fwd = stations.front ().forward;
        const auto& elev = spatial::get<terrain::surface_elevation> (surface);
        const plan_position_t mid_p = plan (poly[poly.size () / 2]);
        const auto& dom = surface.domain ();
        const int mx = terrain::wrap_index (
          static_cast<int> (std::lround (
            (x_of (mid_p) / dom.spacing_x ()).numerical_value_in (one))),
          static_cast<int> (dom.width ()));
        const int mz = terrain::wrap_index (
          static_cast<int> (std::lround (
            (z_of (mid_p) / dom.spacing_z ()).numerical_value_in (one))),
          static_cast<int> (dom.height ()));
        const meters_t mid_cover = quantity_cast<isq::length> (
          elev[static_cast<std::size_t> (mz) * dom.width () +
               static_cast<std::size_t> (mx)] -
          terrain::surface_elevation_point (y_of (poly[poly.size () / 2])));
        std::cerr << "moppe: tunnels: a rock tunnel at "
                  << meters_value (x_of (p_first)) << ' '
                  << meters_value (y_of (p_first)) << ' '
                  << meters_value (z_of (p_first)) << " to "
                  << meters_value (x_of (p_last)) << ' '
                  << meters_value (y_of (p_last)) << ' '
                  << meters_value (z_of (p_last)) << " dir "
                  << direction_value (p_fwd)[0] << ' '
                  << direction_value (p_fwd)[2] << " (length "
                  << meters_value (total_len) << " m, mid cover "
                  << meters_value (mid_cover) << " m, " << bore.lamps.size ()
                  << " lamps)\n";
        m_tunnels.push_back (std::move (bore));
      }
    }
  }

  void TunnelSurface::draw (render::Renderer& renderer,
                            const position_t& camera) const {
    if (m_tunnels.empty ())
      return;
    const plan_position_t cam_p = plan (camera);
    for (const Bore& bore : m_tunnels) {
      if (!bore.mesh)
        continue;
      const plan_position_t nearest =
        terrain::nearest_image (bore.centre, cam_p, m_period);
      if (hypot (nearest - cam_p) > bore.reach)
        continue;
      const Mat4 model = Mat4::translation (Vec3 (
        meters_value (x_of (nearest)), 0.0f, meters_value (z_of (nearest))));
      renderer.draw_mesh (*bore.mesh, model);
      if (bore.signs && hypot (nearest - bore.centre) < 1.0f * m)
        renderer.draw_world_text (*bore.signs);
    }
  }

  void TunnelSurface::draw_glows (render::Renderer& renderer,
                                  const position_t& camera,
                                  proportion_t daylight,
                                  seconds_t time) const {
    if (m_tunnels.empty () || x_of (m_period) <= 0.0f * m ||
        z_of (m_period) <= 0.0f * m)
      return;
    const scale_factor_t dusk =
      (1.0f - 0.55f * daylight.numerical_value_in (one)) * scale_factor[one];
    SpriteBatch batch (renderer);
    auto& dl = batch.list ();
    const plan_position_t cam_p = plan (camera);
    bool any = false;
    std::size_t idx = 0;
    for (const Bore& bore : m_tunnels) {
      const plan_position_t nearest =
        terrain::nearest_image (bore.centre, cam_p, m_period);
      if (hypot (nearest - cam_p) > bore.reach)
        continue;
      const plan_displacement_t shift = nearest - bore.centre;
      for (const Lamp& lamp : bore.lamps) {
        ++idx;
        const position_t p = at_height (plan (lamp.at) + shift, y_of (lamp.at));
        const displacement_t delta = camera - p;
        const meters_t dist = delta.magnitude ();
        if (dist > 320.0f * m || dist < 0.25f * m)
          continue;
        const scale_factor_t fl =
          (1.0f + 0.02f * cr::sin (seconds_value (time) * 5.2f +
                                   static_cast<float> (idx) * 1.37f)) *
          scale_factor[one];
        const proportion_t gain =
          ((lamp.portal ? 0.55f * dusk.numerical_value_in (one) : 0.72f) *
           std::clamp (1.0f - meters_value (dist) / 320.0f, 0.0f, 1.0f) *
           fl.numerical_value_in (one)) *
          proportion[one];
        if (gain < 0.02f * proportion[one])
          continue;
        mesh_primitives::emit_halo (
          dl,
          camera,
          p,
          (lamp.portal ? 0.24f : 0.30f) * m,
          DisplayColor (1.0f, 0.90f, 0.62f),
          std::clamp (0.78f * gain.numerical_value_in (one), 0.0f, 1.0f) *
            proportion[one]);
        mesh_primitives::emit_halo (
          dl,
          camera,
          p,
          (lamp.portal ? 0.65f : 0.85f) * m,
          DisplayColor (1.0f, 0.68f, 0.28f),
          std::clamp (0.24f * gain.numerical_value_in (one), 0.0f, 1.0f) *
            proportion[one]);
        any = true;
      }
    }
    if (any)
      batch.draw ();
  }

  void TunnelSurface::illuminate (SceneLights& lights,
                                  const position_t& camera,
                                  plan_extent_t period) const {
    if (m_tunnels.empty ())
      return;
    const plan_position_t cam_p = plan (camera);
    const direction_t down = unit_direction (Vec3 (0.0f, -1.0f, 0.0f));
    for (const Bore& bore : m_tunnels) {
      const plan_position_t nearest =
        terrain::nearest_image (bore.centre, cam_p, period);
      if (hypot (nearest - cam_p) > bore.reach)
        continue;
      const plan_displacement_t shift = nearest - bore.centre;
      for (const Lamp& lamp : bore.lamps) {
        const position_t p = at_height (plan (lamp.at) + shift, y_of (lamp.at));
        const meters_t dist = hypot (plan (p) - cam_p);
        if (dist > 140.0f * m)
          continue;
        lights.add (render::LocalLight {
          .source = p,
          .axis = down,
          .reach = (lamp.portal ? 18.0f : 28.0f) * m,
          .color = { 1.0f, 0.68f, 0.26f },
          .shape = render::LocalLight::Shape::pendant,
          .intensity = (lamp.portal ? 2.2f : 6.5f) * scale_factor[one],
          .lens = false,
        });
      }
    }
  }
}
