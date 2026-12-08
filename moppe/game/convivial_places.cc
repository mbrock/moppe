#include <moppe/game/convivial_places.hh>

#include <moppe/color.hh>
#include <moppe/correct_math.hh>
#include <moppe/game/kiosk_map.hh>
#include <moppe/game/tiled_texture.hh>
#include <moppe/game/wayside_model.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>

namespace moppe::game {
  namespace {
    namespace cp {
      const direction_t k_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t k_north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

      direction_t level_dir (const direction_t& d) {
        const auto& v = direction_value (d);
        const auto flat = Vec3 (v[0], 0.0f, v[2]);
        return length2 (flat) > 1e-6f ? unit_direction (normalized (flat))
                                      : k_north;
      }

      direction_t left_of (const direction_t& forward) {
        const auto& f = direction_value (forward);
        return unit_direction (Vec3 (f[2], 0.0f, -f[0]));
      }

      direction_t from_plan (const plan_direction_t& d) {
        const auto& p = plan_value (d);
        return level_dir (unit_direction (Vec3 (p.x (), 0.0f, p.z ())));
      }

      Mat4 prop_frame (const position_t& origin,
                       const direction_t& forward,
                       scale_factor_t scale) {
        const direction_t fwd = level_dir (forward);
        const direction_t lft = left_of (fwd);
        const auto s = scale.numerical_value_in (one);
        return Mat4::translation (position_value (origin)) *
               Mat4::basis (direction_value (lft) * s,
                            direction_value (k_up) * s,
                            direction_value (fwd) * s);
      }

      void emit_tri (render::DrawList& dl,
                     const position_t& a,
                     const position_t& b,
                     const position_t& c) {
        const auto area = cross (b - a, c - a);
        const auto n = area.numerical_value_in (u::m * u::m);
        if (length2 (n) < 1e-12f)
          return;
        dl.normal (unit_direction (normalized (n)));
        dl.vertex (a);
        dl.vertex (b);
        dl.vertex (c);
      }

      position_t shift (const position_t& p, const displacement_t& d) {
        return position (position_value (p) + displacement_value (d));
      }

      // Oriented box in local prop metres, centered at `center`, with axes
      // `(ax, ay, az)` and full extents `(sx, sy, sz)`.
      void emit_box (render::DrawList& dl,
                     DisplayColor colour,
                     const position_t& center,
                     const direction_t& ax,
                     const direction_t& ay,
                     const direction_t& az,
                     const spatial_extent_t& size) {
        dl.color (colour);
        const displacement_t ex = along (ax, 0.5f * x_of (size));
        const displacement_t ey = along (ay, 0.5f * y_of (size));
        const displacement_t ez = along (az, 0.5f * z_of (size));
        const position_t v000 = shift (center, -ex - ey - ez);
        const position_t v100 = shift (center, ex - ey - ez);
        const position_t v010 = shift (center, -ex + ey - ez);
        const position_t v110 = shift (center, ex + ey - ez);
        const position_t v001 = shift (center, -ex - ey + ez);
        const position_t v101 = shift (center, ex - ey + ez);
        const position_t v011 = shift (center, -ex + ey + ez);
        const position_t v111 = shift (center, ex + ey + ez);
        dl.begin (render::Prim::Triangles);
        // +Z front, -Z back
        emit_tri (dl, v001, v101, v111);
        emit_tri (dl, v001, v111, v011);
        emit_tri (dl, v100, v000, v010);
        emit_tri (dl, v100, v010, v110);
        // +X left, -X right
        emit_tri (dl, v101, v100, v110);
        emit_tri (dl, v101, v110, v111);
        emit_tri (dl, v000, v001, v011);
        emit_tri (dl, v000, v011, v010);
        // +Y top, -Y bottom
        emit_tri (dl, v011, v111, v110);
        emit_tri (dl, v011, v110, v010);
        emit_tri (dl, v000, v100, v101);
        emit_tri (dl, v000, v101, v001);
        dl.end ();
      }

      void emit_aligned_box (render::DrawList& dl,
                             DisplayColor colour,
                             meters_t cx,
                             meters_t cy,
                             meters_t cz,
                             meters_t sx,
                             meters_t sy,
                             meters_t sz) {
        emit_box (dl,
                  colour,
                  position (Vec3 (
                    meters_value (cx), meters_value (cy), meters_value (cz))),
                  unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
                  k_up,
                  k_north,
                  spatial_extent_in_metres (Vec3 (
                    meters_value (sx), meters_value (sy), meters_value (sz))));
      }

      // Faceted N-sided vertical cylinder/prism centered at `(cx, y0..y1, cz)`.
      void emit_prism (render::DrawList& dl,
                       DisplayColor colour,
                       meters_t cx,
                       meters_t y0,
                       meters_t y1,
                       meters_t cz,
                       meters_t r_bot,
                       meters_t r_top,
                       int sides) {
        dl.color (colour);
        const position_t bot = position (
          Vec3 (meters_value (cx), meters_value (y0), meters_value (cz)));
        const position_t top = position (
          Vec3 (meters_value (cx), meters_value (y1), meters_value (cz)));
        dl.begin (render::Prim::Triangles);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            (2.0f * std::numbers::pi_v<float> * static_cast<float> (i) /
             static_cast<float> (sides)) *
            u::rad;
          const radians_t a1 =
            (2.0f * std::numbers::pi_v<float> * static_cast<float> (i + 1) /
             static_cast<float> (sides)) *
            u::rad;
          const auto c0 = cr::cos (radians_value (a0));
          const auto s0 = cr::sin (radians_value (a0));
          const auto c1 = cr::cos (radians_value (a1));
          const auto s1 = cr::sin (radians_value (a1));
          const position_t b0 =
            shift (bot, displacement (c0 * r_bot, 0.0f * u::m, s0 * r_bot));
          const position_t b1 =
            shift (bot, displacement (c1 * r_bot, 0.0f * u::m, s1 * r_bot));
          const position_t t0 =
            shift (top, displacement (c0 * r_top, 0.0f * u::m, s0 * r_top));
          const position_t t1 =
            shift (top, displacement (c1 * r_top, 0.0f * u::m, s1 * r_top));
          emit_tri (dl, b0, t1, b1);
          emit_tri (dl, b0, t0, t1);
          emit_tri (dl, top, t1, t0);
          emit_tri (dl, bot, b0, b1);
        }
        dl.end ();
      }

      // ---- 4. Sunlit Convivial Garden ----
      void build_garden (render::DrawList& dl) {
        constexpr DisplayColor rail_wood { 0.43f, 0.34f, 0.24f };
        constexpr DisplayColor bed_wood { 0.34f, 0.25f, 0.17f };
        constexpr DisplayColor rich_soil { 0.21f, 0.16f, 0.12f };
        constexpr DisplayColor herb_green { 0.25f, 0.45f, 0.22f };
        constexpr DisplayColor sage_green { 0.35f, 0.52f, 0.29f };
        constexpr DisplayColor stone_step { 0.56f, 0.55f, 0.51f };
        constexpr std::array<DisplayColor, 4> blooms { {
          { 0.90f, 0.68f, 0.16f },
          { 0.55f, 0.34f, 0.72f },
          { 0.85f, 0.30f, 0.22f },
          { 0.93f, 0.90f, 0.80f },
        } };
        // Rustic split-rail corner & intermediate posts on 7.2 x 7.2 m square
        // with open entry on +Z.
        const std::array<std::array<meters_t, 2>, 9> posts { {
          { -3.6f * u::m, -3.6f * u::m },
          { 0.0f * u::m, -3.6f * u::m },
          { 3.6f * u::m, -3.6f * u::m },
          { -3.6f * u::m, 0.0f * u::m },
          { 3.6f * u::m, 0.0f * u::m },
          { -3.6f * u::m, 3.6f * u::m },
          { -1.2f * u::m, 3.6f * u::m },
          { 1.2f * u::m, 3.6f * u::m },
          { 3.6f * u::m, 3.6f * u::m },
        } };
        for (const auto& pt : posts)
          emit_aligned_box (dl,
                            bed_wood,
                            pt[0],
                            0.28f * u::m,
                            pt[1],
                            0.12f * u::m,
                            1.36f * u::m,
                            0.12f * u::m);
        for (const meters_t ry : { 0.44f * u::m, 0.82f * u::m }) {
          // Back rail (-Z)
          emit_aligned_box (dl,
                            rail_wood,
                            0.0f * u::m,
                            ry,
                            -3.6f * u::m,
                            7.2f * u::m,
                            0.08f * u::m,
                            0.06f * u::m);
          // Side rails (-X, +X)
          for (const meters_t sx : { -3.6f * u::m, 3.6f * u::m })
            emit_aligned_box (dl,
                              rail_wood,
                              sx,
                              ry,
                              0.0f * u::m,
                              0.06f * u::m,
                              0.08f * u::m,
                              7.2f * u::m);
          // Front rails flanking open entry gap (+Z)
          for (const meters_t fx : { -2.4f * u::m, 2.4f * u::m })
            emit_aligned_box (dl,
                              rail_wood,
                              fx,
                              ry,
                              3.6f * u::m,
                              2.4f * u::m,
                              0.08f * u::m,
                              0.06f * u::m);
        }
        // Four raised timber planter beds with foliage & blooms.
        int b_idx = 0;
        for (const meters_t bx : { -1.85f * u::m, 1.85f * u::m }) {
          for (const meters_t bz : { -1.55f * u::m, 1.45f * u::m }) {
            emit_aligned_box (dl,
                              bed_wood,
                              bx,
                              0.04f * u::m,
                              bz,
                              2.30f * u::m,
                              0.64f * u::m,
                              1.40f * u::m);
            emit_aligned_box (dl,
                              rich_soil,
                              bx,
                              0.34f * u::m,
                              bz,
                              2.10f * u::m,
                              0.10f * u::m,
                              1.20f * u::m);
            for (int k = -1; k <= 1; ++k) {
              const meters_t ox = bx + static_cast<float> (k) * 0.62f * u::m;
              emit_prism (dl,
                          (k + b_idx) % 2 == 0 ? herb_green : sage_green,
                          ox,
                          0.36f * u::m,
                          0.62f * u::m,
                          bz,
                          0.34f * u::m,
                          0.16f * u::m,
                          6);
              emit_prism (
                dl,
                blooms[static_cast<std::size_t> ((b_idx + k + 4) % 4)],
                ox,
                0.56f * u::m,
                0.70f * u::m,
                bz + (k % 2 == 0 ? 0.10f : -0.10f) * u::m,
                0.15f * u::m,
                0.08f * u::m,
                5);
            }
            ++b_idx;
          }
        }
        // Stone stepping path down the central cross-walk.
        for (int s = -2; s <= 3; ++s)
          emit_prism (dl,
                      stone_step,
                      0.0f * u::m,
                      -0.16f * u::m,
                      0.04f * u::m,
                      static_cast<float> (s) * 1.05f * u::m,
                      0.38f * u::m,
                      0.35f * u::m,
                      6);
      }

      // ---- 6. Stacked Granite Waypoint / Pass / Summit Cairn ----
      void build_cairn_prop (render::DrawList& dl) {
        constexpr std::array<DisplayColor, 5> stones { {
          { 0.52f, 0.51f, 0.47f },
          { 0.58f, 0.57f, 0.51f },
          { 0.49f, 0.51f, 0.45f },
          { 0.62f, 0.60f, 0.55f },
          { 0.76f, 0.74f, 0.68f },
        } };
        // Broad dry-stone base sunk into terrain + tapered stacked courses.
        emit_prism (dl,
                    stones[0],
                    0.0f * u::m,
                    -0.35f * u::m,
                    0.34f * u::m,
                    0.0f * u::m,
                    0.68f * u::m,
                    0.56f * u::m,
                    7);
        emit_prism (dl,
                    stones[1],
                    0.03f * u::m,
                    0.30f * u::m,
                    0.62f * u::m,
                    -0.02f * u::m,
                    0.50f * u::m,
                    0.42f * u::m,
                    7);
        emit_prism (dl,
                    stones[2],
                    -0.02f * u::m,
                    0.58f * u::m,
                    0.88f * u::m,
                    0.03f * u::m,
                    0.38f * u::m,
                    0.30f * u::m,
                    6);
        emit_prism (dl,
                    stones[3],
                    0.01f * u::m,
                    0.84f * u::m,
                    1.10f * u::m,
                    -0.01f * u::m,
                    0.26f * u::m,
                    0.20f * u::m,
                    6);
        // Pale quartz-flecked summit capstone.
        emit_prism (dl,
                    stones[4],
                    0.0f * u::m,
                    1.06f * u::m,
                    1.28f * u::m,
                    0.0f * u::m,
                    0.18f * u::m,
                    0.10f * u::m,
                    5);
      }

      render::MeshPtr bake_wayside (render::Renderer& renderer,
                                    const model_mesh::Mesh& mesh,
                                    const render::Texture* wood,
                                    const render::Texture* stone) {
        using namespace wayside_model;
        const auto x = unit_direction (Vec3 (1, 0, 0));
        const model_mesh::ReliefPaint materials[] {
          { paint_honey_x, wood, x },        { paint_silver_x, wood, x },
          { paint_heart_x, wood, x },        { paint_tar_x, wood, x },
          { paint_honey_y, wood, k_up },     { paint_silver_y, wood, k_up },
          { paint_heart_y, wood, k_up },     { paint_honey_z, wood, k_north },
          { paint_silver_z, wood, k_north }, { paint_heart_z, wood, k_north },
          { paint_tar_z, wood, k_north },    { paint_granite, stone },
          { paint_gneiss, stone },           { paint_rose, stone },
        };
        render::DrawList dl;
        model_mesh::record (dl, mesh, false, nullptr, materials);
        dl.batch_static_materials ();
        return renderer.create_mesh (dl);
      }

      render::MeshPtr map_panel (render::Renderer& renderer,
                                 const render::Texture* chart) {
        render::DrawList dl;
        dl.set_texture (chart);
        dl.material (0.0f, 0.78f, 0.0f);
        dl.normal (k_north);
        dl.lit (true);
        dl.fogged (true);
        dl.color (DisplayColor { 1, 1, 1 });
        dl.begin (render::Prim::Triangles);
        for (int corner : { 0, 1, 2, 0, 2, 3 }) {
          const bool right = corner == 1 || corner == 2;
          const bool top = corner >= 2;
          dl.uv (right ? 1 : 0, top ? 0 : 1);
          dl.vertex (right ? 0.80f : -0.80f, top ? 1.748f : 0.948f, 0.067f);
        }
        dl.end ();
        return renderer.create_mesh (dl);
      }

      render::MeshPtr bake_archetype (render::Renderer& renderer,
                                      ConvivialPropKind kind,
                                      const render::Texture* wood,
                                      const render::Texture* stone) {
        using namespace wayside_model;
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.state ().cull = false;
        dl.material (0.0f, 0.86f, 0.0f);
        switch (kind) {
        case ConvivialPropKind::ViewBench:
          return bake_wayside (renderer, bench, wood, stone);
        case ConvivialPropKind::Campsite:
          return bake_wayside (renderer, shelter, wood, stone);
        case ConvivialPropKind::Fountain:
          return bake_wayside (renderer, fountain, wood, stone);
        case ConvivialPropKind::Trailhead:
          return bake_wayside (renderer, kiosk, wood, stone);
        case ConvivialPropKind::Garden:
          build_garden (dl);
          break;
        case ConvivialPropKind::Cairn:
          build_cairn_prop (dl);
          break;
        case ConvivialPropKind::Count:
          return {};
        }
        return renderer.create_mesh (dl);
      }

      void add_prop_colliders (const ConvivialProp& prop,
                               const Mat4& frame,
                               meters_t seat_lift,
                               std::vector<mov::Trunk>& out) {
        const auto add_post =
          [&] (meters_t lx, meters_t lz, meters_t radius, meters_t height) {
            mov::Trunk t;
            t.root = position (frame.transform_point (
              Vec3 (meters_value (lx), -0.35f, meters_value (lz))));
            t.axis = k_up;
            t.height = height;
            t.radius = radius;
            out.push_back (t);
          };
        switch (prop.kind) {
        case ConvivialPropKind::ViewBench:
          add_post (-0.65f * u::m, 0.0f * u::m, 0.42f * u::m, 1.0f * u::m);
          add_post (0.65f * u::m, 0.0f * u::m, 0.42f * u::m, 1.0f * u::m);
          break;
        case ConvivialPropKind::Campsite:
          add_post (-1.45f * u::m, -1.6f * u::m, 0.25f * u::m, 2.3f * u::m);
          add_post (1.45f * u::m, -1.6f * u::m, 0.25f * u::m, 2.3f * u::m);
          add_post (-1.45f * u::m, -3.5f * u::m, 0.25f * u::m, 1.9f * u::m);
          add_post (0.0f * u::m, -3.5f * u::m, 0.45f * u::m, 1.9f * u::m);
          add_post (1.45f * u::m, -3.5f * u::m, 0.25f * u::m, 1.9f * u::m);
          for (meters_t x : { -0.72f * u::m, 0.72f * u::m }) {
            add_post (x, 1.75f * u::m, 0.29f * u::m, 0.79f * u::m);
            out.back ().root = at_height (plan (out.back ().root),
                                          y_of (out.back ().root) + seat_lift);
          }
          break;
        case ConvivialPropKind::Fountain:
          add_post (0.0f * u::m, 0.0f * u::m, 1.62f * u::m, 1.4f * u::m);
          break;
        case ConvivialPropKind::Garden:
          for (const meters_t gx : { -3.6f * u::m, 3.6f * u::m })
            for (const meters_t gz : { -3.6f * u::m, 3.6f * u::m })
              add_post (gx, gz, 0.25f * u::m, 1.2f * u::m);
          break;
        case ConvivialPropKind::Trailhead:
          add_post (-0.95f * u::m, 0.0f * u::m, 0.22f * u::m, 2.4f * u::m);
          add_post (0.95f * u::m, 0.0f * u::m, 0.22f * u::m, 2.4f * u::m);
          break;
        case ConvivialPropKind::Cairn:
          add_post (0.0f * u::m, 0.0f * u::m, 0.60f * u::m, 1.3f * u::m);
          break;
        case ConvivialPropKind::Count:
          break;
        }
      }

      square_meters_t dist2 (const position_t& a, const position_t& b) {
        const displacement_t d = a - b;
        return dot (d, d);
      }

      bool site_dry_and_clear (const PlaceGround& ground,
                               plan_position_t at,
                               meters_t pad_radius,
                               meters_t max_relief,
                               bool allow_near_road) {
        if (!ground.ground || !ground.water)
          return false;
        const terrain::SurfaceElevation h0 = ground.ground (at);
        if (ground.water (at) >= h0 - 0.15f * u::m)
          return false;
        if (ground.roads && !allow_near_road) {
          const terrain::RoadSample rs = ground.roads->nearest (at);
          if (rs.found && rs.kind == terrain::Road::Kind::Road &&
              abs (rs.across) <
                rs.half_width + rs.shoulder + pad_radius * 0.65f)
            return false;
        }
        terrain::SurfaceElevation lo = h0;
        terrain::SurfaceElevation hi = h0;
        for (int k = 0; k < 4; ++k) {
          const radians_t ang =
            (0.5f * std::numbers::pi_v<float> * static_cast<float> (k)) *
            u::rad;
          const plan_position_t p =
            at + plan_displacement (cr::cos (radians_value (ang)) * pad_radius,
                                    cr::sin (radians_value (ang)) * pad_radius);
          const terrain::SurfaceElevation hp = ground.ground (p);
          if (ground.water (p) >= hp - 0.05f * u::m)
            return false;
          lo = std::min (lo, hp);
          hi = std::max (hi, hp);
        }
        return quantity_cast<isq::height> (hi - lo) <= max_relief;
      }
    } // namespace cp
  } // namespace

  ConvivialPlacesPlan plan_convivial_places (const terrain::RouteGraph& graph,
                                             const PlaceGround& ground,
                                             std::uint32_t seed) {
    using namespace cp;
    ConvivialPlacesPlan plan;
    plan.period = ground.period;
    if (graph.places.empty () || !ground.ground || !ground.water)
      return plan;

    std::array<std::size_t, convivial_prop_kind_count> counts {};
    bool skipped_starter_trailhead = false;
    for (std::size_t i = 0; i < graph.places.size (); ++i) {
      const terrain::RoutePlace& p = graph.places[i];
      ConvivialProp prop;
      meters_t pad = 1.5f * u::m;
      meters_t max_rel = 1.2f * u::m;
      bool want = false;
      bool allow_near_road = false;

      switch (p.kind) {
      case terrain::PlaceKind::ViewBench:
        prop.kind = ConvivialPropKind::ViewBench;
        prop.clearing_radius = 3.6f * u::m;
        prop.reach = 280.0f * u::m;
        pad = 1.2f * u::m;
        max_rel = 0.85f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Campsite:
        prop.kind = ConvivialPropKind::Campsite;
        prop.clearing_radius = 6.8f * u::m;
        prop.reach = 450.0f * u::m;
        pad = 3.2f * u::m;
        max_rel = 1.15f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Fountain:
        prop.kind = ConvivialPropKind::Fountain;
        prop.clearing_radius = 4.6f * u::m;
        prop.reach = 360.0f * u::m;
        pad = 2.1f * u::m;
        max_rel = 0.75f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Garden:
        prop.kind = ConvivialPropKind::Garden;
        prop.clearing_radius = 6.5f * u::m;
        prop.reach = 400.0f * u::m;
        pad = 3.6f * u::m;
        max_rel = 1.10f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Trailhead:
        // The first Trailhead is the main depot/base station; place kiosks at
        // emergent modal-seam trailheads along roads.
        if (!skipped_starter_trailhead && !p.emergent) {
          skipped_starter_trailhead = true;
          break;
        }
        prop.kind = ConvivialPropKind::Trailhead;
        prop.clearing_radius = 4.6f * u::m;
        prop.reach = 380.0f * u::m;
        pad = 1.6f * u::m;
        max_rel = 0.95f * u::m;
        allow_near_road = true;
        want = true;
        break;
      case terrain::PlaceKind::Pass:
      case terrain::PlaceKind::Summit:
      case terrain::PlaceKind::Waypoint:
        prop.kind = ConvivialPropKind::Cairn;
        prop.scale = (p.kind == terrain::PlaceKind::Waypoint ? 0.78f : 1.15f) *
                     scale_factor[one];
        prop.clearing_radius = 2.8f * u::m;
        prop.reach = 420.0f * u::m;
        pad = 0.9f * u::m;
        max_rel = 1.10f * u::m;
        want = true;
        break;
      default:
        break;
      }
      if (!want)
        continue;

      plan_position_t at = p.at;
      // Nudge modal-seam Trailhead kiosks off the road carriageway onto the
      // right verge facing the road.
      direction_t fwd = p.has_facing ? from_plan (p.facing) : k_north;
      if (!p.has_facing) {
        const radians_t yaw =
          (2.0f * std::numbers::pi_v<float> *
           static_cast<float> (
             ((seed ^ static_cast<std::uint32_t> (i * 2654435761u)) >> 8) &
             1023u) /
           1024.0f) *
          u::rad;
        fwd = unit_direction (Vec3 (
          cr::cos (radians_value (yaw)), 0.0f, cr::sin (radians_value (yaw))));
      }
      if (ground.roads) {
        const terrain::RoadSample rs = ground.roads->nearest (at);
        if (rs.found && rs.kind == terrain::Road::Kind::Road) {
          const meters_t safe = rs.half_width + rs.shoulder + 2.4f * u::m;
          if (abs (rs.across) < safe) {
            const direction_t road_dir = from_plan (rs.direction);
            const direction_t side = left_of (road_dir);
            const auto sign = rs.across >= 0.0f * u::m ? 1.0f : -1.0f;
            const meters_t shift = safe - abs (rs.across) + 0.5f * u::m;
            at =
              at + plan_displacement (direction_value (side)[0] * sign * shift,
                                      direction_value (side)[2] * sign * shift);
            if (prop.kind == ConvivialPropKind::Trailhead)
              fwd = unit_direction (-direction_value (side) * sign);
          }
        }
      }

      if (!site_dry_and_clear (ground, at, pad, max_rel, allow_near_road))
        continue;

      const terrain::SurfaceElevation elev = ground.ground (at);
      prop.at = at_height (at, terrain::surface_elevation_value (elev) * u::m);
      prop.forward = level_dir (fwd);
      if (prop.kind == ConvivialPropKind::Campsite)
        plan.campsite_hearths.push_back (prop.at);
      ++counts[static_cast<std::size_t> (prop.kind)];
      plan.props.push_back (prop);
    }

    if (!plan.props.empty ()) {
      std::cerr
        << "moppe: convivial places: "
        << counts[static_cast<std::size_t> (ConvivialPropKind::ViewBench)]
        << " view benches, "
        << counts[static_cast<std::size_t> (ConvivialPropKind::Campsite)]
        << " sheltered campsites, "
        << counts[static_cast<std::size_t> (ConvivialPropKind::Fountain)]
        << " fountains, "
        << counts[static_cast<std::size_t> (ConvivialPropKind::Garden)]
        << " gardens, "
        << counts[static_cast<std::size_t> (ConvivialPropKind::Trailhead)]
        << " trailhead kiosks, "
        << counts[static_cast<std::size_t> (ConvivialPropKind::Cairn)]
        << " cairns" << std::endl;
      std::array<bool, convivial_prop_kind_count> logged {};
      for (const ConvivialProp& p : plan.props) {
        const std::size_t ki = static_cast<std::size_t> (p.kind);
        if (ki >= convivial_prop_kind_count || logged[ki])
          continue;
        logged[ki] = true;
        const char* label = "cairn";
        switch (p.kind) {
        case ConvivialPropKind::ViewBench:
          label = "view bench";
          break;
        case ConvivialPropKind::Campsite:
          label = "campsite";
          break;
        case ConvivialPropKind::Fountain:
          label = "fountain";
          break;
        case ConvivialPropKind::Garden:
          label = "garden";
          break;
        case ConvivialPropKind::Trailhead:
          label = "trailhead kiosk";
          break;
        case ConvivialPropKind::Cairn:
          label = "cairn";
          break;
        case ConvivialPropKind::Count:
          break;
        }
        std::cerr << "moppe: convivial: a " << label << " at "
                  << position_value (p.at)[0] << " " << position_value (p.at)[1]
                  << " " << position_value (p.at)[2] << " facing "
                  << direction_value (p.forward)[0] << " "
                  << direction_value (p.forward)[2] << std::endl;
      }
    }
    return plan;
  }

  void append_convivial_clearings (const ConvivialPlacesPlan& convivial,
                                   PlacesPlan& places) {
    for (const ConvivialProp& prop : convivial.props)
      places.clearings.push_back ({ prop.at, prop.clearing_radius });
  }

  void append_convivial_hearths (const ConvivialPlacesPlan& convivial,
                                 PlacesPlan& places) {
    for (const position_t& hearth : convivial.campsite_hearths)
      places.hearths.push_back (hearth);
  }

  void ConvivialPlacesLandscape::rebuild (render::Renderer& renderer,
                                          const ConvivialPlacesPlan& places,
                                          const terrain::RouteGraph& routes,
                                          const PlaceGround& ground) {
    using namespace cp;
    m_instances.clear ();
    m_meshes.fill ({});
    m_fireside_seat.reset ();
    m_hearth.reset ();
    m_ripple.reset ();
    m_colliders.clear ();
    m_period = places.period;
    if (places.props.empty ())
      return;
    m_wood = load_tiled_tga (renderer, "textures/weathered-timber.tga");
    m_stone = load_tiled_tga (renderer, "textures/aggregate.tga");
    m_instances.reserve (places.props.size ());
    for (const ConvivialProp& prop : places.props) {
      const auto ki = static_cast<std::size_t> (prop.kind);
      if (ki >= convivial_prop_kind_count)
        continue;
      if (!m_meshes[ki])
        m_meshes[ki] =
          bake_archetype (renderer, prop.kind, m_wood.get (), m_stone.get ());
      Instance inst {};
      inst.prop = prop;
      if (prop.kind == ConvivialPropKind::Campsite && !m_fireside_seat) {
        m_hearth = bake_wayside (
          renderer, wayside_model::hearth, m_wood.get (), m_stone.get ());
        m_fireside_seat = bake_wayside (renderer,
                                        wayside_model::fireside_seat,
                                        m_wood.get (),
                                        m_stone.get ());
      }
      if (prop.kind == ConvivialPropKind::Fountain && !m_ripple)
        m_ripple = model_mesh::bake (renderer, wayside_model::ripple);
      if (prop.kind == ConvivialPropKind::Trailhead) {
        inst.chart = kiosk_map (renderer, plan (prop.at), ground, routes);
        inst.panel = map_panel (renderer, inst.chart.get ());
      }
      m_instances.push_back (std::move (inst));
    }
    settle (ground);
  }

  bool ConvivialPlacesLandscape::settle (const PlaceGround& ground) {
    using namespace cp;
    const bool first = m_colliders.empty ();
    bool changed = false;
    for (auto& inst : m_instances) {
      const auto& prop = inst.prop;
      const auto frame = prop_frame (prop.at, prop.forward, prop.scale);
      const auto height = [&] (meters_t x, meters_t z) {
        const auto p = plan (position (frame.transform_point (
          Vec3 (meters_value (x), 0, meters_value (z)))));
        auto h = ground.ground (p);
        if (ground.roads)
          h = ground.roads->ground (p, h);
        return terrain::surface_elevation_value (h) * u::m;
      };
      const meters_t hearth = height (0 * u::m, 0 * u::m);
      meters_t main = hearth;
      meters_t seat = main;
      if (prop.kind == ConvivialPropKind::Campsite) {
        // Level sleeping platform clears the high corner. Its piers and
        // the trestle legs extend into the lower side of the slope.
        main = std::max ({ height (-1.52f * u::m, -1.60f * u::m),
                           height (1.52f * u::m, -1.60f * u::m),
                           height (-1.52f * u::m, -3.58f * u::m),
                           height (1.52f * u::m, -3.58f * u::m) }) -
               0.09f * u::m;
        seat = (height (-0.72f * u::m, 1.75f * u::m) +
                height (0.72f * u::m, 1.75f * u::m)) /
               2;
      }
      if (!first && main == inst.floor && seat == inst.seat_floor &&
          hearth == inst.hearth_floor)
        continue;
      inst.hearth_floor = hearth;
      inst.floor = main;
      inst.seat_floor = seat;
      inst.frame =
        prop_frame (at_height (plan (prop.at), main), prop.forward, prop.scale);
      changed = true;
    }
    if (changed) {
      m_colliders.clear ();
      for (const auto& inst : m_instances)
        add_prop_colliders (
          inst.prop, inst.frame, inst.seat_floor - inst.floor, m_colliders);
    }
    return changed;
  }

  void ConvivialPlacesLandscape::draw (render::Renderer& renderer,
                                       const position_t& camera,
                                       std::uint64_t motion_base,
                                       seconds_t time) const {
    submit (renderer, camera, motion_base, time, false);
  }

  void ConvivialPlacesLandscape::submit (render::Renderer& renderer,
                                         const position_t& camera,
                                         std::uint64_t motion_base,
                                         seconds_t time,
                                         bool shadow) const {
    for (std::size_t i = 0; i < m_instances.size (); ++i) {
      const auto& inst = m_instances[i];
      const auto& prop = inst.prop;
      const position_t origin = at_height (plan (prop.at), inst.floor);
      const position_t at = terrain::nearest_image (origin, camera, m_period);
      const meters_t reach = shadow ? 140.0f * u::m : prop.reach;
      if (cp::dist2 (at, camera) > reach * reach)
        continue;
      const auto id = shadow ? 0 : motion_base + 12 * i + 1;
      const auto model =
        Mat4::translation (displacement_value (at - origin)) * inst.frame;
      const auto& mesh = m_meshes[static_cast<std::size_t> (prop.kind)];
      if (mesh)
        renderer.draw_mesh (*mesh, model, id);
      if (!shadow && prop.kind == ConvivialPropKind::Fountain && m_ripple &&
          cp::dist2 (at, camera) < (24 * u::m) * (24 * u::m)) {
        // Two travelling crests at each jet. Ease each into and below
        // the opaque water at the ends of its cycle.
        constexpr meters_t radius = .85f * u::m, level = .526f * u::m;
        const std::array<displacement_t, 4> hits { {
          displacement (radius, level, 0 * u::m),
          displacement (-radius, level, 0 * u::m),
          displacement (0 * u::m, level, radius),
          displacement (0 * u::m, level, -radius),
        } };
        constexpr frequency_t rate = .72f * u::Hz;
        for (std::size_t k = 0; k < 8; ++k) {
          const proportion_t phase =
            std::fmod ((time * rate).numerical_value_in (one) + .5f * (k % 2) +
                         .13f * (k / 2),
                       1.0f) *
            proportion[one];
          const auto f = phase.numerical_value_in (one);
          const scale_factor_t spread = (.24f + 1.47f * f) * scale_factor[one];
          const meters_t dip = .008f * u::m * (1 - 4 * f * (1 - f));
          const displacement_t centre =
            hits[k / 2] - displacement (0 * u::m, dip, 0 * u::m);
          const auto scale = spread.numerical_value_in (one);
          renderer.draw_mesh (
            *m_ripple,
            model * Mat4::translation (displacement_value (centre)) *
              Mat4::scaling (Vec3 (scale, 1, scale)),
            id + 2 + k);
        }
      }
      if (inst.panel && !shadow)
        renderer.draw_mesh (*inst.panel, model, id + 1);
      if (prop.kind == ConvivialPropKind::Campsite && m_fireside_seat) {
        const meters_t hearth_lift = inst.hearth_floor - inst.floor;
        if (m_hearth)
          renderer.draw_mesh (
            *m_hearth,
            Mat4::translation (Vec3 (0, meters_value (hearth_lift), 0)) * model,
            shadow ? 0 : id + 2);
        const meters_t lift = inst.seat_floor - inst.floor;
        renderer.draw_mesh (
          *m_fireside_seat,
          Mat4::translation (Vec3 (0, meters_value (lift), 0)) * model,
          shadow ? 0 : id + 1);
      }
    }
  }

  void ConvivialPlacesLandscape::cast_shadows (render::Renderer& renderer,
                                               const position_t& camera) const {
    submit (renderer, camera, 0, 0 * u::s, true);
  }
}
