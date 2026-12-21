#include <moppe/game/tunnel_render.hh>

#include <moppe/correct_math.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/shared/tiled_texture.hh>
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

    constexpr DisplayColor asphalt_dark { .255f, .255f, .25f };
    constexpr DisplayColor asphalt_track { .215f, .217f, .22f };
    constexpr DisplayColor curb_concrete { .48f, .46f, .42f };
    constexpr DisplayColor dado_concrete { .61f, .60f, .56f };
    constexpr DisplayColor road_stripe { .93f, .78f, .39f };
    constexpr DisplayColor edge_stripe { 0.86f, 0.86f, 0.84f };
    constexpr DisplayColor granite_base { .50f, .49f, .47f };
    constexpr DisplayColor granite_pale { .65f, .64f, .60f };
    constexpr DisplayColor granite_damp { .335f, .35f, .36f };
    constexpr DisplayColor portal_concrete { .62f, .61f, .575f };
    constexpr DisplayColor portal_trim { .425f, .42f, .40f };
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
        hash_unit (seed ^ (std::uint32_t (ring) * 73856093U) ^
                   (std::uint32_t (seg) * 19349663U));
      const proportion_t b =
        hash_unit ((seed + 131U) ^ (std::uint32_t (ring / 2) * 83492791U) ^
                   (std::uint32_t (seg) * 297121507U));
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

    // Project in metres from the bore anchor. Adjacent pieces on a
    // common plane share the same pour lines, even on a diagonal road.
    void tile_vertex (render::DrawList& dl,
                      const displacement_t& at,
                      const direction_t& normal) {
      const auto& n = direction_value (normal);
      const auto& p = displacement_value (at);
      if (std::abs (n[1]) > .75f)
        dl.uv (p[0] / 2.4f, p[2] / 2.4f);
      else
        dl.uv ((p[0] * n[2] - p[2] * n[0]) / 2.4f, -p[1] / 2.4f);
      dl.vertex (at);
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
      dl.color (c0);
      tile_vertex (dl, p0, normal);
      dl.color (flip ? c3 : c1);
      tile_vertex (dl, flip ? p3 : p1, normal);
      dl.color (c2);
      tile_vertex (dl, p2, normal);
      dl.color (flip ? c1 : c3);
      tile_vertex (dl, flip ? p1 : p3, normal);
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
        tile_vertex (dl, a, n);
        tile_vertex (dl, flip ? c : b, n);
        tile_vertex (dl, flip ? b : c, n);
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
        emit_quad (dl, a, b, c, d, n, colour, colour, colour, colour);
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

    // The arch is a separate course, with an inset bed of mortar, a
    // chamfer in the opening and a drip edge on the outside. Align every
    // joint with a sample of the same vault that cuts the hillside.
    void arch_stones (render::DrawList& dl,
                      const displacement_t& front,
                      direction_t outward,
                      direction_t side,
                      std::uint32_t seed) {
      constexpr auto half = terrain::RoadSurface::tunnel_half_width;
      constexpr auto spring = terrain::RoadSurface::tunnel_wall_height;
      constexpr auto rise = terrain::RoadSurface::tunnel_arch_rise;
      const auto profile = [&] (int i) {
        return arch_profile (
          std::clamp (i, 0, arch_segments), half, spring, rise);
      };
      const auto pt = [&] (int i, meters_t radial, meters_t depth) {
        auto [x, y] = profile (i);
        const auto [xa, ya] = profile (i - 1);
        const auto [xb, yb] = profile (i + 1);
        const meters_t len = hypot (plan_displacement (xb - xa, yb - ya));
        const auto scale = scalar_value (radial / len);
        return front + along (side, x - (yb - ya) * scale) +
               displacement ({}, y + (xb - xa) * scale, {}) +
               along (outward, depth);
      };
      for (int i = 0; i < arch_segments; ++i) {
        const auto ray = hash_unit (seed ^ std::uint32_t (i) * 893U);
        const auto ashlar =
          mix_display (DisplayColor (.61f, .59f, .54f),
                       DisplayColor (.76f, .75f, .71f),
                       ray.numerical_value_in (one) * blend_weight[one]);
        const meters_t back = .012f * m;
        const meters_t face =
          (.188f + .045f * ray.numerical_value_in (one)) * m;
        const meters_t width = .49f * m;
        const auto a = pt (i, {}, back);
        const auto b = pt (i + 1, {}, back);
        emit_quad (dl,
                   a,
                   b,
                   pt (i + 1, width, back),
                   pt (i, width, back),
                   outward,
                   granite_damp,
                   granite_damp,
                   granite_damp,
                   granite_damp);
        const direction_t tangent = direction_of (b - a);
        const auto inset = along (tangent, .013f * m);
        const direction_t radial = unit_direction (normalized (
          cross (direction_value (tangent), direction_value (outward))));
        const auto band = [&] (meters_t r0,
                               meters_t z0,
                               meters_t r1,
                               meters_t z1,
                               direction_t normal,
                               DisplayColor c0,
                               DisplayColor c1) {
          emit_quad (dl,
                     pt (i, r0, z0) + inset,
                     pt (i + 1, r0, z0) - inset,
                     pt (i + 1, r1, z1) - inset,
                     pt (i, r1, z1) + inset,
                     normal,
                     c0,
                     c0,
                     c1,
                     c1);
        };
        band ({},
              back,
              .085f * m,
              face,
              unit_direction (normalized (direction_value (outward) -
                                          direction_value (radial))),
              portal_trim,
              granite_pale);
        band (.085f * m, face, width, face, outward, ashlar, ashlar);
        band (width, face, width, {}, radial, granite_base, granite_damp);
      }
    }

    // Follow the approach on sharp bends so a wall never boxes in the
    // exit. The coping projects beyond the battered face on both sides.
    void wing (render::DrawList& dl,
               const displacement_t& base,
               direction_t out,
               direction_t away,
               direction_t up,
               int side,
               scale_factor_t bend) {
      const auto skew = std::clamp (bend.numerical_value_in (one), -1.5f, 1.5f);
      const meters_t reach = (7.f - 2.4f * std::abs (skew)) * m;
      const auto run =
        along (out, reach) + along (away, 1.65f * m + reach * (side * skew));
      const auto normal = unit_direction (normalized (
        direction_value (away) -
        direction_value (out) *
          scalar_value ((1.65f * m + reach * (side * skew)) / reach)));
      const auto end = base + run;
      const auto point = [&] (bool far, meters_t x, meters_t h) {
        return (far ? end : base) + along (away, x) + along (up, h);
      };
      const auto panel = [&] (meters_t expand,
                              meters_t bottom0,
                              meters_t bottom1,
                              meters_t top0,
                              meters_t top1,
                              DisplayColor low,
                              DisplayColor high) {
        const meters_t w = 1.32f * m;
        const auto a = point (false, -expand, bottom0);
        const auto b = point (true, -expand, bottom1);
        const auto c = point (true, -expand, top1);
        const auto d = point (false, -expand, top0);
        const auto e = point (false, w + expand, bottom0);
        const auto f = point (true, w + expand, bottom1);
        const auto g = point (true, w + expand, top1);
        const auto h = point (false, w + expand, top0);
        emit_quad (dl, a, b, c, d, -normal, low, low, high, high);
        emit_quad (dl, e, f, g, h, normal, low, low, high, high);
        emit_quad (dl, b, c, g, f, out, low, high, high, low);
        emit_quad (dl, d, c, g, h, up, high, high, high, high);
      };
      panel ({},
             -3.6f * m,
             -3.6f * m,
             3.54f * m,
             .85f * m,
             granite_damp,
             portal_trim);
      panel (.035f * m,
             3.50f * m,
             .81f * m,
             3.67f * m,
             .98f * m,
             granite_damp,
             lamp_hood);
      panel (.105f * m,
             3.66f * m,
             .97f * m,
             3.92f * m,
             1.23f * m,
             granite_base,
             granite_pale);
    }

    void hazard_board (render::DrawList& dl,
                       const displacement_t& at,
                       direction_t out,
                       direction_t away,
                       direction_t up) {
      emit_oriented_box (
        dl, at, out, up, away, .06f * m, 1.02f * m, .185f * m, chevron_black);
      const auto edge = at + along (out, .065f * m);
      const auto band = [&] (meters_t h, meters_t x) {
        return edge + along (away, x) + along (up, h + .72f * x);
      };
      for (int i = 0; i < 5; ++i) {
        const meters_t start = (-.875f + .39f * i) * m;
        const meters_t stop = start + .19f * m;
        emit_quad (dl,
                   band (start, -.17f * m),
                   band (start, .17f * m),
                   band (stop, .17f * m),
                   band (stop, -.17f * m),
                   out,
                   chevron_yellow,
                   chevron_yellow,
                   chevron_yellow,
                   chevron_yellow);
      }
    }

  }

  void TunnelSurface::clear () {
    m_tunnels.clear ();
    m_rock.reset ();
    m_shuttering.reset ();
    m_asphalt.reset ();
  }

  void TunnelSurface::rebuild (render::Renderer& renderer,
                               const map::SurfaceGeometry& surface,
                               const terrain::RoadNetwork& roads,
                               const render::Font* sign_font) {
    clear ();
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
        if (++tunnel_id == 1) {
          m_asphalt = load_tiled_tga (renderer, "textures/airstrip.tga");
          m_rock = load_tiled_tga (renderer, "textures/blasted-rock.tga");
          m_shuttering = load_tiled_tga (renderer, "textures/shuttering.tga");
        }
        // Gather the unwrapped polyline along [first..last] and resample at
        // ~2.8 m intervals along the grade.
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

        // A crown, two wheel paths and a wet gutter. Paint is part of
        // the cross section, so the white edges never fight the asphalt.
        const meters_t road_hw = half_w - .55f * m;
        dl.set_texture (m_asphalt.get (), true);
        const auto emit_road_strip = [&] (const Station& a,
                                          const Station& b,
                                          meters_t ext_a,
                                          meters_t ext_b) {
          const meters_t depth = std::min (a.along, total_len - b.along);
          const proportion_t visibility =
            (.07f +
             .82f * (1.f - smoothstep (0.f, 18.f, meters_value (depth)))) *
            proportion[one];
          dl.occlusion (visibility);
          const displacement_t ca = a.centre - along (a.forward, ext_a);
          const displacement_t cb = b.centre + along (b.forward, ext_b);
          const auto deck_pt = [] (const displacement_t& c,
                                   const direction_t& l,
                                   meters_t x,
                                   meters_t y) {
            return c + along (l, x) + displacement ({}, y, {});
          };
          const direction_t up = unit_direction (normalized (
            cross (displacement_value (cb - ca), direction_value (a.left))));
          const auto strip = [&] (int side,
                                  meters_t x0,
                                  meters_t x1,
                                  DisplayColor col0,
                                  DisplayColor col1) {
            const auto corner = [&] (const displacement_t& centre,
                                     const Station& st,
                                     meters_t x) {
              return deck_pt (centre, st.left, side * x, .04f * m - .01f * x);
            };
            emit_quad (dl,
                       corner (ca, a, x0),
                       corner (cb, b, x0),
                       corner (cb, b, x1),
                       corner (ca, a, x1),
                       up,
                       col0,
                       col0,
                       col1,
                       col1);
          };
          const auto gutter =
            scale_display (asphalt_track, .8f * scale_factor[one]);
          for (int side : { -1, 1 }) {
            dl.material (0.f, .62f, .22f);
            strip (side, 0.f * m, 1.42f * m, asphalt_dark, asphalt_track);
            strip (side, 1.42f * m, 2.4f * m, asphalt_track, asphalt_track);
            strip (
              side, 2.4f * m, road_hw - .42f * m, asphalt_track, asphalt_dark);
            dl.material (0.f, .48f, .08f);
            strip (side,
                   road_hw - .42f * m,
                   road_hw - .30f * m,
                   edge_stripe,
                   edge_stripe);
            dl.material (0.f, .50f, .47f);
            strip (side, road_hw - .30f * m, road_hw, asphalt_dark, gutter);
          }
          dl.material (0.f, .77f, .13f);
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

        dl.occlusion (.52f * proportion[one]);
        // Dashed reflective centerline stripes through the bore.
        dl.set_texture (nullptr);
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

        // Sample both skins of the vault from the same arch. At the
        // portal the inner rock meets the concrete without a step.
        dl.material (0.0f, 0.90f, 0.0f);
        std::vector<std::array<displacement_t, arch_segments + 1>> rings (
          stations.size ());
        const std::uint32_t seed = 0x9e3779b9U ^ (tunnel_id * 0x85ebca6bU) ^
                                   static_cast<std::uint32_t> (std::lround (
                                     meters_value (x_of (anchor_plan))));
        for (std::size_t r = 0; r < stations.size (); ++r) {
          const Station& st = stations[r];
          const bool end_ring = r == 0 || r + 1 == stations.size ();
          const scale_factor_t relief_scale =
            (end_ring ? 0.f : 1.0f) * scale_factor[one];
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
              (dado ? 0.f : .155f) *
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
          }
        }
        // Unroll a common chart around the arch and smooth only the
        // shared rock vertices. The kerb and the cast plinth keep a sharp
        // edge. Under grazing light the joints describe smaller planes.
        std::array<meters_t, arch_segments + 1> arc {};
        for (int k = 1; k <= arch_segments; ++k)
          arc[k] = arc[k - 1] + (rings[0][k] - rings[0][k - 1]).magnitude ();
        const auto lining = [&] (std::size_t r, int k, bool cast) {
          const auto& row = rings[r];
          const auto& st = stations[r];
          const auto& pt = row[k];
          const bool left = k < arch_segments / 2;
          const meters_t depth = std::min (st.along, total_len - st.along);
          const proportion_t open =
            (1.f - smoothstep (0.f, 24.f, meters_value (depth))) *
            proportion[one];
          dl.occlusion (.26f * proportion[one] + .74f * open);
          if (cast) {
            dl.normal (left ? st.left : -st.left);
            dl.uv (meters_value (st.along) / 2.4f,
                   -meters_value (y_of (pt - st.centre)) / 2.4f);
            const auto step = std::min (k, arch_segments - k);
            dl.color (step == 0 ? granite_damp : dado_concrete);
          } else {
            const auto across = displacement_value (row[k + 1] - row[k - 1]);
            const auto along = displacement_value (
              rings[std::min (r + 1, rings.size () - 1)][k] -
              rings[r == 0 ? 0 : r - 1][k]);
            dl.normal (normalized (cross (across, along)));
            const meters_t drift =
              st.along * .133f +
              .17f * m *
                rock_relief (seed, int (r), k).numerical_value_in (one);
            dl.uv (meters_value (st.along) / 6.f,
                   meters_value (arc[k] + drift) / 6.f);
            const auto wash =
              hash_unit (seed ^ std::uint32_t (r * 97 + k * 31));
            const auto stone = mix_display (
              granite_base,
              granite_pale,
              .68f * wash.numerical_value_in (one) * blend_weight[one]);
            dl.color (std::min (k, arch_segments - k) == 2 ? granite_damp
                                                           : stone);
          }
          dl.vertex (pt);
        };
        for (bool cast : { false, true }) {
          dl.set_texture (cast ? m_shuttering.get () : m_rock.get (), true);
          dl.material (0.f, cast ? .72f : .79f, cast ? .07f : .19f);
          dl.begin (render::Prim::Quads);
          for (std::size_t r = 0; r + 1 < stations.size (); ++r)
            for (int k = 0; k < arch_segments; ++k) {
              if ((k < 2 || k >= arch_segments - 2) != cast)
                continue;
              lining (r, k, cast);
              lining (r, k + 1, cast);
              lining (r + 1, k + 1, cast);
              lining (r + 1, k, cast);
            }
          dl.end ();
        }
        dl.occlusion (1.f * proportion[one]);
        dl.set_texture (nullptr);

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

        // A cut-and-cover box around the rock follows the actual roof
        // collider. Where shallow cover breaks the mountainside the
        // sloping shoulders and coping remain visible. Only this shell
        // and its headwalls need to be submitted to the shadow cascades.
        render::DrawList shell;
        shell.lit (true);
        shell.fogged (true);
        shell.material (0.f, .8f, .04f);
        const meters_t cap = crown_h + .75f * m;
        const meters_t edge = half_w + .65f * m;
        const auto top = [&] (const Station& st, meters_t x, meters_t h) {
          return st.centre + along (st.left, x) + displacement ({}, h, {});
        };
        // Bores are straight, uniformly graded chords. The box needs no
        // intermediate ribs for the lamp spacing or the blasted relief.
        const auto& start = stations.front ();
        const auto& finish = stations.back ();
        const direction_t slope_up = unit_direction (
          normalized (cross (displacement_value (finish.centre - start.centre),
                             direction_value (start.left))));
        shell.set_texture (m_rock.get (), true);
        constexpr DisplayColor ballast { .45f, .425f, .35f };
        emit_quad (shell,
                   top (start, -edge, cap),
                   top (finish, -edge, cap),
                   top (finish, edge, cap),
                   top (start, edge, cap),
                   slope_up,
                   ballast,
                   ballast,
                   ballast,
                   ballast);
        for (int side : { -1, 1 }) {
          const direction_t outside = side < 0 ? -start.left : start.left;
          const auto panel = [&] (meters_t x0,
                                  meters_t y0,
                                  meters_t x1,
                                  meters_t y1,
                                  DisplayColor lo,
                                  DisplayColor hi,
                                  const direction_t& n) {
            emit_quad (shell,
                       top (start, side * x0, y0),
                       top (finish, side * x0, y0),
                       top (finish, side * x1, y1),
                       top (start, side * x1, y1),
                       n,
                       lo,
                       lo,
                       hi,
                       hi);
          };
          shell.set_texture (m_shuttering.get (), true);
          panel (edge + .18f * m,
                 -2.6f * m,
                 edge - .12f * m,
                 cap - 1.6f * m,
                 granite_damp,
                 portal_trim,
                 outside);
          const auto bevel = unit_direction (normalized (
            direction_value (outside) + .58f * direction_value (slope_up)));
          panel (edge - .12f * m,
                 cap - 1.6f * m,
                 edge - .88f * m,
                 cap - .35f * m,
                 portal_trim,
                 granite_damp,
                 bevel);
          panel (edge - .88f * m,
                 cap - .35f * m,
                 edge,
                 cap - .35f * m,
                 granite_damp,
                 portal_trim,
                 -slope_up);
          panel (edge,
                 cap - .35f * m,
                 edge,
                 cap,
                 granite_base,
                 granite_pale,
                 outside);
        }
        // Portal headwalls, retaining walls and Swedish signs.
        render::TextList sign_text;
        const int length_m =
          static_cast<int> (std::lround (meters_value (total_len) / 5.0f) * 5);
        const std::string label =
          "BERGTUNNEL " + std::to_string (length_m) + " m";
        Bore bore;
        bore.centre = anchor_plan;
        bore.across = stations.front ().left;
        bore.reach = std::max (2200.0f * m, total_len + 1600.0f * m);

        const auto build_portal = [&] (const Station& st, bool is_start) {
          // Outward points away from the mountain, toward the open road.
          const direction_t outward = is_start ? -st.forward : st.forward;
          const direction_t side_r = unit_direction (normalized (
            cross (direction_value (outward), direction_value (world_up))));
          // Heavy monumental arched portal headwall + deep collar (4.2 m into
          // the hillside, buried 2.8 m below road level) sealing any slope.
          shell.set_texture (m_shuttering.get (), true);
          shell.material (0.0f, 0.85f, 0.05f);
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
            emit_quad (shell,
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
            emit_quad (shell,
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
            emit_quad (shell,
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
              shell,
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
          emit_oriented_box (shell,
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
          emit_oriented_box (shell,
                             front_c + along (outward, 0.06f * m) +
                               displacement ({}, outer_h - 0.14f * m, {}),
                             outward,
                             world_up,
                             side_r,
                             0.14f * m,
                             0.12f * m,
                             outer_w + 0.12f * m,
                             granite_pale);

          shell.set_texture (m_rock.get (), true);
          arch_stones (
            shell, front_c, outward, side_r, seed ^ (is_start ? 29U : 71U));
          const std::size_t mouth = is_start ? tunnel.first : tunnel.last;
          const std::size_t next = is_start ? mouth - 1 : mouth + 1;
          scale_factor_t bend {};
          if (next < road.points.size ()) {
            const auto leg =
              plan_value (road.points[next] - road.points[mouth]);
            bend =
              dot (leg, plan (direction_value (side_r))) /
              std::max (.25f, dot (leg, plan (direction_value (outward)))) *
              scale_factor[one];
          }
          for (int side : { -1, 1 }) {
            const direction_t away = side > 0 ? side_r : -side_r;
            const auto base = front_c + along (away, half_w + .72f * m) -
                              along (outward, .12f * m);
            shell.set_texture (m_shuttering.get (), true);
            wing (shell, base, outward, away, world_up, side, bend);
            shell.set_texture (nullptr);
            hazard_board (shell,
                          front_c + along (outward, .289f * m) +
                            along (away, half_w + .28f * m) +
                            along (world_up, 1.31f * m),
                          outward,
                          away,
                          world_up);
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
            displacement ({}, crown_h + 1.28f * m, {});
          emit_oriented_box (shell,
                             sign_c,
                             outward,
                             world_up,
                             side_r,
                             0.07f * m,
                             0.44f * m,
                             sign_hw + 0.08f * m,
                             sign_border);
          emit_oriented_box (shell,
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
            front_c + along (outward, .34f * m) +
            displacement ({}, crown_h + .28f * m, {});
          emit_oriented_box (shell,
                             beacon_c,
                             outward,
                             world_up,
                             side_r,
                             .14f * m,
                             .142f * m,
                             .47f * m,
                             lamp_hood);
          const auto lens = beacon_c + along (outward, .15f * m);
          shell.lit (false);
          emit_oriented_box (shell,
                             lens,
                             outward,
                             world_up,
                             side_r,
                             .03f * m,
                             .067f * m,
                             .36f * m,
                             sodium_bulb);
          shell.lit (true);
          bore.lamps.push_back ({ anchor + quantity_cast<isq::position_vector> (
                                             lens + along (outward, .09f * m)),
                                  true });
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

        shell.batch_static_materials ();
        bore.shell = renderer.create_mesh (shell);
        dl.batch_static_materials ();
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
                            const position_t& camera,
                            bool shadow) const {
    if (m_tunnels.empty ())
      return;
    const plan_position_t cam_p = plan (camera);
    for (const Bore& bore : m_tunnels) {
      if (!bore.mesh || !bore.shell)
        continue;
      const plan_position_t nearest =
        terrain::nearest_image (bore.centre, cam_p, m_period);
      if (hypot (nearest - cam_p) > bore.reach)
        continue;
      const Mat4 model = Mat4::translation (Vec3 (
        meters_value (x_of (nearest)), 0.0f, meters_value (z_of (nearest))));
      renderer.draw_mesh (*bore.shell, model);
      if (shadow)
        continue;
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
        const meters_t dist = (p - camera).magnitude ();
        if (dist > 140.0f * m)
          continue;
        const scale_factor_t fade =
          (1.f - smoothstep (108.f, 140.f, meters_value (dist))) *
          scale_factor[one];
        lights.add (render::LocalLight {
          .source = p,
          .axis = lamp.portal ? down : bore.across,
          .reach = (lamp.portal ? 12.f : 18.f) * m,
          .color = { 1.f, .63f, .28f },
          .shape = lamp.portal ? render::LocalLight::Shape::pendant
                               : render::LocalLight::Shape::tunnel,
          .intensity = (lamp.portal ? 5.f : 14.f) * fade,
          .lens = false,
        });
      }
    }
  }
}
