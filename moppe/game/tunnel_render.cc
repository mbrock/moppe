#include <moppe/game/tunnel_render.hh>

#include <moppe/correct_math.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/tunnel_fittings.hh>
#include <moppe/game/tunnel_masonry.hh>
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
    using mesh_primitives::world_up;

    constexpr DisplayColor asphalt_dark { .255f, .255f, .25f };
    constexpr DisplayColor asphalt_track { .215f, .217f, .22f };
    constexpr DisplayColor curb_concrete { .48f, .46f, .42f };
    constexpr DisplayColor dado_concrete { .61f, .60f, .56f };
    constexpr DisplayColor road_stripe { .90f, .89f, .85f };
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

    constexpr int arch_segments = TunnelProfile::segments;

    // One sample of the drilled vault, shared by the lining and the
    // bolts pinned into it.
    struct RockSample {
      displacement_t at {};
      scale_factor_t lift {};
      proportion_t seep {};
    };
    using RockRing = std::array<RockSample, arch_segments + 1>;

    meters_t station_depth (std::span<const TunnelStation> stations,
                            std::size_t row) {
      const auto length = stations.back ().along;
      return std::min (stations[row].along, length - stations[row].along);
    }

    std::vector<RockRing> rock_rings (const TunnelProfile& profile,
                                      std::span<const TunnelStation> stations,
                                      std::uint32_t seed) {
      std::vector<RockRing> rings (stations.size ());
      for (std::size_t r = 0; r < stations.size (); ++r) {
        const auto& st = stations[r];
        const auto exposure =
          smoothstep (3.4f, 6.f, meters_value (station_depth (stations, r)));
        for (int k = 0; k <= arch_segments; ++k) {
          auto [x, y] = profile.point (k);
          const int level = std::min (k, arch_segments - k);
          const auto rise_dir = y - profile.spring;
          const auto radius = hypot (plan_displacement (x, rise_dir));
          const auto dx = scalar_value (x / radius);
          const auto dy = scalar_value (rise_dir / radius);
          auto& sample = rings[r][k];
          // Successive drill cuts break out along oblique joint sets.
          // Couple broad splits across stations, leave the plinth straight.
          const int i = int (r);
          const auto bedding = [&] (int column) {
            return rock_relief (seed, (i + column / 4) / 3, column / 3);
          };
          const scale_factor_t chip = rock_relief (seed + 97U, i, k);
          const auto damp =
            hash_unit (seed ^ (std::uint32_t ((i + k / 5) / 2) * 51749U));
          sample.seep = smoothstep (.52f, .97f, damp.numerical_value_in (one)) *
                        proportion[one];
          // Keep the broad bedding planes, but let them roll over a
          // shoulder instead of stepping a whole drill width at a time.
          const scale_factor_t shoulder = bedding (k + 1) + bedding (k - 1);
          sample.lift = .42f * bedding (k) + .2f * shoulder + .18f * chip;
          const auto relief =
            level <= 2
              ? meters_t {}
              : exposure *
                  (.064f + .225f * sample.lift.numerical_value_in (one)) * m;
          if (level == 0)
            y -= .25f * m;
          sample.at = st.centre + along (st.left, x + dx * relief) +
                      displacement ({}, y + dy * relief, {});
        }
      }
      return rings;
    }

    direction_t
    rock_normal (const std::vector<RockRing>& rings, std::size_t r, int k) {
      const auto last = rings.size () - 1;
      const auto& row = rings[r];
      const auto across = displacement_value (
        row[std::min (arch_segments, k + 1)].at - row[std::max (0, k - 1)].at);
      const auto run = displacement_value (rings[std::min (r + 1, last)][k].at -
                                           rings[r ? r - 1 : r][k].at);
      return unit_direction (normalized (cross (across, run)));
    }
  }

  // Approximate solid angle of the portal as seen from each station.
  // Fades continuously into the dark, including across adjacent strips.
  proportion_t TunnelProfile::portal_light (meters_t depth) {
    const auto d = scalar_value (depth / (6.2f * m));
    return (.93f / (1.f + d * d)) * proportion[one];
  }

  std::pair<meters_t, meters_t> TunnelProfile::point (int i) const {
    // Four wall steps either side of the parabolic crown.
    constexpr int steps = 4;
    const int level = std::min (i, segments - i);
    if (level <= steps)
      return { i <= steps ? -half_width : half_width,
               footing + (spring - footing) * (float (level) / steps) };
    const scale_factor_t x =
      (2.f * (i - steps) / (segments - 2 * steps) - 1.f) * scale_factor[one];
    const auto offset = x.numerical_value_in (one);
    return { half_width * offset, spring + rise * (1.f - offset * offset) };
  }

  void TunnelProfile::build_lining (render::DrawList& dl,
                                    std::span<const TunnelStation> stations,
                                    const render::Texture* shuttering,
                                    const render::Texture* rock,
                                    std::uint32_t seed) const {
    if (stations.size () < 2)
      return;
    const auto depth = [&] (std::size_t row) {
      return station_depth (stations, row);
    };
    // A continuous strip follows the surveyed grade. The first and last
    // few rings are cast against the portal and end on an actual joint.
    // No coincident rock behind the concrete, even on a steep descent.
    const std::size_t last = stations.size () - 1;
    const auto collar = [&] (std::size_t row) {
      return depth (row) < 3.3f * m;
    };
    std::array<meters_t, segments + 1> arc {};
    for (int k = 1; k <= segments; ++k) {
      const auto [x0, y0] = point (k - 1);
      const auto [x1, y1] = point (k);
      arc[k] = arc[k - 1] + hypot (plan_displacement (x1 - x0, y1 - y0));
    }
    const auto rings = rock_rings (*this, stations, seed);

    dl.push ();
    dl.state ().enclosed = true;
    const auto vertex = [&] (std::size_t r, int k, bool cast) {
      const auto& st = stations[r];
      const auto& v = rings[r][k];
      const int level = std::min (k, segments - k);
      dl.normal (rock_normal (rings, r, k));
      dl.occlusion (portal_light (depth (r)));
      const auto wash = v.seep.numerical_value_in (one);
      if (cast) {
        const auto colour = level == 0   ? granite_damp
                            : level <= 2 ? dado_concrete
                                         : portal_concrete;
        const auto staining = (1.f - (.13f * wash)) * scale_factor[one];
        dl.material (0.f, .77f, .055f + .09f * wash);
        dl.uv (meters_value (st.along) / 2.4f, -meters_value (arc[k]) / 2.4f);
        dl.color (scale_display (colour, staining));
      } else {
        const auto lift = v.lift.numerical_value_in (one);
        const auto variation =
          (.49f - .42f * lift - .25f * wash) * blend_weight[one];
        const auto tint = mix_display (granite_base, granite_pale, variation);
        const auto drift = st.along * .107f + .18f * m * lift;
        constexpr meters_t fracture_period = 5.2f * m;
        dl.material (0.f, .84f - .26f * wash, .06f + .42f * wash);
        dl.uv (scalar_value ((st.along + .13f * m * lift) / fracture_period),
               scalar_value ((arc[k] + drift) / fracture_period));
        dl.color (level == 2 ? granite_damp
                             : mix_display (tint,
                                            granite_damp,
                                            .38f * wash * blend_weight[one]));
      }
      dl.vertex (v.at);
    };
    for (bool cast : { false, true }) {
      dl.set_texture (cast ? shuttering : rock, true);
      dl.begin (render::Prim::Quads);
      for (std::size_t r = 0; r < last; ++r) {
        const bool concrete = collar (r) || collar (r + 1);
        for (int k = 0; k < segments; ++k) {
          if ((concrete || k < 2 || k >= segments - 2) != cast)
            continue;
          vertex (r, k, cast);
          vertex (r, k + 1, cast);
          vertex (r + 1, k + 1, cast);
          vertex (r + 1, k, cast);
        }
      }
      dl.end ();
    }

    // Stagger the bearing plates on the same drilled faces. Leave the
    // cast collars free of bolts.
    constexpr DisplayColor rust { .27f, .215f, .175f };
    constexpr DisplayColor galvanised { .5f, .51f, .5f };
    constexpr DisplayColor nut { .16f, .15f, .14f };
    dl.set_texture (nullptr);
    dl.material (.55f, .58f, .04f);
    for (std::size_t r = 1; r + 1 < stations.size (); r += 2) {
      if (depth (r) < 6.5f * m)
        continue;
      dl.occlusion (portal_light (depth (r)));
      const auto& st = stations[r];
      const int row = int (r / 2);
      for (int k = 3 + 2 * (row % 2); k <= segments - 3; k += 4) {
        const auto key = seed ^ (std::uint32_t (r) * 2654435761U) ^
                         (std::uint32_t (k) * 40503U);
        const auto roll = hash_unit (key).numerical_value_in (one);
        if (roll < .12f)
          continue;
        const auto n = rock_normal (rings, r, k);
        const auto& nv = direction_value (n);
        const auto& f = direction_value (st.forward);
        const auto t = unit_direction (normalized (f - nv * dot (f, nv)));
        const auto w = unit_direction (cross (nv, direction_value (t)));
        const auto at = rings[r][k].at;
        const auto plate = roll < .34f ? rust : galvanised;
        // Only the face of the 8 mm plate shows.
        const auto corner = [&] (int a, int b) {
          return at + along (n, .008f * m) + along (t, a * .075f * m) +
                 along (w, b * .075f * m);
        };
        emit_quad (dl,
                   corner (-1, -1),
                   corner (1, -1),
                   corner (1, 1),
                   corner (-1, 1),
                   n,
                   plate,
                   plate,
                   plate,
                   plate);
        emit_oriented_box (dl,
                           at + along (n, .04f * m),
                           n,
                           t,
                           w,
                           .028f * m,
                           .021f * m,
                           .021f * m,
                           nut);
      }
    }
    dl.pop ();
  }

  // The railway portal cuts a round hole past the end of the last
  // track panel. Carry the shoulders all the way through that cut.
  // The crown sits at the underside of the sleepers, between two
  // channels and raised walks. Share every edge as the grade changes.
  void TunnelProfile::build_track_bed (render::DrawList& dl,
                                       std::span<const TunnelStation> stations,
                                       const render::Texture* ballast,
                                       const render::Texture* shuttering) {
    if (stations.size () < 2)
      return;
    constexpr DisplayColor stones { .43f, .405f, .375f };
    constexpr DisplayColor walk { .56f, .55f, .515f };
    constexpr DisplayColor drain { .19f, .18f, .16f };
    constexpr DisplayColor faded { .81f, .75f, .57f };
    const auto length = stations.back ().along;
    const auto place = [] (const TunnelStation& at, meters_t x, meters_t y) {
      return at.centre + along (at.left, x) + displacement ({}, y, {});
    };
    dl.push ();
    dl.state ().enclosed = true;
    for (bool paving : { false, true }) {
      dl.set_texture (paving ? shuttering : ballast, true);
      dl.material (0.f, paving ? .82f : .91f, .045f);
      dl.begin (render::Prim::Quads);
      const auto between = [&] (const TunnelStation& a,
                                const TunnelStation& b,
                                bool outside) {
        const auto strip = [&] (int side,
                                meters_t x0,
                                meters_t y0,
                                meters_t x1,
                                meters_t y1,
                                DisplayColor c0,
                                DisplayColor c1) {
          const auto across = displacement_value (place (a, side * x1, y1) -
                                                  place (a, side * x0, y0));
          const auto run = displacement_value (b.centre - a.centre);
          const auto normal = normalized (cross (run, across));
          dl.normal (side > 0 ? normal : -normal);
          const auto put = [&] (const TunnelStation& at, bool end) {
            const auto x = end ? x1 : x0;
            const auto y = end ? y1 : y0;
            const auto depth = std::min (at.along, length - at.along);
            dl.occlusion (
              TunnelProfile::portal_light (std::max (depth, 0.f * m)));
            dl.color (end ? c1 : c0);
            const auto tile = paving ? 2.4f : 1.65f;
            dl.uv (meters_value (at.along) / tile,
                   meters_value (side * (x - y)) / tile);
            dl.vertex (place (at, side * x, y));
          };
          put (a, side < 0);
          put (b, side < 0);
          put (b, side > 0);
          put (a, side > 0);
        };
        for (int side : { -1, 1 }) {
          if (!paving) {
            strip (side, {}, -.286f * m, 1.44f * m, -.286f * m, stones, stones);
            strip (
              side, 1.44f * m, -.286f * m, 1.91f * m, -.45f * m, stones, drain);
            if (outside)
              strip (side,
                     1.91f * m,
                     -.45f * m,
                     4.55f * m,
                     -.66f * m,
                     stones,
                     granite_damp);
          } else {
            strip (
              side, 1.91f * m, -.45f * m, 2.08f * m, -.45f * m, drain, drain);
            strip (side,
                   2.08f * m,
                   -.45f * m,
                   2.08f * m,
                   .055f * m,
                   granite_damp,
                   walk);
            strip (side,
                   2.08f * m,
                   .055f * m,
                   2.125f * m,
                   .10f * m,
                   walk,
                   granite_pale);
            strip (
              side, 2.125f * m, .10f * m, 2.21f * m, .10f * m, faded, faded);
            strip (side, 2.21f * m, .10f * m, 2.86f * m, .10f * m, walk, walk);
            strip (side,
                   2.86f * m,
                   .10f * m,
                   3.78f * m,
                   .10f * m,
                   walk,
                   granite_damp);
          }
        }
      };
      for (std::size_t i = 1; i < stations.size (); ++i)
        between (stations[i - 1], stations[i], false);
      if (!paving) {
        for (const bool start : { true, false }) {
          const auto& at = start ? stations.front () : stations.back ();
          const auto& next =
            start ? stations[1] : stations[stations.size () - 2];
          const auto run = at.centre - next.centre;
          const auto direction = direction_of (run);
          TunnelStation apron = at;
          apron.centre += along (direction, 6.4f * m);
          apron.along += (start ? -6.4f : 6.4f) * m;
          between (start ? apron : at, start ? at : apron, true);
        }
      }
      dl.end ();
    }
    // Close the vertical risers into the ballast. The apron sits below
    // the walk, so its horizontal triangles cannot seal the end faces.
    dl.occlusion (portal_light ({}));
    for (const bool start : { true, false }) {
      const auto& at = start ? stations.front () : stations.back ();
      for (int side : { -1, 1 }) {
        const auto inner = side * 2.08f * m;
        const auto outer = side * 3.78f * m;
        emit_quad (dl,
                   place (at, inner, -.74f * m),
                   place (at, outer, -.74f * m),
                   place (at, outer, .10f * m),
                   place (at, inner, .10f * m),
                   start ? -at.forward : at.forward,
                   drain,
                   drain,
                   walk,
                   walk);
        emit_quad (dl,
                   place (at, side * 1.91f * m, -.61f * m),
                   place (at, inner, -.61f * m),
                   place (at, inner, -.45f * m),
                   place (at, side * 1.91f * m, -.45f * m),
                   start ? -at.forward : at.forward,
                   drain,
                   drain,
                   drain,
                   drain);
      }
    }
    dl.pop ();
  }

  namespace {
    // Clockwise corners as seen from outside. Derive the normal from
    // the actual cut, including the taper of a radial joint.
    using StoneFace = std::array<displacement_t, 4>;
    void stone_edge (render::DrawList& dl,
                     const StoneFace& lower,
                     const StoneFace& upper,
                     int k,
                     DisplayColor low,
                     DisplayColor high) {
      const int next = (k + 1) % 4;
      const direction_t n = unit_direction (
        normalized (cross (displacement_value (upper[k] - lower[k]),
                           displacement_value (lower[next] - lower[k]))));
      emit_quad (dl,
                 lower[k],
                 lower[next],
                 upper[next],
                 upper[k],
                 n,
                 low,
                 low,
                 high,
                 high);
    }

    // Align every joint with a sample of the vault that cuts the hillside.
    void arch_stones (render::DrawList& dl,
                      const TunnelProfile& section,
                      const displacement_t& front,
                      direction_t outward,
                      direction_t side,
                      std::uint32_t seed) {
      const auto profile = [&] (int i) {
        return section.point (std::clamp (i, 0, arch_segments));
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
        // All four returns start on shared arrises. Only the dressed
        // face pulls away from its neighbours, leaving a shallow V joint.
        constexpr meters_t width = .59f * m;
        constexpr meters_t bevel = .034f * m;
        const meters_t face = (.19f + .024f * ray.numerical_value_in (one)) * m;
        const auto ring = [&] (meters_t z, meters_t cut) {
          const auto a = pt (i, cut, z);
          const auto b = pt (i + 1, cut, z);
          const auto c = pt (i + 1, width - cut, z);
          const auto d = pt (i, width - cut, z);
          const displacement_t inner = along (direction_of (b - a), cut * .52f);
          const displacement_t outer = along (direction_of (c - d), cut * .52f);
          return std::array { a + inner, b - inner, c - outer, d + outer };
        };
        const auto bed = ring ({}, {});
        const auto joint = ring (.145f * m, {});
        const auto top = ring (face, bevel);
        dl.material (0.f, .78f, .06f);
        dl.occlusion (.68f * proportion[one]);
        stone_edge (dl, bed, joint, 0, portal_trim, granite_base);
        stone_edge (dl, bed, joint, 2, granite_damp, granite_base);
        if (i == 0 || i == arch_segments - 1)
          stone_edge (
            dl, bed, joint, i == 0 ? 3 : 1, granite_damp, granite_base);
        for (int k = 0; k < 4; ++k) {
          dl.occlusion ((k % 2 ? .66f : .92f) * proportion[one]);
          stone_edge (
            dl, joint, top, k, k % 2 ? granite_damp : granite_base, ashlar);
        }
        dl.occlusion (1.f * proportion[one]);
        dl.material (0.f, .68f, .09f);
        const auto stone =
          i == 0 || i == arch_segments - 1 ? granite_base : ashlar;
        emit_quad (dl,
                   top[0],
                   top[1],
                   top[2],
                   top[3],
                   outward,
                   stone,
                   stone,
                   stone,
                   stone);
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
               scale_factor_t bend,
               const render::Texture* rock,
               std::uint32_t seed) {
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
        const direction_t slope =
          direction_of (along (up, reach) + along (out, top0 - top1));
        emit_quad (dl, d, c, g, h, slope, high, high, high, high);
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

      // Stagger two courses of splash stone along the actual splay.
      // The bottom course stays dark and wet up to the road shoulder.
      dl.push ();
      dl.set_texture (rock, true);
      const meters_t length = run.magnitude ();
      const direction_t axis = direction_of (run);
      const int bays =
        std::max (2, int (std::round (scalar_value (length / (1.15f * m)))));
      const meters_t pitch = length / bays;
      for (int row : { 0, 1 }) {
        const meters_t bottom = (row ? .32f : -.34f) * m;
        const meters_t top = (row ? .76f : .32f) * m;
        dl.material (0.f, row ? .71f : .51f, row ? .1f : .34f);
        for (int j = 0; j < bays + row; ++j) {
          const meters_t start =
            std::max (meters_t {}, (j - .5f * row) * pitch);
          const meters_t stop = std::min (length, (j + 1 - .5f * row) * pitch);
          const proportion_t grain = hash_unit (seed ^ (j + 31 * row) * 397U);
          const auto colour =
            mix_display (row ? granite_base : granite_damp,
                         row ? granite_pale : granite_base,
                         grain.numerical_value_in (one) * blend_weight[one]);
          const auto corners = [&] (meters_t cut, meters_t proud) {
            const auto a =
              base + along (axis, start + cut) - along (normal, proud);
            const auto b =
              base + along (axis, stop - cut) - along (normal, proud);
            const auto low = along (up, bottom + cut);
            const auto high = along (up, top - cut);
            StoneFace face { a + low, b + low, b + high, a + high };
            if (side < 0)
              std::reverse (face.begin (), face.end ());
            return face;
          };
          const auto bed = corners ({}, {});
          const auto face = corners (
            .018f * m, (.034f + .022f * grain.numerical_value_in (one)) * m);
          dl.occlusion (.64f * proportion[one]);
          for (int k = 0; k < 4; ++k)
            stone_edge (dl, bed, face, k, granite_damp, colour);
          dl.occlusion ((row ? .92f : .74f) * proportion[one]);
          emit_quad (dl,
                     face[0],
                     face[1],
                     face[2],
                     face[3],
                     -normal,
                     colour,
                     colour,
                     colour,
                     colour);
        }
      }
      dl.pop ();
    }

    void hazard_board (render::DrawList& dl,
                       const displacement_t& at,
                       direction_t out,
                       direction_t away,
                       direction_t up) {
      // A folded zinc tray seats against the jamb. Cut the reflective
      // sheet into adjoining bands rather than floating paint over black.
      dl.push ();
      dl.material (.65f, .46f, .04f);
      emit_oriented_box (
        dl, at, out, up, away, .105f * m, 1.02f * m, .185f * m, granite_base);
      const auto edge = at + along (out, .108f * m);
      const auto band = [&] (int line, meters_t x) {
        const auto h = line == 0   ? -.995f * m
                       : line == 9 ? .995f * m
                                   : (line - 4.5f) * .232f * m + .8f * x;
        return edge + along (away, x) + along (up, h);
      };
      for (int i = 0; i < 9; ++i) {
        const auto colour = i % 2 ? chevron_yellow : chevron_black;
        dl.material (0.f, i % 2 ? .34f : .57f, i % 2 ? .38f : .12f);
        emit_quad (dl,
                   band (i, -.17f * m),
                   band (i, .17f * m),
                   band (i + 1, .17f * m),
                   band (i + 1, -.17f * m),
                   out,
                   colour,
                   colour,
                   colour,
                   colour);
      }
      dl.pop ();
    }

    // How the headwall was poured, and how it has weathered since. Each
    // mark lies a few millimetres proud of the board-formed face and
    // shares its texture projection, so its edges read as joints, cone
    // plugs and runoff, never as separate panels.
    struct Headwall {
      const TunnelProfile& profile;
      displacement_t front;
      direction_t out;
      direction_t side;
      meters_t outer_w;
      meters_t outer_h;

      // Half the clear opening at a height, arch voussoirs included.
      meters_t opening (meters_t y) const {
        constexpr meters_t band = .62f * m;
        const auto crown = profile.spring + profile.rise;
        if (y >= crown + band)
          return {};
        if (y <= profile.spring)
          return profile.half_width + band;
        const auto t = std::clamp (
          scalar_value ((y - profile.spring) / (profile.rise + band)),
          0.f,
          1.f);
        return (profile.half_width + band) * std::sqrt (1.f - t);
      }

      displacement_t at (meters_t x, meters_t y, meters_t proud) const {
        return front + along (side, x) + along (world_up, y) +
               along (out, proud);
      }

      void patch (render::DrawList& dl,
                  meters_t x0,
                  meters_t x1,
                  meters_t y0,
                  meters_t y1,
                  meters_t proud,
                  DisplayColor low,
                  DisplayColor high) const {
        emit_quad (dl,
                   at (x0, y0, proud),
                   at (x1, y0, proud),
                   at (x1, y1, proud),
                   at (x0, y1, proud),
                   out,
                   low,
                   low,
                   high,
                   high);
      }

      // A horizontal mark split around the opening.
      void course (render::DrawList& dl,
                   meters_t y,
                   meters_t h,
                   meters_t proud,
                   DisplayColor c) const {
        const auto gap = std::max (opening (y - h), opening (y + h));
        if (gap <= meters_t {}) {
          patch (dl, -outer_w, outer_w, y - h, y + h, proud, c, c);
          return;
        }
        for (int s : { -1, 1 }) {
          const auto a = s * gap;
          const auto b = s * outer_w;
          patch (
            dl, std::min (a, b), std::max (a, b), y - h, y + h, proud, c, c);
        }
      }

      void build (render::DrawList& dl, std::uint32_t seed) const {
        const auto joint =
          scale_display (portal_concrete, .58f * scale_factor[one]);
        const auto plug =
          scale_display (portal_concrete, .47f * scale_factor[one]);
        // Lifts of 2.4 m with a rebate at each cold joint, and two
        // full-height contraction joints clear of the voussoirs.
        for (meters_t y = 2.4f * m; y < outer_h - .5f * m; y += 2.4f * m)
          course (dl, y, .014f * m, .003f * m, joint);
        for (int s : { -1, 1 }) {
          const auto x = s * (profile.half_width + 1.62f * m);
          patch (dl,
                 x - .012f * m,
                 x + .012f * m,
                 -.3f * m,
                 outer_h - .3f * m,
                 .003f * m,
                 joint,
                 joint);
        }
        // Form-tie cones on the 0.9 by 0.6 m grid of the panels.
        for (meters_t y = .45f * m; y < outer_h - .35f * m; y += .6f * m)
          for (meters_t x = -outer_w + .45f * m; x < outer_w - .3f * m;
               x += .9f * m) {
            if (abs (x) < opening (y) + .2f * m)
              continue;
            if (abs (abs (x) - profile.half_width - 1.62f * m) < .2f * m)
              continue;
            patch (dl,
                   x - .022f * m,
                   x + .022f * m,
                   y - .022f * m,
                   y + .022f * m,
                   .004f * m,
                   plug,
                   plug);
          }
        // Runoff from under the drip, darkest at the top, ending where
        // the voussoirs throw it off. The lower end matches the face.
        const auto top = outer_h - .27f * m;
        int i = 0;
        for (meters_t x = -outer_w + .18f * m; x < outer_w - .2f * m;
             x += .42f * m, ++i) {
          const auto a = hash_unit (seed ^ (std::uint32_t (i) * 2246822519U))
                           .numerical_value_in (one);
          const auto b = hash_unit (seed ^ (std::uint32_t (i) * 3266489917U))
                           .numerical_value_in (one);
          if (a < .3f)
            continue;
          const auto cx = x + (b - .5f) * .3f * m;
          const auto half = (.035f + .11f * b * b) * m;
          auto bottom = top - (.6f + 3.6f * a * a * a) * m;
          while (bottom < top - .3f * m && abs (cx) - half < opening (bottom))
            bottom += .1f * m;
          if (bottom >= top - .3f * m)
            continue;
          const auto stain = scale_display (
            portal_concrete, (.63f + .2f * b) * scale_factor[one]);
          patch (dl,
                 cx - half,
                 cx + half,
                 bottom,
                 top,
                 .002f * m,
                 portal_concrete,
                 stain);
        }
        // Scuppers drain the parapet at both ends, with long algae
        // tracks down to the footing.
        for (int s : { -1, 1 })
          patch (dl,
                 s * (outer_w - .55f * m) - .16f * m,
                 s * (outer_w - .55f * m) + .16f * m,
                 .25f * m,
                 outer_h - .45f * m,
                 .0025f * m,
                 portal_concrete,
                 DisplayColor (.29f, .31f, .27f));
        dl.set_texture (nullptr);
        dl.material (.5f, .5f, .05f);
        for (int s : { -1, 1 })
          emit_oriented_box (
            dl,
            at (s * (outer_w - .55f * m), outer_h - .38f * m, .2f * m),
            out,
            world_up,
            side,
            .2f * m,
            .05f * m,
            .08f * m,
            DisplayColor (.36f, .37f, .37f));
      }

      // A galvanised guard on the coping, returned back over the collar.
      void
      parapet (render::DrawList& dl, meters_t coping, meters_t collar) const {
        constexpr DisplayColor zinc { .52f, .54f, .54f };
        dl.set_texture (nullptr);
        dl.material (.62f, .46f, .04f);
        const auto span = outer_w + .14f * m;
        const auto setback = .1f * m;
        const auto post = [&] (meters_t x, meters_t z) {
          emit_oriented_box (dl,
                             at (x, coping + .55f * m, z),
                             out,
                             world_up,
                             side,
                             .03f * m,
                             .55f * m,
                             .03f * m,
                             zinc);
          emit_oriented_box (dl,
                             at (x, coping + .006f * m, z),
                             out,
                             world_up,
                             side,
                             .07f * m,
                             .006f * m,
                             .07f * m,
                             zinc);
        };
        const int bays =
          std::max (2, int (std::ceil (meters_value (span) / .8f)));
        for (int b = 0; b <= bays; ++b)
          post (-span + 2 * span * (float (b) / bays), setback);
        for (int s : { -1, 1 })
          for (meters_t z = setback - 1.5f * m; z > -collar; z -= 1.5f * m)
            post (s * span, z);
        for (const auto [h, r] : { std::pair { 1.1f * m, .03f * m },
                                   std::pair { .58f * m, .02f * m },
                                   std::pair { .12f * m, .01f * m } }) {
          const auto plate = r <= .01f * m;
          emit_oriented_box (dl,
                             at ({}, coping + h, setback),
                             out,
                             world_up,
                             side,
                             plate ? .006f * m : r,
                             plate ? .07f * m : r,
                             span,
                             zinc);
          for (int s : { -1, 1 })
            emit_oriented_box (
              dl,
              at (s * span, coping + h, (setback - collar) * .5f),
              side,
              world_up,
              out,
              plate ? .006f * m : r,
              plate ? .07f * m : r,
              (setback + collar) * .5f,
              zinc);
        }
      }
    };

    // The closure signal and raised boom on the driver's side of an
    // approach: red over amber on a backboard, both dark while open.
    void closure_post (render::DrawList& dl,
                       const displacement_t& base,
                       direction_t out,
                       direction_t right) {
      constexpr DisplayColor mast { .48f, .5f, .5f };
      constexpr DisplayColor housing { .82f, .8f, .74f };
      constexpr DisplayColor boom_red { .62f, .07f, .05f };
      constexpr DisplayColor boom_white { .86f, .86f, .83f };
      const auto put = [&] (meters_t x, meters_t y, meters_t z) {
        return base + along (right, x) + along (world_up, y) + along (out, z);
      };
      const auto box = [&] (displacement_t c,
                            meters_t hx,
                            meters_t hy,
                            meters_t hz,
                            DisplayColor colour) {
        emit_oriented_box (dl, c, out, world_up, right, hz, hy, hx, colour);
      };
      dl.set_texture (nullptr);
      dl.material (.55f, .5f, .05f);
      box (put ({}, .02f * m, {}), .26f * m, .3f * m, .26f * m, portal_trim);
      box (put ({}, 1.85f * m, {}), .055f * m, 1.55f * m, .055f * m, mast);
      dl.material (0.f, .55f, .2f);
      box (put ({}, 3.4f * m, .07f * m),
           .28f * m,
           .55f * m,
           .02f * m,
           chevron_black);
      box (put ({}, 3.4f * m, .085f * m),
           .25f * m,
           .52f * m,
           .012f * m,
           chevron_yellow);
      box (put ({}, 3.4f * m, .11f * m),
           .17f * m,
           .4f * m,
           .04f * m,
           chevron_black);
      for (const auto [y, lens] :
           { std::pair { 3.62f * m, DisplayColor (.24f, .035f, .03f) },
             std::pair { 3.2f * m, DisplayColor (.26f, .16f, .03f) } }) {
        box (put ({}, y, .16f * m), .11f * m, .11f * m, .012f * m, lens);
        box (put ({}, y + .125f * m, .22f * m),
             .13f * m,
             .012f * m,
             .07f * m,
             chevron_black);
      }
      // Drive cabinet beside the mast, boom pivoted up beside it.
      dl.material (.1f, .6f, .1f);
      box (put (-.42f * m, .55f * m, -.05f * m),
           .17f * m,
           .5f * m,
           .2f * m,
           housing);
      box (put (-.42f * m, 1.0f * m, .19f * m),
           .07f * m,
           .07f * m,
           .07f * m,
           portal_trim);
      dl.material (0.f, .5f, .15f);
      for (int i = 0; i < 9; ++i)
        box (put (-.42f * m, (1.29f + .5f * i) * m, .19f * m),
             .045f * m,
             .25f * m,
             .035f * m,
             i % 2 ? boom_white : boom_red);
    }
  }

  displacement_t TunnelProfile::build_portal (render::DrawList& shell,
                                              displacement_t front_c,
                                              direction_t outward,
                                              const render::Texture* shuttering,
                                              const render::Texture* rock,
                                              std::uint32_t seed,
                                              scale_factor_t bend,
                                              bool hazard_boards) const {
    const auto world_up = unit_direction (Vec3 (0, 1, 0));
    const auto side_r = unit_direction (normalized (
      cross (direction_value (outward), direction_value (world_up))));
    const meters_t crown_h = spring + rise;
    // Heavy monumental arched portal headwall + deep collar (4.2 m into
    // the hillside, buried 2.8 m below road level) sealing any slope.
    shell.set_texture (shuttering, true);
    shell.material (0.0f, 0.85f, 0.05f);
    const meters_t collar_depth = 4.2f * m;
    const meters_t outer_w = half_width + 3.0f * m;
    const meters_t outer_h = crown_h + 2.35f * m;
    const meters_t footing_y = -2.8f * m;
    const displacement_t back_c = front_c - along (outward, collar_depth);

    // Surround face bridging the inner arch profile to the massive
    // concrete outer headwall rectangle (both front & back faces +
    // soffit).
    for (int k = 0; k < arch_segments; ++k) {
      auto [ix0, iy0] = point (k);
      auto [ix1, iy1] = point (k + 1);
      if (k == 0)
        iy0 = footing_y;
      if (k + 1 == arch_segments)
        iy1 = footing_y;
      const auto outer_pt = [&] (meters_t ix, meters_t iy) {
        if (iy < spring * 0.92f)
          return std::pair { ix < 0.0f * m ? -outer_w : outer_w,
                             std::max (footing_y, iy) };
        const scale_factor_t u =
          std::clamp ((ix / half_width).numerical_value_in (one), -1.0f, 1.0f) *
          scale_factor[one];
        return std::pair { u.numerical_value_in (one) * outer_w, outer_h };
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
      const DisplayColor face_col = portal_concrete;
      // Front spandrel
      emit_quad (shell,
                 fi0,
                 fi1,
                 fo1,
                 fo0,
                 outward,
                 face_col,
                 face_col,
                 face_col,
                 face_col);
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
    }
    // Carry the collar's smooth normals and arc-length mapping out to
    // the lip. Both ends use the same clearance section as the bore.
    const std::array throat {
      TunnelStation { front_c, -outward, side_r, {} },
      TunnelStation { front_c - along (outward, lip), -outward, side_r, lip }
    };
    build_lining (shell, throat, shuttering, rock, seed);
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
    const Headwall headwall {
      *this, front_c, outward, side_r, outer_w, outer_h
    };
    headwall.build (shell, seed);
    headwall.parapet (shell, outer_h + .52f * m, collar_depth);
    shell.material (0.0f, 0.85f, 0.05f);

    shell.set_texture (rock, true);
    arch_stones (shell, *this, front_c, outward, side_r, seed);
    for (int side : { -1, 1 }) {
      const direction_t away = side > 0 ? side_r : -side_r;
      const auto base = front_c + along (away, half_width + .72f * m) -
                        along (outward, .12f * m);
      shell.set_texture (shuttering, true);
      shell.material (0.f, .82f, .07f);
      wing (shell,
            base,
            outward,
            away,
            world_up,
            side,
            bend,
            rock,
            seed ^ (side > 0 ? 127U : 281U));
      shell.set_texture (nullptr);
      if (hazard_boards)
        hazard_board (shell,
                      front_c + along (outward, .289f * m) +
                        along (away, half_width + .28f * m) +
                        along (world_up, 1.31f * m),
                      outward,
                      away,
                      world_up);
    }

    // Portal clearance beacon lamp mounted right beneath the brow.
    const displacement_t beacon_c = front_c + along (outward, .34f * m) +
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
    return lens + along (outward, .09f * m);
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

    const TunnelProfile profile { half_w, wall_h, arch_h };
    std::uint32_t tunnel_id = 0;
    for (const terrain::Road& road : roads.roads) {
      if (road.tunnels.empty () || road.heights.size () != road.points.size ())
        continue;
      for (const terrain::RoadTunnel& tunnel : road.tunnels) {
        if (tunnel.first >= tunnel.last || tunnel.last >= road.points.size ())
          continue;
        if (++tunnel_id == 1) {
          m_asphalt = load_tiled_tga (renderer, "textures/tunnel-road.tga");
          m_rock = load_tiled_tga (renderer, "textures/blasted-rock.tga");
          m_shuttering = load_tiled_tga (renderer, "textures/shuttering.tga");
        }
        // Gather the unwrapped polyline along [first..last] and resample at
        // ~1.2 m intervals along the grade.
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
          8, static_cast<int> (std::ceil (meters_value (total_len) / 1.2f)));
        std::vector<TunnelStation> stations;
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
          stations.push_back (
            { quantity_cast<isq::displacement> (p - anchor), fwd, left, s });
        }

        render::DrawList dl;
        dl.state ().enclosed = true;
        dl.lit (true);
        dl.fogged (true);

        // A crown, two wheel paths and a wet gutter. Paint is part of
        // the cross section, so the white edges never fight the asphalt.
        const meters_t road_hw = half_w - .55f * m;
        dl.set_texture (m_asphalt.get (), true);
        const auto emit_road_strip = [&] (const TunnelStation& a,
                                          const TunnelStation& b,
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
                                     const TunnelStation& st,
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
            dl.material (0.f, .67f, .22f);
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
            dl.material (0.f, .51f, .73f);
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

        dl.occlusion (proportion_t {});
        // Dashed reflective centerline stripes through the bore.
        dl.set_texture (nullptr);
        dl.material (0.0f, 0.45f, 0.0f);
        for (meters_t s = 2.0f * m; s + 3.0f * m < total_len; s += 8.0f * m) {
          dl.occlusion (profile.portal_light (std::min (s, total_len - s)));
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

        const std::uint32_t seed = 0x9e3779b9U ^ (tunnel_id * 0x85ebca6bU) ^
                                   static_cast<std::uint32_t> (std::lround (
                                     meters_value (x_of (anchor_plan))));
        profile.build_lining (
          dl, stations, m_shuttering.get (), m_rock.get (), seed);
        dl.set_texture (nullptr);
        dl.occlusion (proportion_t {});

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
        const auto top = [&] (const TunnelStation& st, meters_t x, meters_t h) {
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

        const auto build_portal = [&] (const TunnelStation& st, bool is_start) {
          // Outward points away from the mountain, toward the open road.
          const direction_t outward = is_start ? -st.forward : st.forward;
          const direction_t side_r = unit_direction (normalized (
            cross (direction_value (outward), direction_value (world_up))));
          const displacement_t front_c =
            st.centre + along (outward, TunnelProfile::lip);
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
          const auto lens = profile.build_portal (shell,
                                                  front_c,
                                                  outward,
                                                  m_shuttering.get (),
                                                  m_rock.get (),
                                                  seed ^ (is_start ? 29U : 71U),
                                                  bend,
                                                  true);
          bore.lamps.push_back (
            { anchor + quantity_cast<isq::position_vector> (lens), true });

          // Walk the open road out of the mouth so the closure post
          // follows a bend, and stand it beyond the shoulder on the
          // right of traffic heading in.
          {
            std::size_t k = mouth;
            meters_t walked {};
            bool open = true;
            while (walked < 5.f * m && open) {
              open = is_start ? k > 0 : k + 1 < road.points.size ();
              if (!open)
                break;
              const std::size_t step = is_start ? k - 1 : k + 1;
              walked += hypot (road.points[step] - road.points[k]);
              k = step;
            }
            const std::size_t inner = is_start ? k + 1 : k - 1;
            const auto local = [&] (std::size_t i) {
              return quantity_cast<isq::displacement> (
                at_height (road.points[i] + shift,
                           terrain::surface_elevation_value (road.heights[i]) *
                             m) -
                anchor);
            };
            const auto heading = local (inner) - local (k);
            const auto flat =
              displacement (x_of (heading), 0.0f * m, z_of (heading));
            if (open && flat.magnitude () > .1f * m) {
              const direction_t in = direction_of (flat);
              const direction_t right = unit_direction (normalized (
                cross (direction_value (in), direction_value (world_up))));
              closure_post (
                shell, local (k) + along (right, 4.6f * m), -in, right);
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
        };

        build_portal (stations.front (), true);
        build_portal (stations.back (), false);

        for (const auto& fixture :
             build_tunnel_fittings (dl, profile, stations, TunnelUse::road))
          bore.lamps.push_back (
            { anchor + quantity_cast<isq::position_vector> (fixture.source),
              false });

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
      if (bore.signs)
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
          .color = { 1.f, .799f, .567f },
          .shape = lamp.portal ? render::LocalLight::Shape::pendant
                               : render::LocalLight::Shape::tunnel,
          .intensity = (lamp.portal ? 5.f : 16.8f) * fade,
          .lens = false,
        });
      }
    }
  }
}
