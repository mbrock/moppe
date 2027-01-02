#include <moppe/game/convivial_places.hh>

#include <moppe/color.hh>
#include <moppe/correct_math.hh>
#include <moppe/game/cairn.hh>
#include <moppe/game/fingerposts.hh>
#include <moppe/game/kiosk_map.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/trail_entry_model.hh>
#include <moppe/game/waterfall_surface.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/building_materials.hh>
#include <moppe/shared/play_season.hh>
#include <moppe/shared/random.hh>
#include <moppe/shared/tiled_texture.hh>
#include <moppe/shared/wayside_model.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <type_traits>

namespace moppe::game {
  namespace {
    namespace cp {
      const direction_t k_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t k_north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

      using spatial::left_of;
      using spatial::level_dir;

      direction_t from_plan (const plan_direction_t& d) {
        const auto& p = plan_value (d);
        return level_dir (unit_direction (Vec3 (p.x (), 0.0f, p.z ())));
      }

      plan_direction_t to_plan_dir (const direction_t& d) {
        const auto& v = direction_value (level_dir (d));
        return plan_unit_direction (Vec2 (v[0], v[2]));
      }

      plan_position_t shift_plan (plan_position_t origin,
                                  const direction_t& dir,
                                  meters_t dist) {
        const auto& v = direction_value (level_dir (dir));
        return origin + plan_displacement (v[0] * dist, v[2] * dist);
      }

      meters_t torus_flat_dist (plan_position_t a,
                                plan_position_t b,
                                plan_extent_t period) {
        const plan_displacement_t d = terrain::minimum_image (a - b, period);
        const auto& v = plan_value (d);
        return cr::hypot (v.x (), v.z ()) * u::m;
      }

      // Nordic village square lantern post (weathered timber post on granite
      // plinth, wrought dark-iron bracket arm, peaked iron cap & frosted glass
      // cage; bulb center at (0, 2.24 m, 0.44 m)).
      render::MeshPtr bake_lantern_post (render::Renderer& renderer) {
        namespace mp = mesh_primitives;
        constexpr DisplayColor plinth_col { 0.46f, 0.45f, 0.43f };
        constexpr DisplayColor timber_col { 0.36f, 0.30f, 0.24f };
        constexpr DisplayColor iron_col { 0.14f, 0.15f, 0.16f };
        constexpr DisplayColor glass_col { 0.94f, 0.87f, 0.68f };
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.88f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        mp::emit_box (dl,
                      -0.14f * u::m,
                      -0.30f * u::m,
                      -0.14f * u::m,
                      0.14f * u::m,
                      0.24f * u::m,
                      0.14f * u::m,
                      plinth_col);
        mp::emit_box (dl,
                      -0.065f * u::m,
                      0.24f * u::m,
                      -0.065f * u::m,
                      0.065f * u::m,
                      2.62f * u::m,
                      0.065f * u::m,
                      timber_col);
        mp::emit_box (dl,
                      -0.09f * u::m,
                      2.62f * u::m,
                      -0.09f * u::m,
                      0.09f * u::m,
                      2.68f * u::m,
                      0.09f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.025f * u::m,
                      2.47f * u::m,
                      -0.03f * u::m,
                      0.025f * u::m,
                      2.52f * u::m,
                      0.50f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.02f * u::m,
                      2.26f * u::m,
                      0.06f * u::m,
                      0.02f * u::m,
                      2.31f * u::m,
                      0.24f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.015f * u::m,
                      2.39f * u::m,
                      0.425f * u::m,
                      0.015f * u::m,
                      2.48f * u::m,
                      0.455f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.13f * u::m,
                      2.34f * u::m,
                      0.31f * u::m,
                      0.13f * u::m,
                      2.40f * u::m,
                      0.57f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.08f * u::m,
                      2.40f * u::m,
                      0.36f * u::m,
                      0.08f * u::m,
                      2.45f * u::m,
                      0.52f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.10f * u::m,
                      2.09f * u::m,
                      0.34f * u::m,
                      0.10f * u::m,
                      2.13f * u::m,
                      0.54f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.075f * u::m,
                      2.13f * u::m,
                      0.365f * u::m,
                      0.075f * u::m,
                      2.34f * u::m,
                      0.515f * u::m,
                      glass_col);
        return renderer.create_mesh (dl);
      }

      // Compact hanging dark-iron eave lantern mounted beneath a Trailhead
      // kiosk roof overhang (bulb center at (0, -0.15 m, 0)).
      render::MeshPtr bake_eave_lantern (render::Renderer& renderer) {
        namespace mp = mesh_primitives;
        constexpr DisplayColor iron_col { 0.14f, 0.15f, 0.16f };
        constexpr DisplayColor glass_col { 0.94f, 0.87f, 0.68f };
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.78f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        mp::emit_box (dl,
                      -0.015f * u::m,
                      -0.05f * u::m,
                      -0.015f * u::m,
                      0.015f * u::m,
                      0.06f * u::m,
                      0.015f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.10f * u::m,
                      -0.08f * u::m,
                      -0.10f * u::m,
                      0.10f * u::m,
                      -0.03f * u::m,
                      0.10f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.08f * u::m,
                      -0.27f * u::m,
                      -0.08f * u::m,
                      0.08f * u::m,
                      -0.24f * u::m,
                      0.08f * u::m,
                      iron_col);
        mp::emit_box (dl,
                      -0.06f * u::m,
                      -0.24f * u::m,
                      -0.06f * u::m,
                      0.06f * u::m,
                      -0.08f * u::m,
                      0.06f * u::m,
                      glass_col);
        return renderer.create_mesh (dl);
      }

      struct LanternOffset {
        meters_t x {};
        meters_t z {};
        radians_t yaw {};

        Mat4 at (const Mat4& frame, meters_t lift) const {
          return Mat4::translation (Vec3 (0, meters_value (lift), 0)) * frame *
                 Mat4::translation (
                   Vec3 (meters_value (x), 0, meters_value (z))) *
                 Mat4::rotation (yaw, direction_value (k_up));
        }
      };

      // Local offsets of the two flanking lantern posts around a square's
      // Fountain, angled gently inward toward the granite basin.
      inline constexpr std::array<LanternOffset, 2> k_fountain_lanterns = { {
        { -2.85f * u::m, -2.05f * u::m, 0.62f * u::rad },
        { 2.85f * u::m, -2.05f * u::m, -0.62f * u::rad },
      } };
      // Flanking dry-stone low walls framing the rear corners of each square.
      inline constexpr std::array<LanternOffset, 2> k_fountain_walls = { {
        { -4.55f * u::m, -3.75f * u::m, 0.42f * u::rad },
        { 4.55f * u::m, -3.75f * u::m, -0.42f * u::rad },
      } };
      // Weathered-timber floral planter boxes (blomlådor) brimming with red
      // Swedish geraniums & golden marigolds flanking the front plaza corners.
      inline constexpr std::array<LanternOffset, 2> k_fountain_planters = { {
        { -2.85f * u::m, 2.55f * u::m, -0.58f * u::rad },
        { 2.85f * u::m, 2.55f * u::m, 0.58f * u::rad },
      } };
      // Traditional Swedish white flagpole standing cleanly on the rear-right
      // flank of the village square (clear of kiosks and front sightlines).
      inline constexpr LanternOffset k_fountain_flagpole { 5.45f * u::m,
                                                           -5.55f * u::m,
                                                           0.45f * u::rad };
      // Swedish village entrance sign (ortnamnsskylt) on the front-left verge
      // of each named Village square, flanked by a roofed row of Swedish
      // roadside mailboxes (postlådeställ).
      inline constexpr LanternOffset k_fountain_sign { -4.45f * u::m,
                                                       4.45f * u::m,
                                                       0.14f * u::rad };
      inline constexpr LanternOffset k_fountain_mailboxes { -6.35f * u::m,
                                                            4.20f * u::m,
                                                            0.24f * u::rad };
      // Traditional Swedish diagonal spruce-pole gärdesgård fence balancing
      // the front-right verge of each Village or Crossroads square.
      inline constexpr LanternOffset k_fountain_fence { 4.85f * u::m,
                                                        4.15f * u::m,
                                                        -0.22f * u::rad };
      // Summit & pass elevation plaque beside the stacked granite cairn.
      inline constexpr LanternOffset k_cairn_plaque { 1.28f * u::m,
                                                      0.32f * u::m,
                                                      -0.18f * u::rad };
      // Meadow rest picnic table (rastplatsbord) beside the meadow bench.
      inline constexpr LanternOffset k_meadow_table { 2.45f * u::m,
                                                      0.28f * u::m,
                                                      -0.18f * u::rad };
      // Trailhead wooden bicycle/moped hitching rack (cykelställ) and two
      // granite threshold flagstones in front of the noticeboard map.
      inline constexpr LanternOffset k_kiosk_rack { -2.18f * u::m,
                                                    0.30f * u::m,
                                                    0.20f * u::rad };
      // The two standards in tools/figure/trail_entry.py.
      constexpr meters_t arch_half_span = 1.18f * u::m;
      constexpr meters_t post_radius = 0.14f * u::m;
      // Coastal wooden fishing-net drying rack (nätställning) and crates beside
      // Harbor & Beach waterfront benches.
      inline constexpr LanternOffset k_harbor_rack { -2.65f * u::m,
                                                     -0.40f * u::m,
                                                     0.24f * u::rad };
      inline constexpr std::array<LanternOffset, 2> k_kiosk_steps = { {
        { -0.58f * u::m, 1.02f * u::m, 0.02f * u::rad },
        { 0.58f * u::m, 1.02f * u::m, -0.02f * u::rad },
      } };
      // Twelve individually grounded granite flagstones circling the fountain
      // plinth (8-stone inner ring + 4 cardinal stepping-stone approaches).
      inline constexpr std::array<LanternOffset, 12> k_fountain_flagstones = { {
        { 2.52f * u::m, 0.00f * u::m, 0.00f * u::rad },
        { 1.78f * u::m, 1.78f * u::m, 0.79f * u::rad },
        { 0.00f * u::m, 2.52f * u::m, 1.57f * u::rad },
        { -1.78f * u::m, 1.78f * u::m, 2.36f * u::rad },
        { -2.52f * u::m, 0.00f * u::m, 3.14f * u::rad },
        { -1.78f * u::m, -1.78f * u::m, 3.93f * u::rad },
        { 0.00f * u::m, -2.52f * u::m, 4.71f * u::rad },
        { 1.78f * u::m, -1.78f * u::m, 5.50f * u::rad },
        { 3.85f * u::m, 0.00f * u::m, 0.00f * u::rad },
        { -3.85f * u::m, 0.00f * u::m, 0.00f * u::rad },
        { 0.00f * u::m, 3.85f * u::m, 1.57f * u::rad },
        { 0.00f * u::m, -3.85f * u::m, 1.57f * u::rad },
      } };
      inline const displacement_t k_kiosk_eave_mount =
        displacement (1.02f * u::m, 2.12f * u::m, 0.34f * u::m);
      // Campsite vindskydd front-ridge storm lantern & stacked birch firewood.
      inline const displacement_t k_shelter_eave_mount =
        displacement (0.0f * u::m, 2.02f * u::m, -1.62f * u::m);
      inline constexpr LanternOffset k_shelter_woodpile { -2.02f * u::m,
                                                          -2.55f * u::m,
                                                          1.57f * u::rad };

      // Snow-capped timber summit/pass elevation plaque beside a granite cairn.
      render::MeshPtr bake_summit_plaque (render::Renderer& renderer);

      // Swedish white-and-charcoal village entrance name sign (ortnamnsskylt).
      render::MeshPtr bake_village_sign (render::Renderer& renderer);

      // Emits an axis-aligned box with tiled world-scale planar UVs so
      // fieldstone / granite textures wrap crisply across every face.
      void emit_textured_box (render::DrawList& dl,
                              meters_t x0,
                              meters_t y0,
                              meters_t z0,
                              meters_t x1,
                              meters_t y1,
                              meters_t z1,
                              DisplayColor color,
                              meters_t tile = 1.6f * u::m) {
        namespace mp = mesh_primitives;
        const auto u_of = [tile] (meters_t v) {
          return (v / tile).numerical_value_in (one);
        };
        const auto vtx =
          [&] (meters_t x, meters_t y, meters_t z, meters_t tu, meters_t tv) {
            dl.uv (u_of (tu), u_of (tv));
            mp::emit_vertex (dl, x, y, z);
          };
        dl.color (color);
        dl.begin (render::Prim::Quads);
        // +Y top
        mp::emit_normal (dl, mp::world_up);
        vtx (x0, y1, z1, x0, z1);
        vtx (x1, y1, z1, x1, z1);
        vtx (x1, y1, z0, x1, z0);
        vtx (x0, y1, z0, x0, z0);
        // -Y bottom
        mp::emit_normal (dl, -mp::world_up);
        vtx (x0, y0, z0, x0, z0);
        vtx (x1, y0, z0, x1, z0);
        vtx (x1, y0, z1, x1, z1);
        vtx (x0, y0, z1, x0, z1);
        // +Z front
        mp::emit_normal (dl, mp::axis_z);
        vtx (x0, y0, z1, x0, y0);
        vtx (x1, y0, z1, x1, y0);
        vtx (x1, y1, z1, x1, y1);
        vtx (x0, y1, z1, x0, y1);
        // -Z back
        mp::emit_normal (dl, -mp::axis_z);
        vtx (x1, y0, z0, x1, y0);
        vtx (x0, y0, z0, x0, y0);
        vtx (x0, y1, z0, x0, y1);
        vtx (x1, y1, z0, x1, y1);
        // +X right
        mp::emit_normal (dl, mp::axis_x);
        vtx (x1, y0, z1, z1, y0);
        vtx (x1, y0, z0, z0, y0);
        vtx (x1, y1, z0, z0, y1);
        vtx (x1, y1, z1, z1, y1);
        // -X left
        mp::emit_normal (dl, -mp::axis_x);
        vtx (x0, y0, z0, z0, y0);
        vtx (x0, y0, z1, z1, y0);
        vtx (x0, y1, z1, z1, y1);
        vtx (x0, y1, z0, z0, y1);
        dl.end ();
      }

      // Single weathered Nordic granite flagstone slab (grounded individually
      // to the square floor so no stone floats or buries on gentle slopes).
      render::MeshPtr bake_flagstone_slab (render::Renderer& renderer,
                                           const render::Texture* stone) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.91f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        if (stone)
          dl.set_texture (stone, true);
        emit_textured_box (dl,
                           -0.54f * u::m,
                           -0.14f * u::m,
                           -0.62f * u::m,
                           0.54f * u::m,
                           0.032f * u::m,
                           0.62f * u::m,
                           DisplayColor (0.84f, 0.82f, 0.78f),
                           1.4f * u::m);
        return renderer.create_mesh (dl);
      }

      // Low hand-laid Nordic granite fieldstone wall (stenmur, 3.2 m long),
      // textured with weathered fieldstone masonry.
      render::MeshPtr bake_stone_wall (render::Renderer& renderer,
                                       const render::Texture* stone) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.93f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        if (stone)
          dl.set_texture (stone, true);

        std::uint32_t h = 0x8a11u;
        const auto stone_col = [&] (int course) {
          advance_lcg (h);
          const auto v = static_cast<float> ((h >> 16) & 255u) / 255.0f;
          const auto moss = course == 0 ? 0.08f : 0.0f;
          return DisplayColor (0.76f + 0.16f * v - moss,
                               0.75f + 0.15f * v + moss * 0.4f,
                               0.72f + 0.14f * v - moss);
        };
        constexpr std::array<meters_t, 4> y0s {
          -0.18f * u::m, 0.16f * u::m, 0.36f * u::m, 0.52f * u::m
        };
        constexpr std::array<meters_t, 4> y1s {
          0.18f * u::m, 0.38f * u::m, 0.54f * u::m, 0.62f * u::m
        };
        constexpr std::array<meters_t, 4> hzs {
          0.27f * u::m, 0.24f * u::m, 0.22f * u::m, 0.25f * u::m
        };
        constexpr std::array<int, 4> counts { 6, 7, 6, 5 };
        for (std::size_t c = 0; c < 4; ++c) {
          const int n = counts[c];
          const meters_t span = 3.20f * u::m;
          const meters_t step = span / static_cast<float> (n);
          for (int i = 0; i < n; ++i) {
            const meters_t x0 =
              -0.5f * span + static_cast<float> (i) * step + 0.015f * u::m;
            const meters_t x1 = x0 + step - 0.03f * u::m;
            advance_lcg (h);
            const meters_t jitter_z =
              (static_cast<float> ((h >> 8) & 15u) / 15.0f - 0.5f) * 0.03f *
              u::m;
            emit_textured_box (dl,
                               x0,
                               y0s[c],
                               -hzs[c] + jitter_z,
                               x1,
                               y1s[c],
                               hzs[c] + jitter_z,
                               stone_col (static_cast<int> (c)),
                               1.5f * u::m);
          }
        }
        return renderer.create_mesh (dl);
      }

      // Traditional white Swedish flagpole (flaggstång) with a smooth tapered
      // octagonal mast, golden finial knob (knopp), and gently billowing
      // blue-and-yellow pennant (vimpel).
      render::MeshPtr bake_flagpole (render::Renderer& renderer) {
        namespace mp = mesh_primitives;
        constexpr DisplayColor plinth_col { 0.46f, 0.45f, 0.43f };
        constexpr DisplayColor pole_white { 0.92f, 0.92f, 0.90f };
        constexpr DisplayColor gold_knopp { 0.88f, 0.72f, 0.22f };

        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.76f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        // Granite foundation plinth.
        mp::emit_box (dl,
                      -0.16f * u::m,
                      -0.30f * u::m,
                      -0.16f * u::m,
                      0.16f * u::m,
                      0.24f * u::m,
                      0.16f * u::m,
                      plinth_col);
        // Smoothly tapered octagonal white wooden mast rising to 6.4 m.
        constexpr int sides = 8;
        constexpr meters_t y_bot = 0.24f * u::m;
        constexpr meters_t y_top = 6.40f * u::m;
        constexpr meters_t r_bot = 0.068f * u::m;
        constexpr meters_t r_top = 0.030f * u::m;
        dl.color (pole_white);
        dl.begin (render::Prim::Quads);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            mp::tau * (static_cast<float> (i) / static_cast<float> (sides));
          const radians_t a1 =
            mp::tau * (static_cast<float> (i + 1) / static_cast<float> (sides));
          const radians_t amid = 0.5f * (a0 + a1);
          mp::emit_normal (
            dl,
            unit_direction (Vec3 (libm::cos (amid), 0.0f, libm::sin (amid))));
          mp::emit_vertex (
            dl, r_bot * libm::cos (a0), y_bot, r_bot * libm::sin (a0));
          mp::emit_vertex (
            dl, r_bot * libm::cos (a1), y_bot, r_bot * libm::sin (a1));
          mp::emit_vertex (
            dl, r_top * libm::cos (a1), y_top, r_top * libm::sin (a1));
          mp::emit_vertex (
            dl, r_top * libm::cos (a0), y_top, r_top * libm::sin (a0));
        }
        dl.end ();
        // Gold finial knob (knopp) at the masthead. The blue-and-yellow vimpel
        // pennant is drawn as an animated continuous wind-rippled ribbon in
        // submit(...) so it flutters gracefully in live play.
        mp::emit_box (dl,
                      -0.06f * u::m,
                      6.40f * u::m,
                      -0.06f * u::m,
                      0.06f * u::m,
                      6.52f * u::m,
                      0.06f * u::m,
                      gold_knopp);
        return renderer.create_mesh (dl);
      }

      // Run the same joinery through the mesh and contact builders.
      struct Joinery {
        Mat4 frame;
        std::vector<mov::SolidBox>& boxes;

        void box (meters_t x0,
                  meters_t y0,
                  meters_t z0,
                  meters_t x1,
                  meters_t y1,
                  meters_t z1,
                  bool floor = false) const;
      };

      void emit_textured_box (const Joinery& contact,
                              meters_t x0,
                              meters_t y0,
                              meters_t z0,
                              meters_t x1,
                              meters_t y1,
                              meters_t z1,
                              DisplayColor,
                              meters_t) {
        contact.box (x0, y0, z0, x1, y1, z1);
      }

      render::MeshPtr bake_joinery (render::Renderer& renderer,
                                    const render::Texture* wood,
                                    void (*build) (render::DrawList&),
                                    proportion_t metallic,
                                    proportion_t roughness) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (
          metallic, roughness, 0.0f * proportion[one], 0.0f * proportion[one]);
        if (wood)
          dl.set_texture (wood);
        build (dl);
        return renderer.create_mesh (dl);
      }

      void picnic_table (auto& dl) {
        constexpr DisplayColor top_col { 0.84f, 0.86f, 0.72f };
        constexpr DisplayColor seat_col { 0.80f, 0.82f, 0.68f };
        constexpr DisplayColor frame_col { 0.56f, 0.56f, 0.48f };
        // Four broad tabletop planks (1.88 m x 0.78 m) at y = 0.74 m.
        for (int i = 0; i < 4; ++i) {
          const meters_t z0 = (-0.38f + static_cast<float> (i) * 0.195f) * u::m;
          const meters_t z1 = z0 + 0.175f * u::m;
          emit_textured_box (dl,
                             -0.94f * u::m,
                             0.70f * u::m,
                             z0,
                             0.94f * u::m,
                             0.75f * u::m,
                             z1,
                             top_col,
                             1.5f * u::m);
        }
        // Two integrated side bench seats (1.88 m x 0.27 m) at y = 0.44 m.
        for (const auto sg : { -1.0f, 1.0f }) {
          const meters_t zc = sg * 0.64f * u::m;
          emit_textured_box (dl,
                             -0.94f * u::m,
                             0.40f * u::m,
                             zc - 0.135f * u::m,
                             0.94f * u::m,
                             0.45f * u::m,
                             zc + 0.135f * u::m,
                             seat_col,
                             1.5f * u::m);
        }
        // Twin heavy timber trestle frames (x = ±0.64 m) + lower stretcher.
        for (const meters_t lx : { -0.64f * u::m, 0.64f * u::m }) {
          // Cross bearer under the bench seats and tabletop.
          emit_textured_box (dl,
                             lx - 0.045f * u::m,
                             0.33f * u::m,
                             -0.76f * u::m,
                             lx + 0.045f * u::m,
                             0.40f * u::m,
                             0.76f * u::m,
                             frame_col,
                             1.4f * u::m);
          emit_textured_box (dl,
                             lx - 0.045f * u::m,
                             0.62f * u::m,
                             -0.36f * u::m,
                             lx + 0.045f * u::m,
                             0.70f * u::m,
                             0.36f * u::m,
                             frame_col,
                             1.4f * u::m);
          // Four deeply grounded legs reaching -0.45 m for gentle meadow
          // slopes.
          for (const meters_t lz : { -0.48f * u::m, 0.48f * u::m })
            emit_textured_box (dl,
                               lx - 0.055f * u::m,
                               -0.45f * u::m,
                               lz - 0.055f * u::m,
                               lx + 0.055f * u::m,
                               0.70f * u::m,
                               lz + 0.055f * u::m,
                               frame_col,
                               1.4f * u::m);
        }
        // Longitudinal tie-beam stiffening the trestles.
        emit_textured_box (dl,
                           -0.64f * u::m,
                           0.28f * u::m,
                           -0.04f * u::m,
                           0.64f * u::m,
                           0.36f * u::m,
                           0.04f * u::m,
                           frame_col,
                           1.4f * u::m);
      }

      render::MeshPtr bake_trail_entry (render::Renderer& renderer,
                                        const model_mesh::Mesh& mesh,
                                        const render::Texture* wood) {
        using namespace trail_entry_model;
        using namespace mesh_primitives;
        const model_mesh::ReliefPaint timber[] {
          { paint_pine, wood, axis_x },
          { paint_sleepers, wood, axis_x },
          { paint_posts, wood, world_up },
          { paint_feet, wood, axis_z },
          { paint_shakes, wood, axis_z },
          { paint_rising, wood, unit_direction (normalized (Vec3 (1, 1, 0))) },
          { paint_falling,
            wood,
            unit_direction (normalized (Vec3 (-1, 1, 0))) },
        };
        render::DrawList dl;
        model_mesh::record (dl, mesh, false, nullptr, timber);
        dl.batch_static_materials ();
        return renderer.create_mesh (dl);
      }

      // Traditional Scandinavian coastal fishing-net drying rack (nätställning)
      // draped with dark tarred netting and cork floats, plus two stacked
      // weathered-pine fish crates underneath.
      void harbor_rack (auto& dl) {
        constexpr DisplayColor pole_col { 0.60f, 0.62f, 0.53f };
        constexpr DisplayColor net_col { 0.19f, 0.21f, 0.22f };
        constexpr DisplayColor cork_col { 0.82f, 0.68f, 0.44f };
        constexpr DisplayColor crate_col { 0.78f, 0.78f, 0.64f };

        // Twin stout timber upright posts & horizontal drying poles.
        for (const meters_t px : { -1.24f * u::m, 1.24f * u::m }) {
          emit_textured_box (dl,
                             px - 0.055f * u::m,
                             -0.55f * u::m,
                             -0.055f * u::m,
                             px + 0.055f * u::m,
                             1.78f * u::m,
                             0.055f * u::m,
                             pole_col,
                             1.4f * u::m);
          for (const auto sz : { -1.0f, 1.0f })
            emit_textured_box (dl,
                               px - 0.045f * u::m,
                               -0.30f * u::m,
                               sz * 0.24f * u::m - 0.04f * u::m,
                               px + 0.045f * u::m,
                               0.52f * u::m,
                               sz * 0.24f * u::m + 0.04f * u::m,
                               pole_col,
                               1.2f * u::m);
        }
        for (const meters_t hy : { 1.66f * u::m, 1.08f * u::m })
          emit_textured_box (dl,
                             -1.38f * u::m,
                             hy - 0.04f * u::m,
                             -0.04f * u::m,
                             1.38f * u::m,
                             hy + 0.04f * u::m,
                             0.04f * u::m,
                             pole_col,
                             1.4f * u::m);
        // Open-mesh tarred hemp fishing net lattice draped across the poles
        // with pale cork floats strung along the upper headrope.
        constexpr meters_t net_l = -1.08f * u::m;
        constexpr meters_t net_r = 1.08f * u::m;
        constexpr meters_t net_top = 1.64f * u::m;
        constexpr meters_t net_bot = 0.72f * u::m;
        if constexpr (std::is_same_v<decltype (dl), Joinery&>) {
          // Treat the net between the poles as a thin sheet.
          dl.box (net_l,
                  net_bot - .12f * u::m,
                  -.011f * u::m,
                  net_r,
                  1.04f * u::m,
                  .011f * u::m);
          dl.box (net_l,
                  1.12f * u::m,
                  -.011f * u::m,
                  net_r,
                  1.62f * u::m,
                  .011f * u::m);
        } else {
          for (int v = 0; v <= 12; ++v) {
            const auto f = static_cast<float> (v) / 12.0f;
            const meters_t x = net_l + f * (net_r - net_l);
            const meters_t sag = (0.12f * std::sin (f * 3.14159f)) * u::m;
            emit_textured_box (dl,
                               x - 0.011f * u::m,
                               net_bot - sag,
                               -0.011f * u::m,
                               x + 0.011f * u::m,
                               net_top,
                               0.011f * u::m,
                               net_col,
                               0.6f * u::m);
          }
          for (int r = 0; r <= 5; ++r) {
            const auto f = static_cast<float> (r) / 5.0f;
            const meters_t y = net_bot + f * (net_top - net_bot);
            emit_textured_box (dl,
                               net_l,
                               y - 0.011f * u::m,
                               -0.012f * u::m,
                               net_r,
                               y + 0.011f * u::m,
                               0.012f * u::m,
                               net_col,
                               0.6f * u::m);
          }
          for (int c = 0; c < 6; ++c) {
            const meters_t cx =
              (-0.92f + static_cast<float> (c) * 0.368f) * u::m;
            emit_textured_box (dl,
                               cx - 0.050f * u::m,
                               1.60f * u::m,
                               -0.048f * u::m,
                               cx + 0.050f * u::m,
                               1.70f * u::m,
                               0.048f * u::m,
                               cork_col,
                               1.0f * u::m);
          }
        }
        // Two weathered-pine fish crates resting neatly underneath.
        emit_textured_box (dl,
                           -0.78f * u::m,
                           -0.10f * u::m,
                           0.14f * u::m,
                           -0.16f * u::m,
                           0.32f * u::m,
                           0.56f * u::m,
                           crate_col,
                           1.2f * u::m);
        emit_textured_box (dl,
                           -0.06f * u::m,
                           -0.10f * u::m,
                           0.16f * u::m,
                           0.56f * u::m,
                           0.30f * u::m,
                           0.58f * u::m,
                           crate_col,
                           1.2f * u::m);
        emit_textured_box (dl,
                           -0.52f * u::m,
                           0.32f * u::m,
                           0.16f * u::m,
                           0.10f * u::m,
                           0.68f * u::m,
                           0.56f * u::m,
                           crate_col,
                           1.2f * u::m);
      }

      // Classic Swedish rural roadside mailbox stand (postlådeställ): four
      // painted letterboxes (royal blue, Posten yellow, Falu red, pine green)
      // mounted side by side beneath a little pitched weathered-timber rooflet.
      void mailbox_stand (auto& dl) {
        constexpr DisplayColor frame_col { 0.56f, 0.56f, 0.48f };
        constexpr DisplayColor roof_col { 0.28f, 0.25f, 0.22f };
        constexpr DisplayColor lid_dark { 0.14f, 0.15f, 0.16f };
        constexpr std::array<DisplayColor, 4> box_cols = { {
          { 0.14f, 0.34f, 0.62f },
          { 0.94f, 0.76f, 0.12f },
          { 0.58f, 0.15f, 0.11f },
          { 0.16f, 0.36f, 0.22f },
        } };

        // Twin deeply grounded timber end posts & cross-bar mounting shelf.
        for (const meters_t px : { -0.74f * u::m, 0.74f * u::m })
          emit_textured_box (dl,
                             px - 0.045f * u::m,
                             -0.55f * u::m,
                             -0.045f * u::m,
                             px + 0.045f * u::m,
                             1.58f * u::m,
                             0.045f * u::m,
                             frame_col,
                             1.2f * u::m);
        emit_textured_box (dl,
                           -0.78f * u::m,
                           0.96f * u::m,
                           -0.06f * u::m,
                           0.78f * u::m,
                           1.05f * u::m,
                           0.08f * u::m,
                           frame_col,
                           1.4f * u::m);
        emit_textured_box (dl,
                           -0.78f * u::m,
                           1.24f * u::m,
                           -0.06f * u::m,
                           0.78f * u::m,
                           1.32f * u::m,
                           -0.01f * u::m,
                           frame_col,
                           1.4f * u::m);
        // Pitched timber rain-roof overhang protecting the four letterboxes.
        emit_textured_box (dl,
                           -0.90f * u::m,
                           1.56f * u::m,
                           -0.22f * u::m,
                           0.90f * u::m,
                           1.63f * u::m,
                           0.28f * u::m,
                           roof_col,
                           1.4f * u::m);
        emit_textured_box (dl,
                           -0.88f * u::m,
                           1.63f * u::m,
                           -0.11f * u::m,
                           0.88f * u::m,
                           1.68f * u::m,
                           0.15f * u::m,
                           roof_col,
                           1.4f * u::m);
        // Four painted Swedish letterboxes with overhanging top rain-lids.
        for (int b = 0; b < 4; ++b) {
          const meters_t bx = (-0.51f + static_cast<float> (b) * 0.34f) * u::m;
          emit_textured_box (dl,
                             bx - 0.115f * u::m,
                             1.03f * u::m,
                             -0.02f * u::m,
                             bx + 0.115f * u::m,
                             1.41f * u::m,
                             0.16f * u::m,
                             box_cols[static_cast<std::size_t> (b)],
                             1.2f * u::m);
          emit_textured_box (dl,
                             bx - 0.125f * u::m,
                             1.41f * u::m,
                             -0.03f * u::m,
                             bx + 0.125f * u::m,
                             1.45f * u::m,
                             0.19f * u::m,
                             lid_dark,
                             1.0f * u::m);
        }
      }

      // Weathered-timber Nordic square planter box (blomlåda) filled with dark
      // garden earth, leafy greenery, and bright Swedish red geranium & golden
      // marigold flower clusters.
      render::MeshPtr bake_flower_box (render::Renderer& renderer,
                                       const render::Texture* wood) {
        constexpr DisplayColor box_col { 0.68f, 0.70f, 0.58f };
        constexpr DisplayColor trim_col { 0.52f, 0.52f, 0.44f };
        constexpr DisplayColor soil_col { 0.22f, 0.17f, 0.12f };
        constexpr DisplayColor leaf_a { 0.18f, 0.42f, 0.16f };
        constexpr DisplayColor leaf_b { 0.24f, 0.48f, 0.18f };
        constexpr DisplayColor geranium { 0.86f, 0.16f, 0.14f };
        constexpr DisplayColor marigold { 0.96f, 0.74f, 0.12f };
        constexpr DisplayColor white_bloom { 0.96f, 0.95f, 0.90f };

        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.88f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        if (wood)
          dl.set_texture (wood);
        // Tapered-look planked timber planter trough with rim coping & corner
        // posts anchored -0.25 m into the square.
        emit_textured_box (dl,
                           -0.58f * u::m,
                           -0.25f * u::m,
                           -0.28f * u::m,
                           0.58f * u::m,
                           0.44f * u::m,
                           0.28f * u::m,
                           box_col,
                           1.2f * u::m);
        emit_textured_box (dl,
                           -0.63f * u::m,
                           0.42f * u::m,
                           -0.33f * u::m,
                           0.63f * u::m,
                           0.48f * u::m,
                           0.33f * u::m,
                           trim_col,
                           1.2f * u::m);
        for (const meters_t cx : { -0.57f * u::m, 0.57f * u::m })
          for (const meters_t cz : { -0.27f * u::m, 0.27f * u::m })
            emit_textured_box (dl,
                               cx - 0.045f * u::m,
                               -0.25f * u::m,
                               cz - 0.045f * u::m,
                               cx + 0.045f * u::m,
                               0.48f * u::m,
                               cz + 0.045f * u::m,
                               trim_col,
                               1.0f * u::m);
        // Dark garden soil bed inside the rim.
        emit_textured_box (dl,
                           -0.54f * u::m,
                           0.44f * u::m,
                           -0.24f * u::m,
                           0.54f * u::m,
                           0.49f * u::m,
                           0.24f * u::m,
                           soil_col,
                           1.0f * u::m);
        // Lush leafy clumps and bright Swedish flower heads.
        std::uint32_t h = 0xf10be7u;
        for (int i = 0; i < 9; ++i) {
          advance_lcg (h);
          const auto jitter_x =
            (static_cast<float> ((h >> 16) & 31u) / 31.0f - 0.5f) * 0.08f;
          const auto jitter_z =
            (static_cast<float> ((h >> 8) & 31u) / 31.0f - 0.5f) * 0.22f;
          const meters_t fx =
            (-0.44f + static_cast<float> (i) * 0.11f + jitter_x) * u::m;
          const meters_t fz = jitter_z * u::m;
          const meters_t lh =
            (0.14f + 0.08f * static_cast<float> ((h >> 4) & 7u) / 7.0f) * u::m;
          emit_textured_box (dl,
                             fx - 0.095f * u::m,
                             0.48f * u::m,
                             fz - 0.095f * u::m,
                             fx + 0.095f * u::m,
                             0.48f * u::m + lh,
                             fz + 0.095f * u::m,
                             (i % 2 == 0) ? leaf_a : leaf_b,
                             0.8f * u::m);
          const DisplayColor bloom =
            (i % 3 == 0) ? geranium : ((i % 3 == 1) ? marigold : white_bloom);
          emit_textured_box (dl,
                             fx - 0.055f * u::m,
                             0.46f * u::m + lh,
                             fz - 0.055f * u::m,
                             fx + 0.055f * u::m,
                             0.55f * u::m + lh,
                             fz + 0.055f * u::m,
                             bloom,
                             0.6f * u::m);
        }
        return renderer.create_mesh (dl);
      }

      void overlook_deck (auto& dl) {
        constexpr DisplayColor plank_col { 0.78f, 0.72f, 0.63f };
        constexpr DisplayColor beam_col { 0.50f, 0.45f, 0.39f };
        constexpr DisplayColor rail_col { 0.72f, 0.67f, 0.58f };
        constexpr DisplayColor cap_col { 0.44f, 0.39f, 0.34f };

        // Six deep timber pier posts reaching -2.2 m down rocky cascade banks.
        for (const meters_t px : { -1.46f * u::m, 1.46f * u::m }) {
          for (const meters_t pz :
               { -0.88f * u::m, 0.28f * u::m, 1.36f * u::m }) {
            emit_textured_box (dl,
                               px - 0.08f * u::m,
                               -2.20f * u::m,
                               pz - 0.08f * u::m,
                               px + 0.08f * u::m,
                               0.00f * u::m,
                               pz + 0.08f * u::m,
                               beam_col,
                               1.4f * u::m);
          }
        }
        // Heavy longitudinal bearer beams & front/back rim joists.
        for (const meters_t bx : { -1.42f * u::m, 0.0f * u::m, 1.42f * u::m })
          emit_textured_box (dl,
                             bx - 0.075f * u::m,
                             -0.20f * u::m,
                             -1.02f * u::m,
                             bx + 0.075f * u::m,
                             0.00f * u::m,
                             1.46f * u::m,
                             beam_col,
                             1.4f * u::m);
        for (const meters_t bz : { -1.00f * u::m, 1.44f * u::m })
          emit_textured_box (dl,
                             -1.64f * u::m,
                             -0.18f * u::m,
                             bz - 0.06f * u::m,
                             1.64f * u::m,
                             0.00f * u::m,
                             bz + 0.06f * u::m,
                             beam_col,
                             1.4f * u::m);
        // Eleven weathered timber deck planks with crisp shadow gaps.
        constexpr int planks = 11;
        constexpr meters_t z_start = -1.05f * u::m;
        constexpr meters_t z_end = 1.52f * u::m;
        if constexpr (std::is_same_v<decltype (dl), Joinery&>) {
          // A continuous surface keeps tyres off the plank seams.
          dl.box (-1.66f * u::m,
                  {},
                  z_start,
                  1.66f * u::m,
                  .06f * u::m,
                  z_end - .016f * u::m,
                  true);
          dl.box (-1.30f * u::m,
                  -.16f * u::m,
                  -1.26f * u::m,
                  1.30f * u::m,
                  -.02f * u::m,
                  -1.03f * u::m,
                  true);
        } else {
          const meters_t step = (z_end - z_start) / static_cast<float> (planks);
          std::uint32_t h = 0xfa115u;
          for (int i = 0; i < planks; ++i) {
            advance_lcg (h);
            const auto shade =
              (0.86f + 0.22f * static_cast<float> ((h >> 16) & 255u) / 255.0f) *
              scale_factor[one];
            const meters_t pz0 = z_start + static_cast<float> (i) * step;
            const meters_t pz1 = pz0 + step - 0.016f * u::m;
            emit_textured_box (dl,
                               -1.66f * u::m,
                               0.00f * u::m,
                               pz0,
                               1.66f * u::m,
                               0.06f * u::m,
                               pz1,
                               scale_display (plank_col, shade),
                               1.6f * u::m);
          }
          // Rear trail entry step board bridging smoothly onto the deck.
          emit_textured_box (dl,
                             -1.30f * u::m,
                             -0.16f * u::m,
                             -1.26f * u::m,
                             1.30f * u::m,
                             -0.02f * u::m,
                             -1.03f * u::m,
                             beam_col,
                             1.4f * u::m);
        }
        // Front & short side-wing rustic wooden viewing balustrade posts.
        const std::array<std::pair<meters_t, meters_t>, 5> rail_posts = { {
          { -1.56f * u::m, 1.42f * u::m },
          { 0.00f * u::m, 1.42f * u::m },
          { 1.56f * u::m, 1.42f * u::m },
          { -1.56f * u::m, 0.26f * u::m },
          { 1.56f * u::m, 0.26f * u::m },
        } };
        for (const auto& [rx, rz] : rail_posts) {
          emit_textured_box (dl,
                             rx - 0.055f * u::m,
                             0.06f * u::m,
                             rz - 0.055f * u::m,
                             rx + 0.055f * u::m,
                             1.02f * u::m,
                             rz + 0.055f * u::m,
                             rail_col,
                             1.4f * u::m);
          emit_textured_box (dl,
                             rx - 0.068f * u::m,
                             1.02f * u::m,
                             rz - 0.068f * u::m,
                             rx + 0.068f * u::m,
                             1.055f * u::m,
                             rz + 0.068f * u::m,
                             cap_col,
                             1.4f * u::m);
        }
        // Broad top handrail, mid rail, and toe kickboard along the front edge.
        emit_textured_box (dl,
                           -1.64f * u::m,
                           0.96f * u::m,
                           1.35f * u::m,
                           1.64f * u::m,
                           1.04f * u::m,
                           1.49f * u::m,
                           rail_col,
                           1.6f * u::m);
        emit_textured_box (dl,
                           -1.56f * u::m,
                           0.50f * u::m,
                           1.38f * u::m,
                           1.56f * u::m,
                           0.58f * u::m,
                           1.46f * u::m,
                           rail_col,
                           1.6f * u::m);
        emit_textured_box (dl,
                           -1.56f * u::m,
                           0.06f * u::m,
                           1.39f * u::m,
                           1.56f * u::m,
                           0.16f * u::m,
                           1.45f * u::m,
                           beam_col,
                           1.6f * u::m);
        // Short side-wing handrails and mid rails framing the lookout bay.
        for (const meters_t sx : { -1.56f * u::m, 1.56f * u::m }) {
          emit_textured_box (dl,
                             sx - 0.065f * u::m,
                             0.96f * u::m,
                             0.20f * u::m,
                             sx + 0.065f * u::m,
                             1.04f * u::m,
                             1.42f * u::m,
                             rail_col,
                             1.6f * u::m);
          emit_textured_box (dl,
                             sx - 0.04f * u::m,
                             0.50f * u::m,
                             0.26f * u::m,
                             sx + 0.04f * u::m,
                             0.58f * u::m,
                             1.42f * u::m,
                             rail_col,
                             1.6f * u::m);
        }
      }

      render::MeshPtr bake_summit_plaque (render::Renderer& renderer) {
        namespace mp = mesh_primitives;
        constexpr DisplayColor post_col { 0.34f, 0.29f, 0.23f };
        constexpr DisplayColor frame_col { 0.44f, 0.38f, 0.30f };
        constexpr DisplayColor board_col { 0.14f, 0.20f, 0.17f };
        constexpr DisplayColor roof_col { 0.26f, 0.22f, 0.18f };

        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.88f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        // Twin deeply-grounded timber posts flanking the plaque cleanly.
        for (const meters_t px : { -0.52f * u::m, 0.52f * u::m })
          mp::emit_box (dl,
                        px - 0.045f * u::m,
                        -0.65f * u::m,
                        -0.045f * u::m,
                        px + 0.045f * u::m,
                        1.30f * u::m,
                        0.045f * u::m,
                        post_col);
        // Timber border frame & dark Nordic pine-slate signboard face.
        mp::emit_box (dl,
                      -0.48f * u::m,
                      0.74f * u::m,
                      -0.026f * u::m,
                      0.48f * u::m,
                      1.28f * u::m,
                      0.026f * u::m,
                      frame_col);
        mp::emit_box (dl,
                      -0.44f * u::m,
                      0.78f * u::m,
                      -0.030f * u::m,
                      0.44f * u::m,
                      1.24f * u::m,
                      0.030f * u::m,
                      board_col);
        // Protective Nordic timber snow-cap hood over the plaque.
        mp::emit_box (dl,
                      -0.58f * u::m,
                      1.28f * u::m,
                      -0.12f * u::m,
                      0.58f * u::m,
                      1.35f * u::m,
                      0.12f * u::m,
                      roof_col);
        mp::emit_box (dl,
                      -0.56f * u::m,
                      1.35f * u::m,
                      -0.06f * u::m,
                      0.56f * u::m,
                      1.39f * u::m,
                      0.06f * u::m,
                      roof_col);
        return renderer.create_mesh (dl);
      }

      render::MeshPtr bake_village_sign (render::Renderer& renderer) {
        namespace mp = mesh_primitives;
        constexpr DisplayColor post_col { 0.24f, 0.25f, 0.26f };
        constexpr DisplayColor border_col { 0.13f, 0.14f, 0.15f };
        constexpr DisplayColor face_col { 0.94f, 0.93f, 0.90f };

        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.05f * proportion[one],
                     0.72f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);
        // Twin dark-painted timber/iron posts flanking the outer sign edges.
        for (const meters_t px : { -0.77f * u::m, 0.77f * u::m })
          mp::emit_box (dl,
                        px - 0.042f * u::m,
                        -0.65f * u::m,
                        -0.042f * u::m,
                        px + 0.042f * u::m,
                        1.80f * u::m,
                        0.042f * u::m,
                        post_col);
        // Swedish F19 ortnamnsskylt: charcoal outer border + crisp white face.
        mp::emit_box (dl,
                      -0.73f * u::m,
                      1.26f * u::m,
                      -0.022f * u::m,
                      0.73f * u::m,
                      1.78f * u::m,
                      0.022f * u::m,
                      border_col);
        mp::emit_box (dl,
                      -0.68f * u::m,
                      1.31f * u::m,
                      -0.026f * u::m,
                      0.68f * u::m,
                      1.73f * u::m,
                      0.026f * u::m,
                      face_col);
        // Slim charcoal weather drip cap along top edge.
        mp::emit_box (dl,
                      -0.84f * u::m,
                      1.78f * u::m,
                      -0.06f * u::m,
                      0.84f * u::m,
                      1.83f * u::m,
                      0.06f * u::m,
                      post_col);
        return renderer.create_mesh (dl);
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

      // Each bed and flagstone has its own bearing on the meadow.
      constexpr std::array<std::array<meters_t, 2>, 10> garden_sites {
        { { -1.85f * u::m, -1.55f * u::m },
          { 1.85f * u::m, -1.55f * u::m },
          { -1.85f * u::m, 1.45f * u::m },
          { 1.85f * u::m, 1.45f * u::m },
          { 0 * u::m, -2.14f * u::m },
          { .05f * u::m, -1.08f * u::m },
          { -.04f * u::m, -.06f * u::m },
          { .06f * u::m, 1.02f * u::m },
          { -.05f * u::m, 2.1f * u::m },
          { 0 * u::m, 3.16f * u::m } }
      };

      LanternOffset garden_part (std::size_t j) {
        const auto& p = garden_sites[j];
        return { p[0],
                 p[1],
                 (j < 4 ? (j / 2) * 3.14159f : j * 0.47f) * u::rad };
      }

      render::MeshPtr bake_cairn (render::Renderer& renderer,
                                  const render::Texture* granite) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f, 0.89f, 0.0f);
        dl.set_texture (granite, true);
        const auto place_stone = [&] (int seed,
                                      meters_t x,
                                      meters_t y,
                                      meters_t z,
                                      meters_t r,
                                      meters_t h) {
          build_fieldstone (dl,
                            seed,
                            at_height (plan_position (x, z), y),
                            r,
                            h,
                            seed * 0.65f * u::rad,
                            Vec3 (.06f, 0, -.04f));
        };
        for (int i = 0; i < 5; ++i) {
          const auto a = 1.2566f * i * u::rad;
          place_stone (i + 1,
                       0.34f * u::m * libm::cos (a),
                       -.16f * u::m,
                       .34f * u::m * libm::sin (a),
                       .38f * u::m,
                       .45f * u::m);
        }
        meters_t y = .17f * u::m;
        for (int i = 0; i < 5; ++i) {
          const auto h = (.34f - .035f * i) * u::m;
          place_stone (i + 11,
                       (i % 2 ? .045f : -.02f) * u::m,
                       y,
                       .02f * i * u::m,
                       (.59f - .091f * i) * u::m,
                       h);
          y += .85f * h;
        }
        dl.bake_ambient_occlusion (0.8f * u::m);
        return renderer.create_mesh (dl);
      }

      render::MeshPtr bake_wayside (render::Renderer& renderer,
                                    const model_mesh::Mesh& mesh,
                                    const render::Texture* wood,
                                    const render::Texture* stone) {
        render::DrawList dl;
        record_wayside (dl, mesh, wood, stone);
        dl.batch_static_materials ();
        return renderer.create_mesh (dl);
      }

      // The winter hideout replaces just the first windbreak. Keep the
      // sleeping deck and outside fire in their ordinary site coordinates.
      render::MeshPtr ice_bunker (render::Renderer& renderer) {
        render::DrawList dl;
        dl.fogged (true);
        dl.lit (true);
        constexpr auto mm = .001f * u::m;
        const auto box =
          [&] (int x, int y, int z, int w, int h, int d, DisplayColor c) {
            mesh_primitives::emit_box (dl,
                                       x * mm,
                                       y * mm,
                                       z * mm,
                                       (x + w) * mm,
                                       (y + h) * mm,
                                       (z + d) * mm,
                                       c);
          };
        constexpr DisplayColor iron { .075f, .15f, .24f },
          ice { .46f, .78f, .91f }, frost { .88f, .97f, 1.f },
          lamp { .11f, 1.66f, 1.96f }, blue { .22f, .44f, .67f };
        box (-1670, -750, -3690, 3340, 1040, 2250, iron);
        for (int i = 0; i < 16; ++i)
          box (-1600 + i * 200, 290, -3660, 195, 10, 2220, blue);
        for (int row = 0; row < 6; ++row) {
          const int y = 300 + row * 365;
          for (int i = 0; i < 6; ++i)
            box (-1800 + i * 600,
                 y,
                 -3850,
                 596,
                 362,
                 330,
                 (row + i) % 3 ? ice : frost);
          for (int x : { -1800, 1460 })
            for (int j = 0; j < 4; ++j)
              box (x,
                   y,
                   -3520 + j * 530,
                   340,
                   362,
                   526,
                   (row + j) % 3 ? ice : blue);
          for (int x : { -1800, 740 })
            box (x, y, -1510, 1060, 362, 260, row % 2 ? ice : frost);
        }
        // Snowcap, recessed blast door frame and raised threshold.
        box (-1880, 2470, -3940, 3760, 210, 2840, iron);
        box (-1940, 2680, -4000, 3880, 195, 2960, frost);
        box (-1680, 2875, -3850, 3360, 100, 2660, frost);
        box (-990, 2260, -1590, 1980, 310, 445, iron);
        for (int x : { -944, 706 }) {
          box (x, 230, -1590, 238, 2050, 445, iron);
          for (int i = 0; i < 5; ++i)
            box (x, 410 + 375 * i, -1145, 238, 70, 30, blue);
        }
        box (-700, 0, -1440, 1400, 150, 310, blue);
        // A bank of instruments, storage cells and a polar radar screen.
        box (-1230, 305, -3500, 2460, 548, 288, iron);
        box (-1260, 853, -3510, 2520, 65, 338, blue);
        box (-880, 1000, -3520, 1760, 1090, 105, iron);
        for (int x : { -1370, 980 })
          box (x, 940, -3520, 390, 1170, 103, blue);
        dl.lit (false);
        for (int x : { -720, 690 })
          box (x, 340, -1138, 30, 1890, 20, lamp);
        for (int x : { -1410, 1370 })
          box (x, 2320, -3490, 40, 75, 1930, lamp);
        for (int i = 0; i < 15; ++i)
          box (-1130 + i * 154,
               712,
               -3209,
               94,
               34,
               14,
               i % 4 ? lamp : DisplayColor { 1.8f, .55f, .13f });
        for (int i = 0; i < 3; ++i) {
          dl.push ();
          dl.translate (displacement ({}, 2410 * mm, -1130 * mm));
          dl.rotate (i * 60.f * u::deg, 0, 0, 1);
          box (-125, -13, -10, 250, 26, 20, lamp);
          dl.pop ();
        }
        for (int r : { 145, 280, 430 })
          for (int i = 0; i < 48; ++i) {
            dl.push ();
            dl.translate (displacement ({}, 1545 * mm, -3398 * mm));
            dl.rotate (i * 7.5f * u::deg, 0, 0, 1);
            box (-r / 14, r, -4, r / 7, 10, 8, { .08f, .75f, .8f });
            dl.pop ();
          }
        for (int i = 0; i < 8; ++i) {
          box (
            -770 + i * 211, 1160 + ((i * 311) % 771), -3386, 37, 37, 10, lamp);
          for (int x : { -1300, 1050 })
            box (x, 1050 + 130 * i, -3400, 244, 32, 12, i % 3 ? lamp : frost);
        }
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
          return bake_wayside (renderer, garden_fence, wood, stone);
        case ConvivialPropKind::Cairn:
          return bake_cairn (renderer, stone);
        case ConvivialPropKind::Count:
          return {};
        }
        return {};
      }

      void Joinery::box (meters_t x0,
                         meters_t y0,
                         meters_t z0,
                         meters_t x1,
                         meters_t y1,
                         meters_t z1,
                         bool walkable_floor) const {
        const meters_t hx = 0.5f * abs (x1 - x0);
        const meters_t hy = 0.5f * abs (y1 - y0);
        const meters_t hz = 0.5f * abs (z1 - z0);
        if (hx <= 1e-3f * u::m || hy <= 1e-3f * u::m || hz <= 1e-3f * u::m)
          return;
        const displacement_t mid =
          displacement (0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.5f * (z0 + z1));
        const direction_t ax =
          unit_direction (normalized (frame.transform_vector (Vec3 (1, 0, 0))));
        const direction_t ay =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 1, 0))));
        const direction_t az =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 0, 1))));
        const auto scale = length (frame.transform_vector (Vec3 (1, 0, 0)));
        boxes.push_back ({
          .center = position (frame.transform_point (displacement_value (mid))),
          .x_axis = ax,
          .y_axis = ay,
          .z_axis = az,
          .half_extents = spatial_extent_in_metres (
            Vec3 (meters_value (hx), meters_value (hy), meters_value (hz)) *
            scale),
          .walkable_floor = walkable_floor,
        });
      }

      // Dimensions in millimetres from the boards in tools/figure/wayside.py.
      constexpr auto mm = .001f * u::m;

      void seat_contacts (const Joinery& seat, bool camp) {
        const auto end = (camp ? 985 : 1060) * mm;
        seat.box (-end, 408 * mm, -226 * mm, end, 484 * mm, 226 * mm);
        seat.box (-810 * mm, 172 * mm, -45 * mm, 810 * mm, 268 * mm, 45 * mm);
        for (const auto x : { -720 * mm, 720 * mm }) {
          seat.box (
            x - 80 * mm, 310 * mm, -260 * mm, x + 80 * mm, 408 * mm, 260 * mm);
          for (int side : { -1, 1 }) {
            const Joinery leg { seat.frame *
                                  Mat4::translation (Vec3 (
                                    meters_value (x), -.195f, side * .205f)) *
                                  Mat4::rotation (-side * .132f * u::rad,
                                                  Vec3 (1, 0, 0)),
                                seat.boxes };
            leg.box (-58 * mm, -570 * mm, -60 * mm, 58 * mm, 570 * mm, 60 * mm);
          }
          if (!camp) {
            seat.box (
              x - 32 * mm, 484 * mm, 117 * mm, x + 32 * mm, 656 * mm, 183 * mm);
            seat.box (x - 49 * mm,
                      656 * mm,
                      -310 * mm,
                      x + 49 * mm,
                      705 * mm,
                      200 * mm);
          }
        }
        if (!camp) {
          const Joinery back {
            seat.frame * Mat4::translation (Vec3 (0, .793f, -.269f)) *
              Mat4::rotation (-.224f * u::rad, Vec3 (1, 0, 0)),
            seat.boxes
          };
          back.box (-end, -215 * mm, -27 * mm, end, 215 * mm, 27 * mm);
          for (const auto x : { -720 * mm, 720 * mm })
            back.box (x - 45 * mm,
                      -640 * mm,
                      -100 * mm,
                      x + 45 * mm,
                      210 * mm,
                      -27 * mm);
        }
      }

      void shelter_contacts (const Joinery& shelter, bool bunker) {
        if (bunker) {
          shelter.box (-1670 * mm,
                       -750 * mm,
                       -3690 * mm,
                       1670 * mm,
                       300 * mm,
                       -1440 * mm,
                       true);
          shelter.box (
            -1800 * mm, 300 * mm, -3850 * mm, 1800 * mm, 2470 * mm, -3520 * mm);
          for (int side : { -1, 1 }) {
            shelter.box (side * 1460 * mm,
                         300 * mm,
                         -3520 * mm,
                         side * 1800 * mm,
                         2470 * mm,
                         -1510 * mm);
            shelter.box (side * 706 * mm,
                         230 * mm,
                         -1590 * mm,
                         side * 944 * mm,
                         2260 * mm,
                         -1145 * mm);
            shelter.box (side * 944 * mm,
                         300 * mm,
                         -1510 * mm,
                         side * 1800 * mm,
                         2470 * mm,
                         -1250 * mm);
          }
          shelter.box (
            -990 * mm, 2260 * mm, -1590 * mm, 990 * mm, 2470 * mm, -1145 * mm);
          shelter.box (-1880 * mm,
                       2470 * mm,
                       -3940 * mm,
                       1880 * mm,
                       2875 * mm,
                       -1100 * mm);
          shelter.box (
            -1260 * mm, 300 * mm, -3500 * mm, 1260 * mm, 920 * mm, -3170 * mm);
          shelter.box (
            -700 * mm, {}, -1440 * mm, 700 * mm, 150 * mm, -1130 * mm, true);
          return;
        }
        shelter.box (-1660 * mm,
                     232 * mm,
                     -3685 * mm,
                     1660 * mm,
                     302 * mm,
                     -1435 * mm,
                     true);
        shelter.box (
          -1430 * mm, 302 * mm, -3655 * mm, 1430 * mm, 1606 * mm, -3565 * mm);
        for (const auto z : { -3580 * mm, -1600 * mm }) {
          shelter.box (
            -1690 * mm, 55 * mm, z - 85 * mm, 1690 * mm, 232 * mm, z + 85 * mm);
          for (const auto x : { -1520 * mm, 1520 * mm }) {
            shelter.box (x - 175 * mm,
                         -995 * mm,
                         z - 180 * mm,
                         x + 175 * mm,
                         175 * mm,
                         z + 180 * mm);
            const auto top = z < -2.f * u::m ? 1540 * mm : 2106 * mm;
            shelter.box (x - 90 * mm,
                         302 * mm,
                         z - 90 * mm,
                         x + 90 * mm,
                         top,
                         z + 90 * mm);
          }
        }
        for (const auto x : { -1540 * mm, 1540 * mm }) {
          shelter.box (x - 48 * mm,
                       302 * mm,
                       -3490 * mm,
                       x + 48 * mm,
                       1036 * mm,
                       -1690 * mm);
          for (int i = 0; i < 4; ++i)
            shelter.box (x - 48 * mm,
                         (1036 + i * 143) * mm,
                         -3490 * mm,
                         x + 48 * mm,
                         (1179 + i * 143) * mm,
                         (-1775 - i * 205) * mm);
        }
        const Joinery roof {
          shelter.frame * Mat4::translation (Vec3 (0, 1.98f, -2.55f)) *
            Mat4::rotation (-.28226f * u::rad, Vec3 (1, 0, 0)),
          shelter.boxes
        };
        roof.box (
          -1920 * mm, -120 * mm, -1580 * mm, 1920 * mm, 120 * mm, 1580 * mm);
      }

      void garden_contacts (const Joinery& fence) {
        for (int side : { -1, 1 }) {
          const auto x = side * 3600 * mm;
          const auto gate = side * 1160 * mm;
          for (const auto z : { -3600 * mm, 0 * mm, 3600 * mm })
            fence.box (x - 65 * mm,
                       -720 * mm,
                       z - 70 * mm,
                       x + 65 * mm,
                       1090 * mm,
                       z + 70 * mm);
          fence.box (gate - 65 * mm,
                     -720 * mm,
                     3530 * mm,
                     gate + 65 * mm,
                     1090 * mm,
                     3670 * mm);
          for (const auto y : { 480 * mm, 820 * mm }) {
            fence.box (x - 30 * mm,
                       y - 46 * mm,
                       -3530 * mm,
                       x + 30 * mm,
                       y + 46 * mm,
                       3530 * mm);
            fence.box (side * 65 * mm,
                       y - 46 * mm,
                       -3630 * mm,
                       side * 3535 * mm,
                       y + 46 * mm,
                       -3570 * mm);
            fence.box (side * 1225 * mm,
                       y - 46 * mm,
                       3570 * mm,
                       side * 3535 * mm,
                       y + 46 * mm,
                       3630 * mm);
          }
          const Joinery brace {
            fence.frame *
              Mat4::translation (Vec3 (side * 2.38f, .65f, 3.546f)) *
              Mat4::rotation (-.17046f * u::rad, Vec3 (0, 0, 1)),
            fence.boxes
          };
          brace.box (
            -1238 * mm, -42 * mm, -28 * mm, 1238 * mm, 42 * mm, 28 * mm);
        }
        fence.box (
          -65 * mm, -720 * mm, -3670 * mm, 65 * mm, 1090 * mm, -3530 * mm);
      }

      void fountain_contacts (const Joinery& stone) {
        // Sixteen coping stones around an open pool, not a solid drum.
        // Split the foundation into chords under the water surface.
        for (int i = 0; i < 16; ++i) {
          const auto yaw = mesh_primitives::tau * (i / 16.f);
          const Joinery course {
            stone.frame * Mat4::rotation (yaw, Vec3 (0, 1, 0)), stone.boxes
          };
          course.box (
            -310 * mm, 85 * mm, 1280 * mm, 310 * mm, 655 * mm, 1599 * mm);
          course.box (-370 * mm,
                      -430 * mm,
                      1520 * mm,
                      370 * mm,
                      85 * mm,
                      1952 * mm,
                      true);
        }
        for (int i = -5; i <= 5; ++i) {
          const auto z = i * 280 * mm;
          constexpr auto radius = 1550 * mm;
          const meters_t half = sqrt (radius * radius - z * z);
          stone.box (
            -half, -720 * mm, z - 140 * mm, half, 130 * mm, z + 140 * mm, true);
        }
        stone.box (
          -400 * mm, 130 * mm, -400 * mm, 400 * mm, 670 * mm, 400 * mm);
      }

      square_meters_t dist2 (const position_t& a, const position_t& b) {
        const displacement_t d = a - b;
        return dot (d, d);
      }

      bool flowing_water (const PlaceGround& ground, plan_position_t at) {
        if (!ground.current)
          return false;
        const auto flow = ground.current (at).numerical_value_in (u::m / u::s);
        return length2 (flow) > 1e-4f;
      }

      bool site_dry_and_clear (const PlaceGround& ground,
                               plan_position_t at,
                               meters_t pad_radius,
                               meters_t max_relief,
                               bool allow_near_road) {
        if (!ground.ground || !ground.water)
          return false;
        const terrain::SurfaceElevation h0 = ground.ground (at);
        if (ground.water (at) >= h0 - 0.15f * u::m ||
            flowing_water (ground, at))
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
          if (ground.water (p) >= hp - 0.05f * u::m ||
              flowing_water (ground, p))
            return false;
          lo = std::min (lo, hp);
          hi = std::max (hi, hp);
        }
        return quantity_cast<isq::height> (hi - lo) <= max_relief;
      }

      struct ClaimedZone {
        plan_position_t center {};
        meters_t radius {};
      };

      bool
      clear_of_existing (plan_position_t at,
                         meters_t radius,
                         plan_extent_t period,
                         const PlacesPlan* existing_places,
                         const terrain::SiteEarthworks* existing_earthworks,
                         std::span<const ClaimedZone> claimed) {
        for (const ClaimedZone& z : claimed) {
          const meters_t gap = radius + z.radius;
          if (torus_flat_dist (at, z.center, period) < gap)
            return false;
        }
        if (existing_places) {
          for (const PlacesPlan::Clearing& c : existing_places->clearings) {
            if (torus_flat_dist (at, plan (c.centre), period) <
                radius + c.radius + 2.0f * u::m)
              return false;
          }
          for (const Farm& f : existing_places->farms)
            for (const Building& b : f.buildings)
              if (torus_flat_dist (at, plan (b.at), period) <
                  radius + 11.0f * u::m)
                return false;
        }
        if (existing_earthworks) {
          for (const terrain::GradingPad& pad : existing_earthworks->pads ()) {
            const meters_t pr =
              std::max (pad.half_x, pad.half_z) + pad.min_batter;
            if (torus_flat_dist (at, pad.center, period) <
                radius + pr + 2.0f * u::m)
              return false;
          }
        }
        return true;
      }

      meters_t road_batter_cap (const PlaceGround& ground,
                                plan_position_t at,
                                meters_t pad_extent,
                                meters_t desired_max) {
        if (!ground.roads)
          return desired_max;
        const terrain::RoadSample rs = ground.roads->nearest (at);
        if (!rs.found || rs.kind != terrain::Road::Kind::Road)
          return desired_max;
        const meters_t clearance =
          abs (rs.across) - (rs.half_width + rs.shoulder + pad_extent);
        if (clearance <= 1.5f * u::m)
          return 2.0f * u::m;
        return std::clamp (clearance, 2.0f * u::m, desired_max);
      }

      terrain::SurfaceElevation graded_pad_elevation (const PlaceGround& ground,
                                                      plan_position_t center,
                                                      direction_t forward,
                                                      meters_t half_x,
                                                      meters_t half_z,
                                                      meters_t water_margin) {
        const terrain::SurfaceElevation water_y = ground.water (center);
        const terrain::SurfaceElevation min_dry = water_y + water_margin;
        return terrain::SiteEarthworks::balanced_elevation (
          ground.ground,
          center,
          to_plan_dir (forward),
          half_x,
          half_z,
          min_dry);
      }

      void add_graded_pad (ConvivialPlacesPlan& plan,
                           const PlaceGround& ground,
                           plan_position_t center,
                           direction_t forward,
                           meters_t half_x,
                           meters_t half_z,
                           meters_t corner_radius,
                           terrain::SurfaceElevation elevation,
                           meters_t apron_forward = 0.0f * u::m,
                           meters_t apron_half_x = 0.0f * u::m) {
        const meters_t extent = std::max (half_x, half_z);
        const meters_t max_b =
          road_batter_cap (ground, center, extent, 9.5f * u::m);
        const meters_t min_b = std::min (3.2f * u::m, max_b);
        plan.earthworks.add ({
          .center = center,
          .forward = to_plan_dir (forward),
          .half_x = half_x,
          .half_z = half_z,
          .corner_radius = corner_radius,
          .elevation = elevation,
          .min_batter = min_b,
          .max_batter = max_b,
          .apron_forward = apron_forward,
          .apron_half_x = apron_half_x,
        });
      }

      // Searches around `anchor` for a calm shoreline spot where a timber
      // jetty can project cleanly from dry earth into swimmable/boatable water.
      std::optional<Jetty> plan_waterfront_jetty (const PlaceGround& ground,
                                                  plan_position_t anchor,
                                                  meters_t half_width) {
        if (!ground.ground || !ground.water)
          return std::nullopt;
        for (meters_t r = 4.0f * u::m; r <= 56.0f * u::m; r += 4.0f * u::m) {
          for (int k = 0; k < 24; ++k) {
            const radians_t ang = (2.0f * std::numbers::pi_v<float> *
                                   static_cast<float> (k) / 24.0f) *
                                  u::rad;
            const plan_position_t shore =
              anchor + plan_displacement (cr::cos (radians_value (ang)) * r,
                                          cr::sin (radians_value (ang)) * r);
            const terrain::SurfaceElevation gh = ground.ground (shore);
            const terrain::SurfaceElevation wh = ground.water (shore);
            if (gh < wh + 0.12f * u::m || gh > wh + 1.15f * u::m)
              continue;
            // Find the seaward direction with calm water reaching depth.
            for (int d = 0; d < 12; ++d) {
              const radians_t bang = (2.0f * std::numbers::pi_v<float> *
                                      static_cast<float> (d) / 12.0f) *
                                     u::rad;
              const direction_t out =
                unit_direction (Vec3 (cr::cos (radians_value (bang)),
                                      0.0f,
                                      cr::sin (radians_value (bang))));
              const plan_position_t back =
                shift_plan (shore, out, -3.5f * u::m);
              if (ground.ground (back) < ground.water (back) + 0.25f * u::m)
                continue;
              meters_t best_len = 0.0f * u::m;
              terrain::SurfaceElevation water_level = wh;
              bool calm = true;
              for (meters_t step = 3.0f * u::m; step <= 11.0f * u::m;
                   step += 1.5f * u::m) {
                const plan_position_t pt = shift_plan (shore, out, step);
                const terrain::SurfaceElevation pg = ground.ground (pt);
                const terrain::SurfaceElevation pw = ground.water (pt);
                if (ground.current) {
                  const auto vel = ground.current (pt);
                  const auto sp =
                    cr::hypot (vel.numerical_value_in (u::m / u::s)[0],
                               vel.numerical_value_in (u::m / u::s)[2]) *
                    (u::m / u::s);
                  if (sp > 0.15f * (u::m / u::s)) {
                    calm = false;
                    break;
                  }
                }
                if (pw - pg >= 0.72f * u::m) {
                  best_len = step;
                  water_level = pw;
                  break;
                }
              }
              if (!calm || best_len < 4.5f * u::m)
                continue;
              // Anchor the jetty root firmly on dry land behind the waterline
              // and extend its length to reach the same deep-water berth.
              const plan_position_t dry_root =
                shift_plan (shore, out, -2.5f * u::m);
              const terrain::SurfaceElevation root_g = ground.ground (dry_root);
              const terrain::SurfaceElevation deck =
                std::max (water_level + 0.48f * u::m, root_g + 0.04f * u::m);
              return Jetty {
                .root = at_height (
                  dry_root, terrain::surface_elevation_value (deck) * u::m),
                .out = out,
                .length = best_len + 2.5f * u::m,
                .deck = deck,
                .half_width = half_width,
                .decay = 0.0f * proportion[one],
              };
            }
          }
        }
        return std::nullopt;
      }
    } // namespace cp
  } // namespace

  ConvivialPlacesPlan
  plan_convivial_places (const terrain::RouteGraph& graph,
                         const PlaceGround& ground,
                         std::uint32_t seed,
                         const PlacesPlan* existing_places,
                         const terrain::SiteEarthworks* existing_earthworks,
                         std::span<const std::string> route_names) {
    using namespace cp;
    ConvivialPlacesPlan plan;
    plan.period = ground.period;
    plan.earthworks.set_period (ground.period);
    if (graph.places.empty () || !ground.ground || !ground.water)
      return plan;

    std::array<std::size_t, convivial_prop_kind_count> counts {};
    std::size_t village_squares = 0;
    std::size_t crossroads_squares = 0;
    std::size_t waterfronts = 0;
    std::size_t waterfall_overlooks = 0;
    std::size_t meadow_rests = 0;
    std::vector<ClaimedZone> claimed;

    // Builds the Swedish title and two-destination subtitle for a Trailhead
    // or Crossroads noticeboard kiosk.
    const auto fill_kiosk_labels =
      [&] (ConvivialProp& kiosk, std::size_t self_idx, plan_position_t at) {
        if (self_idx < route_names.size () && !route_names[self_idx].empty ())
          kiosk.title = route_names[self_idx];
        if (route_names.empty ())
          return;
        struct Nearby {
          meters_t dist {};
          std::string_view name;
        };
        std::vector<Nearby> near;
        for (std::size_t j = 0;
             j < graph.places.size () && j < route_names.size ();
             ++j) {
          if (j == self_idx || route_names[j].empty () ||
              route_names[j] == kiosk.title)
            continue;
          using PK = terrain::PlaceKind;
          const PK k = graph.places[j].kind;
          if (k != PK::Village && k != PK::Harbor && k != PK::Crossroads &&
              k != PK::Waterfall && k != PK::Pass && k != PK::Summit &&
              k != PK::Beach && k != PK::Campsite && k != PK::Sanctuary &&
              k != PK::LakeOutlet)
            continue;
          const meters_t d =
            torus_flat_dist (at, graph.places[j].at, plan.period);
          if (d < 120.0f * u::m)
            continue;
          near.push_back ({ d, route_names[j] });
        }
        std::ranges::sort (near, {}, &Nearby::dist);
        std::string sub;
        int added = 0;
        for (const Nearby& n : near) {
          if (added >= 2)
            break;
          if (sub.find (n.name) != std::string::npos)
            continue;
          std::string dist_str = fingerpost_distance (n.dist);
          if (n.dist >= 995.0f * u::m)
            dist_str += " km";
          if (!sub.empty ())
            sub += "  \u00b7  ";
          sub += std::string (n.name) + " " + dist_str;
          ++added;
        }
        kiosk.subtitle = std::move (sub);
      };

    const auto deterministic_dir = [&] (std::size_t idx) {
      const radians_t yaw =
        (2.0f * std::numbers::pi_v<float> *
         static_cast<float> (
           ((seed ^ static_cast<std::uint32_t> (idx * 2654435761u)) >> 8) &
           1023u) /
         1024.0f) *
        u::rad;
      return unit_direction (Vec3 (
        cr::cos (radians_value (yaw)), 0.0f, cr::sin (radians_value (yaw))));
    };

    const auto nudge_off_road = [&] (plan_position_t& at,
                                     direction_t& fwd,
                                     meters_t extra_clearance,
                                     bool face_road) {
      if (!ground.roads)
        return;
      const terrain::RoadSample rs = ground.roads->nearest (at);
      if (rs.found && rs.kind == terrain::Road::Kind::Road) {
        const meters_t safe = rs.half_width + rs.shoulder + extra_clearance;
        if (abs (rs.across) < safe) {
          const direction_t road_dir = from_plan (rs.direction);
          const direction_t side = left_of (road_dir);
          const auto sign = rs.across >= 0.0f * u::m ? 1.0f : -1.0f;
          const meters_t shift = safe - abs (rs.across) + 0.5f * u::m;
          at =
            at + plan_displacement (direction_value (side)[0] * sign * shift,
                                    direction_value (side)[2] * sign * shift);
          if (face_road)
            fwd = unit_direction (-direction_value (side) * sign);
        } else if (face_road) {
          const direction_t road_dir = from_plan (rs.direction);
          const direction_t side = left_of (road_dir);
          const auto sign = rs.across >= 0.0f * u::m ? 1.0f : -1.0f;
          fwd = unit_direction (-direction_value (side) * sign);
        }
      }
    };

    // ---- Phase 1: Nested Alexandrian Centers ----
    // Village & Crossroads squares, Harbor & Beach waterfronts, Waterfall
    // overlooks, and sunlit Meadow rests compose graded terraces, fountains,
    // Nordic cottages/barns, jetties, gardens, hearths, and benches into
    // cohesive stops along the RouteGraph.
    for (std::size_t i = 0; i < graph.places.size (); ++i) {
      const terrain::RoutePlace& p = graph.places[i];
      if (p.kind == terrain::PlaceKind::Village ||
          p.kind == terrain::PlaceKind::Crossroads) {
        const bool is_village = p.kind == terrain::PlaceKind::Village;
        plan_position_t sq = p.at;
        direction_t fwd =
          p.has_facing ? from_plan (p.facing) : deterministic_dir (i);
        const meters_t sq_hx = is_village ? 11.5f * u::m : 8.0f * u::m;
        const meters_t sq_hz = is_village ? 10.5f * u::m : 7.5f * u::m;
        nudge_off_road (sq, fwd, sq_hz + 4.0f * u::m, true);

        const meters_t claim_r = is_village ? 23.0f * u::m : 16.5f * u::m;
        if (!clear_of_existing (sq,
                                claim_r,
                                plan.period,
                                existing_places,
                                existing_earthworks,
                                claimed) ||
            !site_dry_and_clear (ground, sq, sq_hz, 3.8f * u::m, false))
          continue;

        const terrain::SurfaceElevation sq_y =
          graded_pad_elevation (ground, sq, fwd, sq_hx, sq_hz, 0.70f * u::m);
        add_graded_pad (plan,
                        ground,
                        sq,
                        fwd,
                        sq_hx,
                        sq_hz,
                        is_village ? 3.5f * u::m : 2.5f * u::m,
                        sq_y,
                        4.8f * u::m,
                        4.5f * u::m);

        const direction_t lft = left_of (fwd);
        const position_t sq_pos =
          at_height (sq, terrain::surface_elevation_value (sq_y) * u::m);

        // Heart of the square: granite fountain (carries the village name for
        // the Swedish ortnamnsskylt entrance sign at the square's front verge).
        ConvivialProp ftn;
        ftn.kind = ConvivialPropKind::Fountain;
        ftn.at = sq_pos;
        ftn.forward = fwd;
        ftn.clearing_radius = is_village ? 13.0f * u::m : 9.5f * u::m;
        ftn.reach = 420.0f * u::m;
        // Villages carry the standalone Swedish ortnamnsskylt entrance sign;
        // Crossroads squares already display their name on the Trailhead kiosk.
        if (is_village && i < route_names.size () && !route_names[i].empty ())
          ftn.title = route_names[i];
        plan.props.push_back (ftn);
        ++counts[static_cast<std::size_t> (ftn.kind)];

        // Inward-facing bench beside the square fountain.
        const plan_position_t bench_at = shift_plan (sq, lft, 4.4f * u::m);
        ConvivialProp bench;
        bench.kind = ConvivialPropKind::ViewBench;
        bench.at =
          at_height (bench_at, terrain::surface_elevation_value (sq_y) * u::m);
        bench.forward = unit_direction (-direction_value (lft));
        bench.clearing_radius = 3.2f * u::m;
        bench.reach = 300.0f * u::m;
        plan.props.push_back (bench);
        ++counts[static_cast<std::size_t> (bench.kind)];

        // Nested Nordic cottage (and for Villages, a companion barn & garden)
        // framing the graded square inward.
        Farm center_farm;
        center_farm.homestead = true;
        center_farm.kept = p.abandoned <= 0.0f * age[astronomy::Julian_year];
        center_farm.ruined = p.abandoned > 120.0f * age[astronomy::Julian_year];

        const plan_position_t house_at =
          shift_plan (sq, fwd, is_village ? -10.8f * u::m : -8.4f * u::m);
        if (site_dry_and_clear (
              ground, house_at, 4.2f * u::m, 3.2f * u::m, false)) {
          add_graded_pad (plan,
                          ground,
                          house_at,
                          fwd,
                          5.0f * u::m,
                          4.2f * u::m,
                          1.0f * u::m,
                          sq_y);
          center_farm.buildings.push_back (
            { Building::Kind::house,
              at_height (house_at,
                         terrain::surface_elevation_value (sq_y) * u::m),
              fwd });
          plan.center_clearings.push_back (
            { at_height (house_at,
                         terrain::surface_elevation_value (sq_y) * u::m),
              9.5f * u::m });
        }

        if (is_village) {
          // Companion Nordic timber barn on the right flank facing inward.
          const plan_position_t barn_at =
            shift_plan (shift_plan (sq, lft, -13.0f * u::m), fwd, -2.5f * u::m);
          const direction_t barn_fwd = lft;
          if (site_dry_and_clear (
                ground, barn_at, 5.2f * u::m, 3.4f * u::m, false)) {
            const terrain::SurfaceElevation barn_y =
              graded_pad_elevation (ground,
                                    barn_at,
                                    barn_fwd,
                                    6.8f * u::m,
                                    5.0f * u::m,
                                    0.70f * u::m);
            add_graded_pad (plan,
                            ground,
                            barn_at,
                            barn_fwd,
                            6.8f * u::m,
                            5.0f * u::m,
                            1.2f * u::m,
                            barn_y);
            center_farm.buildings.push_back (
              { Building::Kind::barn,
                at_height (barn_at,
                           terrain::surface_elevation_value (barn_y) * u::m),
                barn_fwd });
            plan.center_clearings.push_back (
              { at_height (barn_at,
                           terrain::surface_elevation_value (barn_y) * u::m),
                11.5f * u::m });
          }

          // Enclosed herb & flower garden on the opposite flank facing the
          // square.
          const plan_position_t garden_at =
            shift_plan (shift_plan (sq, lft, 11.8f * u::m), fwd, -2.0f * u::m);
          const direction_t garden_fwd =
            unit_direction (-direction_value (lft));
          if (site_dry_and_clear (
                ground, garden_at, 4.0f * u::m, 2.4f * u::m, false)) {
            const terrain::SurfaceElevation gy =
              graded_pad_elevation (ground,
                                    garden_at,
                                    garden_fwd,
                                    4.8f * u::m,
                                    4.8f * u::m,
                                    0.50f * u::m);
            add_graded_pad (plan,
                            ground,
                            garden_at,
                            garden_fwd,
                            4.8f * u::m,
                            4.8f * u::m,
                            1.0f * u::m,
                            gy);
            ConvivialProp gprop;
            gprop.kind = ConvivialPropKind::Garden;
            gprop.at = at_height (garden_at,
                                  terrain::surface_elevation_value (gy) * u::m);
            gprop.forward = garden_fwd;
            gprop.clearing_radius = 6.8f * u::m;
            gprop.reach = 400.0f * u::m;
            plan.props.push_back (gprop);
            ++counts[static_cast<std::size_t> (gprop.kind)];
          }
        } else {
          // Crossroads: roadside trailhead kiosk with live local route map.
          const plan_position_t kiosk_at =
            shift_plan (shift_plan (sq, lft, -5.2f * u::m), fwd, 4.5f * u::m);
          ConvivialProp kprop;
          kprop.kind = ConvivialPropKind::Trailhead;
          kprop.at = at_height (kiosk_at,
                                terrain::surface_elevation_value (sq_y) * u::m);
          kprop.forward = fwd;
          kprop.clearing_radius = 4.2f * u::m;
          kprop.reach = 380.0f * u::m;
          fill_kiosk_labels (kprop, i, kiosk_at);
          plan.props.push_back (kprop);
          ++counts[static_cast<std::size_t> (kprop.kind)];
        }

        if (!center_farm.buildings.empty ())
          plan.center_farms.push_back (std::move (center_farm));
        plan.center_clearings.push_back (
          { sq_pos, is_village ? 16.0f * u::m : 11.0f * u::m });
        claimed.push_back ({ sq, claim_r });
        if (is_village) {
          if (village_squares == 0)
            std::cerr << "moppe: convivial: a village square at "
                      << position_value (sq_pos)[0] << " "
                      << position_value (sq_pos)[1] << " "
                      << position_value (sq_pos)[2] << " facing "
                      << direction_value (fwd)[0] << " "
                      << direction_value (fwd)[2] << std::endl;
          ++village_squares;
        } else {
          if (crossroads_squares == 0)
            std::cerr << "moppe: convivial: a crossroads square at "
                      << position_value (sq_pos)[0] << " "
                      << position_value (sq_pos)[1] << " "
                      << position_value (sq_pos)[2] << " facing "
                      << direction_value (fwd)[0] << " "
                      << direction_value (fwd)[2] << std::endl;
          ++crossroads_squares;
        }
      } else if (p.kind == terrain::PlaceKind::Harbor ||
                 p.kind == terrain::PlaceKind::Beach) {
        const bool is_harbor = p.kind == terrain::PlaceKind::Harbor;
        const std::optional<Jetty> jetty = plan_waterfront_jetty (
          ground, p.at, is_harbor ? 1.05f * u::m : 0.80f * u::m);
        if (!jetty)
          continue;
        const plan_position_t apron_at =
          shift_plan (moppe::plan (jetty->root), jetty->out, -5.2f * u::m);
        if (!clear_of_existing (apron_at,
                                14.0f * u::m,
                                plan.period,
                                existing_places,
                                existing_earthworks,
                                claimed) ||
            !site_dry_and_clear (
              ground, apron_at, 3.8f * u::m, 2.2f * u::m, false))
          continue;

        const terrain::SurfaceElevation apron_y = graded_pad_elevation (
          ground, apron_at, jetty->out, 4.6f * u::m, 4.0f * u::m, 0.50f * u::m);
        add_graded_pad (plan,
                        ground,
                        apron_at,
                        jetty->out,
                        4.6f * u::m,
                        4.0f * u::m,
                        1.4f * u::m,
                        apron_y);
        const position_t apron_pos = at_height (
          apron_at, terrain::surface_elevation_value (apron_y) * u::m);
        plan.center_jetties.push_back (*jetty);
        plan.campsite_hearths.push_back (apron_pos);
        plan.center_clearings.push_back ({ jetty->root, 5.5f * u::m });
        plan.center_clearings.push_back ({ apron_pos, 7.5f * u::m });

        // Waterfront bench beside the shoreline hearth, facing seaward.
        const direction_t lft = left_of (jetty->out);
        const plan_position_t bench_at =
          shift_plan (apron_at, lft, 2.8f * u::m);
        ConvivialProp bench;
        bench.kind = ConvivialPropKind::ViewBench;
        bench.at = at_height (
          bench_at, terrain::surface_elevation_value (apron_y) * u::m);
        bench.forward = jetty->out;
        bench.clearing_radius = 4.2f * u::m;
        bench.reach = 320.0f * u::m;
        bench.has_harbor_rack = true;
        plan.props.push_back (bench);
        ++counts[static_cast<std::size_t> (bench.kind)];

        // Harbors gain a coastal Nordic cottage facing the jetty & water.
        if (is_harbor) {
          const plan_position_t boathouse_at =
            shift_plan (apron_at, jetty->out, -11.5f * u::m);
          if (site_dry_and_clear (
                ground, boathouse_at, 4.4f * u::m, 2.8f * u::m, false)) {
            const terrain::SurfaceElevation bh_y =
              graded_pad_elevation (ground,
                                    boathouse_at,
                                    jetty->out,
                                    5.0f * u::m,
                                    4.2f * u::m,
                                    0.65f * u::m);
            add_graded_pad (plan,
                            ground,
                            boathouse_at,
                            jetty->out,
                            5.0f * u::m,
                            4.2f * u::m,
                            1.0f * u::m,
                            bh_y);
            Farm harbor_farm;
            harbor_farm.homestead = true;
            harbor_farm.kept =
              p.abandoned <= 0.0f * age[astronomy::Julian_year];
            harbor_farm.ruined =
              p.abandoned > 120.0f * age[astronomy::Julian_year];
            const position_t bh_pos = at_height (
              boathouse_at, terrain::surface_elevation_value (bh_y) * u::m);
            harbor_farm.buildings.push_back (
              { Building::Kind::house, bh_pos, jetty->out });
            plan.center_farms.push_back (std::move (harbor_farm));
            plan.center_clearings.push_back ({ bh_pos, 9.5f * u::m });
          }
        }
        claimed.push_back ({ apron_at, 16.0f * u::m });
        if (waterfronts == 0)
          std::cerr << "moppe: convivial: a waterfront jetty at "
                    << position_value (jetty->root)[0] << " "
                    << position_value (jetty->root)[1] << " "
                    << position_value (jetty->root)[2] << " facing "
                    << direction_value (jetty->out)[0] << " "
                    << direction_value (jetty->out)[2] << std::endl;
        ++waterfronts;
      } else if (p.kind == terrain::PlaceKind::Waterfall) {
        // Find a genuinely dry, elevated bank perch well clear of the flowing
        // river sheet, facing straight across the waterfall cascade.
        plan_position_t perch = p.at;
        direction_t look =
          p.has_facing ? from_plan (p.facing) : deterministic_dir (i);
        const terrain::SurfaceElevation falls_y = ground.ground (p.at);
        bool found = false;
        const auto bank_dry = [&] (plan_position_t cand) {
          if (!site_dry_and_clear (
                ground, cand, 4.5f * u::m, 2.8f * u::m, false))
            return false;
          for (int q = 0; q < 8; ++q) {
            const radians_t qa = (2.0f * std::numbers::pi_v<float> *
                                  static_cast<float> (q) / 8.0f) *
                                 u::rad;
            const plan_position_t pt =
              cand +
              plan_displacement (cr::cos (radians_value (qa)) * 6.0f * u::m,
                                 cr::sin (radians_value (qa)) * 6.0f * u::m);
            if (flowing_water (ground, pt) ||
                ground.water (pt) >= ground.ground (pt) - 0.25f * u::m)
              return false;
          }
          return true;
        };
        for (meters_t r = 18.0f * u::m; r <= 54.0f * u::m && !found;
             r += 6.0f * u::m) {
          for (int k = 0; k < 16; ++k) {
            const radians_t ang = (2.0f * std::numbers::pi_v<float> *
                                   static_cast<float> (k) / 16.0f) *
                                  u::rad;
            const plan_position_t cand =
              p.at + plan_displacement (cr::cos (radians_value (ang)) * r,
                                        cr::sin (radians_value (ang)) * r);
            if (!bank_dry (cand))
              continue;
            const terrain::SurfaceElevation hc = ground.ground (cand);
            if (hc < falls_y - 4.0f * u::m || hc > falls_y + 18.0f * u::m)
              continue;
            perch = cand;
            const plan_displacement_t to_falls =
              terrain::minimum_image (p.at - cand, plan.period);
            look = level_dir (unit_direction (Vec3 (
              plan_value (to_falls).x (), 0.0f, plan_value (to_falls).z ())));
            found = true;
            break;
          }
        }
        if (!found || !clear_of_existing (perch,
                                          6.0f * u::m,
                                          plan.period,
                                          existing_places,
                                          existing_earthworks,
                                          claimed))
          continue;
        const terrain::SurfaceElevation py = graded_pad_elevation (
          ground, perch, look, 2.6f * u::m, 2.2f * u::m, 0.35f * u::m);
        add_graded_pad (
          plan, ground, perch, look, 2.6f * u::m, 2.2f * u::m, 0.8f * u::m, py);
        ConvivialProp bench;
        bench.kind = ConvivialPropKind::ViewBench;
        bench.at =
          at_height (perch, terrain::surface_elevation_value (py) * u::m);
        bench.forward = look;
        bench.clearing_radius = 4.6f * u::m;
        bench.reach = 360.0f * u::m;
        bench.has_overlook_deck = true;
        plan.props.push_back (bench);
        ++counts[static_cast<std::size_t> (bench.kind)];
        claimed.push_back ({ perch, 7.0f * u::m });
        if (waterfall_overlooks == 0)
          std::cerr << "moppe: convivial: a waterfall overlook at "
                    << position_value (bench.at)[0] << " "
                    << position_value (bench.at)[1] << " "
                    << position_value (bench.at)[2] << " facing "
                    << direction_value (look)[0] << " "
                    << direction_value (look)[2] << std::endl;
        ++waterfall_overlooks;
      } else if (p.kind == terrain::PlaceKind::Meadow) {
        plan_position_t at = p.at;
        direction_t fwd =
          p.has_facing ? from_plan (p.facing) : deterministic_dir (i);
        nudge_off_road (at, fwd, 4.0f * u::m, false);
        if (!clear_of_existing (at,
                                6.0f * u::m,
                                plan.period,
                                existing_places,
                                existing_earthworks,
                                claimed) ||
            !site_dry_and_clear (ground, at, 2.2f * u::m, 1.3f * u::m, false))
          continue;
        const terrain::SurfaceElevation my = graded_pad_elevation (
          ground, at, fwd, 2.4f * u::m, 2.0f * u::m, 0.35f * u::m);
        add_graded_pad (
          plan, ground, at, fwd, 2.4f * u::m, 2.0f * u::m, 0.8f * u::m, my);
        ConvivialProp bench;
        bench.kind = ConvivialPropKind::ViewBench;
        bench.at = at_height (at, terrain::surface_elevation_value (my) * u::m);
        bench.forward = fwd;
        bench.clearing_radius = 4.6f * u::m;
        bench.reach = 300.0f * u::m;
        bench.has_picnic_table = true;
        plan.props.push_back (bench);
        ++counts[static_cast<std::size_t> (bench.kind)];
        claimed.push_back ({ at, 7.5f * u::m });
        if (meadow_rests == 0)
          std::cerr << "moppe: convivial: a meadow rest at "
                    << position_value (bench.at)[0] << " "
                    << position_value (bench.at)[1] << " "
                    << position_value (bench.at)[2] << " facing "
                    << direction_value (fwd)[0] << " "
                    << direction_value (fwd)[2] << std::endl;
        ++meadow_rests;
      }
    }

    // ---- Phase 2: Graded Wayside Micro Stops ----
    bool skipped_starter_trailhead = false;
    for (std::size_t i = 0; i < graph.places.size (); ++i) {
      const terrain::RoutePlace& p = graph.places[i];
      ConvivialProp prop;
      meters_t pad = 1.5f * u::m;
      meters_t max_rel = 1.2f * u::m;
      meters_t grade_hx = 0.0f * u::m;
      meters_t grade_hz = 0.0f * u::m;
      meters_t grade_corner = 0.8f * u::m;
      meters_t apron_fwd = 0.0f * u::m;
      meters_t apron_hx = 0.0f * u::m;
      bool want = false;
      bool allow_near_road = false;

      switch (p.kind) {
      case terrain::PlaceKind::ViewBench:
        prop.kind = ConvivialPropKind::ViewBench;
        prop.clearing_radius = 3.6f * u::m;
        prop.reach = 280.0f * u::m;
        pad = 1.6f * u::m;
        max_rel = 1.45f * u::m;
        grade_hx = 2.4f * u::m;
        grade_hz = 2.0f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Campsite:
        prop.kind = ConvivialPropKind::Campsite;
        prop.clearing_radius = 7.2f * u::m;
        prop.reach = 450.0f * u::m;
        pad = 3.6f * u::m;
        max_rel = 1.85f * u::m;
        grade_hx = 5.2f * u::m;
        grade_hz = 5.2f * u::m;
        grade_corner = 1.8f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Fountain:
        prop.kind = ConvivialPropKind::Fountain;
        prop.clearing_radius = 4.8f * u::m;
        prop.reach = 360.0f * u::m;
        pad = 2.4f * u::m;
        max_rel = 1.40f * u::m;
        grade_hx = 3.4f * u::m;
        grade_hz = 0.0f * u::m; // circular granite plaza pad
        want = true;
        break;
      case terrain::PlaceKind::Garden:
        prop.kind = ConvivialPropKind::Garden;
        prop.clearing_radius = 6.8f * u::m;
        prop.reach = 400.0f * u::m;
        pad = 3.8f * u::m;
        max_rel = 1.60f * u::m;
        grade_hx = 4.8f * u::m;
        grade_hz = 4.8f * u::m;
        grade_corner = 1.0f * u::m;
        want = true;
        break;
      case terrain::PlaceKind::Trailhead:
        // The first Trailhead is the main trailhead garage; place kiosks at
        // emergent modal-seam trailheads along roads.
        if (!skipped_starter_trailhead && !p.emergent) {
          skipped_starter_trailhead = true;
          break;
        }
        prop.kind = ConvivialPropKind::Trailhead;
        prop.clearing_radius = 5.4f * u::m;
        prop.reach = 380.0f * u::m;
        pad = 2.0f * u::m;
        max_rel = 1.50f * u::m;
        grade_hx = 3.4f * u::m;
        grade_hz = 2.8f * u::m;
        apron_fwd = 3.2f * u::m;
        apron_hx = 2.6f * u::m;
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

      prop.route_place = i;
      plan_position_t at = p.at;
      direction_t fwd =
        p.has_facing ? from_plan (p.facing) : deterministic_dir (i);
      const meters_t road_margin =
        std::max (2.4f * u::m, std::max (grade_hx, grade_hz) + 1.2f * u::m);
      nudge_off_road (
        at, fwd, road_margin, prop.kind == ConvivialPropKind::Trailhead);
      if (prop.kind == ConvivialPropKind::Trailhead) {
        // Step 5 m along the verge away from the junction vertex so any
        // fingerpost planted at the intersection never overlaps the map.
        at = shift_plan (at, left_of (fwd), -5.0f * u::m);
      }

      const meters_t claim_r = std::max (
        prop.clearing_radius, std::max (grade_hx, grade_hz) + 1.5f * u::m);
      if (!clear_of_existing (at,
                              claim_r,
                              plan.period,
                              existing_places,
                              existing_earthworks,
                              claimed))
        continue;
      if (!site_dry_and_clear (ground, at, pad, max_rel, allow_near_road))
        continue;

      terrain::SurfaceElevation elev = ground.ground (at);
      if (grade_hx > 0.0f * u::m) {
        elev = graded_pad_elevation (
          ground, at, fwd, grade_hx, grade_hz, 0.35f * u::m);
        add_graded_pad (plan,
                        ground,
                        at,
                        fwd,
                        grade_hx,
                        grade_hz,
                        grade_corner,
                        elev,
                        apron_fwd,
                        apron_hx);
      }
      prop.at = at_height (at, terrain::surface_elevation_value (elev) * u::m);
      prop.forward = level_dir (fwd);
      if (prop.kind == ConvivialPropKind::Trailhead)
        fill_kiosk_labels (prop, i, at);
      if (prop.kind == ConvivialPropKind::Cairn &&
          (p.kind == terrain::PlaceKind::Summit ||
           p.kind == terrain::PlaceKind::Pass)) {
        prop.title =
          (i < route_names.size () && !route_names[i].empty ())
            ? route_names[i]
            : (p.kind == terrain::PlaceKind::Summit ? "Toppröse" : "Fjällpass");
        const int elev_m = static_cast<int> (
          std::lround (terrain::surface_elevation_value (elev)));
        prop.subtitle = std::to_string (elev_m) + " m ö.h.";
      }
      if (prop.kind == ConvivialPropKind::Campsite)
        plan.campsite_hearths.push_back (prop.at);
      claimed.push_back ({ at, claim_r });
      ++counts[static_cast<std::size_t> (prop.kind)];
      plan.props.push_back (prop);
    }

    if (!plan.props.empty () || !plan.center_farms.empty () ||
        !plan.center_jetties.empty ()) {
      std::cerr << "moppe: convivial centers: " << village_squares
                << " village squares, " << crossroads_squares << " crossroads, "
                << waterfronts << " waterfronts, " << waterfall_overlooks
                << " waterfall overlooks, " << meadow_rests << " meadow rests, "
                << plan.earthworks.size () << " graded terraces" << std::endl;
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
      bool logged_named_cairn = false;
      for (const ConvivialProp& p : plan.props) {
        if (!logged_named_cairn && p.kind == ConvivialPropKind::Cairn &&
            !p.title.empty ()) {
          logged_named_cairn = true;
          std::cerr << "moppe: convivial: a summit cairn (" << p.title << ", "
                    << p.subtitle << ") at " << position_value (p.at)[0] << " "
                    << position_value (p.at)[1] << " "
                    << position_value (p.at)[2] << " facing "
                    << direction_value (p.forward)[0] << " "
                    << direction_value (p.forward)[2] << std::endl;
        }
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

  void append_convivial_centers (const ConvivialPlacesPlan& convivial,
                                 PlacesPlan& places) {
    for (const Farm& farm : convivial.center_farms)
      places.farms.push_back (farm);
    for (const Jetty& jetty : convivial.center_jetties)
      places.stages.push_back (jetty);
    for (const PlacesPlan::Clearing& c : convivial.center_clearings)
      places.clearings.push_back (c);
  }

  void append_convivial_clearings (const ConvivialPlacesPlan& convivial,
                                   PlacesPlan& places) {
    for (const ConvivialProp& prop : convivial.props)
      places.clearings.push_back ({ prop.at, prop.clearing_radius });
  }

  void fit_trail_arches (ConvivialPlacesPlan& convivial,
                         PlacesPlan& places,
                         const terrain::RouteGraph& graph,
                         const terrain::RoadNetwork& network,
                         const PlaceGround& ground,
                         std::span<const Fingerpost> signs) {
    using namespace cp;
    using namespace terrain;
    if (!ground.roads || !ground.water || !ground.ground)
      return;
    constexpr meters_t clearing = 2.f * u::m;
    constexpr meters_t sign_room = clearing + 1.5f * u::m;
    constexpr meters_t max_step = .35f * u::m; // 60 cm of buried timber
    constexpr meters_t junction_room = 8.f * u::m;
    constexpr meters_t entry_reach = 24.f * u::m;
    constexpr meters_t station_spacing = 2.f * u::m;
    const auto period = ground.period;
    const auto safe =
      [&] (std::size_t road, plan_position_t at, plan_direction_t side) {
        // A carriageway or another path can win even on a connected way.
        // Check the passage and both post feet against the actual formation.
        SurfaceElevation low {}, high {};
        for (const auto x : { meters_t {}, -arch_half_span, arch_half_span }) {
          const auto p = at + along (side, x);
          const auto lane = ground.roads->nearest (p);
          const auto link = ground.roads->link (lane);
          if (!link || link->road != road || lane.bridge || lane.tunnel ||
              lane.to_end < clearing || floor_at (places, p) ||
              flowing_water (ground, p))
            return false;
          const auto h = ground.roads->section (lane, ground.ground (p));
          if (ground.water (p) >= h - .15f * u::m)
            return false;
          if (x == meters_t {}) {
            low = high = h;
          } else {
            if (abs (lane.across) < lane.half_width + post_radius)
              return false;
            low = std::min (low, h);
            high = std::max (high, h);
          }
        }
        if (quantity_cast<isq::height> (high - low) > max_step)
          return false;
        for (const auto& sign : signs)
          if (torus_flat_dist (at, sign.at, period) < sign_room)
            return false;
        return clear_of_existing (at, clearing, period, &places, nullptr, {});
      };
    const auto fit =
      [&] (const RouteWay& way,
           bool reverse,
           plan_position_t kiosk) -> std::optional<ConvivialProp::TrailArch> {
      // Formation subdivides and reorders ways. Match both ends, then walk
      // the built line from this junction, not the kiosk's side of the road.
      if (way.points.size () < 2)
        return {};
      for (std::size_t r = 0; r < network.roads.size (); ++r) {
        const auto& road = network.roads[r];
        const auto& line = road.points;
        if (road.kind != Road::Kind::Footpath || line.size () < 2 ||
            line.front () != way.points.front () ||
            line.back () != way.points.back ())
          continue;
        const auto point = [&] (std::size_t i) {
          return line[reverse ? line.size () - 1 - i : i];
        };
        meters_t run {};
        meters_t station = junction_room;
        for (std::size_t i = 1; i < line.size () && station <= entry_reach;
             ++i) {
          const auto a = point (i - 1);
          const auto delta = point (i) - a;
          const auto span = hypot (delta);
          if (span == 0.f * u::m)
            continue;
          const auto forward = direction_of (delta);
          const auto side = left_of (forward);
          const auto start = run;
          run += span;
          for (; station <= run && station <= entry_reach;
               station += station_spacing) {
            const auto at = nearest_image (
              a + along (forward, station - start), kiosk, period);
            if (safe (r, at, side))
              return ConvivialProp::TrailArch { at, from_plan (forward) };
          }
        }
      }
      return {};
    };
    for (auto& prop : convivial.props) {
      if (prop.kind != ConvivialPropKind::Trailhead || !prop.route_place)
        continue;
      const auto& place = graph.places[*prop.route_place];
      if (place.kind != PlaceKind::Trailhead || place.node == no_route_node)
        continue;
      for (const auto& way : graph.ways) {
        if ((way.from != place.node && way.to != place.node) ||
            (way.tier != WayTier::Trail && way.tier != WayTier::FaintPath))
          continue;
        prop.trail_arch = fit (way, way.to == place.node, plan (prop.at));
        if (const auto& arch = prop.trail_arch) {
          const auto at = arch->at;
          places.clearings.push_back (
            { at_height (at, meters_t (ground.ground (at).delta_from_zero ())),
              clearing });
          std::cerr << "moppe: trail arch " << prop.title << " at "
                    << plan_value (at).x () << ' ' << plan_value (at).z ()
                    << '\n';
          break;
        }
      }
    }
    places.index_footprints ();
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
    m_water.reset ();
    m_garden_meshes.fill ({});
    m_firewood_stack.reset ();
    m_overlook_deck.reset ();
    m_summit_plaque.reset ();
    m_village_sign.reset ();
    m_gardesgard.reset ();
    m_picnic_table.reset ();
    m_bike_rack.reset ();
    m_trail_arch.reset ();
    m_harbor_rack.reset ();
    m_mailbox_stand.reset ();
    m_flower_box.reset ();
    m_granite.reset ();
    m_colliders.clear ();
    m_box_colliders.clear ();
    m_kiosk_text.reset ();
    m_text_dirty = false;
    m_period = places.period;
    if (places.props.empty ())
      return;
    m_wood = load_tiled_tga (renderer, "textures/weathered-timber.tga");
    m_stone = load_tiled_tga (renderer, "textures/aggregate.tga");
    bool hideout = play_season () == Season::Winter;
    m_instances.reserve (places.props.size ());
    for (const ConvivialProp& prop : places.props) {
      const auto ki = static_cast<std::size_t> (prop.kind);
      if (ki >= convivial_prop_kind_count)
        continue;
      if (prop.kind == ConvivialPropKind::Cairn && !m_granite)
        m_granite = load_tiled_tga (renderer, "textures/fieldstone.tga");
      if (!m_meshes[ki])
        m_meshes[ki] = bake_archetype (renderer,
                                       prop.kind,
                                       m_wood.get (),
                                       prop.kind == ConvivialPropKind::Cairn
                                         ? m_granite.get ()
                                         : m_stone.get ());
      if (prop.kind == ConvivialPropKind::Garden && !m_garden_meshes[0]) {
        std::size_t i = 0;
        for (const auto& mesh : { wayside_model::herb_bed,
                                  wayside_model::flower_bed,
                                  wayside_model::garden_step })
          m_garden_meshes[i++] =
            bake_wayside (renderer, mesh, m_wood.get (), m_stone.get ());
      }
      Instance inst {};
      inst.prop = prop;
      if (prop.kind == ConvivialPropKind::Campsite) {
        // Instance-specific geometry, like the kiosk's map panel.
        if (hideout) {
          inst.panel = cp::ice_bunker (renderer);
          hideout = false;
        }
        if (!m_fireside_seat) {
          m_hearth = bake_wayside (
            renderer, wayside_model::hearth, m_wood.get (), m_stone.get ());
          m_fireside_seat = bake_wayside (renderer,
                                          wayside_model::fireside_seat,
                                          m_wood.get (),
                                          m_stone.get ());
        }
        if (!m_eave_lantern)
          m_eave_lantern = cp::bake_eave_lantern (renderer);
        if (!m_firewood_stack)
          m_firewood_stack = bake_wayside (renderer,
                                           wayside_model::firewood_stack,
                                           m_wood.get (),
                                           m_stone.get ());
      }
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_overlook_deck &&
          !m_overlook_deck)
        m_overlook_deck = bake_joinery (
          renderer, m_wood.get (), overlook_deck, {}, .88f * proportion[one]);
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_picnic_table &&
          !m_picnic_table)
        m_picnic_table = bake_joinery (
          renderer, m_wood.get (), picnic_table, {}, .88f * proportion[one]);
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_harbor_rack &&
          !m_harbor_rack)
        m_harbor_rack = bake_joinery (
          renderer, m_wood.get (), harbor_rack, {}, .90f * proportion[one]);
      if (prop.kind == ConvivialPropKind::Cairn && !prop.title.empty () &&
          !m_summit_plaque)
        m_summit_plaque = cp::bake_summit_plaque (renderer);
      if (prop.kind == ConvivialPropKind::Fountain) {
        if (!m_water)
          m_water = fountain_water (renderer, Fountain::Village);
        if (!m_lantern_post)
          m_lantern_post = cp::bake_lantern_post (renderer);
        if (!m_flagstone_slab)
          m_flagstone_slab = cp::bake_flagstone_slab (renderer, m_stone.get ());
        if (!m_stone_wall)
          m_stone_wall = cp::bake_stone_wall (renderer, m_stone.get ());
        if (!m_flagpole)
          m_flagpole = cp::bake_flagpole (renderer);
        if (!prop.title.empty () && !m_village_sign)
          m_village_sign = cp::bake_village_sign (renderer);
        if (!prop.title.empty () && !m_mailbox_stand)
          m_mailbox_stand = bake_joinery (renderer,
                                          m_wood.get (),
                                          mailbox_stand,
                                          .04f * proportion[one],
                                          .78f * proportion[one]);
        if (!m_flower_box)
          m_flower_box = cp::bake_flower_box (renderer, m_wood.get ());
        if (!m_gardesgard)
          m_gardesgard = bake_wayside (
            renderer, wayside_model::gardesgard, m_wood.get (), m_stone.get ());
      }
      if (prop.kind == ConvivialPropKind::Trailhead) {
        inst.chart = kiosk_map (renderer, plan (prop.at), ground, routes);
        inst.panel = map_panel (renderer, inst.chart.get ());
        if (!m_eave_lantern)
          m_eave_lantern = cp::bake_eave_lantern (renderer);
        if (!m_bike_rack)
          m_bike_rack = cp::bake_trail_entry (
            renderer, trail_entry_model::rack, m_wood.get ());
        if (prop.trail_arch && !m_trail_arch)
          m_trail_arch = cp::bake_trail_entry (
            renderer, trail_entry_model::arch, m_wood.get ());
        if (!m_flagstone_slab)
          m_flagstone_slab = cp::bake_flagstone_slab (renderer, m_stone.get ());
      }
      m_instances.push_back (std::move (inst));
    }
    settle (ground, &renderer);
  }

  void
  ConvivialPlacesLandscape::rebuild_kiosk_text (render::Renderer& renderer) {
    m_kiosk_text.reset ();
    bool has_text = false;
    for (const Instance& inst : m_instances)
      if ((inst.prop.kind == ConvivialPropKind::Trailhead ||
           inst.prop.kind == ConvivialPropKind::Cairn ||
           inst.prop.kind == ConvivialPropKind::Fountain) &&
          (!inst.prop.title.empty () || !inst.prop.subtitle.empty ())) {
        has_text = true;
        break;
      }
    if (!has_text)
      return;
    if (!m_font)
      m_font = render::Font::load (renderer, "fonts/Geomini-SemiBold.ttf");
    if (!m_font || !m_font->ok ())
      return;

    render::TextList lettering;
    for (const Instance& inst : m_instances) {
      if (inst.prop.kind == ConvivialPropKind::Trailhead) {
        const direction_t right = unit_direction (
          normalized (inst.frame.transform_vector (Vec3 (1.0f, 0.0f, 0.0f))));
        const direction_t up = cp::k_up;

        if (!inst.prop.title.empty ()) {
          render::TextStyle style;
          style.size = 64.0f; // millimetres, framed on the upper timber rail
          style.red = 0.98f;
          style.green = 0.96f;
          style.blue = 0.90f;
          const meters_t room = 1.66f * u::m;
          const meters_t wanted =
            m_font->measure (inst.prop.title, style) * 0.001f * u::m;
          if (wanted > room && wanted > 0.0f * u::m)
            style.size *= (room / wanted).numerical_value_in (one);
          const meters_t baseline =
            0.044f * u::m +
            0.5f * m_font->cap_height (style.size) * 0.001f * u::m;
          const std::size_t first = lettering.quads ().size ();
          m_font->draw (lettering,
                        0.0f,
                        baseline.numerical_value_in (si::milli<si::metre>),
                        inst.prop.title,
                        style,
                        render::TextAlign::Center);
          const position_t origin =
            position (inst.frame.transform_point (Vec3 (0.0f, 2.081f, 0.114f)));
          lettering.place (position_value (origin),
                           direction_value (right) * 0.001f,
                           direction_value (up) * 0.001f,
                           first);
        }

        if (!inst.prop.subtitle.empty ()) {
          render::TextStyle style;
          style.size = 56.0f; // millimetres
          style.red = 0.97f;
          style.green = 0.95f;
          style.blue = 0.88f;
          const meters_t room = 1.68f * u::m;
          const meters_t wanted =
            m_font->measure (inst.prop.subtitle, style) * 0.001f * u::m;
          if (wanted > room && wanted > 0.0f * u::m)
            style.size *= (room / wanted).numerical_value_in (one);
          const meters_t baseline =
            0.044f * u::m +
            0.5f * m_font->cap_height (style.size) * 0.001f * u::m;
          const std::size_t first = lettering.quads ().size ();
          m_font->draw (lettering,
                        0.0f,
                        baseline.numerical_value_in (si::milli<si::metre>),
                        inst.prop.subtitle,
                        style,
                        render::TextAlign::Center);
          const position_t origin =
            position (inst.frame.transform_point (Vec3 (0.0f, 0.786f, 0.114f)));
          lettering.place (position_value (origin),
                           direction_value (right) * 0.001f,
                           direction_value (up) * 0.001f,
                           first);
        }
      } else if (inst.prop.kind == ConvivialPropKind::Fountain &&
                 !inst.prop.title.empty ()) {
        // Swedish village entrance sign (ortnamnsskylt) on both faces.
        const meters_t slift = inst.sign_floor - inst.floor;
        const Mat4 smat =
          Mat4::translation (Vec3 (0.0f, meters_value (slift), 0.0f)) *
          inst.frame *
          Mat4::translation (Vec3 (meters_value (cp::k_fountain_sign.x),
                                   0.0f,
                                   meters_value (cp::k_fountain_sign.z))) *
          Mat4::rotation (cp::k_fountain_sign.yaw, direction_value (cp::k_up));
        const direction_t sright = unit_direction (
          normalized (smat.transform_vector (Vec3 (1.0f, 0.0f, 0.0f))));
        render::TextStyle style;
        style.size = 152.0f; // millimetres
        style.red = 0.09f;
        style.green = 0.10f;
        style.blue = 0.11f;
        const meters_t room = 1.24f * u::m;
        const meters_t wanted =
          m_font->measure (inst.prop.title, style) * 0.001f * u::m;
        if (wanted > room && wanted > 0.0f * u::m)
          style.size *= (room / wanted).numerical_value_in (one);
        const meters_t baseline =
          0.5f * m_font->cap_height (style.size) * 0.001f * u::m;
        for (const auto fz : { 1.0f, -1.0f }) {
          const std::size_t first = lettering.quads ().size ();
          m_font->draw (lettering,
                        0.0f,
                        baseline.numerical_value_in (si::milli<si::metre>),
                        inst.prop.title,
                        style,
                        render::TextAlign::Center);
          const position_t origin =
            position (smat.transform_point (Vec3 (0.0f, 1.52f, fz * 0.029f)));
          lettering.place (position_value (origin),
                           direction_value (sright) * (fz * 0.001f),
                           direction_value (cp::k_up) * 0.001f,
                           first);
        }
      } else if (inst.prop.kind == ConvivialPropKind::Cairn &&
                 !inst.prop.title.empty ()) {
        // Summit / pass timber elevation plaque beside the granite cairn.
        const meters_t plift = inst.plaque_floor - inst.floor;
        const Mat4 pmat =
          Mat4::translation (Vec3 (0.0f, meters_value (plift), 0.0f)) *
          inst.frame *
          Mat4::translation (Vec3 (meters_value (cp::k_cairn_plaque.x),
                                   0.0f,
                                   meters_value (cp::k_cairn_plaque.z))) *
          Mat4::rotation (cp::k_cairn_plaque.yaw, direction_value (cp::k_up));
        const direction_t pright = unit_direction (
          normalized (pmat.transform_vector (Vec3 (1.0f, 0.0f, 0.0f))));
        const auto emit_line = [&] (const std::string& text,
                                    meters_t cy,
                                    const render::TextStyle& base_style) {
          if (text.empty ())
            return;
          render::TextStyle style = base_style;
          const meters_t room = 0.84f * u::m;
          const meters_t wanted = m_font->measure (text, style) * 0.001f * u::m;
          if (wanted > room && wanted > 0.0f * u::m)
            style.size *= (room / wanted).numerical_value_in (one);
          const meters_t baseline =
            0.5f * m_font->cap_height (style.size) * 0.001f * u::m;
          for (const auto fz : { 1.0f, -1.0f }) {
            const std::size_t first = lettering.quads ().size ();
            m_font->draw (lettering,
                          0.0f,
                          baseline.numerical_value_in (si::milli<si::metre>),
                          text,
                          style,
                          render::TextAlign::Center);
            const position_t origin = position (pmat.transform_point (
              Vec3 (0.0f, meters_value (cy), fz * 0.034f)));
            lettering.place (position_value (origin),
                             direction_value (pright) * (fz * 0.001f),
                             direction_value (cp::k_up) * 0.001f,
                             first);
          }
        };
        render::TextStyle title_style;
        title_style.size = 64.0f;
        title_style.red = 0.97f;
        title_style.green = 0.96f;
        title_style.blue = 0.90f;
        emit_line (inst.prop.title, 1.09f * u::m, title_style);
        render::TextStyle elev_style;
        elev_style.size = 48.0f;
        elev_style.red = 0.94f;
        elev_style.green = 0.86f;
        elev_style.blue = 0.64f;
        emit_line (inst.prop.subtitle, 0.91f * u::m, elev_style);
      }
    }
    if (!lettering.empty ())
      m_kiosk_text = renderer.create_world_text (lettering);
  }

  void ConvivialPlacesLandscape::publish_colliders (mov::TrunkField& obstacles,
                                                    std::uint64_t key) const {
    obstacles.set_tile_trunks (key, m_colliders);
    obstacles.set_tile_boxes (key, m_box_colliders);
  }

  bool ConvivialPlacesLandscape::settle (const PlaceGround& ground,
                                         render::Renderer* renderer) {
    using namespace cp;
    bool changed = false;
    for (auto& inst : m_instances) {
      if (inst.footprint.unchanged (ground))
        continue;
      inst.footprint = {};
      const Floors previous = inst;
      const auto& prop = inst.prop;
      const auto frame = prop_frame (prop.at, prop.forward, prop.scale);
      const auto level = [&] (plan_position_t p) {
        inst.footprint.include (p);
        auto h = ground.ground (p);
        if (ground.roads)
          h = ground.roads->ground (p, h);
        return terrain::surface_elevation_value (h) * u::m;
      };
      const auto height = [&] (meters_t x, meters_t z) {
        return level (plan (position (frame.transform_point (
          Vec3 (meters_value (x), 0, meters_value (z))))));
      };
      const meters_t hearth = height (0 * u::m, 0 * u::m);
      meters_t main = prop.has_footboard ? y_of (prop.at) : hearth;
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
        inst.wood_floor =
          height (cp::k_shelter_woodpile.x, cp::k_shelter_woodpile.z);
      }
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_overlook_deck) {
        // Cantilevered deck clears every corner of the rocky bank while its
        // six deep -2.2 m timber pier posts anchor solidly into the slope.
        main = std::max ({ height (-1.58f * u::m, -1.00f * u::m),
                           height (1.58f * u::m, -1.00f * u::m),
                           height (-1.58f * u::m, 1.45f * u::m),
                           height (1.58f * u::m, 1.45f * u::m),
                           hearth }) +
               0.08f * u::m;
        seat = main + 0.06f * u::m;
      }
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_picnic_table) {
        inst.table_floor = height (cp::k_meadow_table.x, cp::k_meadow_table.z);
      }
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_harbor_rack) {
        inst.rack_floor = height (cp::k_harbor_rack.x, cp::k_harbor_rack.z);
      }
      if (prop.kind == ConvivialPropKind::Trailhead) {
        inst.rack_floor = height (cp::k_kiosk_rack.x, cp::k_kiosk_rack.z);
        if (const auto& arch = prop.trail_arch) {
          const auto side = left_of (arch->forward);
          inst.arch_floor = level (arch->at);
          for (const auto x : { -arch_half_span, arch_half_span })
            inst.arch_floor = std::max (inst.arch_floor,
                                        level (shift_plan (arch->at, side, x)));
          inst.arch_frame = prop_frame (at_height (arch->at, inst.arch_floor),
                                        arch->forward,
                                        1.f * scale_factor[one]);
        }
        for (std::size_t j = 0; j < cp::k_kiosk_steps.size (); ++j) {
          const auto& ks = cp::k_kiosk_steps[j];
          inst.kiosk_step_floor[j] =
            std::max ({ height (ks.x, ks.z),
                        height (ks.x - 0.38f * u::m, ks.z - 0.38f * u::m),
                        height (ks.x + 0.38f * u::m, ks.z + 0.38f * u::m) }) +
            0.035f * u::m;
        }
      }
      if (prop.kind == ConvivialPropKind::Cairn && !prop.title.empty ()) {
        inst.plaque_floor = height (cp::k_cairn_plaque.x, cp::k_cairn_plaque.z);
      }
      if (prop.kind == ConvivialPropKind::Fountain) {
        for (std::size_t j = 0; j < cp::k_fountain_lanterns.size (); ++j) {
          const auto& lp = cp::k_fountain_lanterns[j];
          inst.lantern_floor[j] = height (lp.x, lp.z);
        }
        for (std::size_t j = 0; j < cp::k_fountain_walls.size (); ++j) {
          const auto& wp = cp::k_fountain_walls[j];
          inst.wall_floor[j] = height (wp.x, wp.z);
        }
        for (std::size_t j = 0; j < cp::k_fountain_planters.size (); ++j) {
          const auto& pp = cp::k_fountain_planters[j];
          inst.planter_floor[j] = height (pp.x, pp.z);
        }
        for (std::size_t j = 0; j < cp::k_fountain_flagstones.size (); ++j) {
          const auto& sp = cp::k_fountain_flagstones[j];
          inst.plaza_floor[j] = height (sp.x, sp.z);
        }
        inst.flag_floor =
          height (cp::k_fountain_flagpole.x, cp::k_fountain_flagpole.z);
        inst.fence_floor =
          height (cp::k_fountain_fence.x, cp::k_fountain_fence.z);
        if (!prop.title.empty ()) {
          inst.sign_floor =
            height (cp::k_fountain_sign.x, cp::k_fountain_sign.z);
          inst.mailbox_floor =
            height (cp::k_fountain_mailboxes.x, cp::k_fountain_mailboxes.z);
        }
      }
      if (prop.kind == ConvivialPropKind::Garden)
        for (std::size_t j = 0; j < garden_sites.size (); ++j) {
          const auto& p = garden_sites[j];
          inst.garden_floor[j] = height (p[0], p[1]);
        }
      inst.footprint.remember (ground);
      inst.hearth_floor = hearth;
      inst.floor = main;
      inst.seat_floor = seat;
      if (inst.settled && previous == inst)
        continue;
      // Lettering follows the kiosk, the fountain sign or the cairn
      // plaque. Moving a bench, a fire ring or a planter leaves it alone.
      if ((prop.kind == ConvivialPropKind::Trailhead &&
           (!prop.title.empty () || !prop.subtitle.empty ()) &&
           (!inst.settled || previous.floor != main)) ||
          (prop.kind == ConvivialPropKind::Fountain && !prop.title.empty () &&
           (!inst.settled || previous.sign_floor != inst.sign_floor)) ||
          (prop.kind == ConvivialPropKind::Cairn && !prop.title.empty () &&
           (!inst.settled || previous.plaque_floor != inst.plaque_floor)))
        m_text_dirty = true;
      inst.settled = true;
      inst.frame =
        prop_frame (at_height (plan (prop.at), main), prop.forward, prop.scale);
      changed = true;
    }
    if (changed) {
      using cp::mm;
      m_colliders.clear ();
      m_box_colliders.clear ();
      m_lantern_bulbs.clear ();
      m_camp_hearths.clear ();
      for (const auto& inst : m_instances) {
        const meters_t seat_lift = inst.seat_floor - inst.floor;
        Joinery main { inst.frame, m_box_colliders };
        const auto paving = [&] (const auto& offsets, const auto& floors) {
          for (std::size_t j = 0; j < offsets.size (); ++j) {
            const Joinery slab { offsets[j].at (inst.frame,
                                                floors[j] - inst.floor),
                                 m_box_colliders };
            slab.box (-540 * mm,
                      -140 * mm,
                      -620 * mm,
                      540 * mm,
                      32 * mm,
                      620 * mm,
                      true);
          }
        };
        const auto post = [&] (const Mat4& frame,
                               meters_t x,
                               meters_t z,
                               meters_t base,
                               meters_t top,
                               meters_t radius) {
          const auto scale = length (frame.transform_vector (Vec3 (0, 1, 0)));
          m_colliders.push_back ({
            .root = position (frame.transform_point (
              displacement_value (displacement (x, base, z)))),
            .axis = cp::k_up,
            .height = (top - base - radius) * scale,
            .radius = radius * scale,
          });
        };
        if (inst.prop.kind == ConvivialPropKind::ViewBench ||
            inst.prop.kind == ConvivialPropKind::Campsite) {
          const bool camp = inst.prop.kind == ConvivialPropKind::Campsite;
          const auto seat =
            Mat4::translation (Vec3 (0, meters_value (seat_lift), 0)) *
            inst.frame * Mat4::translation (Vec3 (0, 0, camp ? 1.75f : 0.f));
          seat_contacts ({ seat, m_box_colliders }, camp);
        }
        if (inst.prop.kind == ConvivialPropKind::Garden) {
          garden_contacts (main);
          for (std::size_t j = 0; j < garden_sites.size (); ++j) {
            const auto lift = inst.garden_floor[j] - inst.floor;
            const Joinery part { garden_part (j).at (inst.frame, lift),
                                 m_box_colliders };
            if (j < 4)
              part.box (-1155 * mm,
                        -370 * mm,
                        -705 * mm,
                        1155 * mm,
                        428 * mm,
                        705 * mm);
            else
              part.box (-365 * mm,
                        -150 * mm,
                        -320 * mm,
                        365 * mm,
                        65 * mm,
                        320 * mm,
                        true);
          }
        }
        if (inst.prop.kind == ConvivialPropKind::Cairn)
          post (inst.frame, {}, {}, -160 * mm, 1420 * mm, 500 * mm);
        if (inst.prop.kind == ConvivialPropKind::Fountain) {
          fountain_contacts (main);
          paving (k_fountain_flagstones, inst.plaza_floor);
          post (inst.frame, {}, {}, 670 * mm, 1520 * mm, 285 * mm);
          post (inst.frame, {}, {}, 1520 * mm, 1840 * mm, 134 * mm);
          for (std::size_t j = 0; j < k_fountain_planters.size (); ++j) {
            const auto& p = k_fountain_planters[j];
            const auto lift = inst.planter_floor[j] - inst.floor;
            const Joinery planter { p.at (inst.frame, lift), m_box_colliders };
            planter.box (
              -610 * mm, -250 * mm, -320 * mm, 610 * mm, 480 * mm, 320 * mm);
          }
          for (std::size_t j = 0; j < cp::k_fountain_lanterns.size (); ++j) {
            const auto& lp = cp::k_fountain_lanterns[j];
            const meters_t lift = inst.lantern_floor[j] - inst.floor;
            const Mat4 lmat = lp.at (inst.frame, lift);
            m_lantern_bulbs.push_back (
              position (lmat.transform_point (Vec3 (0.0f, 2.24f, 0.44f))));
            const Joinery lamp { lmat, m_box_colliders };
            lamp.box (
              -140 * mm, -300 * mm, -140 * mm, 140 * mm, 240 * mm, 140 * mm);
            post (lmat, {}, {}, 240 * mm, 2680 * mm, 65 * mm);
            lamp.box (
              -115 * mm, 2070 * mm, 325 * mm, 115 * mm, 2470 * mm, 555 * mm);
          }
          for (std::size_t j = 0; j < cp::k_fountain_walls.size (); ++j) {
            const auto& wp = cp::k_fountain_walls[j];
            const meters_t lift = inst.wall_floor[j] - inst.floor;
            const Mat4 wmat = wp.at (inst.frame, lift);
            Joinery { wmat, m_box_colliders }.box (
              -1585 * mm, -180 * mm, -255 * mm, 1585 * mm, 620 * mm, 255 * mm);
          }
          const meters_t flag_lift = inst.flag_floor - inst.floor;
          const Mat4 fmat = k_fountain_flagpole.at (inst.frame, flag_lift);
          Joinery { fmat, m_box_colliders }.box (
            -160 * mm, -300 * mm, -160 * mm, 160 * mm, 240 * mm, 160 * mm);
          post (fmat, {}, {}, 240 * mm, 6530 * mm, 60 * mm);
          {
            const meters_t glift = inst.fence_floor - inst.floor;
            const Mat4 gmat = k_fountain_fence.at (inst.frame, glift);
            for (int i = -2; i <= 2; ++i)
              for (const auto z : { -70 * mm, 70 * mm })
                post (gmat, i * 900 * mm, z, -550 * mm, 1350 * mm, 40 * mm);
            const auto slope = Mat4::rotation (.291f * u::rad, Vec3 (0, 0, 1));
            for (int i = -1; i <= 1; ++i) {
              const Joinery rail {
                gmat * Mat4::translation (Vec3 (i * .9f - .01f, .665f, 0)) *
                  slope,
                m_box_colliders
              };
              rail.box (
                -1137 * mm, -47 * mm, -34 * mm, 1137 * mm, 47 * mm, 34 * mm);
            }
            for (int side : { -1, 1 }) {
              const Joinery rail {
                gmat *
                  Mat4::translation (
                    Vec3 (side * 1.35f + .02f, .676f - side * .135f, 0)) *
                  slope,
                m_box_colliders
              };
              rail.box (
                -658 * mm, -43 * mm, -31 * mm, 658 * mm, 43 * mm, 31 * mm);
            }
          }
          if (!inst.prop.title.empty ()) {
            const meters_t slift = inst.sign_floor - inst.floor;
            const Mat4 smat = k_fountain_sign.at (inst.frame, slift);
            for (const auto x : { -770 * mm, 770 * mm })
              post (smat, x, {}, -650 * mm, 1800 * mm, 42 * mm);
            Joinery { smat, m_box_colliders }.box (
              -730 * mm, 1260 * mm, -26 * mm, 730 * mm, 1780 * mm, 26 * mm);
            const meters_t mlift = inst.mailbox_floor - inst.floor;
            const Mat4 mmat = k_fountain_mailboxes.at (inst.frame, mlift);
            Joinery mail { mmat, m_box_colliders };
            mailbox_stand (mail);
          }
        }
        if (inst.prop.kind == ConvivialPropKind::ViewBench &&
            inst.prop.has_overlook_deck)
          overlook_deck (main);
        if (inst.prop.kind == ConvivialPropKind::ViewBench &&
            inst.prop.has_picnic_table) {
          const meters_t tlift = inst.table_floor - inst.floor;
          const Mat4 tmat = k_meadow_table.at (inst.frame, tlift);
          Joinery table { tmat, m_box_colliders };
          picnic_table (table);
        }
        if (inst.prop.kind == ConvivialPropKind::ViewBench &&
            inst.prop.has_harbor_rack) {
          const meters_t rlift = inst.rack_floor - inst.floor;
          const Mat4 rmat = k_harbor_rack.at (inst.frame, rlift);
          Joinery rack { rmat, m_box_colliders };
          harbor_rack (rack);
        } else if (inst.prop.kind == ConvivialPropKind::Cairn &&
                   !inst.prop.title.empty ()) {
          const meters_t plift = inst.plaque_floor - inst.floor;
          const Mat4 pmat = k_cairn_plaque.at (inst.frame, plift);
          for (const auto x : { -520 * mm, 520 * mm })
            post (pmat, x, {}, -650 * mm, 1300 * mm, 45 * mm);
          const Joinery plaque { pmat, m_box_colliders };
          plaque.box (
            -480 * mm, 740 * mm, -30 * mm, 480 * mm, 1280 * mm, 30 * mm);
          plaque.box (
            -580 * mm, 1280 * mm, -120 * mm, 580 * mm, 1390 * mm, 120 * mm);
        } else if (inst.prop.kind == ConvivialPropKind::Trailhead) {
          paving (k_kiosk_steps, inst.kiosk_step_floor);
          main.box (
            -905 * mm, 698 * mm, -39 * mm, 905 * mm, 2081 * mm, 77 * mm);
          for (int side : { -1, 1 }) {
            post (
              inst.frame, side * 980 * mm, {}, -760 * mm, 2340 * mm, 75 * mm);
            const Joinery roof {
              inst.frame * Mat4::translation (Vec3 (0, 2.31f, side * .27f)) *
                Mat4::rotation (side * .47f * u::rad, Vec3 (1, 0, 0)),
              m_box_colliders
            };
            roof.box (
              -1260 * mm, -38 * mm, -305 * mm, 1260 * mm, 38 * mm, 305 * mm);
          }
          m_lantern_bulbs.push_back (position (inst.frame.transform_point (
            displacement_value (cp::k_kiosk_eave_mount) +
            Vec3 (0.0f, -0.15f, 0.0f))));
          const meters_t rlift = inst.rack_floor - inst.floor;
          const Mat4 rmat = k_kiosk_rack.at (inst.frame, rlift);
          const Joinery rack { rmat, m_box_colliders };
          rack.box (
            -1040 * mm, 700 * mm, -60 * mm, 1040 * mm, 790 * mm, 60 * mm);
          for (int side : { -1, 1 }) {
            const auto z = side * 240 * mm;
            const auto x = side * 920 * mm;
            rack.box (-1020 * mm,
                      -250 * mm,
                      z - 70 * mm,
                      1020 * mm,
                      70 * mm,
                      z + 70 * mm,
                      true);
            rack.box (
              x - 58 * mm, -400 * mm, -55 * mm, x + 58 * mm, 700 * mm, 55 * mm);
            rack.box (
              x - 65 * mm, 70 * mm, -310 * mm, x + 65 * mm, 143 * mm, 310 * mm);
            for (const auto slot :
                 { -630 * mm, -210 * mm, 210 * mm, 630 * mm }) {
              const auto bow = slot + side * 55 * mm;
              rack.box (bow - 18 * mm,
                        70 * mm,
                        -258 * mm,
                        bow + 18 * mm,
                        455 * mm,
                        -222 * mm);
              const Joinery guide {
                rmat * Mat4::translation (Vec3 (meters_value (bow), .28f, 0)) *
                  Mat4::rotation (.7f * u::rad, Vec3 (1, 0, 0)),
                m_box_colliders
              };
              guide.box (
                -18 * mm, -18 * mm, -280 * mm, 18 * mm, 18 * mm, 280 * mm);
            }
          }
          if (inst.prop.trail_arch) {
            const Joinery arch { inst.arch_frame, m_box_colliders };
            arch.box (
              -1460 * mm, 2240 * mm, -95 * mm, 1460 * mm, 2440 * mm, 95 * mm);
            arch.box (
              -1560 * mm, 2440 * mm, -300 * mm, 1560 * mm, 2600 * mm, 300 * mm);
            for (const meters_t px : { -arch_half_span, arch_half_span })
              post (inst.arch_frame, px, {}, -600 * mm, 2240 * mm, 90 * mm);
          }
        } else if (inst.prop.kind == ConvivialPropKind::Campsite) {
          shelter_contacts (main, bool (inst.panel));
          m_lantern_bulbs.push_back (position (inst.frame.transform_point (
            displacement_value (cp::k_shelter_eave_mount) +
            Vec3 (0.0f, -0.15f, 0.0f))));
          m_camp_hearths.push_back (
            at_height (plan (inst.prop.at), inst.hearth_floor + 0.14f * u::m));
          const meters_t wlift = inst.wood_floor - inst.floor;
          const Joinery stack { k_shelter_woodpile.at (inst.frame, wlift),
                                m_box_colliders };
          stack.box (
            -560 * mm, -120 * mm, -245 * mm, 560 * mm, 780 * mm, 245 * mm);
          const auto lift = inst.hearth_floor - inst.floor;
          const auto hearth =
            Mat4::translation (Vec3 (0, meters_value (lift), 0)) * inst.frame;
          post (hearth, -510 * mm, 10 * mm, -420 * mm, 760 * mm, 26 * mm);
          Joinery { hearth, m_box_colliders }.box (
            -510 * mm, 447 * mm, -183 * mm, -37 * mm, 476 * mm, 203 * mm);
          // Only the rear semicircle is stone; the front opens to the seat.
          for (int i = -3; i <= 3; ++i) {
            const auto yaw = i * .43633f * u::rad;
            const Joinery stone { hearth * Mat4::rotation (yaw, Vec3 (0, 1, 0)),
                                  m_box_colliders };
            stone.box (-125 * mm,
                       -65 * mm,
                       -715 * mm,
                       125 * mm,
                       (std::abs (i) == 3 ? 185 : 309) * mm,
                       -445 * mm,
                       true);
          }
        }
      }
    }
    if (renderer && m_text_dirty) {
      rebuild_kiosk_text (*renderer);
      m_text_dirty = false;
    }
    return changed;
  }

  void ConvivialPlacesLandscape::draw_water (render::Renderer& renderer,
                                             const position_t& camera) const {
    if (!m_water)
      return;
    for (const auto& inst : m_instances) {
      if (inst.prop.kind != ConvivialPropKind::Fountain)
        continue;
      const position_t origin = at_height (plan (inst.prop.at), inst.floor);
      const position_t at = terrain::nearest_image (origin, camera, m_period);
      const meters_t reach = std::min (inst.prop.reach, 90.f * u::m);
      const square_meters_t d2 = cp::dist2 (at, camera);
      const position_t centre = at_height (plan (at), y_of (at) + .8f * u::m);
      constexpr meters_t basin_radius = 1.5f * u::m;
      if (d2 < reach * reach && renderer.in_scene (centre, basin_radius)) {
        const displacement_t offset = at - origin;
        renderer.draw_waterfalls (
          *m_water,
          Mat4::translation (displacement_value (offset)) * inst.frame);
      }
    }
  }

  void ConvivialPlacesLandscape::draw (render::Renderer& renderer,
                                       const position_t& camera,
                                       std::uint64_t motion_base,
                                       seconds_t time) const {
    submit (renderer, camera, motion_base, time, false);
    if (m_kiosk_text)
      renderer.draw_world_text (*m_kiosk_text);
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
      const square_meters_t d2 = cp::dist2 (at, camera);
      if (d2 > reach * reach)
        continue;
      const auto id = shadow ? 0 : motion_base + 32 * i + 1;
      const auto image = Mat4::translation (displacement_value (at - origin));
      const auto model = image * inst.frame;
      const auto& mesh = m_meshes[static_cast<std::size_t> (prop.kind)];
      const bool bunker =
        prop.kind == ConvivialPropKind::Campsite && inst.panel;
      if (bunker)
        renderer.draw_mesh (*inst.panel, model, id);
      else if (mesh) {
        const Mat4 bench_mat =
          (prop.kind == ConvivialPropKind::ViewBench && prop.has_overlook_deck)
            ? Mat4::translation (Vec3 (0.0f, 0.06f, 0.0f)) * model
            : model;
        renderer.draw_mesh (*mesh, bench_mat, id);
      }
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_overlook_deck &&
          m_overlook_deck)
        renderer.draw_mesh (*m_overlook_deck, model, shadow ? 0 : id + 1);
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_picnic_table &&
          m_picnic_table) {
        const meters_t tlift = inst.table_floor - inst.floor;
        const Mat4 tmat =
          Mat4::translation (Vec3 (0.0f, meters_value (tlift), 0.0f)) * model *
          Mat4::translation (Vec3 (meters_value (cp::k_meadow_table.x),
                                   0.0f,
                                   meters_value (cp::k_meadow_table.z))) *
          Mat4::rotation (cp::k_meadow_table.yaw, direction_value (cp::k_up));
        renderer.draw_mesh (*m_picnic_table, tmat, shadow ? 0 : id + 2);
      }
      if (prop.kind == ConvivialPropKind::ViewBench && prop.has_harbor_rack &&
          m_harbor_rack) {
        const meters_t rlift = inst.rack_floor - inst.floor;
        const Mat4 rmat =
          Mat4::translation (Vec3 (0.0f, meters_value (rlift), 0.0f)) * model *
          Mat4::translation (Vec3 (meters_value (cp::k_harbor_rack.x),
                                   0.0f,
                                   meters_value (cp::k_harbor_rack.z))) *
          Mat4::rotation (cp::k_harbor_rack.yaw, direction_value (cp::k_up));
        renderer.draw_mesh (*m_harbor_rack, rmat, shadow ? 0 : id + 3);
      }
      if (prop.kind == ConvivialPropKind::Cairn && !prop.title.empty () &&
          m_summit_plaque) {
        const meters_t plift = inst.plaque_floor - inst.floor;
        const Mat4 pmat =
          Mat4::translation (Vec3 (0.0f, meters_value (plift), 0.0f)) * model *
          Mat4::translation (Vec3 (meters_value (cp::k_cairn_plaque.x),
                                   0.0f,
                                   meters_value (cp::k_cairn_plaque.z))) *
          Mat4::rotation (cp::k_cairn_plaque.yaw, direction_value (cp::k_up));
        renderer.draw_mesh (*m_summit_plaque, pmat, shadow ? 0 : id + 1);
      }
      if (prop.kind == ConvivialPropKind::Garden) {
        for (std::size_t j = 0; j < cp::garden_sites.size (); ++j) {
          const auto lift = inst.garden_floor[j] - inst.floor;
          const auto index = j < 4 ? (j == 0 || j == 3 ? 0 : 1) : 2;
          if (!m_garden_meshes[index])
            continue;
          renderer.draw_mesh (*m_garden_meshes[index],
                              cp::garden_part (j).at (model, lift),
                              shadow ? 0 : id + j + 1);
        }
      }
      if (prop.kind == ConvivialPropKind::Fountain) {
        if (!shadow && m_flagstone_slab) {
          for (std::size_t j = 0; j < cp::k_fountain_flagstones.size (); ++j) {
            const auto& sp = cp::k_fountain_flagstones[j];
            const meters_t lift = inst.plaza_floor[j] - inst.floor;
            const Mat4 smat = sp.at (model, lift);
            renderer.draw_mesh (*m_flagstone_slab, smat, id + 16 + j);
          }
        }
        if (m_lantern_post) {
          for (std::size_t j = 0; j < cp::k_fountain_lanterns.size (); ++j) {
            const auto& lp = cp::k_fountain_lanterns[j];
            const meters_t lift = inst.lantern_floor[j] - inst.floor;
            const Mat4 lmat =
              Mat4::translation (Vec3 (0.0f, meters_value (lift), 0.0f)) *
              model *
              Mat4::translation (
                Vec3 (meters_value (lp.x), 0.0f, meters_value (lp.z))) *
              Mat4::rotation (lp.yaw, direction_value (cp::k_up));
            renderer.draw_mesh (
              *m_lantern_post, lmat, shadow ? 0 : id + 10 + j);
          }
        }
        if (m_stone_wall) {
          for (std::size_t j = 0; j < cp::k_fountain_walls.size (); ++j) {
            const auto& wp = cp::k_fountain_walls[j];
            const meters_t lift = inst.wall_floor[j] - inst.floor;
            const Mat4 wmat =
              Mat4::translation (Vec3 (0.0f, meters_value (lift), 0.0f)) *
              model *
              Mat4::translation (
                Vec3 (meters_value (wp.x), 0.0f, meters_value (wp.z))) *
              Mat4::rotation (wp.yaw, direction_value (cp::k_up));
            renderer.draw_mesh (*m_stone_wall, wmat, shadow ? 0 : id + 13 + j);
          }
        }
        if (m_flower_box) {
          for (std::size_t j = 0; j < cp::k_fountain_planters.size (); ++j) {
            const auto& pp = cp::k_fountain_planters[j];
            const meters_t lift = inst.planter_floor[j] - inst.floor;
            const Mat4 pmat =
              Mat4::translation (Vec3 (0.0f, meters_value (lift), 0.0f)) *
              model *
              Mat4::translation (
                Vec3 (meters_value (pp.x), 0.0f, meters_value (pp.z))) *
              Mat4::rotation (pp.yaw, direction_value (cp::k_up));
            renderer.draw_mesh (*m_flower_box, pmat, shadow ? 0 : id + 31 + j);
          }
        }
        if (m_flagpole) {
          const meters_t lift = inst.flag_floor - inst.floor;
          const Mat4 fmat =
            Mat4::translation (Vec3 (0.0f, meters_value (lift), 0.0f)) * model *
            Mat4::translation (
              Vec3 (meters_value (cp::k_fountain_flagpole.x),
                    0.0f,
                    meters_value (cp::k_fountain_flagpole.z))) *
            Mat4::rotation (cp::k_fountain_flagpole.yaw,
                            direction_value (cp::k_up));
          renderer.draw_mesh (*m_flagpole, fmat, shadow ? 0 : id + 15);
          if (!shadow) {
            // Smooth wind-rippled Swedish blue-and-yellow vimpel ribbon.
            constexpr DisplayColor sweden_blue { 0.05f, 0.34f, 0.66f };
            constexpr DisplayColor sweden_gold { 0.96f, 0.80f, 0.12f };
            constexpr int segs = 8;
            static constexpr int vimpel_key = 0;
            auto& vdl = renderer.cached_resource<render::DrawList> (
              &vimpel_key, [] (auto&) {
                render::DrawList ribbon;
                ribbon.reserve_quads (2 * segs);
                return ribbon;
              });
            vdl.clear ();
            render::DrawState vs;
            vs.cull = false;
            vdl.state (vs);
            vdl.lit (true);
            vdl.fogged (true);
            vdl.material (0.0f * proportion[one],
                          0.82f * proportion[one],
                          0.0f * proportion[one],
                          0.0f * proportion[one]);
            vdl.begin (render::Prim::Quads);
            constexpr meters_t vimpel_len = 2.45f * u::m;
            const auto phase =
              seconds_value (time) * 4.2f + static_cast<float> (i) * 1.37f;
            const auto pt_at = [&] (int k) {
              const auto fn =
                static_cast<float> (k) / static_cast<float> (segs);
              const meters_t x = 0.04f * u::m + fn * vimpel_len;
              const meters_t hh = (0.17f * (1.0f - 0.88f * fn)) * u::m;
              const meters_t yc = (6.22f - 0.14f * fn * fn +
                                   0.035f * std::cos (phase - fn * 3.4f) * fn) *
                                  u::m;
              const meters_t zw =
                (0.14f * std::sin (phase - fn * 4.8f) * fn) * u::m;
              return std::tuple { x, yc, hh, zw };
            };
            for (int k = 0; k < segs; ++k) {
              const auto [x0, y0, h0, z0] = pt_at (k);
              const auto [x1, y1, h1, z1] = pt_at (k + 1);
              const auto p0t = fmat.transform_point (Vec3 (
                meters_value (x0), meters_value (y0 + h0), meters_value (z0)));
              const auto p0m = fmat.transform_point (
                Vec3 (meters_value (x0), meters_value (y0), meters_value (z0)));
              const auto p0b = fmat.transform_point (Vec3 (
                meters_value (x0), meters_value (y0 - h0), meters_value (z0)));
              const auto p1t = fmat.transform_point (Vec3 (
                meters_value (x1), meters_value (y1 + h1), meters_value (z1)));
              const auto p1m = fmat.transform_point (
                Vec3 (meters_value (x1), meters_value (y1), meters_value (z1)));
              const auto p1b = fmat.transform_point (Vec3 (
                meters_value (x1), meters_value (y1 - h1), meters_value (z1)));
              const auto n = normalized (cross (p1m - p0m, p0t - p0m));
              vdl.normal (unit_direction (n));
              vdl.color (sweden_blue);
              vdl.vertex (p0m);
              vdl.vertex (p1m);
              vdl.vertex (p1t);
              vdl.vertex (p0t);
              vdl.color (sweden_gold);
              vdl.vertex (p0b);
              vdl.vertex (p1b);
              vdl.vertex (p1m);
              vdl.vertex (p0m);
            }
            vdl.end ();
            renderer.draw_list (vdl);
          }
        }
        if (m_gardesgard) {
          const meters_t lift = inst.fence_floor - inst.floor;
          const Mat4 gmat =
            Mat4::translation (Vec3 (0.0f, meters_value (lift), 0.0f)) * model *
            Mat4::translation (Vec3 (meters_value (cp::k_fountain_fence.x),
                                     0.0f,
                                     meters_value (cp::k_fountain_fence.z))) *
            Mat4::rotation (cp::k_fountain_fence.yaw,
                            direction_value (cp::k_up));
          renderer.draw_mesh (*m_gardesgard, gmat, shadow ? 0 : id + 29);
        }
        if (m_village_sign && !prop.title.empty ()) {
          const meters_t lift = inst.sign_floor - inst.floor;
          const Mat4 smat =
            Mat4::translation (Vec3 (0.0f, meters_value (lift), 0.0f)) * model *
            Mat4::translation (Vec3 (meters_value (cp::k_fountain_sign.x),
                                     0.0f,
                                     meters_value (cp::k_fountain_sign.z))) *
            Mat4::rotation (cp::k_fountain_sign.yaw,
                            direction_value (cp::k_up));
          renderer.draw_mesh (*m_village_sign, smat, shadow ? 0 : id + 28);
        }
        if (m_mailbox_stand && !prop.title.empty ()) {
          const meters_t lift = inst.mailbox_floor - inst.floor;
          const Mat4 mmat =
            Mat4::translation (Vec3 (0.0f, meters_value (lift), 0.0f)) * model *
            Mat4::translation (
              Vec3 (meters_value (cp::k_fountain_mailboxes.x),
                    0.0f,
                    meters_value (cp::k_fountain_mailboxes.z))) *
            Mat4::rotation (cp::k_fountain_mailboxes.yaw,
                            direction_value (cp::k_up));
          renderer.draw_mesh (*m_mailbox_stand, mmat, shadow ? 0 : id + 30);
        }
      }
      if (prop.kind == ConvivialPropKind::Trailhead) {
        if (m_eave_lantern)
          renderer.draw_mesh (*m_eave_lantern,
                              model * Mat4::translation (displacement_value (
                                        cp::k_kiosk_eave_mount)),
                              shadow ? 0 : id + 10);
        if (m_bike_rack) {
          const meters_t rlift = inst.rack_floor - inst.floor;
          const Mat4 rmat =
            Mat4::translation (Vec3 (0.0f, meters_value (rlift), 0.0f)) *
            model *
            Mat4::translation (Vec3 (meters_value (cp::k_kiosk_rack.x),
                                     0.0f,
                                     meters_value (cp::k_kiosk_rack.z))) *
            Mat4::rotation (cp::k_kiosk_rack.yaw, direction_value (cp::k_up));
          renderer.draw_mesh (*m_bike_rack, rmat, shadow ? 0 : id + 11);
        }
        if (prop.trail_arch && m_trail_arch)
          renderer.draw_mesh (
            *m_trail_arch, image * inst.arch_frame, shadow ? 0 : id + 14);
        if (!shadow && m_flagstone_slab) {
          for (std::size_t j = 0; j < cp::k_kiosk_steps.size (); ++j) {
            const auto& ks = cp::k_kiosk_steps[j];
            const meters_t slift = inst.kiosk_step_floor[j] - inst.floor;
            const Mat4 smat = ks.at (model, slift);
            renderer.draw_mesh (*m_flagstone_slab, smat, id + 12 + j);
          }
        }
      }
      if (inst.panel && !bunker && !shadow)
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
        if (m_eave_lantern && !bunker)
          renderer.draw_mesh (*m_eave_lantern,
                              model * Mat4::translation (displacement_value (
                                        cp::k_shelter_eave_mount)),
                              shadow ? 0 : id + 3);
        if (m_firewood_stack) {
          const meters_t wlift = inst.wood_floor - inst.floor;
          const Mat4 wmat =
            Mat4::translation (Vec3 (0.0f, meters_value (wlift), 0.0f)) *
            model *
            Mat4::translation (Vec3 (meters_value (cp::k_shelter_woodpile.x),
                                     0.0f,
                                     meters_value (cp::k_shelter_woodpile.z))) *
            Mat4::rotation (cp::k_shelter_woodpile.yaw,
                            direction_value (cp::k_up));
          renderer.draw_mesh (*m_firewood_stack, wmat, shadow ? 0 : id + 4);
        }
      }
    }
  }

  void ConvivialPlacesLandscape::draw_glows (render::Renderer& renderer,
                                             const position_t& camera,
                                             proportion_t daylight,
                                             seconds_t time) const {
    if (m_lantern_bulbs.empty () && m_camp_hearths.empty ())
      return;
    // Thin woodsmoke over the banked embers in the campsite rings.
    const auto breeze = WildfireSystem::wind_direction (time);
    for (std::size_t i = 0; i < m_camp_hearths.size (); ++i) {
      const auto near =
        x_of (m_period) > 0.0f * u::m && z_of (m_period) > 0.0f * u::m
          ? terrain::nearest_image (m_camp_hearths[i], camera, m_period)
          : m_camp_hearths[i];
      draw_vapour (renderer,
                   Vapour::smoke,
                   near,
                   camera,
                   breeze,
                   daylight,
                   time + hash_lane (i, 61) * 23.f * u::s);
    }

    const proportion_t dusk =
      (1.0f - smoothstep (0.14f, 0.72f, daylight.numerical_value_in (one))) *
      proportion[one];
    if (dusk <= 0.02f * proportion[one])
      return;

    SpriteBatch batch (renderer);
    auto& dl = batch.list ();

    constexpr meters_t reach = 850.0f * u::m;
    const square_meters_t reach2 = reach * reach;
    const auto dusk_n = dusk.numerical_value_in (one);
    for (std::size_t i = 0; i < m_lantern_bulbs.size (); ++i) {
      const position_t near =
        x_of (m_period) > 0.0f * u::m && z_of (m_period) > 0.0f * u::m
          ? terrain::nearest_image (m_lantern_bulbs[i], camera, m_period)
          : m_lantern_bulbs[i];
      if (cp::dist2 (near, camera) > reach2)
        continue;
      const radians_t phase = static_cast<float> (i) * 1.91f * u::rad;
      const scale_factor_t flicker =
        (1.0f +
         0.035f *
           std::sin (seconds_value (time) * 6.8f + radians_value (phase)) +
         0.02f * std::sin (seconds_value (time) * 11.3f +
                           radians_value (phase) * 1.7f)) *
        scale_factor[one];
      const auto fl = flicker.numerical_value_in (one);
      // Step slightly toward the camera so the lantern's own glass pane never
      // depth-occludes its warm core or twilight halo.
      const displacement_t to_cam = camera - near;
      const position_t lit_pos =
        length2 (displacement_value (to_cam)) > 1e-4f
          ? near + quantity_cast<isq::position_vector> (
                     along (direction_of (to_cam), 0.11f * u::m))
          : near;
      mesh_primitives::emit_halo (dl,
                                  camera,
                                  lit_pos,
                                  (0.13f + 0.04f * dusk_n) * u::m,
                                  DisplayColor (1.0f, 0.94f, 0.72f),
                                  std::clamp (0.85f * dusk_n * fl, 0.0f, 1.0f) *
                                    proportion[one]);
      mesh_primitives::emit_halo (dl,
                                  camera,
                                  lit_pos,
                                  (0.28f + 0.14f * dusk_n) * u::m,
                                  DisplayColor (1.0f, 0.74f, 0.34f),
                                  std::clamp (0.17f * dusk_n * fl, 0.0f, 1.0f) *
                                    proportion[one]);
      mesh_primitives::emit_halo (
        dl,
        camera,
        lit_pos,
        (0.54f + 0.22f * dusk_n) * u::m,
        DisplayColor (1.0f, 0.62f, 0.22f),
        std::clamp (0.065f * dusk_n * fl, 0.0f, 1.0f) * proportion[one]);
    }
    // Cozy banked cherry-orange hearth embers glowing inside every vindskydd
    // campsite stone fire ring at dusk and night.
    for (std::size_t i = 0; i < m_camp_hearths.size (); ++i) {
      const position_t near =
        x_of (m_period) > 0.0f * u::m && z_of (m_period) > 0.0f * u::m
          ? terrain::nearest_image (m_camp_hearths[i], camera, m_period)
          : m_camp_hearths[i];
      if (cp::dist2 (near, camera) > reach2)
        continue;
      const radians_t phase = static_cast<float> (i) * 2.31f * u::rad;
      const auto pulse = 0.86f + 0.14f * std::sin (seconds_value (time) * 3.4f +
                                                   radians_value (phase));
      mesh_primitives::emit_halo (
        dl,
        camera,
        near,
        (0.24f + 0.06f * dusk_n) * u::m,
        DisplayColor (1.0f, 0.42f, 0.10f),
        std::clamp (0.68f * dusk_n * pulse, 0.0f, 1.0f) * proportion[one]);
      mesh_primitives::emit_halo (
        dl,
        camera,
        near,
        (0.58f + 0.16f * dusk_n) * u::m,
        DisplayColor (1.0f, 0.30f, 0.06f),
        std::clamp (0.16f * dusk_n * pulse, 0.0f, 1.0f) * proportion[one]);
    }
    batch.draw ();
  }

  void ConvivialPlacesLandscape::cast_shadows (render::Renderer& renderer,
                                               const position_t& camera) const {
    submit (renderer, camera, 0, 0 * u::s, true);
  }
}
