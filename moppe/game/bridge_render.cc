#include <moppe/game/bridge_render.hh>

#include <moppe/environment.hh>
#include <moppe/game/market.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/shared/tiled_texture.hh>
#include <moppe/shared/walker.hh>

#include <moppe/gfx/mat4.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/terrain/downhill.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <utility>
#include <vector>

namespace moppe::game {
  namespace {
    using Detail = render::SurfaceDetail;

    struct SectionFinish {
      Detail detail = Detail::Plain;
      proportion_t metallic {};
      proportion_t roughness = .81f * proportion[one];

      void apply (render::DrawList& dl) const {
        if (detail == Detail::Plain)
          return;
        dl.surface_detail (detail);
        dl.material (metallic, roughness, proportion_t {}, proportion_t {});
      }
    };

    // Both finishes share a run, including the painted parts and the
    // interiors of pipes. A missing sheet still leaves the base BRDF.
    struct CrossingMaterials {
      SectionFinish concrete { Detail::Solid };
      SectionFinish zinc { Detail::Solid,
                           .61f * proportion[one],
                           .48f * proportion[one] };
      SectionFinish paint { Detail::Solid, {}, .57f * proportion[one] };

      CrossingMaterials (render::Renderer& renderer, render::DrawList& dl) {
        if (const auto* sheet = render::structural_detail (renderer)) {
          dl.set_texture (sheet);
          concrete.detail = Detail::Concrete;
          zinc.detail = Detail::Zinc;
        }
        dl.surface_detail (Detail::Solid);
      }
    };

    // A continuous chart in mesh metres. A cut through a long member
    // keeps its grain. On a wall, runoff follows gravity.
    void structure_uv (render::DrawList& dl,
                       Detail detail,
                       direction_t normal,
                       displacement_t at) {
      if (detail != Detail::Concrete && detail != Detail::Zinc)
        return;
      const auto period = render::surface_period (detail);
      const auto& n = direction_value (normal);
      const bool wall = std::abs (n[1]) < .7f;
      const auto s = wall ? n[2] * x_of (at) - n[0] * z_of (at) : x_of (at);
      const auto t = wall ? y_of (at) : z_of (at);
      dl.uv (scalar_value (s / period), scalar_value (t / period));
    }

    // Weathered timber, tarred stringers, and the abutments' granite.
    constexpr DisplayColor plank { 0.62f, 0.546f, 0.445f };
    constexpr DisplayColor heartwood { 0.535f, 0.45f, 0.35f };
    constexpr DisplayColor tarred { 0.20f, 0.17f, 0.14f };
    constexpr DisplayColor rail { 0.52f, 0.46f, 0.38f };
    constexpr DisplayColor stone { 0.50f, 0.49f, 0.46f };
    // Highway bridge concrete and steel girders.
    constexpr DisplayColor concrete { 0.58f, 0.57f, 0.54f };
    constexpr DisplayColor bridge_steel { 0.23f, 0.28f, 0.32f };
    constexpr DisplayColor parapet_steel { 0.72f, 0.73f, 0.73f };
    // Bog duckboard (spänger) silver pine and dark sleepers.
    constexpr DisplayColor duckboard_pine { 0.58f, 0.52f, 0.43f };
    constexpr DisplayColor sleeper_wood { 0.27f, 0.22f, 0.16f };
    // Swedish roadside craft: snow-marker poles, granite milestones, blazes.
    constexpr DisplayColor snow_pole_white { 0.90f, 0.90f, 0.88f };
    constexpr DisplayColor snow_pole_orange { 0.94f, 0.36f, 0.08f };
    constexpr DisplayColor snow_pole_collar { 0.14f, 0.14f, 0.15f };
    constexpr DisplayColor milestone_face { 0.82f, 0.78f, 0.68f };
    constexpr DisplayColor trail_blaze_red { 0.88f, 0.25f, 0.11f };
    constexpr DisplayColor culvert_bore { 0.08f, 0.09f, 0.10f };

    // A hash of `k` spread evenly over 0..1.
    proportion_t jitter (std::uint32_t k) {
      k ^= k >> 16;
      k *= 0x7feb352dU;
      k ^= k >> 15;
      k *= 0x846ca68bU;
      k ^= k >> 16;
      return static_cast<float> (k & 0xffffU) / 65535.0f * proportion[one];
    }

    // A shade of a colour: `base` plus `swing` of a jitter.
    scale_factor_t shade_of (float base, float swing, proportion_t jitter) {
      return (base + swing * jitter.numerical_value_in (one)) *
             scale_factor[one];
    }

    // `at` brought into the world's one copy, [0, period): the floor
    // wrap these meshes were always placed by (unlike
    // terrain::wrap_coordinate, it lets the period itself through).
    plan_position_t into_period (const plan_position_t& at,
                                 const plan_extent_t& period) {
      const auto wrap = [] (meters_t x, meters_t length) {
        return length > meters_t {}
                 ? x - length * std::floor (scalar_value (x / length))
                 : x;
      };
      return plan_position (wrap (x_of (at), x_of (period)),
                            wrap (z_of (at), z_of (period)));
    }

    // The point `t` of the way from `a` to `b`.
    displacement_t between (const displacement_t& a,
                            const displacement_t& b,
                            blend_weight_t t) {
      return a + (b - a) * t.numerical_value_in (one);
    }

    // A box about `centre` with the given unit axes and half sizes.
    void box (render::DrawList& dl,
              const displacement_t& centre,
              const direction_t& u,
              const direction_t& v,
              const direction_t& w,
              meters_t hu,
              meters_t hv,
              meters_t hw,
              DisplayColor colour,
              scale_factor_t shade = 1.0f * scale_factor[one],
              bool grain = false,
              SectionFinish finish = {}) {
      finish.apply (dl);
      dl.color (scale_display (colour, shade));
      // Each face is wound to face outward whichever hand the axes are:
      // the way across a deck is given to the left of the way along, a
      // beam's to its right.
      const auto face =
        [&] (const displacement_t& n, displacement_t a, displacement_t b) {
          if (dot (cross (displacement_value (a), displacement_value (b)),
                   displacement_value (n)) < 0.0f)
            std::swap (a, b);
          const displacement_t c = centre + n;
          const auto normal = direction_of (n);
          dl.normal (normal);
          // Growth rings run the length of the plank. Cut each
          // from a different part of the stock so knots don't line up.
          const auto ha = grain ? length (displacement_value (a)) : 0.0f;
          const auto hb = grain ? length (displacement_value (b)) : 0.0f;
          const auto cut = shade.numerical_value_in (one);
          const auto vertex = [&] (const displacement_t& at, int i, int j) {
            if (grain) {
              const auto x = i * ha, y = j * hb;
              dl.uv (7.0f * cut + (ha < hb ? x : y) / 1.14f,
                     13.0f * cut + (ha < hb ? y : x) / 2.45f);
            } else
              structure_uv (dl, finish.detail, normal, at);
            dl.vertex (at);
          };
          vertex (c - a - b, -1, -1);
          vertex (c + a - b, 1, -1);
          vertex (c + a + b, 1, 1);
          vertex (c - a - b, -1, -1);
          vertex (c + a + b, 1, 1);
          vertex (c - a + b, -1, 1);
        };
      face (along (u, hu), along (v, hv), along (w, hw));
      face (along (u, -hu), along (w, hw), along (v, hv));
      face (along (v, hv), along (w, hw), along (u, hu));
      face (along (v, -hv), along (u, hu), along (w, hw));
      face (along (w, hw), along (u, hu), along (v, hv));
      face (along (w, -hw), along (v, hv), along (u, hu));
    }

    // One textured draw for the entire deck, even on a winding bridge.
    // The stringers, railings and posts stay together in the other list.
    void start_deck (render::DrawList& deck, const render::Texture* tile) {
      deck.lit (true);
      deck.fogged (true);
      deck.material (0.0f * proportion[one],
                     0.86f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
      deck.set_texture (tile, true);
      deck.begin (render::Prim::Triangles);
    }

    // A quad facing `facing`, whichever way its corners go round.
    void quad (render::DrawList& dl,
               displacement_t p0,
               displacement_t p1,
               displacement_t p2,
               displacement_t p3,
               const direction_t& facing,
               const scale_factor_t* stock = nullptr,
               SectionFinish finish = {}) {
      // The corners' cross product, square metres: its way is the normal.
      Vec3 n =
        cross (displacement_value (p1 - p0), displacement_value (p3 - p0));
      if (dot (n, direction_value (facing)) < 0.0f) {
        std::swap (p1, p3);
        n = -n;
      }
      if (length2 (n) < 1e-12f)
        return;
      const auto normal = unit_direction (normalized (n));
      dl.normal (normal);
      finish.apply (dl);
      const auto a = stock ? length (displacement_value (p1 - p0)) : 0.f;
      const auto b = stock ? length (displacement_value (p3 - p0)) : 0.f;
      const auto vertex = [&] (displacement_t at, int i, int j) {
        if (stock) {
          const auto cut = stock->numerical_value_in (one);
          const auto x = .5f * i * a, y = .5f * j * b;
          dl.uv (7.f * cut + (a < b ? x : y) / 1.14f,
                 13.f * cut + (a < b ? y : x) / 2.45f);
        } else
          structure_uv (dl, finish.detail, normal, at);
        dl.vertex (at);
      };
      vertex (p0, -1, -1);
      vertex (p1, 1, -1);
      vertex (p2, 1, 1);
      vertex (p0, -1, -1);
      vertex (p2, 1, 1);
      vertex (p3, -1, 1);
    }

    // A beam from `a` to `b`, `half` across and `depth` high.
    void beam (render::DrawList& dl,
               const displacement_t& a,
               const displacement_t& b,
               meters_t half,
               meters_t depth,
               DisplayColor colour,
               scale_factor_t shade = 1.0f * scale_factor[one]) {
      const displacement_t run = b - a;
      const meters_t length = std::max (
        moppe::length (displacement_value (run)) * u::m, 1e-3f * u::m);
      const direction_t u =
        unit_direction (displacement_value (run) / meters_value (length));
      const direction_t ref = std::abs (direction_value (u)[1]) < 0.99f
                                ? unit_direction (Vec3 (0.0f, 1.0f, 0.0f))
                                : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      const direction_t side = unit_direction (
        normalized (cross (direction_value (ref), direction_value (u))));
      const direction_t up =
        unit_direction (cross (direction_value (u), direction_value (side)));
      box (dl,
           (a + b) * 0.5f,
           u,
           side,
           up,
           0.5f * length,
           half,
           0.5f * depth,
           colour,
           shade);
    }
  }

  // One bake shares a variation seed and diagnostic counts. Keep the road
  // traversal order stable: each mesh consumes the seed left by its
  // predecessor.
  struct BridgeSurface::Builder {
    BridgeSurface& out;
    render::Renderer& renderer;
    const map::SurfaceGeometry& surface;
    const terrain::RoadSurface& road_surface;
    StreamWaterQuery stream_water;
    std::vector<TrailBlaze>* blazes = nullptr;
    const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    std::uint32_t seed = 0;
    std::size_t hw_bridges = 0, cr_bridges = 0, ft_bridges = 0, tr_bridges = 0;
    bool logged_hw = false, logged_ft = false, logged_bw = false,
         logged_tr = false, logged_culvert = false;

    // At is relative to the mesh origin, at the top of the solid.
    // The local contact grid stores the eye's nearest periodic image.
    void footing (plan_position_t origin,
                  displacement_t at,
                  direction_t axis,
                  meters_t half_length,
                  meters_t radius) {
      const auto p = into_period (origin + plan (at), out.m_period);
      out.m_footings.push_back ({ render::GroundContact::Kind::footing,
                                  at_height (p, y_of (at)),
                                  radius,
                                  axis,
                                  half_length });
      out.m_footing_reach =
        std::max (out.m_footing_reach, half_length + radius + 25.f * u::m);
    }

    // Cast the piers and abutments from the same horizontal section
    // the ground will see. The narrow arris is knocked off in the mould.
    // Sample the bank at each corner so the damp margin follows a slope.
    void support (render::DrawList& dl,
                  plan_position_t origin,
                  displacement_t at,
                  direction_t forward,
                  direction_t side,
                  meters_t half_length,
                  meters_t radius,
                  meters_t bottom,
                  meters_t top,
                  DisplayColor colour,
                  SectionFinish finish) {
      const auto& d = direction_value (forward);
      const auto flat = unit_direction (normalized (Vec3 (d[0], 0, d[2])));
      const auto base = displacement (x_of (at), meters_t {}, z_of (at));
      footing (origin, base + along (up, top), flat, half_length, radius);
      const auto x = along (flat, half_length), z = along (side, radius);
      const auto dx = along (flat, .038f * u::m);
      const auto dz = along (side, .038f * u::m);
      const std::array corners { base - x - z + dx, base + x - z - dx,
                                 base + x - z + dz, base + x + z - dz,
                                 base + x + z - dx, base - x + z + dx,
                                 base - x + z - dz, base - x - z + dz };
      std::array<std::array<meters_t, 4>, 8> levels;
      for (std::size_t i = 0; i < corners.size (); ++i) {
        const auto p = into_period (origin + plan (corners[i]), out.m_period);
        const auto bed =
          mov::mesh_triangle (surface, p, nullptr, &road_surface).height;
        const auto rise = std::min (.53f * u::m, .42f * (top - bottom));
        const auto toe = std::clamp (bed, bottom, top - rise);
        levels[i] = { bottom, toe, toe + rise, top };
      }
      finish.apply (dl);
      for (std::size_t i = 0; i < corners.size (); ++i) {
        const auto j = (i + 1) % corners.size ();
        auto a = i, b = j;
        auto n = cross (displacement_value (corners[b] - corners[a]),
                        direction_value (up));
        if (dot (n, displacement_value (corners[a] - base)) < 0.f) {
          std::swap (a, b);
          n = -n;
        }
        const auto normal = unit_direction (normalized (n));
        dl.normal (normal);
        const auto vertex = [&] (std::size_t k, int level) {
          const auto p = corners[k] + along (up, levels[k][level]);
          const bool wet = level < 2;
          dl.color (wet ? mix_display (colour,
                                       { .21f, .20f, .14f },
                                       .39f * blend_weight[one])
                        : colour);
          dl.occlusion ((wet          ? .71f
                         : level == 3 ? .78f
                                      : .96f) *
                        proportion[one]);
          structure_uv (dl, finish.detail, normal, p);
          dl.vertex (p);
        };
        for (int k = 0; k < 3; ++k) {
          if (levels[a][k] != levels[a][k + 1]) {
            vertex (a, k);
            vertex (b, k);
            vertex (a, k + 1);
          }
          if (levels[b][k] != levels[b][k + 1]) {
            vertex (b, k);
            vertex (b, k + 1);
            vertex (a, k + 1);
          }
        }
        // The base is buried. Close only the horizontal bearing face.
        dl.color (colour);
        dl.occlusion (1.f * proportion[one]);
        dl.normal (up);
        for (const auto& p : { base, corners[a], corners[b] }) {
          const auto q = p + along (up, top);
          structure_uv (dl, finish.detail, up, q);
          dl.vertex (q);
        }
      }
    }

    // The ground's elevation under a plan point, read modulo the period.
    meters_t ground (const plan_position_t& at) const {
      return terrain::surface_elevation_value (
               spatial::sample<terrain::surface_elevation> (
                 surface,
                 at_height (into_period (at, out.m_period), 0.0f * u::m))) *
             u::m;
    }

    meters_t road_ground (const plan_position_t& at) const {
      const plan_position_t wrapped = into_period (at, out.m_period);
      const terrain::SurfaceElevation field =
        spatial::sample<terrain::surface_elevation> (
          surface, at_height (wrapped, 0.0f * u::m));
      return terrain::surface_elevation_value (
               road_surface.ground (wrapped, field)) *
             u::m;
    }

    // The lowest the ground may lie under a plan point once it is refined
    // near the camera (terrain/tile_refinement.cc keeps every fine height
    // within the 3x3 coarse samples around it, give or take 8% of their
    // spread), so legs and blocks reach it rather than hang over a channel
    // the refinement deepened.  Below the ground they are hidden.
    meters_t lowest (const plan_position_t& at) const {
      const meters_t cell = surface.domain ().spacing_x ();
      meters_t lo = ground (at);
      meters_t hi = lo;
      for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
          const meters_t h =
            ground (at + plan_displacement (static_cast<float> (dx) * cell,
                                            static_cast<float> (dz) * cell));
          lo = std::min (lo, h);
          hi = std::max (hi, h);
        }
      return lo - 0.08f * (hi - lo);
    }

    static bool on_bridge (const terrain::Road& road, std::size_t idx) {
      for (const terrain::RoadBridge& br : road.bridges)
        if (idx >= br.first && idx <= br.last)
          return true;
      return false;
    }

    void add_spans (std::size_t index,
                    const terrain::Road& road,
                    terrain::WayTier eff_tier,
                    bool is_foot) {
      const bool is_highway = eff_tier == terrain::WayTier::Highway;
      const bool is_track = eff_tier == terrain::WayTier::ForestTrack;
      for (const terrain::RoadBridge& bridge : road.bridges) {
        const std::size_t first = bridge.first;
        const std::size_t last = bridge.last;
        if (road_surface.shared_deck (index, first) || last <= first ||
            last >= road.points.size () ||
            road.heights.size () != road.points.size ())
          continue;
        // The road's points are raw storage (roads.hh): each becomes a
        // place here.
        const auto at = [&] (std::size_t k) {
          return terrain::at_elevation (road.points[k], road.heights[k]);
        };
        const position_t origin = at (first);
        // Unwrapped, the line runs on past the period; the mesh is built
        // about its first point and placed by its image inside the period.
        const plan_position_t centre =
          into_period (plan (origin), out.m_period);
        // A point of the mesh: its plan offset from the origin, at its own
        // height.
        const auto local = [&] (const position_t& p) {
          const auto offset = plan (p) - plan (origin);
          return displacement (x_of (offset), y_of (p), z_of (offset));
        };
        std::vector<terrain::RoadSurface::DeckPiece> sections;
        for (std::size_t k = first; k < last; ++k)
          road_surface.append_deck (sections, index, k, plan (origin));
        if (sections.empty ())
          continue;
        const meters_t half = sections.front ().deck.half_width;

        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     (is_highway ? 0.82f : 0.9f) * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        const CrossingMaterials sheet (renderer, dl);
        render::DrawList deck;
        start_deck (deck, out.m_timber.get ());
        dl.begin (render::Prim::Triangles);
        meters_t walked = 0.0f * u::m;
        meters_t next_post = 0.0f * u::m;
        const meters_t pier_step =
          is_highway ? 18.0f * u::m : (is_track ? 9.5f * u::m : 12.0f * u::m);
        meters_t next_trestle = pier_step;
        meters_t span {};
        for (const auto& section : sections)
          span += length (position_value (section.deck.b) -
                          position_value (section.deck.a)) *
                  u::m;
        if (span < 1e-3f * u::m)
          continue;

        std::vector<terrain::RoadSurface::Parapet> edges;
        for (const auto& section : sections) {
          const auto a = local (section.deck.a);
          const auto b = local (section.deck.b);
          const auto sa = section.side_a, sb = section.side_b;
          const meters_t run =
            moppe::length (displacement_value (b - a)) * u::m;
          if (run < 1e-3f * u::m)
            continue;
          const direction_t u =
            unit_direction (displacement_value (b - a) / meters_value (run));
          const direction_t side =
            std::abs (direction_value (u)[1]) < 0.99f
              ? unit_direction (normalized (
                  cross (direction_value (u), direction_value (up))))
              : sa;

          edges.clear ();
          for (const auto& rail : section.edges)
            if (const auto part = section.clip (rail))
              edges.push_back (*part);
          // Long structural members sharing cross-sections at each station.
          const auto timber = [&] (meters_t offset,
                                   meters_t y,
                                   meters_t width,
                                   meters_t depth,
                                   DisplayColor colour,
                                   scale_factor_t shade,
                                   terrain::RoadSurface::Parapet part = {},
                                   bool grain = false,
                                   SectionFinish finish = {}) {
            const auto corner = [&] (bool end, int x, int z) {
              const auto d = offset + float (x) * width;
              const auto t = end ? part.last : part.first;
              const auto p =
                t == blend_weight_t {} ? a + along (sa, d)
                : t == 1.f * blend_weight[one]
                  ? b + along (sb, d)
                  : between (a + along (sa, d), b + along (sb, d), t);
              return p + along (up, y + float (z) * depth);
            };
            auto& list = grain ? deck : dl;
            const auto* stock = grain ? &shade : nullptr;
            list.color (scale_display (colour, shade));
            for (const int sign : { -1, 1 }) {
              quad (list,
                    corner (false, -1, sign),
                    corner (true, -1, sign),
                    corner (true, 1, sign),
                    corner (false, 1, sign),
                    sign > 0 ? up : -up,
                    stock,
                    finish);
              quad (list,
                    corner (false, sign, -1),
                    corner (true, sign, -1),
                    corner (true, sign, 1),
                    corner (false, sign, 1),
                    sign > 0 ? side : -side,
                    stock,
                    finish);
            }
            for (const bool end : { false, true }) {
              if (end ? &section != &sections.back () &&
                          part.last == 1.f * blend_weight[one]
                      : &section != &sections.front () &&
                          part.first == blend_weight_t {})
                continue;
              quad (list,
                    corner (end, -1, -1),
                    corner (end, -1, 1),
                    corner (end, 1, 1),
                    corner (end, 1, -1),
                    end ? u : -u,
                    stock,
                    finish);
            }
          };

          if (is_highway) {
            // Leave the wearing course to the road ribbon.
            timber (0.0f * u::m,
                    -0.20f * u::m,
                    half + 0.18f * u::m,
                    0.14f * u::m,
                    concrete,
                    1.0f * scale_factor[one],
                    {},
                    false,
                    sheet.concrete);
            // The broad flanges seat the slab and spread the load at
            // the bearings. Leave the web recessed between them.
            for (const int sign : { -1, 1 }) {
              const auto x = float (sign) * (half * .58f);
              timber (x,
                      -.685f * u::m,
                      .037f * u::m,
                      .32f * u::m,
                      bridge_steel,
                      .86f * scale_factor[one],
                      {},
                      false,
                      sheet.paint);
              for (const auto y : { -.36f * u::m, -1.01f * u::m })
                timber (x,
                        y,
                        .25f * u::m,
                        .035f * u::m,
                        bridge_steel,
                        1.f * scale_factor[one],
                        {},
                        false,
                        sheet.paint);
            }
            for (const auto& part : edges) {
              const auto sign = part.side;
              timber (static_cast<float> (sign) * (half + 0.24f * u::m),
                      0.02f * u::m,
                      0.22f * u::m,
                      0.24f * u::m,
                      concrete,
                      0.95f * scale_factor[one],
                      part,
                      false,
                      sheet.concrete);
              const meters_t edge =
                static_cast<float> (sign) * (half + 0.34f * u::m);
              timber (edge,
                      1.08f * u::m,
                      0.055f * u::m,
                      0.055f * u::m,
                      parapet_steel,
                      1.0f * scale_factor[one],
                      part,
                      false,
                      sheet.zinc);
              timber (edge,
                      0.60f * u::m,
                      0.045f * u::m,
                      0.07f * u::m,
                      parapet_steel,
                      0.92f * scale_factor[one],
                      part,
                      false,
                      sheet.zinc);
            }
          } else {
            // Only walkers tread directly on the timber.
            const auto drop = is_foot ? meters_t {} : .06f * u::m;
            const meters_t plank_step = is_track ? 0.44f * u::m : 0.36f * u::m;
            const int planks =
              std::max (1,
                        static_cast<int> (meters_value (run) /
                                          meters_value (plank_step)));
            // Cut every board between the same two mitres as the kerbs.
            // Square boards on a bend overlap on the inside and leave a
            // wedge of daylight on the outside.
            const auto inset = std::min (
              .2f, (.008f * u::m * planks / run).numerical_value_in (one));
            const auto depth = (is_track ? .055f : .04f) * u::m;
            for (int p = 0; p < planks; ++p) {
              const auto begin = (static_cast<float> (p) + inset) / planks;
              const auto end = (static_cast<float> (p + 1) - inset) / planks;
              timber (meters_t {},
                      -depth - drop,
                      half + (is_foot ? .08f : .15f) * u::m,
                      depth,
                      is_track ? heartwood : plank,
                      shade_of (.88f, .24f, jitter (++seed)),
                      { .first = begin * blend_weight[one],
                        .last = end * blend_weight[one] },
                      true);
            }
            const meters_t stringer_off =
              is_foot ? 0.46f * u::m : (is_track ? 1.15f * u::m : 1.5f * u::m);
            for (const int sign : { -1, 1 }) {
              timber (static_cast<float> (sign) * stringer_off,
                      (is_foot ? -0.22f : -0.38f) * u::m,
                      (is_foot ? 0.10f : 0.16f) * u::m,
                      (is_foot ? 0.18f : 0.30f) * u::m,
                      tarred,
                      1.0f * scale_factor[one]);
            }
            for (const auto& part : edges) {
              const auto sign = part.side;
              if (!is_foot)
                timber (static_cast<float> (sign) * (half + 0.12f * u::m),
                        0.10f * u::m,
                        0.12f * u::m,
                        (is_track ? 0.14f : 0.10f) * u::m,
                        is_track ? tarred : rail,
                        0.9f * scale_factor[one],
                        part);
              // CountryRoad gets dual railings; Trail gets a single rustic
              // handrail on +side; ForestTrack stays open with wheel kerbs.
              if (!is_track && (!is_foot || sign > 0)) {
                const meters_t edge = static_cast<float> (sign) *
                                      (half + (is_foot ? 0.12f : 0.30f) * u::m);
                timber (edge,
                        (is_foot ? 0.96f : 1.05f) * u::m,
                        0.05f * u::m,
                        0.06f * u::m,
                        rail,
                        1.0f * scale_factor[one],
                        part);
                timber (edge,
                        0.55f * u::m,
                        0.04f * u::m,
                        0.045f * u::m,
                        rail,
                        0.92f * scale_factor[one],
                        part);
              }
            }
          }

          // Parapet / railing posts (skipped on open ForestTrack bridges).
          if (!is_track) {
            const meters_t post_step = is_highway ? 2.4f * u::m : 2.2f * u::m;
            while (next_post <= walked + run) {
              const blend_weight_t t =
                std::clamp (meters_value (next_post - walked) /
                              meters_value (run),
                            0.0f,
                            1.0f) *
                blend_weight[one];
              for (const int sign : { -1, 1 }) {
                if ((is_foot && sign < 0) ||
                    std::ranges::none_of (edges, [&] (const auto& part) {
                      return part.side == sign && t >= part.first &&
                             t <= part.last;
                    }))
                  continue;
                const meters_t edge_off =
                  half +
                  (is_highway ? 0.34f : (is_foot ? 0.12f : 0.30f)) * u::m;
                const auto d = static_cast<float> (sign) * edge_off;
                box (dl,
                     between (a + along (sa, d), b + along (sb, d), t) +
                       along (up, 0.52f * u::m),
                     u,
                     side,
                     up,
                     (is_highway ? 0.05f : 0.06f) * u::m,
                     (is_highway ? 0.05f : 0.06f) * u::m,
                     0.6f * u::m,
                     is_highway ? parapet_steel : rail,
                     0.85f * scale_factor[one],
                     false,
                     is_highway ? sheet.zinc : SectionFinish {});
              }
              next_post +=
                span / std::max (1.0f,
                                 std::round (meters_value (span) /
                                             meters_value (post_step)));
            }
          }

          // Piers / trestles standing in the riverbed.
          while (next_trestle < std::min (walked + run, span - 6.0f * u::m)) {
            const blend_weight_t t = meters_value (next_trestle - walked) /
                                     meters_value (run) * blend_weight[one];
            const displacement_t c = between (a, b, t);
            if (is_highway) {
              // A bearing pad between each flange and the cap.
              const displacement_t cap = c - along (up, 1.51f * u::m);
              box (dl,
                   cap,
                   u,
                   side,
                   up,
                   0.55f * u::m,
                   half + 0.15f * u::m,
                   0.38f * u::m,
                   concrete,
                   0.94f * scale_factor[one],
                   false,
                   sheet.concrete);
              for (const int sign : { -1, 1 }) {
                const displacement_t col_xy =
                  c + along (side, static_cast<float> (sign) * (half * 0.58f));
                box (dl,
                     col_xy - along (up, 1.086f * u::m),
                     u,
                     side,
                     up,
                     .32f * u::m,
                     .28f * u::m,
                     .047f * u::m,
                     { .115f, .117f, .123f },
                     1.f * scale_factor[one],
                     false,
                     sheet.paint);
                const meters_t bed =
                  lowest (plan (origin) + plan (col_xy)) - 0.8f * u::m;
                const meters_t top_y =
                  displacement_value (cap)[1] * u::m - 0.30f * u::m;
                const meters_t bot_y = std::min (bed, top_y - 0.6f * u::m);
                support (dl,
                         centre,
                         col_xy,
                         u,
                         side,
                         .46f * u::m,
                         .46f * u::m,
                         bot_y,
                         top_y,
                         concrete,
                         sheet.concrete);
              }
            } else {
              const displacement_t cap =
                c - along (up, (is_foot ? 0.55f : 0.85f) * u::m);
              beam (dl,
                    cap - along (side, half),
                    cap + along (side, half),
                    (is_foot ? 0.12f : 0.18f) * u::m,
                    (is_foot ? 0.20f : 0.30f) * u::m,
                    tarred);
              for (const int sign : { -1, 1 }) {
                const auto s = static_cast<float> (sign);
                const displacement_t top =
                  cap +
                  along (side, s * std::max (0.25f * u::m, half - 0.7f * u::m));
                const displacement_t foot_xz =
                  c +
                  along (side, s * std::max (0.35f * u::m, half - 0.1f * u::m));
                const meters_t bed =
                  lowest (plan (origin) + plan (foot_xz)) - 0.6f * u::m;
                const meters_t top_y = displacement_value (top)[1] * u::m;
                const Vec3& foot = displacement_value (foot_xz);
                beam (dl,
                      top,
                      displacement (Vec3 (
                        foot[0],
                        meters_value (std::min (bed, top_y - 0.5f * u::m)),
                        foot[2])),
                      (is_foot ? 0.11f : 0.16f) * u::m,
                      (is_foot ? 0.20f : 0.32f) * u::m,
                      tarred,
                      0.9f * scale_factor[one]);
              }
            }
            next_trestle +=
              span / std::max (1.0f,
                               std::round (meters_value (span) /
                                           meters_value (pier_step)));
          }
          walked += run;
        }

        // The abutments: granite/concrete blocks at each end.
        for (const std::size_t k : { first, last }) {
          const displacement_t c = local (at (k));
          const auto side =
            k == first ? sections.front ().side_a : sections.back ().side_b;
          const auto flat = unit_direction (
            cross (direction_value (up), direction_value (side)) *
            (k == first ? 1.f : -1.f));
          const meters_t bank = lowest (plan (at (k))) - 1.5f * u::m;
          // Seat the block under the girders. A level cap just below the
          // joint can cut through the wearing course down a sloping span.
          const meters_t inset = (is_highway ? 1.2f : .8f) * u::m;
          const meters_t depth = (is_highway ? 1.4f
                                  : is_foot  ? .65f
                                             : 1.f) *
                                 u::m;
          const auto next = at (k == first ? first + 1 : last - 1);
          const auto run = hypot (plan (next) - plan (at (k)));
          const auto drop = std::max (meters_t {}, y_of (c) - y_of (next));
          const meters_t reach = inset + depth;
          const meters_t top =
            y_of (c) - .14f * u::m - drop * (reach / std::max (run, reach));
          const meters_t bottom = std::min (bank, top - 1.f * u::m);
          const auto width =
            half + (is_highway ? .85f : (is_foot ? .35f : .6f)) * u::m;
          support (dl,
                   centre,
                   c + along (flat, inset),
                   flat,
                   side,
                   depth,
                   width,
                   bottom,
                   top,
                   is_highway ? concrete : stone,
                   sheet.concrete);
          sheet.paint.apply (dl);
          // Warm dusk bridge-end approach lanterns on major Highway &
          // CountryRoad river crossings.
          if ((is_highway || eff_tier == terrain::WayTier::CountryRoad) &&
              span >= 20.0f * u::m) {
            constexpr DisplayColor lamp_iron { 0.14f, 0.15f, 0.16f };
            constexpr DisplayColor lamp_glass { 0.96f, 0.89f, 0.70f };
            const meters_t post_off =
              half + (is_highway ? 0.48f : 0.36f) * u::m;
            const meters_t post_h = is_highway ? 3.10f * u::m : 2.65f * u::m;
            for (const auto sg : { -1.0f, 1.0f }) {
              const displacement_t foot =
                c + along (flat, 0.65f * u::m) + along (side, sg * post_off);
              box (dl,
                   foot + along (up, 0.5f * post_h - 0.10f * u::m),
                   flat,
                   side,
                   up,
                   0.055f * u::m,
                   0.055f * u::m,
                   0.5f * post_h + 0.10f * u::m,
                   lamp_iron);
              box (dl,
                   foot + along (up, post_h + 0.08f * u::m),
                   flat,
                   side,
                   up,
                   0.095f * u::m,
                   0.095f * u::m,
                   0.11f * u::m,
                   lamp_glass);
              box (dl,
                   foot + along (up, post_h + 0.21f * u::m),
                   flat,
                   side,
                   up,
                   0.135f * u::m,
                   0.135f * u::m,
                   0.03f * u::m,
                   lamp_iron);
              const displacement_t bulb_local =
                foot + along (up, post_h + 0.08f * u::m);
              const plan_position_t bulb_plan =
                into_period (centre + plan_displacement (x_of (bulb_local),
                                                         z_of (bulb_local)),
                             out.m_period);
              out.m_lanterns.push_back (
                at_height (bulb_plan, y_of (bulb_local)));
            }
          }
        }
        deck.end ();
        dl.end ();
        dl.append (deck);
        out.m_bridges.push_back ({ renderer.create_mesh (dl), centre });
        ++out.m_bridge_count;
        if (is_highway) {
          if (!logged_hw) {
            logged_hw = true;
            std::cerr << "moppe: bridges: a highway bridge at "
                      << meters_value (x_of (centre)) << " "
                      << position_value (origin)[1] << " "
                      << meters_value (z_of (centre)) << " (span "
                      << meters_value (span) << " m)" << std::endl;
          }
          ++hw_bridges;
        } else if (is_track) {
          if (!logged_ft) {
            logged_ft = true;
            std::cerr << "moppe: bridges: a forest track bridge at "
                      << meters_value (x_of (centre)) << " "
                      << position_value (origin)[1] << " "
                      << meters_value (z_of (centre)) << " (span "
                      << meters_value (span) << " m)" << std::endl;
          }
          ++ft_bridges;
        } else if (is_foot) {
          ++tr_bridges;
        } else {
          ++cr_bridges;
        }
      }
    }

    void add_footbridges (const terrain::Road& road) {
      const auto bank = [&] (plan_position_t p) { return road_ground (p); };
      for (const auto& bridge : out.m_trails->lay (road, bank, stream_water)) {
        const plan_position_t origin_p = bridge.bays.front ().from;
        const plan_position_t centre = into_period (origin_p, out.m_period);
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.92f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        render::DrawList deck;
        start_deck (deck, out.m_timber.get ());
        dl.begin (render::Prim::Triangles);
        constexpr meters_t fb_hw = TrailBridge::half_width;
        meters_t walked = 0.0f * u::m;
        meters_t next_plank = 0.0f * u::m;
        meters_t next_post = 0.0f * u::m;
        meters_t next_pier = 2.4f * u::m;
        for (const auto& bay : bridge.bays) {
          const plan_position_t p0 = bay.from, p1 = bay.to;
          const plan_displacement_t d = p1 - p0;
          const direction_t dir = unit_direction (normalized (
            Vec3 (meters_value (x_of (d)), 0.0f, meters_value (z_of (d)))));
          const direction_t side = unit_direction (
            Vec3 (-direction_value (dir)[2], 0.0f, direction_value (dir)[0]));
          const meters_t sub_len = bay.length;
          const meters_t h0 = bay.first, h1 = bay.last;
          const plan_displacement_t o0 = p0 - origin_p;
          const plan_displacement_t o1 = p1 - origin_p;
          const displacement_t a = displacement (x_of (o0), h0, z_of (o0));
          const displacement_t b = displacement (x_of (o1), h1, z_of (o1));
          const meters_t run3 = (b - a).magnitude ();
          if (run3 < 0.05f * u::m) {
            walked += sub_len;
            continue;
          }
          const direction_t u_sub =
            unit_direction (displacement_value (b - a) / meters_value (run3));
          const direction_t d_up = unit_direction (
            cross (direction_value (side), direction_value (u_sub)));
          const displacement_t mid = between (a, b, 0.5f * blend_weight[one]);
          // Twin stout log stringers under the deck.
          for (const auto sg : { -1.0f, 1.0f })
            box (dl,
                 mid + along (side, sg * 0.42f * u::m) -
                   along (d_up, 0.14f * u::m),
                 u_sub,
                 side,
                 d_up,
                 0.5f * run3 + 0.04f * u::m,
                 0.09f * u::m,
                 0.10f * u::m,
                 sleeper_wood,
                 shade_of (0.86f, 0.14f, jitter (++seed)));
          // Single rustic timber handrail + mid rail along +side.
          box (dl,
               mid + along (side, fb_hw - 0.05f * u::m) +
                 along (d_up, 0.94f * u::m),
               u_sub,
               side,
               d_up,
               0.5f * run3 + 0.03f * u::m,
               0.045f * u::m,
               0.045f * u::m,
               rail,
               shade_of (0.88f, 0.14f, jitter (++seed)));
          box (dl,
               mid + along (side, fb_hw - 0.05f * u::m) +
                 along (d_up, 0.50f * u::m),
               u_sub,
               side,
               d_up,
               0.5f * run3 + 0.03f * u::m,
               0.032f * u::m,
               0.032f * u::m,
               rail,
               shade_of (0.84f, 0.14f, jitter (++seed)));
          // Crosswise weathered silver-pine deck planks.
          while (next_plank <= walked + sub_len) {
            const auto f = std::clamp (
              ((next_plank - walked) / sub_len).numerical_value_in (one),
              0.0f,
              1.0f);
            const displacement_t pp = between (a, b, f * blend_weight[one]);
            box (deck,
                 pp,
                 u_sub,
                 side,
                 d_up,
                 0.115f * u::m,
                 fb_hw,
                 TrailBridge::half_thickness,
                 duckboard_pine,
                 shade_of (0.92f, 0.19f, jitter (++seed)),
                 true);
            next_plank += 0.26f * u::m;
          }
          // Handrail posts along +side every 1.8 m.
          while (next_post <= walked + sub_len) {
            const auto f = std::clamp (
              ((next_post - walked) / sub_len).numerical_value_in (one),
              0.0f,
              1.0f);
            const displacement_t pp = between (a, b, f * blend_weight[one]);
            box (dl,
                 pp + along (side, fb_hw - 0.05f * u::m) +
                   along (up, 0.44f * u::m),
                 dir,
                 side,
                 up,
                 0.048f * u::m,
                 0.048f * u::m,
                 0.56f * u::m,
                 rail,
                 shade_of (0.86f, 0.16f, jitter (++seed)));
            next_post += 1.80f * u::m;
          }
          // Timber trestle post pairs grounded deep into the streambed.
          while (next_pier <= walked + sub_len) {
            const auto f = std::clamp (
              ((next_pier - walked) / sub_len).numerical_value_in (one),
              0.0f,
              1.0f);
            const plan_position_t pier_p = p0 + (p1 - p0) * f;
            const meters_t bed = lowest (pier_p) - 1.1f * u::m;
            const meters_t top_y = h0 + (h1 - h0) * f - 0.14f * u::m;
            const meters_t ph = std::max (0.6f * u::m, top_y - bed);
            const displacement_t base_p = between (a, b, f * blend_weight[one]);
            for (const auto sg : { -1.0f, 1.0f })
              box (
                dl,
                displacement (x_of (base_p), top_y - 0.5f * ph, z_of (base_p)) +
                  along (side, sg * .42f * u::m),
                dir,
                side,
                up,
                0.075f * u::m,
                0.075f * u::m,
                0.5f * ph,
                tarred,
                shade_of (0.82f, 0.14f, jitter (++seed)));
            next_pier += 3.80f * u::m;
          }
          walked += sub_len;
        }
        deck.end ();
        dl.end ();
        dl.append (deck);
        if (!dl.empty ()) {
          if (!logged_tr) {
            logged_tr = true;
            std::cerr << "moppe: bridges: a footbridge at "
                      << meters_value (x_of (centre)) << " "
                      << meters_value (bridge.crest) << " "
                      << meters_value (z_of (centre)) << " (span "
                      << meters_value (bridge.length) << " m)" << std::endl;
          }
          out.m_bridges.push_back (
            { renderer.create_mesh (dl), centre, 500.0f * u::m });
          ++out.m_bridge_count;
          ++tr_bridges;
        }
      }
    }

    void add_boardwalks (const terrain::Road& road,
                         const TrailTest& is_bog,
                         const TrailTest& cleared) {
      std::size_t idx = 0;
      while (idx + 1 < road.points.size ()) {
        if (on_bridge (road, idx) ||
            !is_bog (into_period (road.points[idx], out.m_period))) {
          ++idx;
          continue;
        }
        const std::size_t run_first = idx;
        while (idx + 1 < road.points.size () && !on_bridge (road, idx) &&
               is_bog (into_period (road.points[idx], out.m_period)))
          ++idx;
        const std::size_t run_last = idx;
        if (run_last <= run_first)
          continue;
        // A coarse cell can span a whole settlement. Split the mesh at
        // the actual yard edge and resume with a new sleeper on the far
        // bank. Bound the runs so both ends stay within culling reach.
        plan_position_t origin_p {};
        render::DrawList dl, deck;
        meters_t walked {}, next_sleeper {};
        bool building = false;
        const auto start = [&] (plan_position_t p) {
          origin_p = p;
          walked = next_sleeper = meters_t {};
          dl.clear ();
          deck.clear ();
          dl.lit (true);
          dl.fogged (true);
          dl.material (0.0f * proportion[one],
                       0.92f * proportion[one],
                       0.0f * proportion[one],
                       0.0f * proportion[one]);
          start_deck (deck, out.m_timber.get ());
          dl.begin (render::Prim::Triangles);
          building = true;
        };
        const auto flush = [&] {
          if (!building)
            return;
          building = false;
          deck.end ();
          dl.end ();
          if (walked < 2.5f * u::m)
            return;
          dl.append (deck);
          const auto centre = into_period (origin_p, out.m_period);
          out.m_boardwalks.push_back (
            { renderer.create_mesh (dl), centre, 320.0f * u::m + walked });
          if (!logged_bw) {
            logged_bw = true;
            std::cerr << "moppe: boardwalks: first bog spänger at "
                      << meters_value (x_of (centre)) << " "
                      << meters_value (ground (centre)) << " "
                      << meters_value (z_of (centre)) << " ("
                      << meters_value (walked) << " m)\n";
          }
        };
        for (std::size_t k = run_first + 1; k <= run_last; ++k) {
          const plan_displacement_t d = road.points[k] - road.points[k - 1];
          const meters_t seg =
            std::hypot (meters_value (x_of (d)), meters_value (z_of (d))) *
            u::m;
          if (seg < 0.2f * u::m)
            continue;
          const int sub = std::max (
            1, static_cast<int> (std::ceil (meters_value (seg) / 2.6f)));
          const direction_t dir = unit_direction (normalized (
            Vec3 (meters_value (x_of (d)), 0.0f, meters_value (z_of (d)))));
          const direction_t side = unit_direction (
            Vec3 (-direction_value (dir)[2], 0.0f, direction_value (dir)[0]));
          for (int s_i = 0; s_i < sub; ++s_i) {
            const auto t0 = static_cast<float> (s_i) / static_cast<float> (sub);
            const auto t1 =
              static_cast<float> (s_i + 1) / static_cast<float> (sub);
            const plan_position_t p0 = road.points[k - 1] + d * t0;
            const plan_position_t p1 = road.points[k - 1] + d * t1;
            if (cleared &&
                (cleared (into_period (p0, out.m_period)) ||
                 cleared (into_period (p1, out.m_period)) ||
                 cleared (into_period (p0 + .5f * (p1 - p0), out.m_period)))) {
              flush ();
              continue;
            }
            if (building && walked >= 240.0f * u::m)
              flush ();
            if (!building)
              start (p0);
            const meters_t h0 = ground (p0) + 0.24f * u::m;
            const meters_t h1 = ground (p1) + 0.24f * u::m;
            const plan_displacement_t o0 = p0 - origin_p;
            const plan_displacement_t o1 = p1 - origin_p;
            const displacement_t a =
              displacement (Vec3 (meters_value (x_of (o0)),
                                  meters_value (h0),
                                  meters_value (z_of (o0))));
            const displacement_t b =
              displacement (Vec3 (meters_value (x_of (o1)),
                                  meters_value (h1),
                                  meters_value (z_of (o1))));
            const meters_t sub_len = length (displacement_value (b - a)) * u::m;
            if (sub_len < 0.1f * u::m)
              continue;
            const direction_t u_sub = unit_direction (
              displacement_value (b - a) / meters_value (sub_len));
            const direction_t d_up = unit_direction (
              cross (direction_value (side), direction_value (u_sub)));
            const displacement_t mid = between (a, b, 0.5f * blend_weight[one]);
            // Twin weathered Nordic duckboard planks side-by-side.
            for (const int pside : { -1, 1 }) {
              box (deck,
                   mid +
                     along (side, static_cast<float> (pside) * 0.16f * u::m),
                   u_sub,
                   side,
                   d_up,
                   0.5f * sub_len - 0.01f * u::m,
                   0.125f * u::m,
                   0.032f * u::m,
                   duckboard_pine,
                   shade_of (0.94f, 0.18f, jitter (++seed)),
                   true);
            }
            if (walked >= next_sleeper) {
              box (dl,
                   a - along (up, 0.14f * u::m),
                   dir,
                   side,
                   up,
                   0.09f * u::m,
                   0.46f * u::m,
                   0.13f * u::m,
                   sleeper_wood,
                   shade_of (0.86f, 0.20f, jitter (++seed)));
              next_sleeper = walked + 2.2f * u::m;
            }
            walked += sub_len;
          }
        }
        flush ();
      }
    }

    // A folded post with a pitched top and a bright insert facing
    // each stream of traffic. Share the edge at each change of
    // finish, so the collar meets the shell without overlapping boxes.
    void marker (render::DrawList& dl,
                 plan_position_t origin,
                 displacement_t base,
                 direction_t dir,
                 direction_t side,
                 int sign) {
      const auto a = along (dir, .032f * u::m);
      const auto b = along (side, .028f * u::m);
      const auto c = along (side, .046f * u::m);
      const std::array shell { a - b, a + b, c, b - a, -a - b, -c };
      const auto top = base + along (up, 1.18f * u::m);
      footing (origin, top, dir, .032f * u::m, .041f * u::m);
      const auto facing = sign > 0 ? side : -side;
      const auto point = [&] (std::size_t k, int row) {
        const auto& p = shell[k % shell.size ()];
        constexpr std::array heights {
          -.40f * u::m, .806f * u::m, .96f * u::m, 1.18f * u::m
        };
        const meters_t tilt =
          row == 3
            ? -.52f * dot (direction_value (facing), displacement_value (p)) *
                u::m
            : meters_t {};
        return base + p + along (up, heights[row] + tilt);
      };
      constexpr std::array bands { snow_pole_white,
                                   snow_pole_collar,
                                   snow_pole_orange };
      const auto clear = proportion_t {};
      dl.material (clear,
                   .43f * proportion[one],
                   .18f * proportion[one],
                   clear,
                   .17f * proportion[one]);
      for (int j = 0; j < 3; ++j) {
        dl.color (bands[j]);
        for (std::size_t i = 0; i < shell.size (); ++i)
          quad (dl,
                point (i, j),
                point (i + 1, j),
                point (i + 1, j + 1),
                point (i, j + 1),
                direction_of (shell[i] + shell[(i + 1) % shell.size ()]));
      }
      quad (dl, point (0, 3), point (1, 3), point (2, 3), point (3, 3), up);
      quad (dl, point (3, 3), point (4, 3), point (5, 3), point (0, 3), up);
      dl.material (clear,
                   .23f * proportion[one],
                   .73f * proportion[one],
                   clear,
                   .09f * proportion[one]);
      for (const int approach : { -1, 1 }) {
        const auto outward = approach > 0 ? dir : -dir;
        const auto p =
          base + along (outward, .035f * u::m) + along (up, .883f * u::m);
        const auto x = along (side, .020f * u::m);
        const auto y = along (up, .049f * u::m);
        dl.color (approach == sign ? DisplayColor { .99f, .98f, .88f }
                                   : DisplayColor { .97f, .60f, .11f });
        quad (dl, p - x - y, p + x - y, p + x + y, p - x + y, outward);
      }
      dl.material (clear, .85f * proportion[one], clear, clear);
    }

    void add_markers (const terrain::Road& road, terrain::WayTier eff_tier) {
      const bool is_highway = eff_tier == terrain::WayTier::Highway;
      const bool hiking = eff_tier == terrain::WayTier::Trail;
      const bool kept = hiking && road.abandoned == age_t::zero ();
      constexpr meters_t between_blazes = Walker::walk_speed * (40.f * u::s);
      const meters_t post_interval =
        is_highway ? 52.0f * u::m : (kept ? between_blazes : 140.f * u::m);
      const meters_t chunk_reach = hiking ? 260.f * u::m : 480.f * u::m;
      const terrain::TierSpec& spec = terrain::tier_spec (eff_tier);
      const meters_t verge_off =
        hiking ? 1.15f * u::m : spec.half_width + spec.shoulder + 0.42f * u::m;

      render::DrawList dl;
      plan_position_t chunk_origin {};
      meters_t radius {};
      bool chunk_open = false;
      meters_t total_walked = 0.0f * u::m;
      meters_t next_mark = post_interval * 0.5f;
      meters_t next_milestone = 1000.0f * u::m;

      const auto flush_chunk = [&] () {
        if (!chunk_open)
          return;
        dl.end ();
        if (!dl.empty ()) {
          out.m_bridges.push_back ({ renderer.create_mesh (dl),
                                     into_period (chunk_origin, out.m_period),
                                     chunk_reach + radius });
          ++out.m_furniture_count;
        }
        dl.clear ();
        chunk_open = false;
      };
      const auto ensure_chunk = [&] (plan_position_t pt) {
        // Culling tests the first stake. Include the farthest stake in
        // its radius, even on a single long survey segment.
        if (chunk_open) {
          const meters_t span = length (pt - chunk_origin);
          if (span <= chunk_reach) {
            radius = std::max (radius, span);
            return;
          }
          flush_chunk ();
        }
        radius = {};
        chunk_origin = pt;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.85f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        dl.begin (render::Prim::Triangles);
        chunk_open = true;
      };

      for (std::size_t k = 1; k < road.points.size (); ++k) {
        const plan_displacement_t d = road.points[k] - road.points[k - 1];
        const meters_t seg =
          std::hypot (meters_value (x_of (d)), meters_value (z_of (d))) * u::m;
        if (seg < 0.2f * u::m)
          continue;
        const bool skip = on_bridge (road, k - 1) || on_bridge (road, k);
        if (skip) {
          while (next_mark <= total_walked + seg)
            next_mark += post_interval;
          while (next_milestone <= total_walked + seg)
            next_milestone += 1000.0f * u::m;
        } else {
          const direction_t dir = unit_direction (normalized (
            Vec3 (meters_value (x_of (d)), 0.0f, meters_value (z_of (d)))));
          const direction_t side = unit_direction (
            Vec3 (-direction_value (dir)[2], 0.0f, direction_value (dir)[0]));

          // Bring a blaze forward to the skyline rather than dropping it
          // down the far slope. Leave at least half a walk between stakes.
          if (kept && total_walked + seg >= between_blazes * .5f &&
              k + 1 < road.heights.size () && next_mark > total_walked + seg &&
              next_mark - (total_walked + seg) <= between_blazes * .5f &&
              road.heights[k] > road.heights[k - 1] &&
              road.heights[k] >= road.heights[k + 1])
            next_mark = total_walked + seg;
          while ((is_highway || hiking) && next_mark <= total_walked + seg) {
            const auto frac = std::clamp (
              meters_value (next_mark - total_walked) / meters_value (seg),
              0.0f,
              1.0f);
            const plan_position_t pt = road.points[k - 1] + d * frac;
            if (is_highway) {
              ensure_chunk (pt);
              // Swedish highway snow-marker reflector poles on both verges.
              for (const int sgn : { -1, 1 }) {
                const plan_position_t at_p =
                  pt +
                  plan_displacement (direction_value (side)[0] *
                                       static_cast<float> (sgn) * verge_off,
                                     direction_value (side)[2] *
                                       static_cast<float> (sgn) * verge_off);
                const meters_t gy = road_ground (at_p);
                const plan_displacement_t off = at_p - chunk_origin;
                const displacement_t base =
                  displacement (Vec3 (meters_value (x_of (off)),
                                      meters_value (gy),
                                      meters_value (z_of (off))));
                marker (dl, chunk_origin, base, dir, side, sgn);
              }
            } else {
              // Stand on the high verge, above the grass and ditch.
              const plan_displacement_t verge = plan (along (side, verge_off));
              const meters_t left = road_ground (pt + verge);
              const meters_t right = road_ground (pt - verge);
              const plan_position_t at_p =
                left >= right ? pt + verge : pt - verge;
              const meters_t gy = std::max (left, right);
              blazes->push_back ({ { at_height (at_p, gy), dir },
                                   shade_of (0.85f, 0.16f, jitter (++seed)),
                                   kept });
            }
            next_mark += post_interval;
          }

          // Carved granite kilometer milestones every 1000 m on Highway &
          // CountryRoad (right verge).
          if (is_highway || eff_tier == terrain::WayTier::CountryRoad) {
            while (next_milestone <= total_walked + seg) {
              const auto frac =
                std::clamp (meters_value (next_milestone - total_walked) /
                              meters_value (seg),
                            0.0f,
                            1.0f);
              const plan_position_t pt = road.points[k - 1] + d * frac;
              ensure_chunk (pt);
              const meters_t ms_off = verge_off + 0.55f * u::m;
              const plan_position_t at_p =
                pt + plan_displacement (-direction_value (side)[0] * ms_off,
                                        -direction_value (side)[2] * ms_off);
              const meters_t gy = road_ground (at_p);
              const plan_displacement_t off = at_p - chunk_origin;
              const displacement_t base =
                displacement (Vec3 (meters_value (x_of (off)),
                                    meters_value (gy),
                                    meters_value (z_of (off))));
              box (dl,
                   base + along (up, 0.36f * u::m),
                   dir,
                   side,
                   up,
                   0.18f * u::m,
                   0.14f * u::m,
                   0.52f * u::m,
                   stone,
                   0.94f * scale_factor[one]);
              box (dl,
                   base + along (up, 0.72f * u::m) + along (side, 0.08f * u::m),
                   dir,
                   side,
                   up,
                   0.12f * u::m,
                   0.08f * u::m,
                   0.18f * u::m,
                   milestone_face,
                   1.0f * scale_factor[one]);
              next_milestone += 1000.0f * u::m;
            }
          }
        }
        total_walked += seg;
      }
      flush_chunk ();
    }

    void add_culverts (const terrain::Road& road, terrain::WayTier eff_tier) {
      const terrain::TierSpec& spec = terrain::tier_spec (eff_tier);
      for (const terrain::RoadCulvert& c : road.culverts) {
        if (c.at >= road.points.size () || c.diameter < 0.2f * u::m)
          continue;
        const std::size_t i0 = c.at > 0 ? c.at - 1 : 0;
        const std::size_t i1 =
          c.at + 1 < road.points.size () ? c.at + 1 : road.points.size () - 1;
        const plan_displacement_t d = road.points[i1] - road.points[i0];
        if (dot (d, d) < 1e-6f * u::m * u::m)
          continue;
        const direction_t dir = unit_direction (normalized (
          Vec3 (meters_value (x_of (d)), 0.0f, meters_value (z_of (d)))));
        const direction_t side = unit_direction (
          Vec3 (-direction_value (dir)[2], 0.0f, direction_value (dir)[0]));
        const plan_position_t origin_p = road.points[c.at];
        const plan_position_t centre = into_period (origin_p, out.m_period);
        // A track can end at a wider road. Its outlet and the back of
        // its masonry must clear both shoulders there.
        const auto lane = road_surface.nearest (origin_p);
        const auto tread = std::max (spec.half_width + spec.shoulder,
                                     lane.half_width + lane.shoulder);
        const meters_t toe_min = tread + .65f * u::m;
        const meters_t road_y = road_ground (origin_p);
        const meters_t inv_y =
          terrain::surface_elevation_value (c.invert) * u::m;
        // Only build masonry culvert headwalls where genuine embankment fill
        // sits above the pipe invert so no headwall ever rises above the
        // road.
        const meters_t cover = road_y - inv_y;
        if (cover < 0.85f * u::m)
          continue;
        const meters_t diam = std::clamp (
          std::min (c.diameter, cover * 0.72f), 0.45f * u::m, 2.2f * u::m);
        const meters_t wall_hw = 0.5f * diam + 0.72f * u::m;
        const meters_t pipe_r = 0.5f * diam + 0.09f * u::m;
        const meters_t bore_r = 0.44f * diam;

        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        const CrossingMaterials sheet (renderer, dl);
        dl.begin (render::Prim::Triangles);
        meters_t logged_toe = toe_min;
        int logged_sgn = 1;
        for (const int sgn : { -1, 1 }) {
          const auto fs = static_cast<float> (sgn);
          const direction_t out_n = sgn > 0 ? side : -side;
          // March outward down the graded embankment slope until the slope
          // descends to the culvert crown so the masonry headwall seats
          // directly into the fill as a retaining face.
          meters_t toe_off = toe_min;
          meters_t best_gy = 1e9f * u::m;
          bool daylight = false;
          for (int step = 0; step <= 26; ++step) {
            const meters_t probe_off =
              toe_min + static_cast<float> (step) * 0.5f * u::m;
            const plan_position_t probe_p =
              origin_p +
              plan_displacement (fs * direction_value (side)[0] * probe_off,
                                 fs * direction_value (side)[2] * probe_off);
            // The broad near-field triangles can carry a bank well past
            // the nominal verge. Find daylight on the same triangles as
            // the wheel contact, before any fine tiles have streamed in.
            const meters_t gy =
              mov::mesh_triangle (surface, probe_p, nullptr, &road_surface)
                .height;
            if (gy < best_gy) {
              best_gy = gy;
              toe_off = probe_off;
            }
            if (gy <= inv_y + 0.62f * diam) {
              toe_off = probe_off;
              best_gy = gy;
              daylight = true;
              break;
            }
          }
          if (!daylight && best_gy > inv_y + diam + 0.35f * u::m)
            continue;
          const meters_t local_inv =
            std::min (road_y - diam - 0.32f * u::m,
                      std::max (inv_y, best_gy - 0.32f * diam));
          const meters_t pipe_mid_y = local_inv + 0.5f * diam;
          const meters_t wall_bot = local_inv - 0.75f * u::m;
          const meters_t wall_top =
            std::min (local_inv + diam + 0.30f * u::m, road_y - 0.14f * u::m);
          if (wall_top <= pipe_mid_y + 0.25f * diam)
            continue;
          if (sgn > 0 || !daylight) {
            logged_toe = toe_off;
            logged_sgn = sgn;
          }
          const auto wall_depth =
            std::min (.58f * diam + .22f * u::m, toe_off - tread - .12f * u::m);
          const meters_t wall_mid_off = toe_off - 0.5f * wall_depth;
          const auto mid = along (side, fs * wall_mid_off);
          footing (
            centre, mid + along (up, wall_top), dir, wall_hw, .5f * wall_depth);
          // The channel may dip well below the invert between stations.
          // Sink only the bottom course so the rest keep their size.
          const auto bed =
            std::min (wall_bot, lowest (origin_p + plan (mid)) - .3f * u::m);
          const int courses = 4;
          const meters_t course_h = (wall_top - wall_bot) / courses;
          for (int c_idx = 0; c_idx < courses; ++c_idx) {
            const meters_t cy =
              wall_bot + (static_cast<float> (c_idx) + 0.5f) * course_h;
            const auto sink = c_idx == 0 ? .5f * (wall_bot - bed) : meters_t {};
            box (dl,
                 mid + along (up, cy - sink),
                 dir,
                 side,
                 up,
                 wall_hw,
                 0.5f * wall_depth,
                 0.485f * course_h + sink,
                 stone,
                 shade_of (0.82f, 0.16f, jitter (++seed)),
                 false,
                 sheet.concrete);
          }
          // Separate capstones. The lip throws a narrow shadow on the
          // face. Use local variation so the other bridges keep their
          // sequence of timber cuts.
          const auto lip = .06f * u::m;
          const auto width = wall_hw + lip;
          const int blocks = diam > 1.2f * u::m ? 5 : 3;
          const auto size = 2.f * width / blocks;
          for (int k = 0; k < blocks; ++k) {
            const auto variation = jitter (seed * 71u + k);
            const auto thick =
              (.12f + .035f * variation.numerical_value_in (one)) * u::m;
            box (dl,
                 along (side, fs * (wall_mid_off + .025f * u::m)) +
                   along (dir, (static_cast<float> (k) + .5f) * size - width) +
                   along (up, wall_top + .5f * thick),
                 dir,
                 side,
                 up,
                 .5f * size - .009f * u::m,
                 .5f * wall_depth + lip,
                 .5f * thick,
                 { .535f, .458f, .37f },
                 shade_of (.74f, .31f, variation),
                 false,
                 sheet.concrete);
          }
          // Low granite cheek wing-walls framing the stream mouth.
          const meters_t wing_top = local_inv + 0.68f * diam;
          const meters_t wing_hh = 0.5f * (wing_top - bed);
          for (const auto ws : { -1.0f, 1.0f }) {
            const auto wing = along (side, fs * (toe_off + .32f * u::m)) +
                              along (dir, ws * (wall_hw - .1f * u::m));
            footing (centre,
                     wing + along (up, wing_top),
                     side,
                     .36f * u::m,
                     .16f * u::m);
            box (dl,
                 wing + along (up, bed + wing_hh),
                 dir,
                 side,
                 up,
                 0.16f * u::m,
                 0.36f * u::m,
                 wing_hh,
                 stone,
                 shade_of (0.80f, 0.14f, jitter (++seed)),
                 false,
                 sheet.concrete);
            box (dl,
                 along (side, fs * (toe_off + 0.33f * u::m)) +
                   along (dir, ws * (wall_hw - 0.10f * u::m)) +
                   along (up, wing_top + 0.04f * u::m),
                 dir,
                 side,
                 up,
                 0.19f * u::m,
                 0.39f * u::m,
                 0.04f * u::m,
                 stone,
                 0.92f * scale_factor[one],
                 false,
                 sheet.concrete);
          }
          // A cast collar with an inner return. Put the dark closure
          // just ahead of the headwall, 31 cm behind the mouth.
          const int sides = diam < .85f * u::m ? 18 : 28;
          const displacement_t c_back =
            along (side, fs * (toe_off - 0.08f * u::m)) +
            along (up, pipe_mid_y);
          const displacement_t c_front =
            along (side, fs * (toe_off + 0.32f * u::m)) +
            along (up, pipe_mid_y);
          const displacement_t c_bore =
            along (side, fs * (toe_off + 0.01f * u::m)) +
            along (up, pipe_mid_y);
          for (int k = 0; k < sides; ++k) {
            const radians_t a0 =
              6.2831853f * static_cast<float> (k) / sides * u::rad;
            const radians_t a1 =
              6.2831853f * static_cast<float> (k + 1) / sides * u::rad;
            const auto ca0 = libm::cos (a0);
            const auto sa0 = libm::sin (a0);
            const auto ca1 = libm::cos (a1);
            const auto sa1 = libm::sin (a1);
            const displacement_t r0 =
              along (dir, ca0 * pipe_r) + along (up, sa0 * pipe_r);
            const displacement_t r1 =
              along (dir, ca1 * pipe_r) + along (up, sa1 * pipe_r);
            const displacement_t b0 =
              along (dir, ca0 * bore_r) + along (up, sa0 * bore_r);
            const displacement_t b1 =
              along (dir, ca1 * bore_r) + along (up, sa1 * bore_r);
            const direction_t rn = unit_direction (
              normalized (direction_value (dir) * (0.5f * (ca0 + ca1)) +
                          direction_value (up) * (0.5f * (sa0 + sa1))));
            dl.color (scale_display (concrete, .9f * scale_factor[one]));
            quad (dl,
                  c_back + r0,
                  c_front + r0,
                  c_front + r1,
                  c_back + r1,
                  rn,
                  nullptr,
                  sheet.concrete);
            dl.color (concrete);
            quad (dl,
                  c_front + r0,
                  c_front + b0,
                  c_front + b1,
                  c_front + r1,
                  out_n,
                  nullptr,
                  sheet.concrete);
            dl.color ({ .32f, .315f, .29f });
            dl.occlusion (.48f * proportion[one]);
            quad (dl,
                  c_front + b0,
                  c_bore + b0,
                  c_bore + b1,
                  c_front + b1,
                  -rn,
                  nullptr,
                  sheet.concrete);
            dl.surface_detail (Detail::Solid);
            dl.occlusion (.08f * proportion[one]);
            dl.color (culvert_bore);
            dl.normal (out_n);
            dl.vertex (displacement_value (c_bore));
            if (sgn > 0) {
              dl.vertex (displacement_value (c_bore + b0));
              dl.vertex (displacement_value (c_bore + b1));
            } else {
              dl.vertex (displacement_value (c_bore + b1));
              dl.vertex (displacement_value (c_bore + b0));
            }
            dl.occlusion (1.f * proportion[one]);
          }
        }
        dl.end ();
        if (!dl.empty ()) {
          if (!logged_culvert && diam >= 0.8f * u::m) {
            logged_culvert = true;
            std::cerr << "moppe: bridges: a culvert at "
                      << meters_value (x_of (centre)) << ' '
                      << meters_value (inv_y + 0.5f * diam) << ' '
                      << meters_value (z_of (centre)) << " (diam "
                      << meters_value (diam) << " m, side "
                      << direction_value (side)[0] * logged_sgn << ' '
                      << direction_value (side)[2] * logged_sgn << ", toe "
                      << meters_value (logged_toe) << " m)\n";
          }
          out.m_bridges.push_back (
            { renderer.create_mesh (dl), centre, 360.0f * u::m });
          ++out.m_culvert_count;
        }
      }
    }

    static terrain::WayTier tier (const terrain::Road& road) {
      return road.tier != terrain::WayTier::Count
               ? road.tier
               : (road.kind == terrain::Road::Kind::Footpath
                    ? terrain::WayTier::Trail
                    : terrain::WayTier::CountryRoad);
    }

    static bool trail (const terrain::Road& road) {
      const auto t = tier (road);
      return t == terrain::WayTier::Trail || t == terrain::WayTier::FaintPath;
    }

    // Flexible course poles, in pairs so even the blind side of a
    // takeoff reads against the sky. The checkerboards face up-course.
    void add_course (const terrain::DownhillRun& run) {
      render::DrawList dl;
      dl.lit (true);
      dl.fogged (true);
      dl.begin (render::Prim::Triangles);
      const auto& line = run.points;
      const auto origin = line[line.size () / 2];
      constexpr DisplayColor orange { 1.f, .285f, .035f };
      constexpr DisplayColor blue { .055f, .39f, .66f };
      constexpr DisplayColor cream { .99f, .95f, .8f };
      constexpr DisplayColor ink { .085f, .108f, .125f };
      enum class Gate { Start, Lip, Landing };
      const auto gate = [&] (std::size_t i, Gate kind) {
        const auto d = direction_of (line[i + 1] - line[i - 1]);
        const auto dir = unit_direction (lift (plan_value (d)));
        const auto across = plan_unit_direction (
          Vec2 (-plan_value (d).z (), plan_value (d).x ()));
        const auto side = unit_direction (lift (plan_value (across)));
        const bool low = kind == Gate::Landing;
        const auto start = kind == Gate::Start;
        const auto top = (start ? 4.4f : low ? .85f : 1.75f) * u::m;
        const auto colour = low ? blue : orange;
        const auto ground = road_ground (line[i]);
        if (start) {
          const auto head = displacement (
            lift (plan_value (line[i] - origin), meters_value (ground + top)));
          box (dl,
               head - along (up, .42f * u::m),
               dir,
               side,
               up,
               .08f * u::m,
               run.half_width,
               .42f * u::m,
               orange);
          const int columns = run.rally ? 24 : 16;
          const auto square = 2.f * run.half_width / float (columns);
          for (int col = 0; col < columns; ++col)
            for (int row = 0; row < 2; ++row) {
              const auto centre =
                head + along (side, (col + .5f) * square - run.half_width) -
                along (up, .12f * u::m + (row + .5f) * square);
              box (dl,
                   centre,
                   dir,
                   side,
                   up,
                   .09f * u::m,
                   square * .5f,
                   square * .5f,
                   (row + col) % 2 ? cream : ink);
            }
        }
        for (const auto offset : { -run.half_width, run.half_width }) {
          const auto sign = offset / run.half_width;
          const auto at = line[i] + along (across, offset);
          const auto base = displacement (
            lift (plan_value (at - origin),
                  meters_value (start ? ground : road_ground (at))));
          const auto stripe = [&] (meters_t a, meters_t b, DisplayColor c) {
            box (dl,
                 base + along (up, .5f * (a + b)),
                 dir,
                 side,
                 up,
                 .05f * u::m,
                 .05f * u::m,
                 .5f * (b - a),
                 c);
          };
          stripe (-.55f * u::m, top - .62f * u::m, start ? orange : ink);
          stripe (top - .62f * u::m, top - .45f * u::m, cream);
          stripe (top - .45f * u::m, top, colour);
          if (low)
            continue;
          // Two broad orange bands on takeoff pennants. Start and
          // finish carry four rows of alternating squares instead.
          const int columns = start ? 3 : 1;
          const int rows = start ? 4 : 3;
          const auto x = start ? .21f * u::m : .47f * u::m;
          const auto y = start ? .21f * u::m : .15f * u::m;
          for (int r = 0; r < rows; ++r)
            for (int c = 0; c < columns; ++c) {
              const auto centre =
                base + along (side, sign * (.05f * u::m + (c + .5f) * x)) +
                along (up, top - (r + .5f) * y);
              box (dl,
                   centre,
                   dir,
                   side,
                   up,
                   .012f * u::m,
                   x * .5f,
                   y * .5f,
                   (r + c) % 2 ? cream
                   : start     ? ink
                               : colour);
            }
        }
      };
      gate (terrain::downhill_start_gate, Gate::Start);
      if (run.rally) {
        // Blue edge posts every 20 m. Orange pennants warn of tight bends.
        for (std::size_t i = 21; i + 21 < line.size (); i += 10) {
          const auto in = direction_of (line[i] - line[i - 10]);
          const auto out = direction_of (line[i + 10] - line[i]);
          const bool tight = dot (plan_value (in), plan_value (out)) < .93f;
          gate (i, tight ? Gate::Lip : Gate::Landing);
        }
      }
      for (const auto& jump : run.jumps) {
        gate (jump.lip, Gate::Lip);
        gate (jump.landing, Gate::Landing);
      }
      dl.end ();
      out.m_bridges.push_back ({ renderer.create_mesh (dl),
                                 into_period (origin, out.m_period),
                                 .55f * run.length + 280.f * u::m });
      ++out.m_furniture_count;
    }

    void add_road (std::size_t index, const terrain::Road& road) {
      const auto eff_tier = tier (road);
      const bool is_foot = trail (road);
      add_spans (index, road, eff_tier, is_foot);
      if (road.points.size () < 2)
        return;
      if (is_foot && stream_water)
        add_footbridges (road);
      if (eff_tier == terrain::WayTier::Highway ||
          eff_tier == terrain::WayTier::CountryRoad ||
          eff_tier == terrain::WayTier::Trail)
        add_markers (road, eff_tier);
      if (!is_foot && !road.culverts.empty ())
        add_culverts (road, eff_tier);
    }

    void report () const {
      if (out.m_bridge_count > 0 || out.m_furniture_count > 0 ||
          out.m_culvert_count > 0) {
        std::cerr << "moppe: bridges: " << out.m_bridge_count << " ("
                  << hw_bridges << " highway, " << cr_bridges << " country, "
                  << ft_bridges << " track, " << tr_bridges << " foot); "
                  << out.m_culvert_count << " culverts; "
                  << out.m_furniture_count << " roadside craft chunks"
                  << std::endl;
      }
    }
  };

  void BridgeSurface::rebuild (render::Renderer& renderer,
                               const map::SurfaceGeometry& surface,
                               const terrain::RoadNetwork& roads,
                               const terrain::RoadSurface& road_surface,
                               const StreamWaterQuery& stream_water) {
    begin_rebuild (renderer, surface, roads, road_surface, stream_water)
      .finish ();
  }

  BuildSteps
  BridgeSurface::begin_rebuild (render::Renderer& renderer,
                                const map::SurfaceGeometry& surface,
                                const terrain::RoadNetwork& roads,
                                const terrain::RoadSurface& road_surface,
                                StreamWaterQuery stream_water,
                                std::span<const terrain::DownhillRun> runs,
                                std::vector<TrailBlaze>* later) {
    m_bridges.clear ();
    m_footings.clear ();
    m_footing_reach = {};
    m_lanterns.clear ();
    m_bridge_count = 0;
    m_boardwalks.clear ();
    m_furniture_count = 0;
    m_culvert_count = 0;
    m_period = plan_extent (surface.domain ().period_x (),
                            surface.domain ().period_z ());
    if (!m_timber && !roads.roads.empty ())
      m_timber = load_tiled_tga (renderer, "textures/weathered-timber.tga");
    m_trails = std::make_shared<TrailBridges> (m_period);
    std::vector<TrailBlaze> standalone;
    Builder builder { *this,        renderer,     surface,
                      road_surface, stream_water, later ? later : &standalone };
    for (std::size_t i = 0; i < roads.roads.size (); ++i) {
      builder.add_road (i, roads.roads[i]);
      co_await std::suspend_always {};
    }
    for (const auto& run : runs)
      builder.add_course (run);
    if (!later)
      paint_trails (renderer, standalone).finish ();
    std::ranges::sort (
      m_footings, {}, [] (const auto& c) { return x_of (c.at); });
    builder.report ();
    add_guardrails (road_surface);
  }

  BuildSteps BridgeSurface::paint_trails (render::Renderer& renderer,
                                          std::span<const TrailBlaze> marks,
                                          const MarketDay* day) {
    constexpr auto m = u::m;
    constexpr auto reach = 260.f * m;
    render::DrawList dl;
    const auto up = unit_direction (Vec3 (0, 1, 0));
    std::optional<plan_position_t> origin;
    meters_t radius {};
    const auto flush = [&] {
      if (!origin)
        return;
      dl.end ();
      m_bridges.push_back ({ renderer.create_mesh (dl),
                             into_period (*origin, m_period),
                             reach + radius });
      ++m_furniture_count;
      dl.clear ();
      origin.reset ();
      radius = {};
    };
    int batch = 0;
    for (const auto& mark : marks) {
      if (++batch == 128) {
        batch = 0;
        co_await std::suspend_always {};
      }
      std::optional<SiteFrame> post;
      if (day)
        for (const auto& h : day->halls)
          if (h.arcade && (post = h.arcade->waypost (mark.stake.at, m_period)))
            break;
      // Retired markers have no paint. Leave the old wood at the
      // verge, but do not plant a dead stake inside a new building.
      if (post && !mark.kept)
        continue;
      const auto& base = post ? *post : mark.stake;
      if (origin && length (plan (base.at) - *origin) > reach)
        flush ();
      if (!origin) {
        origin = plan (base.at);
        dl.lit (true);
        dl.fogged (true);
        dl.material (0, .85f, 0);
        dl.begin (render::Prim::Triangles);
      }
      const auto foot = base.at - at_height (*origin, {});
      radius = std::max (radius, length (plan (foot)));
      const auto band = [&] (meters_t bottom,
                             meters_t top,
                             DisplayColor colour,
                             scale_factor_t shade = 1.f * scale_factor[one]) {
        const auto r = (post ? .108f : .075f) * m;
        box (dl,
             foot + along (up, (top + bottom) / 2),
             base.forward,
             base.across (),
             up,
             r,
             r,
             (top - bottom) / 2,
             colour,
             shade);
      };
      if (post) {
        if (environment ("MOPPE_MARKET_TRACE"))
          std::cerr << "moppe: trail blaze on a column at "
                    << meters_value (x_of (base.at)) << " "
                    << meters_value (z_of (base.at)) << '\n';
        band (1.10f * m, 1.19f * m, snow_pole_white);
        band (1.19f * m, 1.39f * m, trail_blaze_red);
      } else {
        band (-.30f * m, 1.20f * m, rail, mark.shade);
        band (1.20f * m, 1.40f * m, mark.kept ? snow_pole_white : rail);
        band (1.40f * m, 1.80f * m, mark.kept ? trail_blaze_red : heartwood);
      }
    }
    flush ();
  }

  void BridgeSurface::lay_boardwalks (render::Renderer& renderer,
                                      const map::SurfaceGeometry& surface,
                                      const terrain::RoadNetwork& roads,
                                      const TrailTest& is_bog,
                                      const TrailTest& cleared) {
    m_boardwalks.clear ();
    if (!m_road_surface || !is_bog)
      return;
    Builder builder { *this, renderer, surface, *m_road_surface, {} };
    for (const auto& road : roads.roads)
      if (Builder::trail (road))
        builder.add_boardwalks (road, is_bog, cleared);
    if (!m_boardwalks.empty ())
      std::cerr << "moppe: " << m_boardwalks.size () << " bog boardwalks\n";
  }

  void BridgeSurface::add_guardrails (const terrain::RoadSurface& roads) {
    m_road_surface = &roads;
    m_guardrail_chunks.clear ();
    constexpr std::size_t spans_a_mesh = 40;
    std::uint32_t seed = 0x67726c73U;
    const auto& runs = roads.guardrails ();
    for (std::size_t r = 0; r < runs.size (); ++r) {
      const std::size_t n = runs[r].posts.size ();
      for (std::size_t first = 0; first + 1 < n; first += spans_a_mesh) {
        const std::size_t last = std::min (n - 1, first + spans_a_mesh);
        m_guardrail_chunks.push_back ({
          .run_index = r,
          .first = first,
          .last = last,
          .seed = seed,
          .centre = into_period (runs[r].posts[first].at, m_period),
        });
        const std::size_t spans = last - first;
        const std::size_t posts = last - (first == 0 ? 0 : first + 1) + 1;
        seed += static_cast<std::uint32_t> (spans + posts);
      }
    }
  }

  render::MeshPtr
  BridgeSurface::build_guardrail_chunk (render::Renderer& renderer,
                                        const GuardrailChunk& chunk) const {
    if (!m_road_surface ||
        chunk.run_index >= m_road_surface->guardrails ().size ())
      return {};
    const terrain::Guardrail& run =
      m_road_surface->guardrails ()[chunk.run_index];
    const std::size_t n = run.posts.size ();
    const std::size_t first = chunk.first;
    const std::size_t last = chunk.last;
    std::uint32_t seed = chunk.seed;

    constexpr DisplayColor steel { 0.60f, 0.62f, 0.63f };
    constexpr DisplayColor post_steel { 0.48f, 0.50f, 0.51f };
    struct Fold {
      meters_t rise;
      meters_t out;
    };
    constexpr Fold section[] = {
      { -0.155f * u::m, 0.0f * u::m },   { -0.105f * u::m, 0.083f * u::m },
      { -0.045f * u::m, 0.083f * u::m }, { 0.0f * u::m, 0.035f * u::m },
      { 0.045f * u::m, 0.083f * u::m },  { 0.105f * u::m, 0.083f * u::m },
      { 0.155f * u::m, 0.0f * u::m },
    };
    const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    render::DrawList dl;
    const CrossingMaterials coating (renderer, dl);
    const auto beam_span = [&] (render::DrawList& dl,
                                const displacement_t& a,
                                const direction_t& oa,
                                const displacement_t& b,
                                const direction_t& ob,
                                scale_factor_t shade) {
      dl.color (scale_display (steel, shade));
      const Vec3 toward = -(direction_value (oa) + direction_value (ob));
      for (std::size_t j = 0; j + 1 < std::size (section); ++j) {
        const auto [h0, d0] = section[j];
        const auto [h1, d1] = section[j + 1];
        const direction_t facing = unit_direction (
          normalized (toward * meters_value (h1 - h0) -
                      direction_value (up) * meters_value (d1 - d0) * 2.0f));
        quad (dl,
              a - along (oa, d0) + along (up, h0),
              b - along (ob, d0) + along (up, h0),
              b - along (ob, d1) + along (up, h1),
              a - along (oa, d1) + along (up, h1),
              facing,
              nullptr,
              coating.zinc);
        const meters_t sheet = 0.004f * u::m;
        quad (dl,
              a - along (oa, d0 - sheet) + along (up, h0),
              b - along (ob, d0 - sheet) + along (up, h0),
              b - along (ob, d1 - sheet) + along (up, h1),
              a - along (oa, d1 - sheet) + along (up, h1),
              -facing,
              nullptr,
              coating.zinc);
      }
    };
    const auto line = [&] (std::size_t i, const plan_position_t& origin) {
      const terrain::Guardrail::Post& p = run.posts[i];
      const Vec2& at = plan_value (p.at);
      const Vec2& o = plan_value (origin);
      return displacement (Vec3 (at.x () - o.x (),
                                 terrain::surface_elevation_value (p.rail),
                                 at.z () - o.z ()));
    };
    const auto out = [&] (std::size_t i) {
      const Vec2& o = plan_value (run.posts[i].out);
      return unit_direction (Vec3 (o.x (), 0.0f, o.z ()));
    };
    const plan_position_t origin = run.posts[first].at;
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);
    for (std::size_t i = first + 1; i <= last; ++i)
      beam_span (dl,
                 line (i - 1, origin),
                 out (i - 1),
                 line (i, origin),
                 out (i),
                 shade_of (0.9f, 0.12f, jitter (++seed)));
    for (const std::size_t end : { std::size_t (0), n - 1 }) {
      if (end < first || end > last)
        continue;
      const std::size_t inner = end == 0 ? 1 : n - 2;
      const displacement_t p = line (end, origin);
      const direction_t o = out (end);
      const displacement_t back = p - line (inner, origin);
      const meters_t back_horiz = libm::hypot (x_of (back), z_of (back));
      const direction_t away =
        back_horiz > 1e-4f * u::m
          ? unit_direction (
              Vec3 ((x_of (back) / back_horiz).numerical_value_in (one),
                    0.0f,
                    (z_of (back) / back_horiz).numerical_value_in (one)))
          : unit_direction (cross (direction_value (up), direction_value (o)));
      const meters_t buried =
        terrain::surface_elevation_value (run.posts[end].foot) * u::m -
        0.12f * u::m;
      const meters_t p_y = displacement_value (p)[1] * u::m;
      const displacement_t mid = p + along (away, 2.0f * u::m) +
                                 along (o, 0.15f * u::m) +
                                 along (up, 0.6f * (buried - p_y));
      const Vec3 reach = displacement_value (p + along (away, 4.0f * u::m) +
                                             along (o, 0.45f * u::m));
      const displacement_t tip =
        displacement (Vec3 (reach[0], meters_value (buried), reach[2]));
      beam_span (dl, p, o, mid, o, 0.92f * scale_factor[one]);
      beam_span (dl, mid, o, tip, o, 0.92f * scale_factor[one]);
    }
    const std::size_t first_post = first == 0 ? 0 : first + 1;
    for (std::size_t i = first_post; i <= last; ++i) {
      const displacement_t p = line (i, origin);
      const direction_t o = out (i);
      const direction_t t =
        unit_direction (cross (direction_value (up), direction_value (o)));
      const meters_t foot =
        terrain::surface_elevation_value (run.posts[i].foot) * u::m -
        0.4f * u::m;
      const meters_t top = displacement_value (p)[1] * u::m + 0.12f * u::m;
      const Vec3 base = displacement_value (p + along (o, 0.17f * u::m));
      box (dl,
           displacement (
             Vec3 (base[0], meters_value (0.5f * (foot + top)), base[2])),
           o,
           t,
           up,
           0.05f * u::m,
           0.06f * u::m,
           0.5f * (top - foot),
           post_steel,
           shade_of (0.9f, 0.15f, jitter (++seed)),
           false,
           coating.zinc);
      box (dl,
           p + along (o, 0.065f * u::m),
           o,
           t,
           up,
           0.055f * u::m,
           0.04f * u::m,
           0.1f * u::m,
           post_steel,
           0.8f * scale_factor[one],
           false,
           coating.zinc);
    }
    dl.end ();
    return renderer.create_mesh (dl);
  }

  void BridgeSurface::clear () {
    m_trails.reset ();
    m_bridges.clear ();
    m_footings.clear ();
    m_footing_reach = {};
    m_boardwalks.clear ();
    m_guardrail_chunks.clear ();
    m_timber.reset ();
    m_lanterns.clear ();
    m_bridge_count = 0;
    m_furniture_count = 0;
    m_culvert_count = 0;
    m_road_surface = nullptr;
  }

  void
  BridgeSurface::ground_contacts (std::vector<render::GroundContact>& contacts,
                                  position_t eye) const {
    // Several thousand culverts and piers in an 80 km world. Search
    // just the intersecting strips, including when a strip wraps.
    if (m_footings.empty ())
      return;
    const auto visit = [&] (meters_t lo, meters_t hi) {
      const auto first = std::ranges::lower_bound (
        m_footings, lo, {}, [] (const auto& c) { return x_of (c.at); });
      for (auto i = first; i != m_footings.end () && x_of (i->at) <= hi; ++i) {
        auto c = *i;
        c.at = terrain::nearest_image (c.at, eye, m_period);
        const auto limit = 25.f * u::m + c.half_length + c.radius;
        if (abs (z_of (c.at) - z_of (eye)) < limit &&
            abs (x_of (c.at) - x_of (eye)) < limit)
          contacts.push_back (c);
      }
    };
    const auto x = x_of (into_period (plan (eye), m_period));
    const auto width = x_of (m_period);
    const auto lo = x - m_footing_reach, hi = x + m_footing_reach;
    if (hi - lo >= width) {
      visit ({}, width);
      return;
    }
    visit (lo, hi);
    if (lo < meters_t {})
      visit (lo + width, width);
    if (hi >= width)
      visit ({}, hi - width);
  }

  void BridgeSurface::draw (render::Renderer& renderer,
                            const position_t& camera) const {
    if (x_of (m_period) <= 0.0f * u::m || z_of (m_period) <= 0.0f * u::m)
      return;
    const plan_position_t eye = plan (camera);
    const auto draw_near = [&] (const Bridge& bridge) {
      // The mesh's image nearest the camera.
      const plan_position_t image =
        terrain::nearest_image (bridge.centre, eye, m_period);
      const plan_displacement_t d = image - eye;
      if (dot (d, d) > bridge.reach * bridge.reach)
        return;
      renderer.draw_mesh (
        *bridge.mesh,
        Mat4::translation (position_value (at_height (image, 0.0f * u::m))),
        0);
    };
    for (const Bridge& bridge : m_bridges)
      draw_near (bridge);
    for (const Bridge& walk : m_boardwalks)
      draw_near (walk);
    constexpr meters_t guardrail_load_reach = 950.0f * u::m;
    constexpr meters_t guardrail_evict_reach = 1200.0f * u::m;
    constexpr square_meters_t load_r2 =
      guardrail_load_reach * guardrail_load_reach;
    constexpr square_meters_t evict_r2 =
      guardrail_evict_reach * guardrail_evict_reach;
    for (const GuardrailChunk& chunk : m_guardrail_chunks) {
      const plan_position_t image =
        terrain::nearest_image (chunk.centre, eye, m_period);
      const plan_displacement_t d = image - eye;
      const square_meters_t d2 = dot (d, d);
      if (d2 > evict_r2) {
        chunk.mesh.reset ();
        continue;
      }
      if (d2 > load_r2)
        continue;
      if (!chunk.mesh)
        chunk.mesh = build_guardrail_chunk (renderer, chunk);
      if (chunk.mesh)
        renderer.draw_mesh (
          *chunk.mesh,
          Mat4::translation (position_value (at_height (image, 0.0f * u::m))),
          0);
    }
  }

  void BridgeSurface::draw_glows (render::Renderer& renderer,
                                  const position_t& camera,
                                  proportion_t daylight,
                                  seconds_t time) const {
    if (m_lanterns.empty () || x_of (m_period) <= 0.0f * u::m ||
        z_of (m_period) <= 0.0f * u::m)
      return;
    const proportion_t dusk =
      (1.0f - smoothstep (0.14f, 0.72f, daylight.numerical_value_in (one))) *
      proportion[one];
    if (dusk <= 0.02f * proportion[one])
      return;

    SpriteBatch batch (renderer);
    auto& dl = batch.list ();

    constexpr meters_t reach = 1150.0f * u::m;
    const square_meters_t reach2 = reach * reach;
    const auto dusk_n = dusk.numerical_value_in (one);
    for (std::size_t i = 0; i < m_lanterns.size (); ++i) {
      const position_t near =
        terrain::nearest_image (m_lanterns[i], camera, m_period);
      const displacement_t delta = camera - near;
      if (dot (delta, delta) > reach2)
        continue;
      const radians_t phase = static_cast<float> (i) * 1.41f * u::rad;
      const scale_factor_t flicker =
        (1.0f + 0.025f * std::sin (seconds_value (time) * 6.2f +
                                   radians_value (phase))) *
        scale_factor[one];
      const auto fl = flicker.numerical_value_in (one);
      const position_t lit_pos =
        length2 (displacement_value (delta)) > 1e-4f
          ? near + quantity_cast<isq::position_vector> (
                     along (direction_of (delta), 0.14f * u::m))
          : near;
      mesh_primitives::emit_halo (dl,
                                  camera,
                                  lit_pos,
                                  (0.15f + 0.05f * dusk_n) * u::m,
                                  DisplayColor (1.0f, 0.94f, 0.72f),
                                  std::clamp (0.86f * dusk_n * fl, 0.0f, 1.0f) *
                                    proportion[one]);
      mesh_primitives::emit_halo (dl,
                                  camera,
                                  lit_pos,
                                  (0.36f + 0.18f * dusk_n) * u::m,
                                  DisplayColor (1.0f, 0.74f, 0.34f),
                                  std::clamp (0.19f * dusk_n * fl, 0.0f, 1.0f) *
                                    proportion[one]);
      mesh_primitives::emit_halo (
        dl,
        camera,
        lit_pos,
        (0.68f + 0.28f * dusk_n) * u::m,
        DisplayColor (1.0f, 0.62f, 0.22f),
        std::clamp (0.075f * dusk_n * fl, 0.0f, 1.0f) * proportion[one]);
    }
    batch.draw ();
  }
}
