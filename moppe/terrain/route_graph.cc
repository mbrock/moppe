#include <moppe/terrain/route_graph.hh>

#include <moppe/correct_math.hh>
#include <moppe/environment.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace moppe::terrain {
  namespace {
    namespace rg {
      constexpr float inf_f = std::numeric_limits<float>::infinity ();
      constexpr meters_t k_unreachable = inf_f * u::m;
      constexpr auto k_years = age[astronomy::Julian_year];
      constexpr square_meters_t sq_km = 1.0e6f * u::m * u::m;

      using ForestCover = quantity<map::forest_cover[one], float>;
      using MireCover = quantity<map::sphagnum_abundance[one], float>;
      using PlanningScore = quantity<planning_score[one], float>;
      constexpr MireCover impassable_mire = 0.5f * map::sphagnum_abundance[one];
      const plan_direction_t k_zero_dir =
        plan_unit_direction (Vec2 (0.0f, 0.0f));
      const plan_direction_t k_east_dir =
        plan_unit_direction (Vec2 (1.0f, 0.0f));

      constexpr std::array<TierSpec, way_tier_count> k_tier_specs = { {
        { .tier = WayTier::Highway,
          .name = "highway",
          .half_width = 4.2f * u::m,
          .shoulder = 1.25f * u::m,
          .designed_grade = 0.03f * grade[one],
          .maximum_grade = 0.06f * grade[one],
          .min_turn_radius = 35.0f * u::m,
          .persistence = 0.90f * proportion[one],
          .bridge_area = 50000.0f * u::m * u::m },
        { .tier = WayTier::CountryRoad,
          .name = "country_road",
          .half_width = 3.0f * u::m,
          .shoulder = 0.75f * u::m,
          .designed_grade = 0.05f * grade[one],
          .maximum_grade = 0.10f * grade[one],
          .min_turn_radius = 16.0f * u::m,
          .persistence = 0.72f * proportion[one],
          .bridge_area = 175000.0f * u::m * u::m },
        { .tier = WayTier::ForestTrack,
          .name = "forest_track",
          .half_width = 1.8f * u::m,
          .shoulder = 0.45f * u::m,
          .designed_grade = 0.08f * grade[one],
          .maximum_grade = 0.14f * grade[one],
          .min_turn_radius = 10.0f * u::m,
          .persistence = 0.55f * proportion[one],
          .bridge_area = 350000.0f * u::m * u::m },
        { .tier = WayTier::Trail,
          .name = "trail",
          .half_width = 0.85f * u::m,
          .shoulder = 0.25f * u::m,
          .designed_grade = 0.10f * grade[one],
          .maximum_grade = 0.18f * grade[one],
          .min_turn_radius = 4.0f * u::m,
          .persistence = 0.42f * proportion[one],
          .bridge_area = 600000.0f * u::m * u::m },
        { .tier = WayTier::FaintPath,
          .name = "faint_path",
          .half_width = 0.45f * u::m,
          .shoulder = 0.15f * u::m,
          .designed_grade = 0.15f * grade[one],
          .maximum_grade = 0.35f * grade[one],
          .min_turn_radius = 1.5f * u::m,
          .persistence = 0.15f * proportion[one],
          .bridge_area = 1.0e9f * u::m * u::m },
      } };

      constexpr std::array<const char*, place_kind_count> k_place_names = {
        "harbor",    "village", "crossroads", "lake_outlet",
        "trailhead", "pass",    "sanctuary",  "waterfall",
        "beach",     "meadow",  "garden",     "fountain",
        "campsite",  "summit",  "view_bench", "waypoint",
      };

      meters_t rise_m (SurfaceElevation a, SurfaceElevation b) {
        return quantity_cast<isq::height> (abs (b - a));
      }

      meters_t above_m (SurfaceElevation level, SurfaceElevation base) {
        return quantity_cast<isq::height> (level - base);
      }

      SurfaceElevation
      lerp_elev (SurfaceElevation a, SurfaceElevation b, blend_weight_t t) {
        return surface_elevation_point (std::lerp (surface_elevation_value (a),
                                                   surface_elevation_value (b),
                                                   t.numerical_value_in (one)) *
                                        u::m);
      }

      age_t whole_years (age_t value) {
        return std::round (value.numerical_value_in (astronomy::Julian_year)) *
               k_years;
      }

      proportion_t
      hash_unit (std::uint32_t seed, std::uint32_t a, std::uint32_t b) {
        std::uint32_t x = seed ^ (a * 0x9e3779b9U) ^ (b * 0x85ebca6bU);
        for (int r = 0; r < 2; ++r) {
          x ^= x >> 16;
          x *= 0x7feb352dU;
          x ^= x >> 15;
          x *= 0x846ca68bU;
          x ^= x >> 16;
        }
        return (static_cast<float> (x >> 8) / static_cast<float> (1u << 24)) *
               proportion[one];
      }

      // Full-resolution source ground view (read-only).
      struct SourceGround {
        const TerrainDomain& domain;
        std::span<const SurfaceElevation> heights;
        const FloodField& flood;
        const DrainageGraph& drainage;
        const RoadGround& cover;
        int w = 0;
        int h = 0;
        meters_t sx {};
        meters_t sz {};
        plan_extent_t period {};

        std::size_t cell (int x, int z) const {
          return static_cast<std::size_t> (wrap_index (z, h)) *
                   static_cast<std::size_t> (w) +
                 static_cast<std::size_t> (wrap_index (x, w));
        }

        SurfaceElevation elevation_at (plan_position_t p) const {
          const auto gx = static_cast<float> (x_of (p) / sx);
          const auto gz = static_cast<float> (z_of (p) / sz);
          const auto fx = std::floor (gx);
          const auto fz = std::floor (gz);
          const int x0 = wrap_index (static_cast<int> (fx), w);
          const int x1 = x0 + 1 < w ? x0 + 1 : 0;
          const int z0 = wrap_index (static_cast<int> (fz), h);
          const int z1 = z0 + 1 < h ? z0 + 1 : 0;
          const blend_weight_t tx = (gx - fx) * blend_weight[one];
          const blend_weight_t tz = (gz - fz) * blend_weight[one];
          const std::size_t r0 = static_cast<std::size_t> (z0) * w;
          const std::size_t r1 = static_cast<std::size_t> (z1) * w;
          return lerp_elev (lerp_elev (heights[r0 + x0], heights[r0 + x1], tx),
                            lerp_elev (heights[r1 + x0], heights[r1 + x1], tx),
                            tz);
        }

        meters_t water_depth_at (plan_position_t p) const {
          const int x =
            static_cast<int> (std::lround (static_cast<float> (x_of (p) / sx)));
          const int z =
            static_cast<int> (std::lround (static_cast<float> (z_of (p) / sz)));
          return flood.water_depths ()[cell (x, z)];
        }

        slope_t slope_at (plan_position_t p) const {
          const meters_t h_step = std::max (sx, sz);
          const SurfaceElevation hx0 =
            elevation_at (p - plan_displacement (h_step, 0.0f * u::m));
          const SurfaceElevation hx1 =
            elevation_at (p + plan_displacement (h_step, 0.0f * u::m));
          const SurfaceElevation hz0 =
            elevation_at (p - plan_displacement (0.0f * u::m, h_step));
          const SurfaceElevation hz1 =
            elevation_at (p + plan_displacement (0.0f * u::m, h_step));
          const grade_t gx =
            quantity_cast<grade> (above_m (hx1, hx0) / (2.0f * h_step));
          const grade_t gz =
            quantity_cast<grade> (above_m (hz1, hz0) / (2.0f * h_step));
          return cr::hypot (gx.numerical_value_in (one),
                            gz.numerical_value_in (one)) *
                 terrain_slope[one];
        }
      };

      // 16-neighbor stencil (8 compass + 8 knight moves) for smooth grade
      // holding on coarse lattices.
      constexpr std::array<std::array<int, 2>, 16> k_steps16 { {
        { 1, 0 },
        { -1, 0 },
        { 0, 1 },
        { 0, -1 },
        { 1, 1 },
        { 1, -1 },
        { -1, 1 },
        { -1, -1 },
        { 2, 1 },
        { 2, -1 },
        { -2, 1 },
        { -2, -1 },
        { 1, 2 },
        { 1, -2 },
        { -1, 2 },
        { -1, -2 },
      } };

      // 8 compass directions in clockwise order for heading-aware mountain
      // walker search (Hague & Gilks directional persistence).
      constexpr std::array<std::array<int, 2>, 8> k_dirs8 { {
        { 1, 0 },
        { 1, 1 },
        { 0, 1 },
        { -1, 1 },
        { -1, 0 },
        { -1, -1 },
        { 0, -1 },
        { 1, -1 },
      } };

      struct MacroLattice {
        enum Water : std::uint8_t { Dry = 0, Shallow = 1, Deep = 2, Sea = 3 };

        int width = 0;
        int height = 0;
        meters_t sx {};
        meters_t sz {};
        plan_extent_t period {};

        std::vector<SurfaceElevation> elevation;
        std::vector<std::uint8_t> water;
        std::vector<scale_factor_t> river;
        std::vector<square_meters_t> catchment;
        std::vector<slope_t> steepness;
        // Plan/profile convexity (positive = spur/ridge, negative = couloir).
        std::vector<meters_t> convexity;
        // Unit downhill flow direction (for Half-Rule & Water's Veto).
        std::vector<plan_direction_t> downhill;
        std::vector<ForestCover> forest;
        std::vector<MireCover> mire;
        std::vector<SoilWetness> wetness;
        // Watershed basin ID (from steepest descent on macro lattice).
        std::vector<std::int32_t> watershed;
        // Positive-control-point cost multiplier (0.72..1.0): routes gently
        // bend toward meadows, waterfalls, beaches, and passes.
        std::vector<scale_factor_t> convivial_mult;

        std::size_t size () const {
          return elevation.size ();
        }

        std::size_t node (int x, int y) const {
          return static_cast<std::size_t> (wrap_index (y, height)) *
                   static_cast<std::size_t> (width) +
                 static_cast<std::size_t> (wrap_index (x, width));
        }

        int x_of_node (std::size_t n) const {
          return static_cast<int> (n % static_cast<std::size_t> (width));
        }

        int y_of_node (std::size_t n) const {
          return static_cast<int> (n / static_cast<std::size_t> (width));
        }

        int delta (int from, int to, int per) const {
          int d = to - from;
          if (d > per / 2)
            d -= per;
          if (d < -per / 2)
            d += per;
          return d;
        }

        plan_position_t at (std::size_t n) const {
          return plan_position (x_of_node (n) * sx, y_of_node (n) * sz);
        }

        std::size_t nearest_node (plan_position_t p) const {
          const int x =
            static_cast<int> (std::lround (static_cast<float> (x_of (p) / sx)));
          const int y =
            static_cast<int> (std::lround (static_cast<float> (z_of (p) / sz)));
          return node (x, y);
        }

        meters_t distance (std::size_t a, std::size_t b) const {
          return hypot (plan_displacement (
            delta (x_of_node (a), x_of_node (b), width) * sx,
            delta (y_of_node (a), y_of_node (b), height) * sz));
        }

        bool dry (std::size_t n) const {
          return water[n] == Dry && river[n] == 0.0f * scale_factor[one];
        }
      };

      scale_factor_t world_scale (plan_extent_t period) {
        const square_meters_t area = x_of (period) * z_of (period);
        const scale_factor_t ratio =
          static_cast<float> (area / (100.0f * sq_km)) * scale_factor[one];
        return (ratio > 1.0f * scale_factor[one]
                  ? std::sqrt (ratio.numerical_value_in (one))
                  : 1.0f) *
               scale_factor[one];
      }

      scale_factor_t spacing_scale (scale_factor_t scale) {
        return std::sqrt (scale.numerical_value_in (one)) * scale_factor[one];
      }

      MacroLattice build_macro_lattice (const SourceGround& src,
                                        square_meters_t river_area,
                                        SurfaceElevation sea_level,
                                        int max_side) {
        constexpr meters_t target_spacing = 24.0f * u::m;
        MacroLattice lat;
        lat.width =
          std::clamp (static_cast<int> (std::round (static_cast<float> (
                        x_of (src.period) / target_spacing))),
                      std::min (16, src.w),
                      std::min (src.w, std::max (32, max_side)));
        lat.height =
          std::clamp (static_cast<int> (std::round (static_cast<float> (
                        z_of (src.period) / target_spacing))),
                      std::min (16, src.h),
                      std::min (src.h, std::max (32, max_side)));
        lat.sx = x_of (src.period) / static_cast<float> (lat.width);
        lat.sz = z_of (src.period) / static_cast<float> (lat.height);
        lat.period = src.period;

        const std::size_t count =
          static_cast<std::size_t> (lat.width) * lat.height;
        lat.elevation.resize (count);
        lat.water.resize (count);
        lat.river.assign (count, 0.0f * scale_factor[one]);
        lat.catchment.resize (count);
        lat.steepness.resize (count);
        lat.convexity.assign (count, 0.0f * u::m);
        lat.downhill.assign (count, k_zero_dir);
        lat.forest.assign (count, 0.0f * map::forest_cover[one]);
        lat.mire.assign (count, 0.0f * map::sphagnum_abundance[one]);
        lat.wetness.assign (count, 0.0f * soil_wetness[one]);
        lat.watershed.assign (count, -1);
        lat.convivial_mult.assign (count, 1.0f * scale_factor[one]);

        // Sample source terrain and aggregate water & catchment across
        // footprint.
        parallel_for (
          static_cast<std::size_t> (lat.height),
          16,
          [&] (std::size_t y0, std::size_t y1) {
            for (std::size_t uy = y0; uy < y1; ++uy) {
              const int y = static_cast<int> (uy);
              const int cy0 = y * src.h / lat.height;
              const int cy1 = std::max (cy0 + 1, (y + 1) * src.h / lat.height);
              const std::size_t row = uy * static_cast<std::size_t> (lat.width);
              for (int x = 0; x < lat.width; ++x) {
                const std::size_t n = row + static_cast<std::size_t> (x);
                const int cx0 = x * src.w / lat.width;
                const int cx1 = std::max (cx0 + 1, (x + 1) * src.w / lat.width);
                const std::size_t center =
                  static_cast<std::size_t> ((cy0 + cy1) / 2) * src.w +
                  static_cast<std::size_t> ((cx0 + cx1) / 2);
                lat.elevation[n] = src.heights[center];

                MacroLattice::Water wkind = MacroLattice::Dry;
                square_meters_t max_catch = 0.0f * u::m * u::m;
                for (int cy = cy0; cy < cy1; ++cy) {
                  const std::size_t srow =
                    static_cast<std::size_t> (cy) * src.w;
                  for (int cx = cx0; cx < cx1; ++cx) {
                    const std::size_t sc = srow + static_cast<std::size_t> (cx);
                    max_catch = std::max (
                      max_catch, src.drainage.contributing_area_at (sc));
                    const StandingWaterDepth d = src.flood.water_depths ()[sc];
                    if (d <= 1e-3f * u::m)
                      continue;
                    const MacroLattice::Water k =
                      src.flood.water_levels ()[sc] < sea_level + 0.35f * u::m
                        ? MacroLattice::Sea
                      : d > 0.5f * u::m ? MacroLattice::Deep
                                        : MacroLattice::Shallow;
                    if (k > wkind)
                      wkind = k;
                  }
                }
                lat.water[n] = wkind;
                lat.catchment[n] = max_catch;
                auto read_cov = [center]<typename T> (std::span<const T> sp) {
                  return center < sp.size () ? std::clamp (sp[center],
                                                           0.0f * T::reference,
                                                           1.0f * T::reference)
                                             : 0.0f * T::reference;
                };
                lat.forest[n] = read_cov (src.cover.forest_cover);
                lat.mire[n] = read_cov (src.cover.mire);
                lat.wetness[n] = read_cov (src.cover.wetness);
              }
            }
          });

        // Mark and 1-cell dilate rivers so no step leaps a river unpriced.
        std::vector<scale_factor_t> marked (count, 0.0f * scale_factor[one]);
        for (std::size_t n = 0; n < count; ++n) {
          if (lat.water[n] == MacroLattice::Dry &&
              lat.catchment[n] >= river_area) {
            marked[n] = (1.0f + 0.5f * cr::log2 (static_cast<float> (
                                         lat.catchment[n] / river_area))) *
                        scale_factor[one];
          }
        }
        parallel_for (
          static_cast<std::size_t> (lat.height),
          16,
          [&] (std::size_t y0, std::size_t y1) {
            for (std::size_t uy = y0; uy < y1; ++uy) {
              const int y = static_cast<int> (uy);
              const std::size_t row = uy * static_cast<std::size_t> (lat.width);
              for (int x = 0; x < lat.width; ++x) {
                scale_factor_t best = 0.0f * scale_factor[one];
                for (int dy = -1; dy <= 1; ++dy)
                  for (int dx = -1; dx <= 1; ++dx)
                    best = std::max (best, marked[lat.node (x + dx, y + dy)]);
                lat.river[row + static_cast<std::size_t> (x)] = best;
              }
            }
          });

        // Compute steepness, convexity (spurs vs couloirs), and downhill unit
        // vector.
        const meters_t diag = hypot (plan_displacement (lat.sx, lat.sz));
        parallel_for (
          static_cast<std::size_t> (lat.height),
          16,
          [&] (std::size_t y0, std::size_t y1) {
            for (std::size_t uy = y0; uy < y1; ++uy) {
              const int y = static_cast<int> (uy);
              const std::size_t row = uy * static_cast<std::size_t> (lat.width);
              for (int x = 0; x < lat.width; ++x) {
                const std::size_t n = row + static_cast<std::size_t> (x);
                const SurfaceElevation h0 = lat.elevation[n];
                slope_t steepest = 0.0f * terrain_slope[one];
                grade_t best_drop = 0.0f * grade[one];
                plan_direction_t down = k_zero_dir;
                for (int dy = -1; dy <= 1; ++dy)
                  for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0)
                      continue;
                    const std::size_t o = lat.node (x + dx, y + dy);
                    const meters_t run =
                      dx == 0 ? lat.sz : (dy == 0 ? lat.sx : diag);
                    if (lat.water[o] == MacroLattice::Dry) {
                      steepest =
                        std::max (steepest,
                                  quantity_cast<terrain_slope> (
                                    rise_m (h0, lat.elevation[o]) / run));
                    }
                    const grade_t drop = quantity_cast<grade> (
                      above_m (h0, lat.elevation[o]) / run);
                    if (drop > best_drop) {
                      best_drop = drop;
                      const auto len = cr::hypot (static_cast<float> (dx),
                                                  static_cast<float> (dy));
                      down = plan_unit_direction (Vec2 (dx / len, dy / len));
                    }
                  }
                lat.steepness[n] = steepest;
                lat.downhill[n] = down;

                const SurfaceElevation avg4 = surface_elevation_point (
                  0.25f *
                  (surface_elevation_value (
                     lat.elevation[lat.node (x + 1, y)]) +
                   surface_elevation_value (
                     lat.elevation[lat.node (x - 1, y)]) +
                   surface_elevation_value (
                     lat.elevation[lat.node (x, y + 1)]) +
                   surface_elevation_value (
                     lat.elevation[lat.node (x, y - 1)])) *
                  u::m);
                lat.convexity[n] = above_m (h0, avg4);
              }
            }
          });

        // Compute watershed basin IDs by steepest descent into sea/lakes/sinks.
        std::vector<std::int32_t> receiver (count, -1);
        for (int y = 0; y < lat.height; ++y) {
          for (int x = 0; x < lat.width; ++x) {
            const std::size_t n = lat.node (x, y);
            if (lat.water[n] != MacroLattice::Dry)
              continue;
            const SurfaceElevation h0 = lat.elevation[n];
            grade_t best_slope = 0.0f * grade[one];
            std::int32_t rec = -1;
            for (int dy = -1; dy <= 1; ++dy)
              for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0)
                  continue;
                const std::size_t o = lat.node (x + dx, y + dy);
                const meters_t run =
                  dx == 0 ? lat.sz : (dy == 0 ? lat.sx : diag);
                const grade_t drop =
                  quantity_cast<grade> (above_m (h0, lat.elevation[o]) / run);
                if (drop > best_slope) {
                  best_slope = drop;
                  rec = static_cast<std::int32_t> (o);
                }
              }
            receiver[n] = rec;
          }
        }
        // Label each dry node by its terminal sink/outlet basin (grouped onto
        // a coarse 8x8 block ID at the outlet so coastal mouths form coherent
        // watershed regions).
        std::vector<std::int32_t> trail_stack;
        for (std::size_t n = 0; n < count; ++n) {
          if (lat.water[n] != MacroLattice::Dry || lat.watershed[n] >= 0)
            continue;
          trail_stack.clear ();
          std::size_t cur = n;
          std::int32_t label = -1;
          while (true) {
            if (lat.watershed[cur] >= 0) {
              label = lat.watershed[cur];
              break;
            }
            trail_stack.push_back (static_cast<std::int32_t> (cur));
            const std::int32_t next = receiver[cur];
            if (next < 0 || lat.water[static_cast<std::size_t> (next)] !=
                              MacroLattice::Dry) {
              const int bx = lat.x_of_node (cur) / 16;
              const int by = lat.y_of_node (cur) / 16;
              label = by * ((lat.width + 15) / 16) + bx;
              break;
            }
            cur = static_cast<std::size_t> (next);
            if (trail_stack.size () > 8192) {
              label = static_cast<std::int32_t> (cur);
              break;
            }
          }
          for (const std::int32_t idx : trail_stack)
            lat.watershed[static_cast<std::size_t> (idx)] = label;
        }

        return lat;
      }

      // Viewshed regard + best vista ray direction (used for Sanctuaries,
      // Summits, and oriented ViewBenches).
      struct VistaReading {
        scale_factor_t regard = 0.0f * scale_factor[one];
        plan_direction_t best_dir = k_east_dir;
        bool has_vista = false;
      };

      struct VistaTable {
        static constexpr int rays = 36;
        struct Sample {
          int dx = 0;
          int dy = 0;
          meters_t d = 0.0f * u::m;
          meters_t weight = 0.0f * u::m;
        };
        std::array<plan_direction_t, rays> dirs;
        std::array<std::vector<Sample>, rays> samples;

        explicit VistaTable (const MacroLattice& lat, meters_t reach) {
          const meters_t step = std::max (lat.sx, 45.0f * u::m);
          for (int r = 0; r < rays; ++r) {
            const radians_t ang = (2.0f * std::numbers::pi_v<float> *
                                   static_cast<float> (r) / rays) *
                                  si::radian;
            const auto ux = cr::cos (ang.numerical_value_in (si::radian));
            const auto uy = cr::sin (ang.numerical_value_in (si::radian));
            dirs[r] = plan_unit_direction (Vec2 (ux, uy));
            for (meters_t d = step * 1.5f; d < reach; d += step) {
              const int dx = static_cast<int> (
                std::lround (ux * static_cast<float> (d / lat.sx)));
              const int dy = static_cast<int> (
                std::lround (uy * static_cast<float> (d / lat.sz)));
              const meters_t w = d * (1.0f - static_cast<float> (d / reach));
              samples[r].push_back ({ dx, dy, d, w });
            }
          }
        }
      };

      VistaReading evaluate_vista (const MacroLattice& lat,
                                   const VistaTable& table,
                                   std::size_t site,
                                   bool reward_water = true) {
        const int sx = lat.x_of_node (site);
        const int sy = lat.y_of_node (site);
        const SurfaceElevation eye = lat.elevation[site] + 2.5f * u::m;
        const SurfaceElevation low_ground = eye - 18.0f * u::m;
        meters_t total = 0.0f * u::m;
        std::array<meters_t, VistaTable::rays> ray_scores {};
        for (int r = 0; r < VistaTable::rays; ++r) {
          grade_t horizon = -inf_f * grade[one];
          meters_t rscore = 0.0f * u::m;
          for (const VistaTable::Sample& s : table.samples[r]) {
            const std::size_t n = lat.node (sx + s.dx, sy + s.dy);
            const SurfaceElevation g = lat.elevation[n];
            const meters_t dist = std::max (s.d, 1.0f * u::m);
            const grade_t ang_target =
              quantity_cast<grade> (above_m (g + 1.5f * u::m, eye) / dist);
            const grade_t ang_block =
              quantity_cast<grade> (above_m (g, eye) / dist);
            if (ang_target >= horizon) {
              if (lat.water[n] != MacroLattice::Dry && reward_water) {
                rscore += s.weight * 1.35f;
              } else if (lat.water[n] == MacroLattice::Dry && g < low_ground) {
                const scale_factor_t gentle =
                  (lat.steepness[n] < 0.12f * terrain_slope[one] ? 1.0f
                                                                 : 0.45f) *
                  scale_factor[one];
                rscore += s.weight * gentle.numerical_value_in (one);
              }
            }
            horizon = std::max (horizon, ang_block);
          }
          ray_scores[r] = rscore;
          total += rscore;
        }
        // Smooth ray scores with a 3-ray window to find the strongest panoramic
        // sector for orienting benches and overlooks.
        int best_ray = 0;
        meters_t best_sector = -1.0f * u::m;
        for (int r = 0; r < VistaTable::rays; ++r) {
          const meters_t sec =
            ray_scores[(r + VistaTable::rays - 1) % VistaTable::rays] * 0.5f +
            ray_scores[r] + ray_scores[(r + 1) % VistaTable::rays] * 0.5f;
          if (sec > best_sector) {
            best_sector = sec;
            best_ray = r;
          }
        }
        VistaReading out;
        out.regard =
          static_cast<float> (total / (1.0e6f * u::m)) * scale_factor[one];
        out.best_dir = table.dirs[best_ray];
        out.has_vista = best_sector > 0.0f * u::m;
        return out;
      }

      bool line_of_sight (const MacroLattice& lat,
                          std::size_t a,
                          meters_t eye_a,
                          std::size_t b,
                          meters_t eye_b) {
        const int dx_i =
          lat.delta (lat.x_of_node (a), lat.x_of_node (b), lat.width);
        const int dy_i =
          lat.delta (lat.y_of_node (a), lat.y_of_node (b), lat.height);
        const int steps =
          std::max (1, std::max (std::abs (dx_i), std::abs (dy_i)));
        const SurfaceElevation ha = lat.elevation[a] + eye_a;
        const SurfaceElevation hb = lat.elevation[b] + eye_b;
        for (int i = 1; i < steps; ++i) {
          const blend_weight_t t =
            (static_cast<float> (i) / static_cast<float> (steps)) *
            blend_weight[one];
          const auto tv = t.numerical_value_in (one);
          const std::size_t n = lat.node (
            lat.x_of_node (a) + static_cast<int> (std::lround (dx_i * tv)),
            lat.y_of_node (a) + static_cast<int> (std::lround (dy_i * tv)));
          if (lat.elevation[n] > lerp_elev (ha, hb, t) + 0.6f * u::m)
            return false;
        }
        return true;
      }

      // Stamp a smooth positive-control-point cost discount around convivial
      // centers so macro roads and trails naturally bend toward meadows,
      // beaches, waterfalls, and passes.
      void stamp_convivial_pull (MacroLattice& lat,
                                 const std::vector<RoutePlace>& places,
                                 proportion_t pull_strength,
                                 meters_t base_radius) {
        if (pull_strength <= 1e-4f * proportion[one])
          return;
        for (const RoutePlace& p : places) {
          if (p.kind == PlaceKind::Sanctuary || p.kind == PlaceKind::Summit)
            continue;
          const meters_t radius =
            p.kind == PlaceKind::Pass ? base_radius * 1.35f : base_radius;
          const int rx =
            static_cast<int> (std::ceil (static_cast<float> (radius / lat.sx)));
          const int ry =
            static_cast<int> (std::ceil (static_cast<float> (radius / lat.sz)));
          const std::size_t cn = lat.nearest_node (p.at);
          const int cx = lat.x_of_node (cn);
          const int cy = lat.y_of_node (cn);
          const proportion_t amp =
            std::clamp (
              pull_strength.numerical_value_in (one) *
                (0.22f + 0.08f * p.attraction.numerical_value_in (one)),
              0.0f,
              0.32f) *
            proportion[one];
          for (int dy = -ry; dy <= ry; ++dy) {
            for (int dx = -rx; dx <= rx; ++dx) {
              const meters_t d =
                hypot (plan_displacement (dx * lat.sx, dy * lat.sz));
              if (d >= radius)
                continue;
              const auto u = 1.0f - static_cast<float> (d / radius);
              const blend_weight_t smooth =
                (u * u * (3.0f - 2.0f * u)) * blend_weight[one];
              const scale_factor_t mult =
                (1.0f - amp.numerical_value_in (one) *
                          smooth.numerical_value_in (one)) *
                scale_factor[one];
              const std::size_t n = lat.node (cx + dx, cy + dy);
              lat.convivial_mult[n] = std::min (lat.convivial_mult[n], mult);
            }
          }
        }
      }

      // 4-ary min-heap for fast A* and Dijkstra.
      template <typename Key>
      struct QuadHeap {
        std::vector<Key> data;
        bool empty () const {
          return data.empty ();
        }
        void clear () {
          data.clear ();
        }
        void push (Key item) {
          std::size_t i = data.size ();
          data.push_back (item);
          while (i > 0) {
            const std::size_t p = (i - 1) >> 2;
            if (!(item < data[p]))
              break;
            data[i] = data[p];
            i = p;
          }
          data[i] = item;
        }
        Key pop () {
          const Key top = data[0];
          const Key last = data.back ();
          data.pop_back ();
          const std::size_t n = data.size ();
          if (n > 0) {
            std::size_t i = 0;
            for (;;) {
              const std::size_t f = (i << 2) + 1;
              if (f >= n)
                break;
              std::size_t best = f;
              const std::size_t e = std::min (f + 4, n);
              for (std::size_t c = f + 1; c < e; ++c)
                if (data[c] < data[best])
                  best = c;
              if (!(data[best] < last))
                break;
              data[i] = data[best];
              i = best;
            }
            data[i] = last;
          }
          return top;
        }
      };

      // Road step cost on the macro lattice (Galin et al. + convivial pull).
      meters_t road_step_cost (const MacroLattice& lat,
                               std::size_t a,
                               std::size_t b,
                               meters_t run,
                               bool allow_steep = false) {
        if (lat.water[a] >= MacroLattice::Deep ||
            lat.water[b] >= MacroLattice::Deep)
          return k_unreachable;
        if (lat.mire[b] > impassable_mire)
          return k_unreachable;
        const grade_t g =
          quantity_cast<grade> (rise_m (lat.elevation[a], lat.elevation[b]) /
                                std::max (run, 1e-3f * u::m));
        const grade_t max_g = (allow_steep ? 0.22f : 0.16f) * grade[one];
        if (g > max_g)
          return k_unreachable;
        const auto steep = static_cast<float> (g / (0.055f * grade[one]));
        meters_t cost = run * (1.0f + steep * steep);
        if (lat.water[b] == MacroLattice::Shallow)
          cost *= 45.0f;
        cost += run * 11.0f * lat.river[b].numerical_value_in (one);
        cost += run * (1.3f * lat.forest[b].numerical_value_in (one) +
                       5.5f * lat.mire[b].numerical_value_in (one) +
                       0.9f * lat.wetness[b].numerical_value_in (one));
        cost *= lat.convivial_mult[b].numerical_value_in (one);
        return cost;
      }

      struct AStarScratch {
        std::vector<meters_t> g;
        std::vector<std::uint32_t> parent;
        std::vector<std::uint32_t> touched;
        struct Entry {
          meters_t f;
          meters_t g;
          std::uint32_t node;
          bool operator< (const Entry& o) const {
            if (f != o.f)
              return f < o.f;
            if (g != o.g)
              return g < o.g;
            return node < o.node;
          }
        };
        QuadHeap<Entry> open;

        explicit AStarScratch (std::size_t n)
            : g (n, k_unreachable), parent (n, 0) {
          open.data.reserve (std::min<std::size_t> (n, 32768));
        }

        void reset () {
          for (const std::uint32_t idx : touched)
            g[idx] = k_unreachable;
          touched.clear ();
          open.clear ();
        }
      };

      // Bounded torus A* between two macro lattice nodes for vehicle corridors.
      std::vector<std::size_t> route_macro_corridor (AStarScratch& scratch,
                                                     const MacroLattice& lat,
                                                     std::size_t start,
                                                     std::size_t goal,
                                                     meters_t max_cost_budget) {
        scratch.reset ();
        const int w = lat.width;
        const int h = lat.height;
        const int gx = lat.x_of_node (goal);
        const int gy = lat.y_of_node (goal);

        std::array<meters_t, 16> runs {};
        for (std::size_t k = 0; k < 16; ++k)
          runs[k] = hypot (plan_displacement (k_steps16[k][0] * lat.sx,
                                              k_steps16[k][1] * lat.sz));

        auto heur = [&] (int x, int y) -> meters_t {
          return 0.68f *
                 hypot (plan_displacement (lat.delta (x, gx, w) * lat.sx,
                                           lat.delta (y, gy, h) * lat.sz));
        };

        scratch.g[start] = 0.0f * u::m;
        scratch.parent[start] = static_cast<std::uint32_t> (start);
        scratch.touched.push_back (static_cast<std::uint32_t> (start));
        scratch.open.push (
          { heur (lat.x_of_node (start), lat.y_of_node (start)),
            0.0f * u::m,
            static_cast<std::uint32_t> (start) });

        while (!scratch.open.empty ()) {
          const auto [f, cur_g, u] = scratch.open.pop ();
          if (cur_g > scratch.g[u])
            continue;
          if (f > max_cost_budget)
            break;
          if (u == goal) {
            std::vector<std::size_t> path;
            std::size_t c = goal;
            path.push_back (c);
            while (scratch.parent[c] != c) {
              c = scratch.parent[c];
              path.push_back (c);
            }
            std::ranges::reverse (path);
            return path;
          }
          const int ux = static_cast<int> (u % static_cast<std::size_t> (w));
          const int uy = static_cast<int> (u / static_cast<std::size_t> (w));
          for (std::size_t k = 0; k < 16; ++k) {
            const int dx = k_steps16[k][0];
            const int dy = k_steps16[k][1];
            const std::size_t v = lat.node (ux + dx, uy + dy);
            const meters_t step = road_step_cost (lat, u, v, runs[k]);
            if (!(step < k_unreachable))
              continue;
            // Knight moves must not jump across water/mire corners.
            if (std::abs (dx) == 2 || std::abs (dy) == 2) {
              const int mx = std::abs (dx) == 2 ? dx / 2 : 0;
              const int my = std::abs (dy) == 2 ? dy / 2 : 0;
              const std::size_t m1 = lat.node (ux + mx, uy + my);
              const std::size_t m2 =
                lat.node (ux + (mx ? mx : dx), uy + (my ? my : dy));
              if (lat.water[m1] >= MacroLattice::Deep ||
                  lat.water[m2] >= MacroLattice::Deep ||
                  lat.mire[m1] > impassable_mire ||
                  lat.mire[m2] > impassable_mire)
                continue;
            }
            const meters_t ng = cur_g + step;
            if (ng < scratch.g[v]) {
              if (!(scratch.g[v] < k_unreachable))
                scratch.touched.push_back (static_cast<std::uint32_t> (v));
              scratch.g[v] = ng;
              scratch.parent[v] = u;
              const int vx =
                static_cast<int> (v % static_cast<std::size_t> (w));
              const int vy =
                static_cast<int> (v / static_cast<std::size_t> (w));
              scratch.open.push (
                { ng + heur (vx, vy), ng, static_cast<std::uint32_t> (v) });
            }
          }
        }
        return {};
      }

      // Continental periodic loop around axis (0 = X, 1 = Z) through `source`.
      std::pair<std::vector<std::size_t>, meters_t> route_continental_loop (
        const MacroLattice& lat, std::size_t source, int axis) {
        const std::size_t N = lat.size ();
        const int w = lat.width;
        const int h = lat.height;
        const int per = axis == 0 ? w : h;
        const int sx_i = lat.x_of_node (source);
        const int sy_i = lat.y_of_node (source);
        std::array<meters_t, 16> runs {};
        for (std::size_t k = 0; k < 16; ++k)
          runs[k] = hypot (plan_displacement (k_steps16[k][0] * lat.sx,
                                              k_steps16[k][1] * lat.sz));

        auto heur = [&] (int x, int y, std::size_t lap) -> meters_t {
          const meters_t dx_t = std::abs (lat.delta (x, sx_i, w)) * lat.sx;
          const meters_t dy_t = std::abs (lat.delta (y, sy_i, h)) * lat.sz;
          if (lap == 1)
            return 0.68f * hypot (plan_displacement (dx_t, dy_t));
          if (axis == 0) {
            const meters_t dx_need =
              std::min (x + (w - sx_i), (w - x) + sx_i) * lat.sx;
            return 0.68f * hypot (plan_displacement (dx_need, dy_t));
          }
          const meters_t dy_need =
            std::min (y + (h - sy_i), (h - y) + sy_i) * lat.sz;
          return 0.68f * hypot (plan_displacement (dx_t, dy_need));
        };

        std::vector<meters_t> g (2 * N, k_unreachable);
        std::vector<std::uint32_t> parent (2 * N, 0);
        struct Entry {
          meters_t f;
          meters_t g;
          std::uint32_t lifted;
          bool operator< (const Entry& o) const {
            if (f != o.f)
              return f < o.f;
            if (g != o.g)
              return g < o.g;
            return lifted < o.lifted;
          }
        };
        QuadHeap<Entry> open;
        open.data.reserve (std::min<std::size_t> (N, 65536));
        const std::size_t target = source + N;
        g[source] = 0.0f * u::m;
        parent[source] = static_cast<std::uint32_t> (source);
        open.push ({ heur (sx_i, sy_i, 0),
                     0.0f * u::m,
                     static_cast<std::uint32_t> (source) });

        while (!open.empty ()) {
          const auto [f, cur_g, lifted] = open.pop ();
          (void)f;
          if (cur_g > g[lifted])
            continue;
          if (lifted == target)
            break;
          const std::size_t lap = lifted >= N ? 1 : 0;
          const std::size_t u = lap ? lifted - N : lifted;
          const int ux = static_cast<int> (u % static_cast<std::size_t> (w));
          const int uy = static_cast<int> (u / static_cast<std::size_t> (w));
          for (std::size_t k = 0; k < 16; ++k) {
            const int dx = k_steps16[k][0];
            const int dy = k_steps16[k][1];
            const std::size_t v = lat.node (ux + dx, uy + dy);
            const meters_t step = road_step_cost (lat, u, v, runs[k]);
            if (!(step < k_unreachable))
              continue;
            const int along = axis == 0 ? ux + dx : uy + dy;
            const std::size_t nlap =
              (along < 0 || along >= per) ? 1 - lap : lap;
            const std::size_t next = v + nlap * N;
            const meters_t ng = cur_g + step;
            if (ng < g[next]) {
              g[next] = ng;
              parent[next] = lifted;
              const int vx =
                static_cast<int> (v % static_cast<std::size_t> (w));
              const int vy =
                static_cast<int> (v / static_cast<std::size_t> (w));
              open.push ({ ng + heur (vx, vy, nlap),
                           ng,
                           static_cast<std::uint32_t> (next) });
            }
          }
        }
        if (!(g[target] < k_unreachable))
          return { {}, k_unreachable };
        std::vector<std::size_t> path;
        for (std::size_t cur = target;; cur = parent[cur]) {
          path.push_back (cur >= N ? cur - N : cur);
          if (cur == source)
            break;
        }
        std::ranges::reverse (path);
        return { std::move (path), g[target] };
      }

      // Mountain Active-Walker A* (Hague & Gilks directional persistence +
      // California State Parks Half-Rule & Water's Veto + spur switchbacking +
      // stigmergic tread reuse). Operates on any 2D grid (macro or fine
      // regional tile).
      struct TrailGrid {
        int width = 0;
        int height = 0;
        bool periodic = true;
        plan_position_t origin {};
        meters_t sx {};
        meters_t sz {};
        std::vector<SurfaceElevation> elevation;
        std::vector<std::uint8_t> water;
        std::vector<scale_factor_t> river;
        std::vector<square_meters_t> catchment;
        std::vector<slope_t> sideslope;
        std::vector<meters_t> convexity;
        std::vector<plan_direction_t> downhill;
        std::vector<ForestCover> forest;
        std::vector<MireCover> mire;
        std::vector<scale_factor_t> convivial_mult;
        // Stigmergic tread wear: 0 = fresh ground, 1 = faint path, 2 = trail,
        // 3 = road/track.
        std::vector<std::uint8_t> wear;
        // Optional soft avoidance (for loop return legs).
        std::vector<scale_factor_t> avoid;

        std::size_t size () const {
          return elevation.size ();
        }

        bool valid (int x, int y) const {
          return periodic || (x >= 0 && x < width && y >= 0 && y < height);
        }

        std::size_t node (int x, int y) const {
          if (periodic) {
            x = wrap_index (x, width);
            y = wrap_index (y, height);
          }
          return static_cast<std::size_t> (y) *
                   static_cast<std::size_t> (width) +
                 static_cast<std::size_t> (x);
        }

        int x_of (std::size_t n) const {
          return static_cast<int> (n % static_cast<std::size_t> (width));
        }

        int y_of (std::size_t n) const {
          return static_cast<int> (n / static_cast<std::size_t> (width));
        }

        int delta (int a, int b, int per) const {
          int d = b - a;
          if (periodic) {
            if (d > per / 2)
              d -= per;
            if (d < -per / 2)
              d += per;
          }
          return d;
        }

        plan_position_t pos (std::size_t n) const {
          return origin + plan_displacement (x_of (n) * sx, y_of (n) * sz);
        }
      };

      struct MountainWalkerParams {
        grade_t designed_grade = 0.10f * grade[one];
        grade_t max_grade = 0.24f * grade[one];
        // Hague & Gilks directional persistence weight (higher = longer clean
        // switchback legs before reversing direction).
        proportion_t persistence = 0.45f * proportion[one];
        // California State Parks Half-Rule & Water's Veto penalty strength.
        scale_factor_t half_rule_weight = 2.6f * scale_factor[one];
        proportion_t trail_reuse = 0.36f * proportion[one];
        proportion_t road_reuse = 0.55f * proportion[one];
        bool allow_steep_shortcut = false;
      };

      // Heading-aware 8-direction mountain walker A*. State = node * 9 +
      // heading (heading 8 = start / unoriented).
      std::pair<std::vector<std::size_t>, meters_t>
      route_mountain_trail (const TrailGrid& grid,
                            std::size_t start,
                            std::size_t goal,
                            const MountainWalkerParams& params,
                            meters_t max_cost_budget) {
        const std::size_t N = grid.size ();
        constexpr std::size_t H = 9;
        const int w = grid.width;
        const int h = grid.height;
        const int gx = grid.x_of (goal);
        const int gy = grid.y_of (goal);

        std::array<meters_t, 8> dir_run {};
        std::array<plan_direction_t, 8> dir_unit {};
        for (int d = 0; d < 8; ++d) {
          const plan_displacement_t step_d = plan_displacement (
            k_dirs8[d][0] * grid.sx, k_dirs8[d][1] * grid.sz);
          dir_run[d] = hypot (step_d);
          dir_unit[d] = plan_unit_direction (plan_value (step_d) /
                                             meters_value (dir_run[d]));
        }

        // Heuristic scaled by minimum possible multiplier (reuse * convivial).
        const scale_factor_t min_mult =
          (std::min (params.trail_reuse.numerical_value_in (one), 0.5f) *
           0.68f) *
          scale_factor[one];
        auto heur = [&] (int x, int y) -> meters_t {
          return min_mult.numerical_value_in (one) *
                 hypot (plan_displacement (grid.delta (x, gx, w) * grid.sx,
                                           grid.delta (y, gy, h) * grid.sz));
        };

        std::vector<meters_t> best_g (N * H, k_unreachable);
        std::vector<std::uint32_t> parent (N * H, 0);
        struct Entry {
          meters_t f;
          meters_t g;
          std::uint32_t state;
          bool operator< (const Entry& o) const {
            if (f != o.f)
              return f < o.f;
            if (g != o.g)
              return g < o.g;
            return state < o.state;
          }
        };
        QuadHeap<Entry> open;
        open.data.reserve (std::min<std::size_t> (N * 2, 32768));

        const std::uint32_t s0 = static_cast<std::uint32_t> (start * H + 8);
        best_g[s0] = 0.0f * u::m;
        parent[s0] = s0;
        open.push (
          { heur (grid.x_of (start), grid.y_of (start)), 0.0f * u::m, s0 });

        std::uint32_t reached_state =
          std::numeric_limits<std::uint32_t>::max ();
        meters_t reached_cost = k_unreachable;

        while (!open.empty ()) {
          const auto [f, cur_g, st] = open.pop ();
          if (cur_g > best_g[st])
            continue;
          if (f > max_cost_budget)
            break;
          const std::size_t u = st / H;
          const int prev_dir = static_cast<int> (st % H);
          if (u == goal) {
            reached_state = st;
            reached_cost = cur_g;
            break;
          }
          const int ux = grid.x_of (u);
          const int uy = grid.y_of (u);
          const SurfaceElevation hu = grid.elevation[u];
          const meters_t conv_u = grid.convexity[u];

          for (int d = 0; d < 8; ++d) {
            const int nx = ux + k_dirs8[d][0];
            const int ny = uy + k_dirs8[d][1];
            if (!grid.valid (nx, ny))
              continue;
            const std::size_t v = grid.node (nx, ny);
            if (grid.water[v] != MacroLattice::Dry)
              continue;
            const meters_t run = dir_run[d];
            const grade_t grade_v =
              quantity_cast<grade> (rise_m (hu, grid.elevation[v]) / run);
            if (grade_v > params.max_grade)
              continue;

            // Base grade cost.
            const auto g_ratio =
              static_cast<float> (grade_v / params.designed_grade);
            scale_factor_t mult =
              (1.0f + 0.85f * g_ratio * g_ratio) * scale_factor[one];

            // California State Parks Half-Rule & Water's Veto:
            // penalize alignments running straight down steep fall lines,
            // especially where contributing area concentrates runoff.
            const slope_t ss = grid.sideslope[v];
            if (!params.allow_steep_shortcut &&
                ss > 0.10f * terrain_slope[one]) {
              const grade_t half_cap =
                (0.50f * ss.numerical_value_in (one)) * grade[one];
              if (grade_v > half_cap) {
                const auto excess =
                  (grade_v - half_cap).numerical_value_in (one) /
                  std::max (ss.numerical_value_in (one), 0.1f);
                const auto fall_align = std::fabs (
                  dot (dir_unit[d], grid.downhill[v]).numerical_value_in (one));
                const scale_factor_t catch_f =
                  (1.0f +
                   0.35f * cr::log2 (1.0f + static_cast<float> (
                                              grid.catchment[v] /
                                              (2500.0f * u::m * u::m)))) *
                  scale_factor[one];
                mult += (params.half_rule_weight.numerical_value_in (one) *
                         excess * excess * (0.4f + 0.6f * fall_align) *
                         catch_f.numerical_value_in (one)) *
                        scale_factor[one];
              }
            }

            // Terrain cover & rivers.
            mult += (1.6f * grid.river[v].numerical_value_in (one) +
                     0.35f * grid.forest[v].numerical_value_in (one) +
                     2.4f * grid.mire[v].numerical_value_in (one)) *
                    scale_factor[one];

            // Convivial positive-control-point pull.
            mult = (mult.numerical_value_in (one) *
                    grid.convivial_mult[v].numerical_value_in (one)) *
                   scale_factor[one];

            // Optional loop-separation avoidance.
            if (!grid.avoid.empty ())
              mult += grid.avoid[v];

            // Stigmergic tread reuse discount.
            const std::uint8_t wv = grid.wear[v];
            if (wv == 2 || wv == 1)
              mult = (mult.numerical_value_in (one) *
                      params.trail_reuse.numerical_value_in (one)) *
                     scale_factor[one];
            else if (wv >= 3)
              mult = (mult.numerical_value_in (one) *
                      params.road_reuse.numerical_value_in (one)) *
                     scale_factor[one];

            // Hague & Gilks directional persistence: turning costs extra,
            // making switchbacks form long, clean traverses. Turning on convex
            // spurs (conv_u > 0) is cheaper than turning inside wet gullies
            // (conv_u < 0), matching real trail-engineering switchback rules.
            meters_t turn_pen = 0.0f * u::m;
            if (prev_dir < 8 && prev_dir != d) {
              int diff = std::abs (d - prev_dir);
              if (diff > 4)
                diff = 8 - diff;
              // Disallow immediate 180-degree hairpins back to same cell.
              if (diff == 4)
                continue;
              const scale_factor_t spur_bonus =
                (conv_u > 0.15f * u::m    ? 0.65f
                 : conv_u < -0.15f * u::m ? 1.45f
                                          : 1.0f) *
                scale_factor[one];
              const proportion_t turn_mag =
                (static_cast<float> (diff) / 3.0f) * proportion[one];
              const auto tm = turn_mag.numerical_value_in (one);
              turn_pen =
                run * (params.persistence.numerical_value_in (one) * 1.85f *
                       tm * tm * spur_bonus.numerical_value_in (one));
            }

            const meters_t ng =
              cur_g + run * mult.numerical_value_in (one) + turn_pen;
            const std::uint32_t nst = static_cast<std::uint32_t> (v * H + d);
            if (ng < best_g[nst]) {
              best_g[nst] = ng;
              parent[nst] = st;
              const int vx = grid.x_of (v);
              const int vy = grid.y_of (v);
              open.push ({ ng + heur (vx, vy), ng, nst });
            }
          }
        }

        if (reached_state == std::numeric_limits<std::uint32_t>::max ())
          return { {}, k_unreachable };

        std::vector<std::size_t> path;
        for (std::uint32_t cur = reached_state;; cur = parent[cur]) {
          path.push_back (cur / H);
          if (cur == s0)
            break;
        }
        std::ranges::reverse (path);
        return { std::move (path), reached_cost };
      }

      // Unwrap a sequence of lattice nodes into continuous world coordinates,
      // followed by gentle passable Chaikin corner-cutting.
      std::vector<plan_position_t>
      unwrap_and_smooth (const MacroLattice& lat,
                         const std::vector<std::size_t>& nodes,
                         const SourceGround& src,
                         bool loop,
                         int smooth_rounds = 2) {
        std::vector<plan_position_t> pts;
        if (nodes.empty ())
          return pts;
        pts.reserve (nodes.size ());
        int x = lat.x_of_node (nodes.front ());
        int y = lat.y_of_node (nodes.front ());
        for (std::size_t i = 0; i < nodes.size (); ++i) {
          if (i > 0) {
            x += lat.delta (lat.x_of_node (nodes[i - 1]),
                            lat.x_of_node (nodes[i]),
                            lat.width);
            y += lat.delta (lat.y_of_node (nodes[i - 1]),
                            lat.y_of_node (nodes[i]),
                            lat.height);
          }
          pts.push_back (plan_position (x * lat.sx, y * lat.sz));
        }
        for (int r = 0; r < smooth_rounds && pts.size () > 2; ++r) {
          std::vector<plan_position_t> next;
          next.reserve (pts.size () * 2);
          if (loop) {
            const plan_displacement_t wrap = pts.back () - pts.front ();
            const std::size_t span = pts.size () - 1;
            for (std::size_t i = 0; i < span; ++i) {
              const plan_position_t a = pts[i];
              const plan_position_t b = pts[i + 1];
              const plan_position_t p1 = a + (b - a) * 0.25f;
              const plan_position_t p2 = a + (b - a) * 0.75f;
              next.push_back (src.water_depth_at (p1) <= 0.5f * u::m ? p1 : a);
              next.push_back (src.water_depth_at (p2) <= 0.5f * u::m ? p2 : b);
            }
            next.push_back (next.front () + wrap);
          } else {
            next.push_back (pts.front ());
            for (std::size_t i = 0; i + 1 < pts.size (); ++i) {
              const plan_position_t a = pts[i];
              const plan_position_t b = pts[i + 1];
              const plan_position_t p1 = a + (b - a) * 0.25f;
              const plan_position_t p2 = a + (b - a) * 0.75f;
              next.push_back (src.water_depth_at (p1) <= 0.5f * u::m ? p1 : a);
              next.push_back (src.water_depth_at (p2) <= 0.5f * u::m ? p2 : b);
            }
            next.push_back (pts.back ());
          }
          pts = std::move (next);
        }
        return pts;
      }

      std::vector<plan_position_t>
      smooth_local_polyline (const std::vector<plan_position_t>& raw,
                             const SourceGround& src,
                             int rounds = 1) {
        std::vector<plan_position_t> pts = raw;
        for (int r = 0; r < rounds && pts.size () > 2; ++r) {
          std::vector<plan_position_t> next;
          next.reserve (pts.size () * 2);
          next.push_back (pts.front ());
          for (std::size_t i = 0; i + 1 < pts.size (); ++i) {
            const plan_position_t a = pts[i];
            const plan_position_t b = pts[i + 1];
            const plan_position_t p1 = a + (b - a) * 0.25f;
            const plan_position_t p2 = a + (b - a) * 0.75f;
            next.push_back (src.water_depth_at (p1) <= 0.2f * u::m ? p1 : a);
            next.push_back (src.water_depth_at (p2) <= 0.2f * u::m ? p2 : b);
          }
          next.push_back (pts.back ());
          pts = std::move (next);
        }
        return pts;
      }

      // Measure length, grade statistics, half-rule compliance, and switchback
      // count for a finished way.
      void measure_way (RouteWay& way, const SourceGround& src) {
        way.heights.resize (way.points.size ());
        for (std::size_t i = 0; i < way.points.size (); ++i)
          way.heights[i] = src.elevation_at (way.points[i]);

        meters_t total_len = 0.0f * u::m;
        meters_t weighted_rise = 0.0f * u::m;
        grade_t max_g = 0.0f * grade[one];
        std::size_t sloped_segs = 0;
        std::size_t half_ok_segs = 0;
        std::uint32_t switchbacks = 0;

        // Track running tangent over ~35 m windows to detect true switchback
        // reversals rather than single-segment grid jitter.
        plan_direction_t prev_leg = k_zero_dir;
        bool have_prev_leg = false;
        meters_t since_turn = 0.0f * u::m;

        for (std::size_t i = 1; i < way.points.size (); ++i) {
          const plan_displacement_t d = way.points[i] - way.points[i - 1];
          const meters_t seg_len = hypot (d);
          if (seg_len < 1e-3f * u::m)
            continue;
          total_len += seg_len;
          since_turn += seg_len;
          const meters_t dh = rise_m (way.heights[i - 1], way.heights[i]);
          const grade_t g = quantity_cast<grade> (dh / seg_len);
          weighted_rise += dh;
          max_g = std::max (max_g, g);

          const plan_position_t mid = way.points[i - 1] + d * 0.5f;
          const slope_t ss = src.slope_at (mid);
          if (ss > 0.12f * terrain_slope[one]) {
            ++sloped_segs;
            if (g <= (0.55f * ss.numerical_value_in (one)) * grade[one])
              ++half_ok_segs;
          }

          if (since_turn >= 28.0f * u::m) {
            const plan_direction_t unit =
              plan_unit_direction (plan_value (d) / meters_value (seg_len));
            if (have_prev_leg && ss > 0.12f * terrain_slope[one]) {
              const auto dot_v = dot (prev_leg, unit).numerical_value_in (one);
              // Heading reversal > ~105 degrees on sloped hillside.
              if (dot_v < -0.25f) {
                ++switchbacks;
                since_turn = 0.0f * u::m;
              }
            }
            prev_leg = unit;
            have_prev_leg = true;
          }
        }

        way.length = total_len;
        way.mean_grade = total_len > 0.0f * u::m
                           ? quantity_cast<grade> (weighted_rise / total_len)
                           : 0.0f * grade[one];
        way.max_grade = max_g;
        way.half_rule_compliance =
          (sloped_segs > 0 ? static_cast<float> (half_ok_segs) /
                               static_cast<float> (sloped_segs)
                           : 1.0f) *
          proportion[one];
        way.switchbacks = switchbacks;
      }

      // Roll place historical ages (founded / abandoned) by kind.
      void roll_place_history (RoutePlace& p,
                               std::uint32_t idx,
                               std::uint32_t seed) {
        struct Hist {
          age_t f_lo;
          age_t f_hi;
          probability_t abandon_p;
          age_t a_lo;
          age_t a_hi;
        };
        Hist h {};
        switch (p.kind) {
        case PlaceKind::Harbor:
          h = { 300.0f * k_years,
                750.0f * k_years,
                0.15f * probability[one],
                20.0f * k_years,
                140.0f * k_years };
          break;
        case PlaceKind::Village:
          h = { 250.0f * k_years,
                700.0f * k_years,
                0.20f * probability[one],
                15.0f * k_years,
                160.0f * k_years };
          break;
        case PlaceKind::Crossroads:
          h = { 120.0f * k_years,
                400.0f * k_years,
                0.10f * probability[one],
                10.0f * k_years,
                80.0f * k_years };
          break;
        case PlaceKind::LakeOutlet:
          h = { 160.0f * k_years,
                500.0f * k_years,
                0.35f * probability[one],
                15.0f * k_years,
                130.0f * k_years };
          break;
        case PlaceKind::Trailhead:
          h = { 20.0f * k_years,
                80.0f * k_years,
                0.0f * probability[one],
                0.0f * k_years,
                0.0f * k_years };
          break;
        case PlaceKind::Pass:
          h = { 400.0f * k_years,
                1200.0f * k_years,
                0.0f * probability[one],
                0.0f * k_years,
                0.0f * k_years };
          break;
        case PlaceKind::Sanctuary:
          h = { 1500.0f * k_years,
                3500.0f * k_years,
                0.55f * probability[one],
                150.0f * k_years,
                1400.0f * k_years };
          break;
        case PlaceKind::Waterfall:
        case PlaceKind::Beach:
        case PlaceKind::Meadow:
        case PlaceKind::Summit:
          h = { 100.0f * k_years,
                600.0f * k_years,
                0.0f * probability[one],
                0.0f * k_years,
                0.0f * k_years };
          break;
        case PlaceKind::Garden:
        case PlaceKind::Fountain:
          h = { 60.0f * k_years,
                260.0f * k_years,
                0.15f * probability[one],
                10.0f * k_years,
                60.0f * k_years };
          break;
        case PlaceKind::Campsite:
        case PlaceKind::ViewBench:
        case PlaceKind::Waypoint:
          h = { 10.0f * k_years,
                70.0f * k_years,
                0.08f * probability[one],
                5.0f * k_years,
                25.0f * k_years };
          break;
        case PlaceKind::Count:
          break;
        }
        const proportion_t r1 = hash_unit (seed, idx, 11);
        const proportion_t r2 = hash_unit (seed, idx, 23);
        const proportion_t r3 = hash_unit (seed, idx, 37);
        p.founded = whole_years (h.f_lo + (h.f_hi - h.f_lo) *
                                            r1.numerical_value_in (one));
        p.abandoned =
          r2.numerical_value_in (one) < h.abandon_p.numerical_value_in (one)
            ? std::min (whole_years (h.a_lo + (h.a_hi - h.a_lo) *
                                                r3.numerical_value_in (one)),
                        whole_years (0.9f * p.founded))
            : 0.0f * k_years;
      }

      // Distance between two points on the world torus.
      meters_t
      torus_dist (plan_position_t a, plan_position_t b, plan_extent_t period) {
        return hypot (minimum_image (a - b, period));
      }

      // Check minimum spacing against existing places matching a predicate.
      template <typename Pred>
      bool too_close (const std::vector<RoutePlace>& places,
                      plan_position_t at,
                      plan_extent_t period,
                      meters_t min_dist,
                      Pred&& pred) {
        for (const RoutePlace& p : places)
          if (pred (p) && torus_dist (p.at, at, period) < min_dist)
            return true;
        return false;
      }

      // Compact graph shortest-path helper used inside the adaptive-conductance
      // loop.
      struct GraphEdge {
        std::uint32_t u = 0;
        std::uint32_t v = 0;
        bool circuit = false;
        meters_t base_cost = 1.0f * u::m;
        meters_t length_m = 1.0f * u::m;
        scale_factor_t conductance = 1.0f * scale_factor[one];
        scale_factor_t flux = 0.0f * scale_factor[one];
        bool alive = true;
        std::vector<std::size_t> lattice_nodes;
      };

      void graph_dijkstra (std::size_t num_nodes,
                           const std::vector<GraphEdge>& edges,
                           const std::vector<std::vector<std::uint32_t>>& adj,
                           std::uint32_t source,
                           bool use_conductance,
                           std::vector<meters_t>& dist,
                           std::vector<std::uint32_t>& prev_edge,
                           std::vector<std::uint32_t>& prev_node) {
        dist.assign (num_nodes, k_unreachable);
        prev_edge.assign (num_nodes, no_route_node);
        prev_node.assign (num_nodes, no_route_node);
        struct QItem {
          meters_t d;
          std::uint32_t u;
          bool operator< (const QItem& o) const {
            return d != o.d ? d < o.d : u < o.u;
          }
        };
        QuadHeap<QItem> pq;
        dist[source] = 0.0f * u::m;
        pq.push ({ 0.0f * u::m, source });
        while (!pq.empty ()) {
          const auto [du, u] = pq.pop ();
          if (du > dist[u])
            continue;
          for (const std::uint32_t ei : adj[u]) {
            const GraphEdge& e = edges[ei];
            if (!e.alive || e.u == e.v)
              continue;
            const std::uint32_t v = e.u == u ? e.v : e.u;
            const meters_t w =
              use_conductance
                ? e.base_cost /
                    (0.25f +
                     0.75f * cr::pow (
                               std::max (e.conductance.numerical_value_in (one),
                                         0.02f),
                               0.65f))
                : e.length_m;
            const meters_t nd = du + w;
            if (nd < dist[v]) {
              dist[v] = nd;
              prev_edge[v] = ei;
              prev_node[v] = u;
              pq.push ({ nd, v });
            }
          }
        }
      }
    } // namespace rg
  } // namespace

  const TierSpec& tier_spec (WayTier tier) noexcept {
    return rg::k_tier_specs[static_cast<std::size_t> (tier)];
  }

  const char* place_kind_name (PlaceKind kind) noexcept {
    return rg::k_place_names[static_cast<std::size_t> (kind)];
  }

  PlaceScale default_place_scale (PlaceKind kind) noexcept {
    switch (kind) {
    case PlaceKind::Harbor:
    case PlaceKind::Village:
    case PlaceKind::Crossroads:
      return PlaceScale::Macro;
    case PlaceKind::LakeOutlet:
    case PlaceKind::Trailhead:
    case PlaceKind::Pass:
    case PlaceKind::Sanctuary:
    case PlaceKind::Waterfall:
    case PlaceKind::Beach:
    case PlaceKind::Meadow:
    case PlaceKind::Garden:
      return PlaceScale::Meso;
    case PlaceKind::Fountain:
    case PlaceKind::Campsite:
    case PlaceKind::Summit:
    case PlaceKind::ViewBench:
    case PlaceKind::Waypoint:
    case PlaceKind::Count:
      return PlaceScale::Micro;
    }
    return PlaceScale::Micro;
  }

  void RouteGraph::rebuild_incidence () {
    incident.assign (nodes.size (), {});
    for (std::uint32_t wi = 0; wi < ways.size (); ++wi) {
      const RouteWay& w = ways[wi];
      if (w.from < nodes.size ())
        incident[w.from].push_back (wi);
      if (w.to < nodes.size () && w.to != w.from)
        incident[w.to].push_back (wi);
    }
  }

  namespace {
    namespace rg {
      // The lattice and the graph share a node index across road and trail
      // passes. Candidate paths and traffic scratch, in contrast, live only in
      // plan_roads.
      struct Planner {
        const SourceGround& src;
        MacroLattice& lat;
        RouteGraph& graph;
        const RoutePlanOptions& options;
        square_meters_t river_area;
        SurfaceElevation sea_level;
        const TerrainDomain& domain = src.domain;
        const scale_factor_t wscale = world_scale (src.period);
        const scale_factor_t sscale = spacing_scale (wscale);
        const meters_t vista_reach = std::min (
          9000.0f * u::m, 4200.0f * u::m * sscale.numerical_value_in (one));
        const VistaTable vista_table { lat, vista_reach };
        std::vector<std::uint32_t> lattice_to_node =
          std::vector<std::uint32_t> (lat.size (), no_route_node);

        std::uint32_t add_place (PlaceKind kind,
                                 std::size_t node_idx,
                                 scale_factor_t attraction,
                                 scale_factor_t regard = 0.0f *
                                                         scale_factor[one],
                                 bool has_facing = false,
                                 plan_direction_t facing = k_east_dir,
                                 bool emergent = false) {
          const std::uint32_t id =
            static_cast<std::uint32_t> (graph.places.size ());
          RoutePlace p;
          p.kind = kind;
          p.scale = default_place_scale (kind);
          p.at = lat.at (node_idx);
          p.height = src.elevation_at (p.at);
          p.facing = facing;
          p.has_facing = has_facing;
          p.attraction = attraction;
          p.regard = regard;
          p.emergent = emergent;
          graph.places.push_back (p);
          return id;
        }

        std::uint32_t
        get_or_create_node (std::size_t lnode,
                            RouteNodeKind kind,
                            std::uint32_t place_id = no_route_place) {
          if (lattice_to_node[lnode] != no_route_node) {
            const std::uint32_t existing = lattice_to_node[lnode];
            if (place_id != no_route_place &&
                graph.nodes[existing].place == no_route_place) {
              graph.nodes[existing].place = place_id;
              graph.nodes[existing].kind = kind;
              graph.places[place_id].node = existing;
            }
            return existing;
          }
          const std::uint32_t nid =
            static_cast<std::uint32_t> (graph.nodes.size ());
          const plan_position_t pos = lat.at (lnode);
          graph.nodes.push_back (
            { kind, pos, src.elevation_at (pos), place_id });
          lattice_to_node[lnode] = nid;
          if (place_id != no_route_place)
            graph.places[place_id].node = nid;
          return nid;
        }

        void place_home (CellIndex home_base) {
          std::size_t starter_node = lat.node (lat.width / 2, lat.height / 2);
          if (home_base != no_cell && home_base.value < domain.size ()) {
            const int hx = static_cast<int> (home_base.value % domain.width ());
            const int hz = static_cast<int> (home_base.value / domain.width ());
            starter_node =
              lat.node (hx * lat.width / src.w, hz * lat.height / src.h);
          }
          if (!lat.dry (starter_node)) {
            // Find nearest dry gentle node.
            const auto origin = starter_node;
            meters_t best_d = k_unreachable;
            for (std::size_t n = 0; n < lat.size (); ++n) {
              if (!lat.dry (n) || lat.steepness[n] > 0.14f * terrain_slope[one])
                continue;
              const meters_t d = lat.distance (n, origin);
              if (d < best_d) {
                best_d = d;
                starter_node = n;
              }
            }
          }
          add_place (
            PlaceKind::Trailhead, starter_node, 2.2f * scale_factor[one]);
        }

        void place_harbors () {
          struct Cand {
            std::size_t node;
            PlanningScore score;
            plan_direction_t sea_dir;
          };
          std::vector<Cand> cands;
          const int rad =
            std::max (2,
                      static_cast<int> (std::lround (
                        static_cast<float> (450.0f * u::m / lat.sx))));
          for (int y = 0; y < lat.height; ++y) {
            for (int x = 0; x < lat.width; ++x) {
              const std::size_t n = lat.node (x, y);
              if (!lat.dry (n) ||
                  lat.steepness[n] > 0.09f * terrain_slope[one] ||
                  lat.mire[n] > 0.25f * map::sphagnum_abundance[one])
                continue;
              bool adj_sea = false;
              int sx_sum = 0, sy_sum = 0;
              for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                  if (lat.water[lat.node (x + dx, y + dy)] ==
                      MacroLattice::Sea) {
                    adj_sea = true;
                    sx_sum += dx;
                    sy_sum += dy;
                  }
              if (!adj_sea)
                continue;
              // Shelter: count land vs sea in a neighborhood (ideal cove
              // ~55-75% land, not an exposed cape).
              int land_n = 0, sea_n = 0;
              for (int dy = -rad; dy <= rad; dy += std::max (1, rad / 2))
                for (int dx = -rad; dx <= rad; dx += std::max (1, rad / 2)) {
                  const auto w = lat.water[lat.node (x + dx, y + dy)];
                  if (w == MacroLattice::Sea)
                    ++sea_n;
                  else if (w == MacroLattice::Dry)
                    ++land_n;
                }
              const proportion_t land_share =
                (static_cast<float> (land_n) /
                 static_cast<float> (std::max (1, land_n + sea_n))) *
                proportion[one];
              const PlanningScore shelter =
                (1.0f -
                 std::fabs (land_share.numerical_value_in (one) - 0.65f) *
                   2.0f) *
                planning_score[one];
              const PlanningScore flat =
                (1.0f - lat.steepness[n].numerical_value_in (one) / 0.09f) *
                planning_score[one];
              const PlanningScore mouth_bonus =
                (0.25f * cr::log2 (1.0f + static_cast<float> (
                                            lat.catchment[n] /
                                            std::max (river_area,
                                                      1.0e4f * u::m * u::m)))) *
                planning_score[one];
              const auto slen =
                std::max (cr::hypot (static_cast<float> (sx_sum),
                                     static_cast<float> (sy_sum)),
                          1e-3f);
              cands.push_back (
                { n,
                  shelter + flat + mouth_bonus,
                  plan_unit_direction (Vec2 (sx_sum / slen, sy_sum / slen)) });
            }
          }
          std::sort (
            cands.begin (), cands.end (), [] (const Cand& a, const Cand& b) {
              return a.score != b.score ? a.score > b.score : a.node < b.node;
            });
          const std::size_t limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       2.5f * wscale.numerical_value_in (one))),
                                     2,
                                     12);
          const meters_t sep = 3400.0f * u::m * sscale.numerical_value_in (one);
          std::size_t kept = 0;
          for (const Cand& c : cands) {
            if (kept >= limit)
              break;
            if (too_close (graph.places,
                           lat.at (c.node),
                           src.period,
                           sep,
                           [] (const RoutePlace& p) {
                             return p.scale == PlaceScale::Macro;
                           }))
              continue;
            add_place (PlaceKind::Harbor,
                       c.node,
                       3.4f * scale_factor[one],
                       0.0f * scale_factor[one],
                       true,
                       c.sea_dir);
            ++kept;
          }
        }

        void place_villages () {
          struct Cand {
            std::size_t node;
            PlanningScore score;
          };
          std::vector<Cand> cands;
          const int stride = std::max (1, lat.width / 256);
          for (int y = 0; y < lat.height; y += stride) {
            for (int x = 0; x < lat.width; x += stride) {
              const std::size_t n = lat.node (x, y);
              if (!lat.dry (n) ||
                  lat.steepness[n] > 0.065f * terrain_slope[one] ||
                  lat.mire[n] > 0.20f * map::sphagnum_abundance[one])
                continue;
              const meters_t elev_above = above_m (lat.elevation[n], sea_level);
              if (elev_above < 4.0f * u::m || elev_above > 380.0f * u::m)
                continue;
              // Look for nearby river / confluence within ~250 m.
              square_meters_t near_catch = lat.catchment[n];
              const int r2 =
                std::max (1,
                          static_cast<int> (std::lround (
                            static_cast<float> (220.0f * u::m / lat.sx))));
              for (int dy = -r2; dy <= r2; dy += std::max (1, r2))
                for (int dx = -r2; dx <= r2; dx += std::max (1, r2))
                  near_catch = std::max (
                    near_catch, lat.catchment[lat.node (x + dx, y + dy)]);
              const PlanningScore hydro =
                cr::log2 (
                  1.0f +
                  static_cast<float> (
                    near_catch / std::max (river_area, 1.0e4f * u::m * u::m))) *
                planning_score[one];
              const PlanningScore flat =
                (1.0f - lat.steepness[n].numerical_value_in (one) / 0.065f) *
                planning_score[one];
              const PlanningScore low =
                (1.0f /
                 (1.0f + static_cast<float> (elev_above / (160.0f * u::m)))) *
                planning_score[one];
              const PlanningScore open =
                (1.0f - 0.5f * lat.forest[n].numerical_value_in (one)) *
                planning_score[one];
              const PlanningScore score =
                0.65f * hydro + 1.2f * flat + 0.9f * low + open;
              cands.push_back ({ n, score });
            }
          }
          std::sort (
            cands.begin (), cands.end (), [] (const Cand& a, const Cand& b) {
              return a.score != b.score ? a.score > b.score : a.node < b.node;
            });
          const std::size_t limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       3.5f * wscale.numerical_value_in (one))),
                                     3,
                                     20);
          const meters_t sep = 3000.0f * u::m * sscale.numerical_value_in (one);
          std::size_t kept = 0;
          for (const Cand& c : cands) {
            if (kept >= limit)
              break;
            if (too_close (graph.places,
                           lat.at (c.node),
                           src.period,
                           sep,
                           [] (const RoutePlace& p) {
                             return p.scale == PlaceScale::Macro ||
                                    p.kind == PlaceKind::Trailhead;
                           }))
              continue;
            add_place (PlaceKind::Village, c.node, 3.0f * scale_factor[one]);
            ++kept;
          }
        }

        void place_lake_outlets () {
          std::vector<std::int32_t> label (lat.size (), -1);
          struct Lake {
            std::size_t cells = 0;
            std::size_t outlet = 0;
            square_meters_t area = -1.0f * u::m * u::m;
          };
          std::vector<Lake> lakes;
          std::vector<std::size_t> stack;
          for (std::size_t s = 0; s < lat.size (); ++s) {
            if (label[s] >= 0 || lat.water[s] == MacroLattice::Dry ||
                lat.water[s] == MacroLattice::Sea)
              continue;
            Lake lk;
            const std::int32_t id = static_cast<std::int32_t> (lakes.size ());
            label[s] = id;
            stack.push_back (s);
            while (!stack.empty ()) {
              const std::size_t n = stack.back ();
              stack.pop_back ();
              ++lk.cells;
              const int nx = lat.x_of_node (n);
              const int ny = lat.y_of_node (n);
              for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                  const std::size_t o = lat.node (nx + dx, ny + dy);
                  if (lat.water[o] == MacroLattice::Dry) {
                    if (lat.catchment[o] > lk.area &&
                        lat.steepness[o] < 0.18f * terrain_slope[one]) {
                      lk.area = lat.catchment[o];
                      lk.outlet = o;
                    }
                  } else if (lat.water[o] != MacroLattice::Sea &&
                             label[o] < 0) {
                    label[o] = id;
                    stack.push_back (o);
                  }
                }
            }
            lakes.push_back (lk);
          }
          std::sort (
            lakes.begin (), lakes.end (), [] (const Lake& a, const Lake& b) {
              return a.cells != b.cells ? a.cells > b.cells
                                        : a.outlet < b.outlet;
            });
          const square_meters_t cell_a = lat.sx * lat.sz;
          const std::size_t limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       2.8f * wscale.numerical_value_in (one))),
                                     2,
                                     18);
          const meters_t sep = 1500.0f * u::m * sscale.numerical_value_in (one);
          std::size_t kept = 0;
          for (const Lake& lk : lakes) {
            if (kept >= limit)
              break;
            const square_meters_t la = static_cast<float> (lk.cells) * cell_a;
            if (lk.area < 0.0f * u::m * u::m || la < 5.0e4f * u::m * u::m)
              continue;
            if (too_close (graph.places,
                           lat.at (lk.outlet),
                           src.period,
                           sep,
                           [] (const RoutePlace& p) {
                             return p.scale == PlaceScale::Macro ||
                                    p.kind == PlaceKind::LakeOutlet;
                           }))
              continue;
            add_place (
              PlaceKind::LakeOutlet, lk.outlet, 2.0f * scale_factor[one]);
            ++kept;
          }
        }

        void place_passes () {
          struct PassCand {
            std::size_t node = 0;
            meters_t score = 0.0f * u::m;
          };
          std::vector<PassCand> passes;
          const int rad = std::clamp (
            static_cast<int> (std::lround (static_cast<float> (
              550.0f * u::m * sscale.numerical_value_in (one) / lat.sx))),
            2,
            14);
          const int stride = std::max (1, lat.width / 256);
          for (int y = 0; y < lat.height; y += stride) {
            for (int x = 0; x < lat.width; x += stride) {
              const std::size_t n = lat.node (x, y);
              if (!lat.dry (n) || lat.steepness[n] > 0.24f * terrain_slope[one])
                continue;
              const SurfaceElevation h0 = lat.elevation[n];
              if (above_m (h0, sea_level) < 45.0f * u::m)
                continue;
              // Evaluate saddle signature along two perpendicular pairs:
              // (E-W vs N-S) and (NE-SW vs NW-SE).
              auto axis_minmax = [&] (int dx, int dy) {
                const SurfaceElevation ha =
                  lat.elevation[lat.node (x + dx, y + dy)];
                const SurfaceElevation hb =
                  lat.elevation[lat.node (x - dx, y - dy)];
                return std::pair (above_m (std::min (ha, hb), h0),
                                  above_m (std::max (ha, hb), h0));
              };
              const auto [ew_min, ew_max] = axis_minmax (rad, 0);
              const auto [ns_min, ns_max] = axis_minmax (0, rad);
              const int dr = std::max (1, (rad * 7) / 10);
              const auto [d1_min, d1_max] = axis_minmax (dr, dr);
              const auto [d2_min, d2_max] = axis_minmax (dr, -dr);

              const meters_t s1 = std::min (ew_min, -ns_max);
              const meters_t s2 = std::min (ns_min, -ew_max);
              const meters_t s3 = std::min (d1_min, -d2_max);
              const meters_t s4 = std::min (d2_min, -d1_max);
              const meters_t saddle = std::max ({ s1, s2, s3, s4 });
              if (saddle >= 14.0f * u::m) {
                const proportion_t flat =
                  (1.0f - lat.steepness[n].numerical_value_in (one) / 0.24f) *
                  proportion[one];
                passes.push_back (
                  { n,
                    saddle * (0.6f + 0.4f * flat.numerical_value_in (one)) });
              }
            }
          }
          std::sort (passes.begin (),
                     passes.end (),
                     [] (const PassCand& a, const PassCand& b) {
                       return a.score != b.score ? a.score > b.score
                                                 : a.node < b.node;
                     });
          const std::size_t limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       3.2f * wscale.numerical_value_in (one))),
                                     3,
                                     22);
          const meters_t sep = 2200.0f * u::m * sscale.numerical_value_in (one);
          std::size_t kept = 0;
          for (const PassCand& pc : passes) {
            if (kept >= limit)
              break;
            if (too_close (graph.places,
                           lat.at (pc.node),
                           src.period,
                           sep,
                           [] (const RoutePlace& p) {
                             return p.kind == PlaceKind::Pass ||
                                    p.scale == PlaceScale::Macro;
                           }))
              continue;
            add_place (PlaceKind::Pass, pc.node, 1.85f * scale_factor[one]);
            ++kept;
          }
        }

        void place_peaks () {
          const int block = std::max (
            1,
            static_cast<int> (std::lround (static_cast<float> (
              220.0f * u::m * sscale.numerical_value_in (one) / lat.sx))));
          const int bx_n = std::max (1, lat.width / block);
          const int by_n = std::max (1, lat.height / block);
          std::vector<std::size_t> tops (static_cast<std::size_t> (bx_n) * by_n,
                                         0);
          std::vector<SurfaceElevation> top_h (
            tops.size (), surface_elevation_point (-inf_f * u::m));
          for (int y = 0; y < by_n * block; ++y)
            for (int x = 0; x < bx_n * block; ++x) {
              const std::size_t b =
                static_cast<std::size_t> (y / block) * bx_n +
                static_cast<std::size_t> (x / block);
              const std::size_t n = lat.node (x, y);
              const SurfaceElevation h = lat.elevation[n];
              if (h > top_h[b]) {
                top_h[b] = h;
                tops[b] = n;
              }
            }
          std::vector<std::size_t> peak_nodes;
          for (int by = 0; by < by_n; ++by)
            for (int bx = 0; bx < bx_n; ++bx) {
              const std::size_t b = static_cast<std::size_t> (by) * bx_n + bx;
              if (above_m (top_h[b], sea_level) < 50.0f * u::m)
                continue;
              bool highest = true;
              for (int dy = -2; dy <= 2 && highest; ++dy)
                for (int dx = -2; dx <= 2 && highest; ++dx) {
                  const std::size_t o =
                    static_cast<std::size_t> (wrap_index (by + dy, by_n)) *
                      bx_n +
                    static_cast<std::size_t> (wrap_index (bx + dx, bx_n));
                  highest = o == b || top_h[o] < top_h[b] ||
                            (top_h[o] == top_h[b] && o > b);
                }
              if (highest && lat.dry (tops[b]))
                peak_nodes.push_back (tops[b]);
            }

          struct PeakSite {
            std::size_t node;
            VistaReading vista;
            SurfaceElevation elev;
          };
          std::vector<PeakSite> evaluated (peak_nodes.size ());
          parallel_for (
            peak_nodes.size (), 1, [&] (std::size_t b0, std::size_t b1) {
              for (std::size_t i = b0; i < b1; ++i) {
                const std::size_t n = peak_nodes[i];
                evaluated[i] = { n,
                                 evaluate_vista (lat, vista_table, n, true),
                                 lat.elevation[n] };
              }
            });
          std::sort (evaluated.begin (),
                     evaluated.end (),
                     [] (const PeakSite& a, const PeakSite& b) {
                       return a.vista.regard != b.vista.regard
                                ? a.vista.regard > b.vista.regard
                                : a.node < b.node;
                     });

          // Elect intervisible Sanctuaries (Peatfield).
          const std::size_t sanc_limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       2.5f * wscale.numerical_value_in (one))),
                                     2,
                                     16);
          const meters_t sanc_sep =
            2200.0f * u::m * sscale.numerical_value_in (one);
          const meters_t sight_reach =
            7000.0f * u::m * sscale.numerical_value_in (one);
          std::vector<std::uint32_t> sanc_ids;
          std::vector<std::size_t> sanc_nodes;
          std::vector<bool> taken (evaluated.size (), false);
          while (sanc_ids.size () < sanc_limit) {
            std::size_t best_i = evaluated.size ();
            scale_factor_t best_worth = 0.0f * scale_factor[one];
            for (std::size_t i = 0; i < evaluated.size (); ++i) {
              if (taken[i])
                continue;
              bool crowded = false;
              bool answered = sanc_nodes.empty ();
              for (const std::size_t other : sanc_nodes) {
                const meters_t apart = lat.distance (evaluated[i].node, other);
                if (apart < sanc_sep)
                  crowded = true;
                if (!answered && apart < sight_reach &&
                    line_of_sight (
                      lat, evaluated[i].node, 4.0f * u::m, other, 4.0f * u::m))
                  answered = true;
              }
              if (crowded)
                continue;
              const scale_factor_t worth =
                evaluated[i].vista.regard * (answered ? 1.0f : 0.38f);
              if (worth > best_worth) {
                best_worth = worth;
                best_i = i;
              }
            }
            if (best_i == evaluated.size ())
              break;
            taken[best_i] = true;
            sanc_nodes.push_back (evaluated[best_i].node);
            sanc_ids.push_back (add_place (PlaceKind::Sanctuary,
                                           evaluated[best_i].node,
                                           2.1f * scale_factor[one],
                                           evaluated[best_i].vista.regard,
                                           evaluated[best_i].vista.has_vista,
                                           evaluated[best_i].vista.best_dir));
          }
          for (std::size_t a = 0; a < sanc_ids.size (); ++a)
            for (std::size_t b = a + 1; b < sanc_ids.size (); ++b)
              if (lat.distance (sanc_nodes[a], sanc_nodes[b]) < sight_reach &&
                  line_of_sight (lat,
                                 sanc_nodes[a],
                                 4.0f * u::m,
                                 sanc_nodes[b],
                                 4.0f * u::m))
                graph.sightlines.push_back ({ sanc_ids[a], sanc_ids[b] });

          // Elect additional alpine Summits (distinct from sanctuaries).
          const std::size_t sum_limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       4.0f * wscale.numerical_value_in (one))),
                                     3,
                                     28);
          const meters_t sum_sep =
            1600.0f * u::m * sscale.numerical_value_in (one);
          std::size_t sum_kept = 0;
          for (std::size_t i = 0; i < evaluated.size () && sum_kept < sum_limit;
               ++i) {
            if (taken[i])
              continue;
            if (too_close (graph.places,
                           lat.at (evaluated[i].node),
                           src.period,
                           sum_sep,
                           [] (const RoutePlace& p) {
                             return p.kind == PlaceKind::Sanctuary ||
                                    p.kind == PlaceKind::Summit;
                           }))
              continue;
            add_place (PlaceKind::Summit,
                       evaluated[i].node,
                       1.35f * scale_factor[one],
                       evaluated[i].vista.regard,
                       evaluated[i].vista.has_vista,
                       evaluated[i].vista.best_dir);
            ++sum_kept;
          }
        }

        void place_waterfalls (const RiverNetwork& rivers) {
          struct WfCand {
            const Waterfall* wf;
            meters_t score;
          };
          std::vector<WfCand> wfs;
          wfs.reserve (rivers.waterfalls.size ());
          for (const Waterfall& wf : rivers.waterfalls) {
            const meters_t sc =
              wf.drop *
              (1.0f +
               0.35f * cr::log2 (1.0f + static_cast<float> (
                                          wf.contributing_area /
                                          std::max (river_area,
                                                    1.0e4f * u::m * u::m))));
            wfs.push_back ({ &wf, sc });
          }
          std::sort (
            wfs.begin (), wfs.end (), [] (const WfCand& a, const WfCand& b) {
              return a.score != b.score
                       ? a.score > b.score
                       : a.wf->foot_cell.value < b.wf->foot_cell.value;
            });
          const std::size_t limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       3.0f * wscale.numerical_value_in (one))),
                                     2,
                                     24);
          const meters_t sep = 1500.0f * u::m * sscale.numerical_value_in (one);
          std::size_t kept = 0;
          for (const WfCand& c : wfs) {
            if (kept >= limit)
              break;
            const int fx =
              static_cast<int> (c.wf->foot_cell.value % domain.width ());
            const int fz =
              static_cast<int> (c.wf->foot_cell.value / domain.width ());
            const plan_position_t wf_pos =
              plan_position (fx * src.sx, fz * src.sz);
            const std::size_t center = lat.nearest_node (wf_pos);
            // Pick nearest dry viewing bank within 3 macro cells.
            std::size_t bank = lat.size ();
            meters_t best_bank_d = k_unreachable;
            const int cx = lat.x_of_node (center);
            const int cy = lat.y_of_node (center);
            for (int dy = -3; dy <= 3; ++dy)
              for (int dx = -3; dx <= 3; ++dx) {
                const std::size_t o = lat.node (cx + dx, cy + dy);
                if (lat.water[o] != MacroLattice::Dry ||
                    lat.steepness[o] > 0.28f * terrain_slope[one])
                  continue;
                const meters_t d =
                  hypot (plan_displacement (dx * lat.sx, dy * lat.sz));
                if (d < best_bank_d) {
                  best_bank_d = d;
                  bank = o;
                }
              }
            if (bank == lat.size ())
              continue;
            if (too_close (graph.places,
                           lat.at (bank),
                           src.period,
                           sep,
                           [] (const RoutePlace& p) {
                             return p.kind == PlaceKind::Waterfall;
                           }))
              continue;
            const plan_displacement_t to_wf =
              minimum_image (wf_pos - lat.at (bank), src.period);
            const meters_t d_wf = hypot (to_wf);
            const plan_direction_t face =
              d_wf > 1.0f * u::m
                ? plan_unit_direction (plan_value (to_wf) / meters_value (d_wf))
                : k_east_dir;
            add_place (PlaceKind::Waterfall,
                       bank,
                       1.9f * scale_factor[one],
                       0.0f * scale_factor[one],
                       true,
                       face);
            ++kept;
          }
          // Fallback when rivers.waterfalls has not yet been extracted (e.g.
          // during form_world_roads before extract_river_network): find steep
          // high-catchment cascades directly on the macro lattice.
          if (wfs.empty ()) {
            struct DropCand {
              std::size_t node;
              meters_t score;
            };
            std::vector<DropCand> drops;
            for (int y = 0; y < lat.height; ++y)
              for (int x = 0; x < lat.width; ++x) {
                const std::size_t n = lat.node (x, y);
                if (lat.water[n] != MacroLattice::Dry ||
                    lat.catchment[n] < river_area ||
                    lat.steepness[n] < 0.28f * terrain_slope[one])
                  continue;
                const meters_t drop =
                  lat.sx * lat.steepness[n].numerical_value_in (one);
                drops.push_back ({ n, drop });
              }
            std::sort (drops.begin (),
                       drops.end (),
                       [] (const DropCand& a, const DropCand& b) {
                         return a.score != b.score ? a.score > b.score
                                                   : a.node < b.node;
                       });
            for (const DropCand& dc : drops) {
              if (kept >= limit)
                break;
              if (too_close (graph.places,
                             lat.at (dc.node),
                             src.period,
                             sep,
                             [] (const RoutePlace& p) {
                               return p.kind == PlaceKind::Waterfall;
                             }))
                continue;
              add_place (PlaceKind::Waterfall,
                         dc.node,
                         1.9f * scale_factor[one],
                         0.0f * scale_factor[one],
                         true,
                         lat.downhill[dc.node]);
              ++kept;
            }
          }
        }

        void place_beaches () {
          struct BeachCand {
            std::size_t node;
            PlanningScore score;
            plan_direction_t water_dir;
          };
          std::vector<BeachCand> cands;
          const int stride = std::max (1, lat.width / 384);
          for (int y = 0; y < lat.height; y += stride) {
            for (int x = 0; x < lat.width; x += stride) {
              const std::size_t n = lat.node (x, y);
              if (!lat.dry (n) ||
                  lat.steepness[n] > 0.075f * terrain_slope[one] ||
                  lat.mire[n] > 0.15f * map::sphagnum_abundance[one] ||
                  lat.forest[n] > 0.55f * map::forest_cover[one])
                continue;
              int water_adj = 0;
              int wx = 0, wy = 0;
              for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                  const auto w = lat.water[lat.node (x + dx, y + dy)];
                  if (w == MacroLattice::Sea || w == MacroLattice::Deep) {
                    ++water_adj;
                    wx += dx;
                    wy += dy;
                  }
                }
              if (water_adj == 0)
                continue;
              const PlanningScore flat =
                (1.0f - lat.steepness[n].numerical_value_in (one) / 0.075f) *
                planning_score[one];
              const PlanningScore open =
                (1.0f - lat.forest[n].numerical_value_in (one)) *
                planning_score[one];
              const auto wlen = std::max (
                cr::hypot (static_cast<float> (wx), static_cast<float> (wy)),
                1e-3f);
              cands.push_back (
                { n,
                  flat + open +
                    (0.15f * static_cast<float> (water_adj)) *
                      planning_score[one],
                  plan_unit_direction (Vec2 (wx / wlen, wy / wlen)) });
            }
          }
          std::sort (cands.begin (),
                     cands.end (),
                     [] (const BeachCand& a, const BeachCand& b) {
                       return a.score != b.score ? a.score > b.score
                                                 : a.node < b.node;
                     });
          const std::size_t limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       2.8f * wscale.numerical_value_in (one))),
                                     2,
                                     20);
          const meters_t sep = 1800.0f * u::m * sscale.numerical_value_in (one);
          std::size_t kept = 0;
          for (const BeachCand& c : cands) {
            if (kept >= limit)
              break;
            if (too_close (graph.places,
                           lat.at (c.node),
                           src.period,
                           sep,
                           [] (const RoutePlace& p) {
                             return p.kind == PlaceKind::Beach ||
                                    p.kind == PlaceKind::Harbor;
                           }))
              continue;
            add_place (PlaceKind::Beach,
                       c.node,
                       1.65f * scale_factor[one],
                       0.0f * scale_factor[one],
                       true,
                       c.water_dir);
            ++kept;
          }
        }

        void place_meadows () {
          struct MeadCand {
            std::size_t node;
            PlanningScore score;
          };
          std::vector<MeadCand> cands;
          const int stride = std::max (1, lat.width / 256);
          for (int y = 0; y < lat.height; y += stride) {
            for (int x = 0; x < lat.width; x += stride) {
              const std::size_t n = lat.node (x, y);
              if (!lat.dry (n) ||
                  lat.steepness[n] > 0.065f * terrain_slope[one] ||
                  lat.mire[n] > 0.12f * map::sphagnum_abundance[one] ||
                  lat.forest[n] > 0.42f * map::forest_cover[one])
                continue;
              const meters_t elev_above = above_m (lat.elevation[n], sea_level);
              if (elev_above < 8.0f * u::m || elev_above > 460.0f * u::m)
                continue;
              const PlanningScore open =
                (1.0f - lat.forest[n].numerical_value_in (one)) *
                planning_score[one];
              const PlanningScore flat =
                (1.0f - lat.steepness[n].numerical_value_in (one) / 0.065f) *
                planning_score[one];
              const PlanningScore dry_mesic =
                (1.0f -
                 std::fabs (lat.wetness[n].numerical_value_in (one) - 0.30f)) *
                planning_score[one];
              cands.push_back ({ n, open + flat + 0.6f * dry_mesic });
            }
          }
          std::sort (cands.begin (),
                     cands.end (),
                     [] (const MeadCand& a, const MeadCand& b) {
                       return a.score != b.score ? a.score > b.score
                                                 : a.node < b.node;
                     });
          const std::size_t limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       3.8f * wscale.numerical_value_in (one))),
                                     3,
                                     28);
          const meters_t sep = 1700.0f * u::m * sscale.numerical_value_in (one);
          std::size_t kept = 0;
          for (const MeadCand& c : cands) {
            if (kept >= limit)
              break;
            if (too_close (graph.places,
                           lat.at (c.node),
                           src.period,
                           sep,
                           [] (const RoutePlace& p) {
                             return p.kind == PlaceKind::Meadow ||
                                    p.scale == PlaceScale::Macro;
                           }))
              continue;
            add_place (PlaceKind::Meadow, c.node, 1.45f * scale_factor[one]);
            ++kept;
          }
        }
        void select_places (CellIndex home_base, const RiverNetwork& rivers) {
          place_home (home_base);
          place_harbors ();
          place_villages ();
          place_lake_outlets ();
          place_passes ();
          place_peaks ();
          place_waterfalls (rivers);
          place_beaches ();
          place_meadows ();
          // Stamp positive-control-point convivial pull onto macro lattice so
          // road corridors naturally curve past meadows, waterfalls, beaches,
          // and passes.
          stamp_convivial_pull (lat,
                                graph.places,
                                options.convivial_pull,
                                450.0f * u::m *
                                  sscale.numerical_value_in (one));
        }
        using Anchors = std::vector<std::uint32_t>;
        Anchors select_anchors () const {
          // Select road-eligible anchor places (Macro hubs + Passes + Outlets +
          // accessible Beaches + best Meadows).
          std::vector<std::uint32_t> road_anchors;
          std::size_t beach_added = 0;
          std::size_t meadow_added = 0;
          for (std::uint32_t pi = 0; pi < graph.places.size (); ++pi) {
            const PlaceKind k = graph.places[pi].kind;
            if (k == PlaceKind::Trailhead || k == PlaceKind::Harbor ||
                k == PlaceKind::Village || k == PlaceKind::LakeOutlet ||
                k == PlaceKind::Pass) {
              road_anchors.push_back (pi);
            } else if (k == PlaceKind::Beach && beach_added < 8) {
              road_anchors.push_back (pi);
              ++beach_added;
            } else if (k == PlaceKind::Meadow && meadow_added < 8) {
              road_anchors.push_back (pi);
              ++meadow_added;
            }
          }
          return road_anchors;
        }
        struct CorridorJob {
          std::size_t node_a = 0;
          std::size_t node_b = 0;
          meters_t direct_m = 0.0f * u::m;
          std::vector<std::size_t> path;
        };
        std::vector<CorridorJob>
        route_neighbors (const Anchors& road_anchors) const {
          std::vector<CorridorJob> jobs;
          {
            std::unordered_set<std::uint64_t> seen_pairs;
            const meters_t max_pair =
              std::min (std::min (x_of (src.period), z_of (src.period)) * 0.49f,
                        16500.0f * u::m * sscale.numerical_value_in (one));
            for (std::size_t i = 0; i < road_anchors.size (); ++i) {
              const std::uint32_t pa = road_anchors[i];
              std::vector<std::pair<meters_t, std::uint32_t>> nbrs;
              for (std::size_t j = 0; j < road_anchors.size (); ++j) {
                if (i == j)
                  continue;
                const std::uint32_t pb = road_anchors[j];
                const meters_t d = torus_dist (
                  graph.places[pa].at, graph.places[pb].at, src.period);
                if (d <= max_pair)
                  nbrs.push_back ({ d, pb });
              }
              std::sort (nbrs.begin (), nbrs.end ());
              const std::size_t k_max = std::min<std::size_t> (nbrs.size (), 6);
              for (std::size_t k = 0; k < k_max; ++k) {
                const std::uint32_t pb = nbrs[k].second;
                const std::uint32_t lo = std::min (pa, pb);
                const std::uint32_t hi = std::max (pa, pb);
                const std::uint64_t key =
                  (static_cast<std::uint64_t> (lo) << 32) | hi;
                if (!seen_pairs.insert (key).second)
                  continue;
                jobs.push_back ({ lat.nearest_node (graph.places[lo].at),
                                  lat.nearest_node (graph.places[hi].at),
                                  nbrs[k].first,
                                  {} });
              }
            }
          }

          // Route all candidate corridors in parallel using bounded torus A*.
          {
            const std::size_t workers = std::min (
              parallel_width (), std::max<std::size_t> (1, jobs.size ()));
            std::atomic<std::size_t> cursor { 0 };
            parallel_for (workers, 1, [&] (std::size_t, std::size_t) {
              AStarScratch scratch (lat.size ());
              for (;;) {
                const std::size_t ji =
                  cursor.fetch_add (1, std::memory_order_relaxed);
                if (ji >= jobs.size ())
                  break;
                CorridorJob& job = jobs[ji];
                const meters_t budget =
                  std::max (job.direct_m * 10.5f, 38000.0f * u::m);
                job.path = route_macro_corridor (
                  scratch, lat, job.node_a, job.node_b, budget);
              }
            });
          }
          return jobs;
        }
        std::vector<std::size_t>
        route_backbone (const Anchors& road_anchors,
                        std::vector<CorridorJob>& jobs) const {
          // The first anchor is always home. A harbor may lie on an island
          // with no winding route, even when the mainland has one.
          const auto home = road_anchors.front ();
          auto harbor = home;
          for (const std::uint32_t pi : road_anchors)
            if (graph.places[pi].kind == PlaceKind::Harbor) {
              harbor = pi;
              break;
            }
          std::vector<std::size_t> cont_loop_nodes;
          for (const auto anchor : { harbor, home }) {
            const std::size_t src_n =
              lat.nearest_node (graph.places[anchor].at);
            std::array<std::pair<std::vector<std::size_t>, meters_t>, 2> rounds;
            parallel_for (2, 1, [&] (std::size_t b0, std::size_t b1) {
              for (std::size_t ax = b0; ax < b1; ++ax)
                rounds[ax] =
                  route_continental_loop (lat, src_n, static_cast<int> (ax));
            });
            const int axis = rounds[1].second < rounds[0].second ? 1 : 0;
            cont_loop_nodes = std::move (rounds[axis].first);
            if (!cont_loop_nodes.empty () || anchor == home)
              break;
          }
          // A harbor on a peninsula may need the same approach both ways.
          // A shortest path never revisits a lifted node, so the first repeat
          // on the map closes a winding circuit on the opposite sheet. Keep
          // the approach as a branch rather than paving it twice.
          std::unordered_map<std::size_t, std::size_t> visited;
          for (std::size_t i = 0; i < cont_loop_nodes.size (); ++i) {
            const auto [it, fresh] = visited.emplace (cont_loop_nodes[i], i);
            if (fresh)
              continue;
            const auto start = cont_loop_nodes.begin () + it->second;
            if (start != cont_loop_nodes.begin ())
              jobs.push_back (
                { .path = { cont_loop_nodes.begin (), start + 1 } });
            return { start, cont_loop_nodes.begin () + i + 1 };
          }
          return {};
        }
        void mark_junctions (const Anchors& road_anchors,
                             const std::vector<CorridorJob>& jobs,
                             const std::vector<std::size_t>& cont_loop_nodes) {
          for (const std::uint32_t pi : road_anchors) {
            const RouteNodeKind nk =
              graph.places[pi].kind == PlaceKind::Pass ? RouteNodeKind::Pass
              : graph.places[pi].kind == PlaceKind::Trailhead
                ? RouteNodeKind::Trailhead
                : RouteNodeKind::Place;
            get_or_create_node (lat.nearest_node (graph.places[pi].at), nk, pi);
          }

          if (!cont_loop_nodes.empty ())
            get_or_create_node (cont_loop_nodes.front (),
                                RouteNodeKind::Junction);

          // Count corridor occupancy per lattice cell to find branch/merge
          // junctions.
          std::vector<std::uint16_t> occ (lat.size (), 0);
          for (const CorridorJob& job : jobs) {
            if (job.path.size () < 2)
              continue;
            for (const std::size_t n : job.path)
              if (occ[n] < 65000)
                ++occ[n];
          }
          for (const std::size_t n : cont_loop_nodes)
            if (occ[n] < 65000)
              ++occ[n];

          // Mark explicit junction nodes where occupancy transitions between 1
          // and >1 (or where two corridors cross).
          auto mark_junctions_along =
            [&] (const std::vector<std::size_t>& path) {
              if (path.size () < 3)
                return;
              for (std::size_t i = 1; i + 1 < path.size (); ++i) {
                const std::size_t n = path[i];
                if (lattice_to_node[n] != no_route_node)
                  continue;
                const bool shared_here = occ[n] >= 2;
                const bool shared_prev = occ[path[i - 1]] >= 2;
                const bool shared_next = occ[path[i + 1]] >= 2;
                if (shared_here && (!shared_prev || !shared_next)) {
                  // Avoid packing junctions within 3 macro cells of each other.
                  bool near_node = false;
                  const int nx = lat.x_of_node (n);
                  const int ny = lat.y_of_node (n);
                  for (int dy = -2; dy <= 2 && !near_node; ++dy)
                    for (int dx = -2; dx <= 2 && !near_node; ++dx)
                      if (lattice_to_node[lat.node (nx + dx, ny + dy)] !=
                          no_route_node)
                        near_node = true;
                  if (!near_node)
                    get_or_create_node (n, RouteNodeKind::Junction);
                }
              }
            };
          if (!cont_loop_nodes.empty ())
            mark_junctions_along (cont_loop_nodes);
          for (const CorridorJob& job : jobs)
            mark_junctions_along (job.path);
        }
        using Edges = std::vector<GraphEdge>;
        using Adjacency = std::vector<std::vector<std::uint32_t>>;
        Edges split_corridors (
          const std::vector<CorridorJob>& jobs,
          const std::vector<std::size_t>& cont_loop_nodes) const {
          // Emit the circuit first, in travel order. Its two arcs can share
          // the same endpoints, so deduplicate only the local alternatives.
          std::vector<GraphEdge> macro_edges;
          std::unordered_map<std::uint64_t, std::size_t> edge_by_pair;

          auto emit_macro_segment = [&] (std::span<const std::size_t> sub,
                                         bool circuit) {
            if (sub.size () < 2)
              return;
            const std::uint32_t u = lattice_to_node[sub.front ()];
            const std::uint32_t v = lattice_to_node[sub.back ()];
            if (u == no_route_node || v == no_route_node)
              return;
            if (!circuit && u == v)
              return;
            meters_t len_m = 0.0f * u::m;
            meters_t cost_m = 0.0f * u::m;
            for (std::size_t i = 1; i < sub.size (); ++i) {
              const meters_t run = lat.distance (sub[i - 1], sub[i]);
              len_m += run;
              const meters_t sc =
                road_step_cost (lat, sub[i - 1], sub[i], run, true);
              cost_m += (sc < k_unreachable ? sc : run * 12.0f);
            }
            if (len_m < 1.0f * u::m)
              return;
            if (u != v) {
              const std::uint32_t lo = std::min (u, v);
              const std::uint32_t hi = std::max (u, v);
              const std::uint64_t key =
                (static_cast<std::uint64_t> (lo) << 32) | hi;
              auto it = edge_by_pair.find (key);
              if (!circuit && it != edge_by_pair.end ()) {
                auto& edge = macro_edges[it->second];
                if (!edge.circuit && cost_m < edge.base_cost) {
                  edge.base_cost = cost_m;
                  edge.length_m = len_m;
                  edge.lattice_nodes.assign (sub.begin (), sub.end ());
                  edge.u = u;
                  edge.v = v;
                }
                return;
              }
              edge_by_pair[key] = macro_edges.size ();
            }
            macro_edges.push_back ({ u,
                                     v,
                                     circuit,
                                     cost_m,
                                     len_m,
                                     1.0f * scale_factor[one],
                                     0.0f * scale_factor[one],
                                     true,
                                     { sub.begin (), sub.end () } });
          };

          auto split_path_into_edges = [&] (std::span<const std::size_t> path,
                                            bool circuit) {
            if (path.size () < 2)
              return;
            std::size_t seg_start = 0;
            for (std::size_t i = 1; i + 1 < path.size (); ++i) {
              if (lattice_to_node[path[i]] != no_route_node) {
                emit_macro_segment (path.subspan (seg_start, i + 1 - seg_start),
                                    circuit);
                seg_start = i;
              }
            }
            emit_macro_segment (path.subspan (seg_start), circuit);
          };

          if (!cont_loop_nodes.empty ())
            split_path_into_edges (cont_loop_nodes, true);
          for (const CorridorJob& job : jobs)
            split_path_into_edges (job.path, false);
          return macro_edges;
        }

        void reinforce (Edges& macro_edges, const Adjacency& macro_adj) {
          // Each round routes demand using the preceding round's traffic.
          const auto mu =
            options.reinforcement_exponent.numerical_value_in (one);
          const meters_t gravity_scale =
            3500.0f * u::m * sscale.numerical_value_in (one);
          std::vector<scale_factor_t> node_betweenness (
            graph.nodes.size (), 0.0f * scale_factor[one]);

          for (std::uint32_t round = 0; round < options.conductance_rounds;
               ++round) {
            for (GraphEdge& e : macro_edges)
              e.flux = (e.circuit ? 2.5f : 0.0f) * scale_factor[one];
            std::ranges::fill (node_betweenness, 0.0f * scale_factor[one]);

            // Collect active place nodes currently in MacroGraph.
            std::vector<std::uint32_t> active_nodes;
            for (std::uint32_t ni = 0; ni < graph.nodes.size (); ++ni)
              if (graph.nodes[ni].place != no_route_place)
                active_nodes.push_back (ni);

            std::vector<meters_t> dist;
            std::vector<std::uint32_t> prev_edge;
            std::vector<std::uint32_t> prev_node;
            for (std::size_t a = 0; a < active_nodes.size (); ++a) {
              const std::uint32_t nu = active_nodes[a];
              const RoutePlace& pu = graph.places[graph.nodes[nu].place];
              graph_dijkstra (graph.nodes.size (),
                              macro_edges,
                              macro_adj,
                              nu,
                              true,
                              dist,
                              prev_edge,
                              prev_node);
              for (std::size_t b = a + 1; b < active_nodes.size (); ++b) {
                const std::uint32_t nv = active_nodes[b];
                if (!(dist[nv] < k_unreachable))
                  continue;
                const RoutePlace& pv = graph.places[graph.nodes[nv].place];
                // Convivial gravity demand: Macro-Macro pairs carry strong
                // regional commerce/bus flow; Meso pairs add excursion traffic.
                const auto wu = pu.attraction.numerical_value_in (one);
                const auto wv = pv.attraction.numerical_value_in (one);
                const scale_factor_t macro_boost =
                  ((pu.scale == PlaceScale::Macro &&
                    pv.scale == PlaceScale::Macro)
                     ? 2.2f
                     : 1.0f) *
                  scale_factor[one];
                const auto d_norm =
                  static_cast<float> (dist[nv] / gravity_scale);
                const scale_factor_t demand =
                  (macro_boost.numerical_value_in (one) * wu * wv /
                   (1.0f + cr::pow (d_norm, 1.35f))) *
                  scale_factor[one];

                std::uint32_t cur = nv;
                while (cur != nu && prev_edge[cur] != no_route_node) {
                  macro_edges[prev_edge[cur]].flux += demand;
                  if (cur != nv)
                    node_betweenness[cur] += demand;
                  cur = prev_node[cur];
                }
              }
            }

            // Physarum / Levinson-Yerra conductance update.
            scale_factor_t mean_flux = 0.0f * scale_factor[one];
            std::size_t live_cnt = 0;
            for (const GraphEdge& e : macro_edges)
              if (e.alive) {
                mean_flux += e.flux;
                ++live_cnt;
              }
            mean_flux = live_cnt > 0
                          ? std::max (mean_flux / static_cast<float> (live_cnt),
                                      1e-4f * scale_factor[one])
                          : 1.0f * scale_factor[one];
            for (GraphEdge& e : macro_edges) {
              if (!e.alive)
                continue;
              const auto rel = static_cast<float> (e.flux / mean_flux);
              const scale_factor_t target =
                std::clamp (cr::pow (rel, mu), 0.03f, 8.0f) * scale_factor[one];
              e.conductance = 0.55f * e.conductance + 0.45f * target;
            }

            // Alexandrian Center Precipitation (at rounds 3 and 6):
            // High-betweenness junctions on dry gentle ground precipitate into
            // convivial Crossroads nuclei (Kohr: "where traffic pauses"), and
            // road nodes facing unconnected alpine clusters precipitate
            // Trailheads!
            if (round == 3 || round == 6) {
              std::vector<std::pair<scale_factor_t, std::uint32_t>> j_cands;
              for (std::uint32_t ni = 0; ni < graph.nodes.size (); ++ni) {
                if (graph.nodes[ni].place != no_route_place)
                  continue;
                if (macro_adj[ni].size () < 3 ||
                    node_betweenness[ni] <= 0.0f * scale_factor[one])
                  continue;
                const std::size_t ln = lat.nearest_node (graph.nodes[ni].at);
                if (!lat.dry (ln) ||
                    lat.steepness[ln] > 0.14f * terrain_slope[one])
                  continue;
                j_cands.push_back ({ node_betweenness[ni], ni });
              }
              std::sort (j_cands.begin (), j_cands.end (), [] (auto a, auto b) {
                return a.first > b.first;
              });
              const std::size_t max_add = std::clamp<std::size_t> (
                static_cast<std::size_t> (
                  std::lround (1.4f * wscale.numerical_value_in (one))),
                1,
                8);
              const meters_t cr_sep =
                2200.0f * u::m * sscale.numerical_value_in (one);
              std::size_t added = 0;
              for (const auto& [btw, ni] : j_cands) {
                (void)btw;
                if (added >= max_add)
                  break;
                if (too_close (graph.places,
                               graph.nodes[ni].at,
                               src.period,
                               cr_sep,
                               [] (const RoutePlace& p) {
                                 return p.scale == PlaceScale::Macro;
                               }))
                  continue;
                const std::uint32_t pid =
                  add_place (PlaceKind::Crossroads,
                             lat.nearest_node (graph.nodes[ni].at),
                             2.5f * scale_factor[one],
                             0.0f * scale_factor[one],
                             false,
                             k_east_dir,
                             /*emergent=*/true);
                graph.places[pid].at = graph.nodes[ni].at;
                graph.places[pid].height = graph.nodes[ni].height;
                graph.places[pid].node = ni;
                graph.nodes[ni].place = pid;
                graph.nodes[ni].kind = RouteNodeKind::Place;
                ++added;
              }
            }
          }
        }

        void prune (Edges& macro_edges, const Adjacency& macro_adj) const {
          std::vector<std::uint32_t> order (macro_edges.size ());
          for (std::uint32_t i = 0; i < macro_edges.size (); ++i)
            order[i] = i;
          std::sort (order.begin (),
                     order.end (),
                     [&] (std::uint32_t a, std::uint32_t b) {
                       return macro_edges[a].flux < macro_edges[b].flux;
                     });
          scale_factor_t mean_flux = 0.0f * scale_factor[one];
          for (const GraphEdge& e : macro_edges)
            mean_flux += e.flux;
          mean_flux = macro_edges.empty ()
                        ? 1.0f * scale_factor[one]
                        : mean_flux / static_cast<float> (macro_edges.size ());
          const auto detour_cap =
            options.loop_detour_threshold.numerical_value_in (one);
          std::vector<meters_t> dist;
          std::vector<std::uint32_t> pe, pn;
          for (const std::uint32_t ei : order) {
            GraphEdge& e = macro_edges[ei];
            if (e.circuit || e.flux > 0.30f * mean_flux)
              continue;
            e.alive = false;
            graph_dijkstra (graph.nodes.size (),
                            macro_edges,
                            macro_adj,
                            e.u,
                            false,
                            dist,
                            pe,
                            pn);
            // Restore if disconnecting or if the detour would exceed threshold.
            if (!(dist[e.v] < k_unreachable) ||
                dist[e.v] > detour_cap * e.length_m)
              e.alive = true;
          }
        }
        std::vector<std::uint8_t> build_roads (const Edges& macro_edges,
                                               const Adjacency& macro_adj) {
          // The entire bus circuit stays paved, including low-traffic arcs.
          std::vector<bool> is_highway (macro_edges.size (), false);
          for (std::size_t ei = 0; ei < macro_edges.size (); ++ei)
            if (macro_edges[ei].circuit)
              is_highway[ei] = true;
          {
            std::vector<std::uint32_t> major_hubs;
            for (std::uint32_t ni = 0; ni < graph.nodes.size (); ++ni) {
              const std::uint32_t pi = graph.nodes[ni].place;
              if (pi != no_route_place &&
                  (graph.places[pi].kind == PlaceKind::Harbor ||
                   graph.places[pi].kind == PlaceKind::Village))
                major_hubs.push_back (ni);
            }
            // Connect each major hub to its 2 nearest reachable major hubs
            // along lowest-impedance edges to form a coherent arterial
            // backbone.
            std::vector<meters_t> dist;
            std::vector<std::uint32_t> pe, pn;
            for (std::size_t i = 0; i < major_hubs.size (); ++i) {
              const std::uint32_t nu = major_hubs[i];
              graph_dijkstra (graph.nodes.size (),
                              macro_edges,
                              macro_adj,
                              nu,
                              true,
                              dist,
                              pe,
                              pn);
              std::vector<std::pair<meters_t, std::uint32_t>> reach;
              for (std::size_t j = 0; j < major_hubs.size (); ++j) {
                if (i != j && dist[major_hubs[j]] < k_unreachable)
                  reach.push_back ({ dist[major_hubs[j]], major_hubs[j] });
              }
              std::sort (reach.begin (), reach.end ());
              const std::size_t links =
                std::min<std::size_t> (reach.size (), 2);
              const auto pave = [&] (std::uint32_t cur) {
                while (cur != nu && pe[cur] != no_route_node) {
                  is_highway[pe[cur]] = true;
                  cur = pn[cur];
                }
              };
              for (std::size_t k = 0; k < links; ++k)
                pave (reach[k].second);

              // Two nearby villages can both belong to the same remote
              // cluster. Give each reachable hub a paved way to the bus too.
              auto nearest = no_route_node;
              for (const GraphEdge& e : macro_edges) {
                if (!e.circuit)
                  break;
                if (dist[e.u] < k_unreachable &&
                    (nearest == no_route_node || dist[e.u] < dist[nearest]))
                  nearest = e.u;
              }
              if (nearest != no_route_node)
                pave (nearest);
            }
          }

          // Rank non-highway macro edges cleanly so the top ~58% form
          // CountryRoads and the quieter ~42% form ForestTracks (guaranteed
          // heavy-tailed ladder even when many side spurs share low flux).
          std::vector<std::size_t> non_hwy;
          for (std::size_t ei = 0; ei < macro_edges.size (); ++ei)
            if (macro_edges[ei].alive && !is_highway[ei])
              non_hwy.push_back (ei);
          std::sort (non_hwy.begin (),
                     non_hwy.end (),
                     [&] (std::size_t a, std::size_t b) {
                       if (macro_edges[a].flux != macro_edges[b].flux)
                         return macro_edges[a].flux < macro_edges[b].flux;
                       return macro_edges[a].length_m > macro_edges[b].length_m;
                     });
          std::vector<bool> is_forest_track (macro_edges.size (), false);
          const std::size_t track_count = non_hwy.size () * 42 / 100;
          for (std::size_t k = 0; k < track_count; ++k)
            is_forest_track[non_hwy[k]] = true;

          // Materialize surviving macro edges as RouteWays.
          std::vector<std::uint8_t> macro_wear (lat.size (), 0);
          for (std::size_t ei = 0; ei < macro_edges.size (); ++ei) {
            const GraphEdge& e = macro_edges[ei];
            if (!e.alive)
              continue;
            WayTier tier = WayTier::CountryRoad;
            if (is_highway[ei])
              tier = WayTier::Highway;
            else if (is_forest_track[ei])
              tier = WayTier::ForestTrack;

            RouteWay way;
            way.from = e.u;
            way.to = e.v;
            way.tier = tier;
            way.loop = e.u == e.v;
            if (e.circuit)
              ++graph.circuit_ways;
            way.flux = e.flux;
            way.points = unwrap_and_smooth (lat,
                                            e.lattice_nodes,
                                            src,
                                            way.loop,
                                            tier == WayTier::Highway ? 3 : 2);
            measure_way (way, src);
            graph.ways.push_back (std::move (way));

            const std::uint8_t wval = tier == WayTier::ForestTrack ? 2 : 3;
            for (const std::size_t n : e.lattice_nodes)
              macro_wear[n] = std::max (macro_wear[n], wval);
          }
          return macro_wear;
        }

        void place_trailheads () {
          const meters_t th_sep =
            2000.0f * u::m * sscale.numerical_value_in (one);
          const std::size_t n_places_pre = graph.places.size ();
          for (std::uint32_t pi = 0; pi < n_places_pre; ++pi) {
            const RoutePlace& p = graph.places[pi];
            if (p.kind != PlaceKind::Sanctuary &&
                p.kind != PlaceKind::Waterfall && p.kind != PlaceKind::Pass &&
                p.kind != PlaceKind::Summit)
              continue;
            if (p.node != no_route_node)
              continue;
            // Scan road polylines for the closest dry point to this upland
            // center.
            plan_position_t best_pt {};
            meters_t best_d = 5200.0f * u::m * sscale.numerical_value_in (one);
            bool found = false;
            for (const RouteWay& w : graph.ways) {
              if (w.tier != WayTier::Highway &&
                  w.tier != WayTier::CountryRoad &&
                  w.tier != WayTier::ForestTrack)
                continue;
              for (std::size_t i = 0; i < w.points.size (); i += 2) {
                const meters_t d = torus_dist (w.points[i], p.at, src.period);
                if (d < best_d) {
                  const std::size_t ln = lat.nearest_node (w.points[i]);
                  if (lat.dry (ln) &&
                      lat.steepness[ln] < 0.16f * terrain_slope[one]) {
                    best_d = d;
                    best_pt = w.points[i];
                    found = true;
                  }
                }
              }
            }
            if (!found || best_d < 350.0f * u::m)
              continue;
            if (too_close (graph.places,
                           best_pt,
                           src.period,
                           th_sep,
                           [] (const RoutePlace& q) {
                             return q.kind == PlaceKind::Trailhead ||
                                    q.scale == PlaceScale::Macro;
                           }))
              continue;
            const std::size_t th_ln = lat.nearest_node (best_pt);
            const std::uint32_t th_id =
              add_place (PlaceKind::Trailhead,
                         th_ln,
                         2.0f * scale_factor[one],
                         0.0f * scale_factor[one],
                         false,
                         plan_unit_direction (Vec2 (1.0f, 0.0f)),
                         /*emergent=*/true);
            graph.places[th_id].at = best_pt;
            graph.places[th_id].height = src.elevation_at (best_pt);
            const std::uint32_t nid =
              static_cast<std::uint32_t> (graph.nodes.size ());
            graph.places[th_id].node = nid;
            graph.nodes.push_back ({ RouteNodeKind::Trailhead,
                                     best_pt,
                                     graph.places[th_id].height,
                                     th_id });
            lattice_to_node[th_ln] = nid;
          }
        }
        std::vector<std::uint8_t> plan_roads () {
          const auto anchors = select_anchors ();
          auto jobs = route_neighbors (anchors);
          const auto backbone = route_backbone (anchors, jobs);
          mark_junctions (anchors, jobs, backbone);
          auto macro_edges = split_corridors (jobs, backbone);
          Adjacency macro_adj (graph.nodes.size ());
          for (std::uint32_t ei = 0; ei < macro_edges.size (); ++ei) {
            macro_adj[macro_edges[ei].u].push_back (ei);
            if (macro_edges[ei].v != macro_edges[ei].u)
              macro_adj[macro_edges[ei].v].push_back (ei);
          }
          reinforce (macro_edges, macro_adj);
          prune (macro_edges, macro_adj);
          auto wear = build_roads (macro_edges, macro_adj);
          place_trailheads ();
          return wear;
        }
        std::vector<std::uint8_t>
        trunk_trails (std::vector<std::uint8_t> macro_wear) {
          TrailGrid macro_trail_grid;
          macro_trail_grid.width = lat.width;
          macro_trail_grid.height = lat.height;
          macro_trail_grid.periodic = true;
          macro_trail_grid.origin = plan_position (0.0f, 0.0f);
          macro_trail_grid.sx = lat.sx;
          macro_trail_grid.sz = lat.sz;
          macro_trail_grid.elevation = lat.elevation;
          macro_trail_grid.water = lat.water;
          macro_trail_grid.river = lat.river;
          macro_trail_grid.catchment = lat.catchment;
          macro_trail_grid.sideslope = lat.steepness;
          macro_trail_grid.convexity = lat.convexity;
          macro_trail_grid.downhill = lat.downhill;
          macro_trail_grid.forest = lat.forest;
          macro_trail_grid.mire = lat.mire;
          macro_trail_grid.convivial_mult = lat.convivial_mult;
          macro_trail_grid.wear = std::move (macro_wear);
          MountainWalkerParams trunk_p;
          trunk_p.designed_grade = 0.11f * grade[one];
          trunk_p.max_grade = 0.34f * grade[one];
          trunk_p.persistence = 0.45f * proportion[one];
          trunk_p.half_rule_weight = 2.6f * scale_factor[one];
          trunk_p.trail_reuse = 0.34f * proportion[one];
          trunk_p.road_reuse = 0.55f * proportion[one];

          std::vector<std::uint32_t> trail_targets;
          for (std::uint32_t pi = 0; pi < graph.places.size (); ++pi) {
            if (graph.places[pi].node != no_route_node)
              continue;
            const PlaceKind k = graph.places[pi].kind;
            if (k == PlaceKind::Sanctuary || k == PlaceKind::Waterfall ||
                k == PlaceKind::Beach || k == PlaceKind::Meadow ||
                k == PlaceKind::Summit || k == PlaceKind::Pass ||
                k == PlaceKind::LakeOutlet)
              trail_targets.push_back (pi);
          }
          // Route high-attraction destinations first so secondary destinations
          // stigmergically merge onto earlier trunk trails.
          std::sort (trail_targets.begin (),
                     trail_targets.end (),
                     [&] (std::uint32_t a, std::uint32_t b) {
                       return graph.places[a].attraction >
                              graph.places[b].attraction;
                     });

          for (const std::uint32_t pi : trail_targets) {
            const std::size_t goal_l = lat.nearest_node (graph.places[pi].at);
            // Find nearest attached node (preferring Trailheads, Passes,
            // Villages, or existing Trail junctions).
            std::uint32_t best_src_n = no_route_node;
            meters_t best_d = k_unreachable;
            for (std::uint32_t ni = 0; ni < graph.nodes.size (); ++ni) {
              const meters_t d = torus_dist (
                graph.nodes[ni].at, graph.places[pi].at, src.period);
              const scale_factor_t bias =
                (graph.nodes[ni].kind == RouteNodeKind::Trailhead ? 0.78f
                 : graph.nodes[ni].kind == RouteNodeKind::Pass    ? 0.85f
                                                                  : 1.0f) *
                scale_factor[one];
              const meters_t weighted_d = d * bias.numerical_value_in (one);
              if (weighted_d < best_d) {
                best_d = weighted_d;
                best_src_n = ni;
              }
            }
            if (best_src_n == no_route_node)
              continue;
            const std::size_t start_l =
              lat.nearest_node (graph.nodes[best_src_n].at);
            const meters_t direct = lat.distance (start_l, goal_l);
            const meters_t budget = std::max (direct * 5.0f, 8000.0f * u::m);
            auto [path, cost] = route_mountain_trail (
              macro_trail_grid, start_l, goal_l, trunk_p, budget);
            if (path.size () < 2)
              continue;

            // Trim leading steps that already walk along road/trail tread,
            // starting from the last worn junction cell (clean Y-junction
            // branching!).
            std::size_t branch_idx = 0;
            for (std::size_t i = 0; i + 1 < path.size (); ++i) {
              if (macro_trail_grid.wear[path[i]] >= 2)
                branch_idx = i;
              else
                break;
            }
            std::vector<std::size_t> new_leg (path.begin () + branch_idx,
                                              path.end ());
            if (new_leg.size () < 2)
              continue;

            const std::uint32_t from_nid =
              branch_idx == 0 ? best_src_n
                              : get_or_create_node (new_leg.front (),
                                                    RouteNodeKind::Junction);
            const std::uint32_t to_nid =
              get_or_create_node (goal_l, RouteNodeKind::Place, pi);

            // Decide tier: gentle valley approaches to beaches/meadows can
            // become ForestTracks; alpine/waterfall routes become Trails; steep
            // summit spurs become FaintPaths.
            WayTier tier = WayTier::Trail;
            RouteWay way;
            way.from = from_nid;
            way.to = to_nid;
            way.flux = graph.places[pi].attraction;
            way.points = unwrap_and_smooth (lat, new_leg, src, false, 1);
            measure_way (way, src);
            if ((graph.places[pi].kind == PlaceKind::Beach ||
                 graph.places[pi].kind == PlaceKind::Meadow ||
                 graph.places[pi].kind == PlaceKind::LakeOutlet) &&
                way.max_grade <= 0.13f * grade[one])
              tier = WayTier::ForestTrack;
            else if (graph.places[pi].kind == PlaceKind::Summit &&
                     way.mean_grade > 0.15f * grade[one])
              tier = WayTier::FaintPath;
            way.tier = tier;
            graph.ways.push_back (std::move (way));

            const std::uint8_t mark = tier == WayTier::FaintPath ? 1 : 2;
            for (const std::size_t n : new_leg)
              macro_trail_grid.wear[n] =
                std::max (macro_trail_grid.wear[n], mark);
          }

          // Stitch neighboring Sanctuaries, Passes, and Waterfalls into long-
          // distance ridge/valley trunk loops (Kungsleden-style thru-trails).
          std::vector<std::uint32_t> scenic_nodes;
          for (std::uint32_t pi = 0; pi < graph.places.size (); ++pi) {
            const PlaceKind k = graph.places[pi].kind;
            if (graph.places[pi].node != no_route_node &&
                (k == PlaceKind::Sanctuary || k == PlaceKind::Pass ||
                 k == PlaceKind::Waterfall || k == PlaceKind::Trailhead))
              scenic_nodes.push_back (graph.places[pi].node);
          }
          const meters_t ridge_max =
            5500.0f * u::m * sscale.numerical_value_in (one);
          std::size_t trunk_links = 0;
          const std::size_t max_trunk_links =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       3.5f * wscale.numerical_value_in (one))),
                                     3,
                                     24);
          for (std::size_t i = 0;
               i < scenic_nodes.size () && trunk_links < max_trunk_links;
               ++i) {
            const std::uint32_t na = scenic_nodes[i];
            std::uint32_t best_nb = no_route_node;
            meters_t best_d = ridge_max;
            for (std::size_t j = i + 1; j < scenic_nodes.size (); ++j) {
              const std::uint32_t nb = scenic_nodes[j];
              const meters_t d =
                torus_dist (graph.nodes[na].at, graph.nodes[nb].at, src.period);
              if (d > 600.0f * u::m && d < best_d) {
                // Skip if already directly connected.
                bool direct = false;
                for (const RouteWay& w : graph.ways)
                  if ((w.from == na && w.to == nb) ||
                      (w.from == nb && w.to == na)) {
                    direct = true;
                    break;
                  }
                if (!direct) {
                  best_d = d;
                  best_nb = nb;
                }
              }
            }
            if (best_nb == no_route_node)
              continue;
            const std::size_t la = lat.nearest_node (graph.nodes[na].at);
            const std::size_t lb = lat.nearest_node (graph.nodes[best_nb].at);
            auto [path, cost] = route_mountain_trail (
              macro_trail_grid, la, lb, trunk_p, best_d * 4.2f);
            if (path.size () < 3)
              continue;
            RouteWay way;
            way.from = na;
            way.to = best_nb;
            way.tier = WayTier::Trail;
            way.flux = 1.3f * scale_factor[one];
            way.points = unwrap_and_smooth (lat, path, src, false, 1);
            measure_way (way, src);
            graph.ways.push_back (std::move (way));
            for (const std::size_t n : path)
              macro_trail_grid.wear[n] =
                std::max<std::uint8_t> (macro_trail_grid.wear[n], 2);
            ++trunk_links;
          }
          return std::move (macro_trail_grid.wear);
        }
        struct RegionalOutput {
          std::vector<RoutePlace> new_places;
          std::vector<RouteWay> new_ways;
          std::uint32_t hub_node = no_route_node;
        };
        static constexpr int tile_n = 192;
        TrailGrid regional_grid (const RoutePlace& hub,
                                 std::span<const std::uint8_t> wear) const {
          const meters_t step = std::max (options.regional_trail_spacing,
                                          std::max (src.sx, src.sz));
          const meters_t half_span = step * (tile_n * 0.5f);
          TrailGrid local;
          local.width = tile_n;
          local.height = tile_n;
          local.periodic = false;
          local.sx = step;
          local.sz = step;
          local.origin = hub.at - plan_displacement (half_span, half_span);
          const std::size_t N = static_cast<std::size_t> (tile_n) * tile_n;
          local.elevation.resize (N);
          local.water.resize (N);
          local.river.assign (N, 0.0f * scale_factor[one]);
          local.catchment.resize (N);
          local.sideslope.resize (N);
          local.convexity.assign (N, 0.0f * u::m);
          local.downhill.assign (N, k_zero_dir);
          local.forest.assign (N, 0.0f * map::forest_cover[one]);
          local.mire.assign (N, 0.0f * map::sphagnum_abundance[one]);
          local.convivial_mult.assign (N, 1.0f * scale_factor[one]);
          local.wear.assign (N, 0);
          local.avoid.assign (N, 0.0f * scale_factor[one]);

          for (int y = 0; y < tile_n; ++y) {
            for (int x = 0; x < tile_n; ++x) {
              const std::size_t idx = local.node (x, y);
              const plan_position_t p = local.pos (idx);
              local.elevation[idx] = src.elevation_at (p);
              const meters_t wd = src.water_depth_at (p);
              local.water[idx] = wd > 0.5f * u::m    ? MacroLattice::Deep
                                 : wd > 1e-3f * u::m ? MacroLattice::Shallow
                                                     : MacroLattice::Dry;
              const int sx_i = static_cast<int> (
                std::lround (static_cast<float> (x_of (p) / src.sx)));
              const int sz_i = static_cast<int> (
                std::lround (static_cast<float> (z_of (p) / src.sz)));
              const std::size_t sc = src.cell (sx_i, sz_i);
              const square_meters_t ca = src.drainage.contributing_area_at (sc);
              local.catchment[idx] = ca;
              if (local.water[idx] == MacroLattice::Dry && ca >= river_area)
                local.river[idx] =
                  (1.0f +
                   0.4f * cr::log2 (static_cast<float> (ca / river_area))) *
                  scale_factor[one];
              if (sc < src.cover.forest_cover.size ())
                local.forest[idx] = src.cover.forest_cover[sc];
              if (sc < src.cover.mire.size ())
                local.mire[idx] = src.cover.mire[sc];
              const std::size_t ml = lat.nearest_node (p);
              local.wear[idx] = wear[ml];
            }
          }

          // Local slopes, convexity, downhill vector.
          const meters_t diag_step = step * 1.41421356f;
          for (int y = 1; y + 1 < tile_n; ++y) {
            for (int x = 1; x + 1 < tile_n; ++x) {
              const std::size_t idx = local.node (x, y);
              const SurfaceElevation h0 = local.elevation[idx];
              slope_t max_s = 0.0f * terrain_slope[one];
              grade_t best_drop = 0.0f * grade[one];
              plan_direction_t down = k_zero_dir;
              for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                  if (dx == 0 && dy == 0)
                    continue;
                  const std::size_t o = local.node (x + dx, y + dy);
                  const meters_t run = (dx == 0 || dy == 0) ? step : diag_step;
                  const SurfaceElevation ho = local.elevation[o];
                  max_s = std::max (
                    max_s,
                    quantity_cast<terrain_slope> (rise_m (h0, ho) / run));
                  const grade_t drop =
                    quantity_cast<grade> (above_m (h0, ho) / run);
                  if (drop > best_drop) {
                    best_drop = drop;
                    const auto l = cr::hypot (static_cast<float> (dx),
                                              static_cast<float> (dy));
                    down = plan_unit_direction (Vec2 (dx / l, dy / l));
                  }
                }
              local.sideslope[idx] = max_s;
              local.downhill[idx] = down;
              const SurfaceElevation avg4 = surface_elevation_point (
                0.25f *
                (surface_elevation_value (
                   local.elevation[local.node (x + 1, y)]) +
                 surface_elevation_value (
                   local.elevation[local.node (x - 1, y)]) +
                 surface_elevation_value (
                   local.elevation[local.node (x, y + 1)]) +
                 surface_elevation_value (
                   local.elevation[local.node (x, y - 1)])) *
                u::m);
              local.convexity[idx] = above_m (h0, avg4);
            }
          }
          return local;
        }
        struct LocalStop {
          std::size_t idx = 0;
          PlaceKind kind = PlaceKind::Campsite;
          PlanningScore score = -1.0f * planning_score[one];
        };
        std::vector<LocalStop> excursion_stops (const TrailGrid& local) const {
          const meters_t step = local.sx;
          const meters_t half_span = step * (tile_n * 0.5f);
          // Elect 3 local convivial excursion stops inside this tile:
          // (a) a sheltered Campsite (flat, dry, near fresh water, off road)
          // (b) a local overlook / scenic spur (high convexity + relief)
          // (c) a sunlit glade / Meadow or shore stop.
          const std::size_t center_idx = local.node (tile_n / 2, tile_n / 2);
          LocalStop best_camp { 0,
                                PlaceKind::Campsite,
                                -1.0f * planning_score[one] };
          LocalStop best_spur { 0,
                                PlaceKind::ViewBench,
                                -1.0f * planning_score[one] };
          LocalStop best_glade { 0,
                                 PlaceKind::Meadow,
                                 -1.0f * planning_score[one] };

          const SurfaceElevation hub_h = local.elevation[center_idx];
          for (int y = 14; y < tile_n - 14; y += 2) {
            for (int x = 14; x < tile_n - 14; x += 2) {
              const std::size_t idx = local.node (x, y);
              if (local.water[idx] != MacroLattice::Dry ||
                  local.mire[idx] > 0.15f * map::sphagnum_abundance[one])
                continue;
              const meters_t dist_m = hypot (plan_displacement (
                (x - tile_n / 2) * step, (y - tile_n / 2) * step));
              if (dist_m < 320.0f * u::m || dist_m > half_span * 0.82f)
                continue;
              const slope_t ss = local.sideslope[idx];
              const SurfaceElevation hi = local.elevation[idx];
              const auto fc = local.forest[idx].numerical_value_in (one);

              // Campsite: flat, near creek/lake, sheltered, off main roads.
              if (ss < 0.08f * terrain_slope[one] && local.wear[idx] < 3) {
                bool near_water = false;
                for (int dy = -4; dy <= 4 && !near_water; dy += 2)
                  for (int dx = -4; dx <= 4 && !near_water; dx += 2) {
                    const std::size_t o = local.node (x + dx, y + dy);
                    if (local.water[o] != MacroLattice::Dry ||
                        local.catchment[o] >= 40000.0f * u::m * u::m)
                      near_water = true;
                  }
                if (near_water) {
                  const PlanningScore sc =
                    ((1.0f - ss.numerical_value_in (one) / 0.08f) + 0.5f * fc +
                     0.35f * (1.0f -
                              static_cast<float> (abs (dist_m - 950.0f * u::m) /
                                                  (1200.0f * u::m)))) *
                    planning_score[one];
                  if (sc > best_camp.score)
                    best_camp = { idx, PlaceKind::Campsite, sc };
                }
              }

              // Scenic spur / overlook: elevated above hub, convex spur,
              // climbable.
              if (above_m (hi, hub_h) > 18.0f * u::m &&
                  ss < 0.24f * terrain_slope[one]) {
                const PlanningScore sc =
                  (static_cast<float> (above_m (hi, hub_h) / (50.0f * u::m)) +
                   static_cast<float> (local.convexity[idx] / (1.0f * u::m)) *
                     0.35f +
                   (1.0f - fc) * 0.8f) *
                  planning_score[one];
                if (sc > best_spur.score)
                  best_spur = { idx, PlaceKind::ViewBench, sc };
              }

              // Sunlit glade / meadow on opposite side from spur.
              if (ss < 0.07f * terrain_slope[one] &&
                  local.forest[idx] < 0.38f * map::forest_cover[one] &&
                  local.wear[idx] < 3) {
                const PlanningScore sc =
                  ((1.0f - fc) + (1.0f - ss.numerical_value_in (one) / 0.07f) +
                   0.4f *
                     (1.0f - static_cast<float> (abs (dist_m - 750.0f * u::m) /
                                                 (1000.0f * u::m)))) *
                  planning_score[one];
                if (sc > best_glade.score)
                  best_glade = { idx, PlaceKind::Meadow, sc };
              }
            }
          }

          std::vector<LocalStop> stops;
          if (best_camp.score > 0.0f * planning_score[one])
            stops.push_back (best_camp);
          if (best_spur.score > 0.0f * planning_score[one] &&
              (stops.empty () ||
               hypot (local.pos (best_spur.idx) - local.pos (stops[0].idx)) >
                 350.0f * u::m))
            stops.push_back (best_spur);
          if (best_glade.score > 0.0f * planning_score[one]) {
            bool ok = true;
            for (const LocalStop& s : stops)
              if (hypot (local.pos (best_glade.idx) - local.pos (s.idx)) <
                  350.0f * u::m)
                ok = false;
            if (ok)
              stops.push_back (best_glade);
          }
          return stops;
        }
        void plan_region (const RoutePlace& hub,
                          std::span<const std::uint8_t> wear,
                          RegionalOutput& out) const {
          out.hub_node = hub.node;
          auto local = regional_grid (hub, wear);
          const auto stops = excursion_stops (local);
          if (stops.empty ())
            return;
          const std::size_t center_idx = local.node (tile_n / 2, tile_n / 2);
          // Route a regional convivial trail loop through the stops and back
          // to the hub, using directional persistence + half-rule + outbound
          // avoidance so the return leg traces a distinct path!
          MountainWalkerParams loc_p;
          loc_p.designed_grade = 0.09f * grade[one];
          loc_p.max_grade = 0.28f * grade[one];
          loc_p.persistence = 0.50f * proportion[one];
          loc_p.half_rule_weight = 3.0f * scale_factor[one];
          loc_p.trail_reuse = 0.40f * proportion[one];
          loc_p.road_reuse = 0.60f * proportion[one];

          std::vector<std::size_t> cycle_anchors { center_idx };
          for (const LocalStop& s : stops) {
            cycle_anchors.push_back (s.idx);
            RoutePlace rp;
            rp.kind = s.kind;
            rp.scale = default_place_scale (s.kind);
            rp.at = local.pos (s.idx);
            rp.height = src.elevation_at (rp.at);
            rp.attraction =
              (s.kind == PlaceKind::Campsite ? 1.3f : 1.1f) * scale_factor[one];
            rp.emergent = true;
            if (s.kind == PlaceKind::ViewBench ||
                s.kind == PlaceKind::Campsite) {
              const VistaReading vr = evaluate_vista (
                lat, vista_table, lat.nearest_node (rp.at), true);
              rp.regard = vr.regard;
              rp.facing = vr.best_dir;
              rp.has_facing = vr.has_vista;
            }
            out.new_places.push_back (rp);
          }
          cycle_anchors.push_back (center_idx);

          for (std::size_t leg = 0; leg + 1 < cycle_anchors.size (); ++leg) {
            const std::size_t a = cycle_anchors[leg];
            const std::size_t b = cycle_anchors[leg + 1];
            const meters_t direct = hypot (local.pos (b) - local.pos (a));
            auto [path, cost] =
              route_mountain_trail (local, a, b, loc_p, direct * 5.0f);
            if (path.size () < 3)
              continue;
            std::vector<plan_position_t> pts;
            pts.reserve (path.size ());
            for (const std::size_t n : path)
              pts.push_back (local.pos (n));
            RouteWay w;
            w.tier = (leg == 2 && stops.size () >= 2) ? WayTier::FaintPath
                                                      : WayTier::Trail;
            w.flux =
              (w.tier == WayTier::Trail ? 0.9f : 0.4f) * scale_factor[one];
            w.points = smooth_local_polyline (pts, src, 1);
            measure_way (w, src);
            // Add a steep fall-line FaintPath shortcut whenever a Trail
            // switched back or climbed steeply (second-author.md: graded
            // contour trail + scrambly shortcut coexisting!).
            if (w.tier == WayTier::Trail &&
                (w.switchbacks >= 1 || w.length > 1.35f * direct)) {
              MountainWalkerParams short_p = loc_p;
              short_p.designed_grade = 0.20f * grade[one];
              short_p.max_grade = 0.45f * grade[one];
              short_p.persistence = 0.08f * proportion[one];
              short_p.half_rule_weight = 0.0f * scale_factor[one];
              short_p.allow_steep_shortcut = true;
              auto [sp, sc] =
                route_mountain_trail (local, a, b, short_p, direct * 2.4f);
              if (sp.size () >= 3 && sp.size () < path.size () * 85 / 100) {
                std::vector<plan_position_t> spts;
                spts.reserve (sp.size ());
                for (const std::size_t n : sp)
                  spts.push_back (local.pos (n));
                RouteWay sw;
                sw.tier = WayTier::FaintPath;
                sw.flux = 0.35f * scale_factor[one];
                sw.points = smooth_local_polyline (spts, src, 1);
                measure_way (sw, src);
                out.new_ways.push_back (std::move (sw));
              }
            }
            out.new_ways.push_back (std::move (w));

            // Discourage the next leg from simply retracing this leg back so
            // the regional network forms a real loop!
            for (std::size_t k = 2; k + 2 < path.size (); ++k) {
              const int px = local.x_of (path[k]);
              const int py = local.y_of (path[k]);
              for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                  if (local.valid (px + dx, py + dy))
                    local.avoid[local.node (px + dx, py + dy)] +=
                      1.6f * scale_factor[one];
            }
          }
        }
        void regional_trails (std::span<const std::uint8_t> wear) {
          std::vector<std::uint32_t> region_hubs;
          for (std::uint32_t pi = 0; pi < graph.places.size (); ++pi) {
            const PlaceKind k = graph.places[pi].kind;
            if (graph.places[pi].node != no_route_node &&
                (k == PlaceKind::Trailhead || k == PlaceKind::Village ||
                 k == PlaceKind::Crossroads || k == PlaceKind::Harbor ||
                 k == PlaceKind::Pass))
              region_hubs.push_back (pi);
          }
          // Thin hubs so regional windows cover distinct valleys without
          // overlap.
          std::vector<std::uint32_t> selected_hubs;
          const meters_t hub_sep = 2800.0f * u::m;
          const std::size_t max_regions =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       3.5f * wscale.numerical_value_in (one))),
                                     3,
                                     20);
          for (const std::uint32_t pi : region_hubs) {
            if (selected_hubs.size () >= max_regions)
              break;
            bool ok = true;
            for (const std::uint32_t kept : selected_hubs)
              if (torus_dist (graph.places[pi].at,
                              graph.places[kept].at,
                              src.period) < hub_sep) {
                ok = false;
                break;
              }
            if (ok)
              selected_hubs.push_back (pi);
          }

          std::vector<RegionalOutput> reg_out (selected_hubs.size ());

          parallel_for (
            selected_hubs.size (), 1, [&] (std::size_t b0, std::size_t b1) {
              for (std::size_t ri = b0; ri < b1; ++ri)
                plan_region (
                  graph.places[selected_hubs[ri]], wear, reg_out[ri]);
            });

          // Merge regional outputs in deterministic region order.
          for (RegionalOutput& ro : reg_out) {
            std::vector<std::uint32_t> local_place_nodes;
            for (RoutePlace& rp : ro.new_places) {
              const std::uint32_t pid =
                static_cast<std::uint32_t> (graph.places.size ());
              const std::uint32_t nid =
                static_cast<std::uint32_t> (graph.nodes.size ());
              rp.node = nid;
              graph.places.push_back (rp);
              graph.nodes.push_back (
                { RouteNodeKind::Place, rp.at, rp.height, pid });
              local_place_nodes.push_back (nid);
            }
            for (RouteWay& rw : ro.new_ways) {
              if (rw.points.size () < 2)
                continue;
              // Snap endpoints to the nearest of {hub_node, local_place_nodes}.
              auto nearest_local = [&] (plan_position_t pt) {
                std::uint32_t best = ro.hub_node;
                meters_t bd = torus_dist (graph.nodes[best].at, pt, src.period);
                for (const std::uint32_t ln : local_place_nodes) {
                  const meters_t d =
                    torus_dist (graph.nodes[ln].at, pt, src.period);
                  if (d < bd) {
                    bd = d;
                    best = ln;
                  }
                }
                return best;
              };
              rw.from = nearest_local (rw.points.front ());
              rw.to = nearest_local (rw.points.back ());
              graph.ways.push_back (std::move (rw));
            }
          }
        }

        void place_benches () {
          struct BenchCand {
            plan_position_t at;
            std::size_t lnode;
            VistaReading vista;
            PlanningScore score;
          };
          std::vector<std::pair<plan_position_t, std::size_t>> bench_probes;
          for (const RouteWay& w : graph.ways) {
            if (w.tier == WayTier::Highway || w.points.size () < 4)
              continue;
            meters_t accum = 0.0f * u::m;
            const meters_t stride_m =
              w.tier == WayTier::Trail ? 260.0f * u::m : 420.0f * u::m;
            for (std::size_t i = 1; i + 1 < w.points.size (); ++i) {
              accum += hypot (w.points[i] - w.points[i - 1]);
              if (accum < stride_m)
                continue;
              accum = 0.0f * u::m;
              const std::size_t ln = lat.nearest_node (w.points[i]);
              if (!lat.dry (ln) ||
                  lat.steepness[ln] > 0.22f * terrain_slope[one])
                continue;
              if (above_m (lat.elevation[ln], sea_level) < 25.0f * u::m)
                continue;
              bench_probes.push_back ({ w.points[i], ln });
            }
          }
          // Cap probes deterministically so viewshed scans stay sub-second.
          if (bench_probes.size () > 400) {
            std::vector<std::pair<plan_position_t, std::size_t>> thinned;
            const std::size_t step = bench_probes.size () / 400;
            for (std::size_t i = 0; i < bench_probes.size ();
                 i += std::max<std::size_t> (1, step))
              thinned.push_back (bench_probes[i]);
            bench_probes = std::move (thinned);
          }
          std::vector<BenchCand> bench_cands (bench_probes.size ());
          parallel_for (
            bench_probes.size (), 4, [&] (std::size_t b0, std::size_t b1) {
              for (std::size_t i = b0; i < b1; ++i) {
                const VistaReading vr = evaluate_vista (
                  lat, vista_table, bench_probes[i].second, true);
                const meters_t elev_b =
                  above_m (lat.elevation[bench_probes[i].second], sea_level);
                const proportion_t flat =
                  (1.0f -
                   lat.steepness[bench_probes[i].second].numerical_value_in (
                     one) /
                     0.24f) *
                  proportion[one];
                bench_cands[i] = {
                  bench_probes[i].first,
                  bench_probes[i].second,
                  vr,
                  (vr.regard.numerical_value_in (one) *
                   (0.7f + 0.3f * flat.numerical_value_in (one)) *
                   (1.0f + static_cast<float> (elev_b / (400.0f * u::m)))) *
                    planning_score[one]
                };
              }
            });
          std::sort (bench_cands.begin (),
                     bench_cands.end (),
                     [] (const BenchCand& a, const BenchCand& b) {
                       return a.score != b.score ? a.score > b.score
                                                 : a.lnode < b.lnode;
                     });
          const std::size_t bench_limit =
            std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (
                                       7.5f * wscale.numerical_value_in (one))),
                                     6,
                                     80);
          const meters_t bench_sep =
            850.0f * u::m * sscale.numerical_value_in (one);
          std::size_t bench_kept = 0;
          for (const BenchCand& bc : bench_cands) {
            if (bench_kept >= bench_limit)
              break;
            if (!bc.vista.has_vista || bc.score <= 0.05f * planning_score[one])
              break;
            if (too_close (graph.places,
                           bc.at,
                           src.period,
                           bench_sep,
                           [] (const RoutePlace& p) {
                             return p.kind == PlaceKind::ViewBench;
                           }))
              continue;
            // Offset bench 3.5 m beside the way, facing directly toward its
            // best vista ray!
            const plan_position_t perch =
              bc.at + along (bc.vista.best_dir, 3.5f * u::m);
            if (src.water_depth_at (perch) > 1e-3f * u::m)
              continue;
            RoutePlace bp;
            bp.kind = PlaceKind::ViewBench;
            bp.scale = PlaceScale::Micro;
            bp.at = perch;
            bp.height = src.elevation_at (perch);
            bp.facing = bc.vista.best_dir;
            bp.has_facing = true;
            bp.attraction = 0.85f * scale_factor[one];
            bp.regard = bc.vista.regard;
            bp.emergent = true;
            const std::uint32_t pid =
              static_cast<std::uint32_t> (graph.places.size ());
            const std::uint32_t nid =
              static_cast<std::uint32_t> (graph.nodes.size ());
            bp.node = nid;
            graph.places.push_back (bp);
            graph.nodes.push_back (
              { RouteNodeKind::Place, bp.at, bp.height, pid });
            ++bench_kept;
          }
        }

        void place_gardens_and_fountains () {
          const std::size_t existing_places = graph.places.size ();
          for (std::uint32_t pi = 0; pi < existing_places; ++pi) {
            const PlaceKind k = graph.places[pi].kind;
            if (k != PlaceKind::Village && k != PlaceKind::Crossroads &&
                k != PlaceKind::Harbor)
              continue;
            const plan_position_t hub_at = graph.places[pi].at;
            // Place a Fountain right at the convivial square edge.
            {
              const plan_position_t fp =
                hub_at + plan_displacement (14.0f * u::m, 10.0f * u::m);
              if (src.water_depth_at (fp) <= 1e-3f * u::m) {
                RoutePlace f;
                f.kind = PlaceKind::Fountain;
                f.scale = PlaceScale::Micro;
                f.at = fp;
                f.height = src.elevation_at (fp);
                f.attraction = 1.05f * scale_factor[one];
                f.emergent = true;
                f.node = graph.places[pi].node;
                graph.places.push_back (f);
              }
            }
            // Search 55..150 m around hub for the flattest, driest, sunniest
            // pocket for a Garden, linked by a short FaintPath stroll.
            plan_position_t best_g = hub_at;
            PlanningScore best_g_score = -1.0f * planning_score[one];
            for (int a = 0; a < 12; ++a) {
              const radians_t ang = (2.0f * std::numbers::pi_v<float> *
                                     static_cast<float> (a) / 12.0f) *
                                    si::radian;
              const auto ca = cr::cos (ang.numerical_value_in (si::radian));
              const auto sa = cr::sin (ang.numerical_value_in (si::radian));
              for (const meters_t r :
                   { 65.0f * u::m, 105.0f * u::m, 145.0f * u::m }) {
                const plan_position_t cand =
                  hub_at + plan_displacement (ca * r, sa * r);
                if (src.water_depth_at (cand) > 1e-3f * u::m)
                  continue;
                const slope_t sl = src.slope_at (cand);
                if (sl > 0.08f * terrain_slope[one])
                  continue;
                const std::size_t ln = lat.nearest_node (cand);
                if (lat.mire[ln] > 0.15f * map::sphagnum_abundance[one])
                  continue;
                const PlanningScore sc =
                  ((1.0f - sl.numerical_value_in (one) / 0.08f) +
                   0.7f * (1.0f - lat.forest[ln].numerical_value_in (one))) *
                  planning_score[one];
                if (sc > best_g_score) {
                  best_g_score = sc;
                  best_g = cand;
                }
              }
            }
            if (best_g_score > 0.0f * planning_score[one] &&
                graph.places[pi].node != no_route_node) {
              RoutePlace g;
              g.kind = PlaceKind::Garden;
              g.scale = PlaceScale::Meso;
              g.at = best_g;
              g.height = src.elevation_at (best_g);
              g.attraction = 1.25f * scale_factor[one];
              g.emergent = true;
              const std::uint32_t gid =
                static_cast<std::uint32_t> (graph.places.size ());
              const std::uint32_t gnid =
                static_cast<std::uint32_t> (graph.nodes.size ());
              g.node = gnid;
              graph.places.push_back (g);
              graph.nodes.push_back (
                { RouteNodeKind::Place, g.at, g.height, gid });

              RouteWay stroll;
              stroll.from = graph.places[pi].node;
              stroll.to = gnid;
              stroll.tier = WayTier::FaintPath;
              stroll.flux = 0.6f * scale_factor[one];
              stroll.points = { hub_at,
                                hub_at + (best_g - hub_at) * 0.5f,
                                best_g };
              measure_way (stroll, src);
              graph.ways.push_back (std::move (stroll));
            }
          }
        }

        void place_cairns () {
          graph.rebuild_incidence ();
          for (std::uint32_t ni = 0; ni < graph.nodes.size (); ++ni) {
            if (graph.nodes[ni].place != no_route_place)
              continue;
            std::size_t trail_deg = 0;
            for (const std::uint32_t wi : graph.incident[ni])
              if (graph.ways[wi].tier == WayTier::Trail ||
                  graph.ways[wi].tier == WayTier::FaintPath)
                ++trail_deg;
            if (trail_deg >= 2) {
              RoutePlace wp;
              wp.kind = PlaceKind::Waypoint;
              wp.scale = PlaceScale::Micro;
              wp.at = graph.nodes[ni].at;
              wp.height = graph.nodes[ni].height;
              wp.attraction = 0.5f * scale_factor[one];
              wp.emergent = true;
              wp.node = ni;
              const std::uint32_t pid =
                static_cast<std::uint32_t> (graph.places.size ());
              graph.places.push_back (wp);
              graph.nodes[ni].place = pid;
            }
          }
        }
      };

      void assign_history (RouteGraph& graph, std::uint32_t seed) {
        graph.rebuild_incidence ();
        for (std::uint32_t pi = 0; pi < graph.places.size (); ++pi)
          roll_place_history (graph.places[pi], pi, seed);

        for (RouteWay& w : graph.ways) {
          age_t a_age = 150.0f * k_years;
          bool any_living = w.loop || w.tier == WayTier::Highway;
          age_t min_abandoned = inf_f * k_years;
          for (const std::uint32_t ni : { w.from, w.to }) {
            if (ni >= graph.nodes.size ())
              continue;
            const std::uint32_t pi = graph.nodes[ni].place;
            if (pi >= graph.places.size ())
              continue;
            a_age = std::max (a_age, graph.places[pi].founded);
            if (graph.places[pi].abandoned == 0.0f * k_years)
              any_living = true;
            else
              min_abandoned =
                std::min (min_abandoned, graph.places[pi].abandoned);
          }
          w.age = a_age;
          w.abandoned = (any_living || !(min_abandoned < inf_f * k_years))
                          ? 0.0f * k_years
                          : min_abandoned;
        }
      }

      void summarize (RouteGraph& graph) {
        RouteGraphReport& rep = graph.report;
        for (const RoutePlace& p : graph.places) {
          ++rep.places_by_kind[static_cast<std::size_t> (p.kind)];
          if (p.scale == PlaceScale::Macro)
            ++rep.macro_places;
          else if (p.scale == PlaceScale::Meso)
            ++rep.meso_places;
          else
            ++rep.micro_places;
          if (p.emergent)
            ++rep.emergent_places;
          if (p.node != no_route_node)
            ++rep.connected_places;
        }
        meters_f64_t trail_half_sum = 0.0 * u::m;
        meters_f64_t trail_len_sum = 0.0 * u::m;
        for (const RouteWay& w : graph.ways) {
          const std::size_t ti = static_cast<std::size_t> (w.tier);
          ++rep.ways_by_tier[ti];
          const meters_f64_t wl =
            static_cast<double> (meters_value (w.length)) * u::m;
          rep.length_by_tier[ti] += wl;
          rep.total_switchbacks += w.switchbacks;
          if (w.tier == WayTier::Trail) {
            trail_half_sum +=
              wl * static_cast<double> (
                     w.half_rule_compliance.numerical_value_in (one));
            trail_len_sum += wl;
          }
        }
        rep.trail_half_rule_compliance =
          (trail_len_sum > 0.0 * u::m
             ? static_cast<float> (trail_half_sum / trail_len_sum)
             : 1.0f) *
          proportion[one];
      }
    } // namespace rg
  } // namespace

  RouteGraph plan_route_graph (const TerrainDomain& domain,
                               std::span<const SurfaceElevation> elevations,
                               const FloodField& flood,
                               const DrainageGraph& drainage,
                               const RiverNetwork& rivers,
                               const RoadGround& ground,
                               square_meters_t river_area,
                               CellIndex home_base,
                               SurfaceElevation sea_level,
                               std::uint32_t seed,
                               const RoutePlanOptions& options) {
    MOPPE_PROFILE_ZONE ("plan_route_graph");
    using namespace rg;
    using Clock = std::chrono::steady_clock;
    const auto t_start = Clock::now ();
    auto elapsed = [] (Clock::time_point a, Clock::time_point b) {
      return std::chrono::duration<double> (b - a).count () * u::s;
    };

    const SourceGround src {
      .domain = domain,
      .heights = elevations,
      .flood = flood,
      .drainage = drainage,
      .cover = ground,
      .w = static_cast<int> (domain.width ()),
      .h = static_cast<int> (domain.height ()),
      .sx = domain.spacing_x (),
      .sz = domain.spacing_z (),
      .period = plan_extent (domain.period_x (), domain.period_z ()),
    };

    RouteGraph graph;
    graph.period = src.period;

    // ---- Stage A: Macro lattice & landscape readings ----
    MacroLattice lat = build_macro_lattice (
      src, river_area, sea_level, options.max_macro_lattice);
    const auto t_lattice = Clock::now ();

    Planner planner { src, lat, graph, options, river_area, sea_level };
    planner.select_places (home_base, rivers);
    const auto t_centers = Clock::now ();
    auto road_wear = planner.plan_roads ();
    const auto t_macro = Clock::now ();
    const auto wear = planner.trunk_trails (std::move (road_wear));
    if (options.generate_regional_trails)
      planner.regional_trails (wear);
    const auto t_trails = Clock::now ();
    if (options.generate_micro_stops) {
      planner.place_benches ();
      planner.place_gardens_and_fountains ();
      planner.place_cairns ();
    }
    graph.rebuild_incidence ();
    assign_history (graph, seed);
    const auto t_end = Clock::now ();
    summarize (graph);
    auto& rep = graph.report;
    rep.lattice_seconds = elapsed (t_start, t_lattice);
    rep.centers_seconds = elapsed (t_lattice, t_centers);
    rep.macro_seconds = elapsed (t_centers, t_macro);
    rep.trails_seconds = elapsed (t_macro, t_trails);
    rep.micro_seconds = elapsed (t_trails, t_end);
    rep.total_seconds = elapsed (t_start, t_end);

    return graph;
  }

  bool wants_convivial_route_graph (const TerrainDomain& domain) noexcept {
    if (const char* env = environment ("MOPPE_ROUTE_GRAPH")) {
      const std::string_view v (env);
      if (v == "0" || v == "false" || v == "off")
        return false;
      if (v == "1" || v == "true" || v == "on")
        return true;
    }
    return std::max (domain.period_x (), domain.period_z ()) >= 20000.0f * u::m;
  }

  RoadNetwork to_road_network (const RouteGraph& graph) {
    RoadNetwork out;
    std::vector<std::size_t> place_map (graph.places.size (),
                                        graph.places.size ());
    // Project Trailhead, primary Harbor -> Landing, LakeOutlets, and
    // Sanctuaries into RoadNetwork::places so existing landing, farm,
    // sanctuary, bus, and fingerpost systems stay fully wired.
    bool have_trailhead = false;
    bool have_landing = false;
    for (std::size_t i = 0; i < graph.places.size (); ++i) {
      const RoutePlace& p = graph.places[i];
      RoadPlace::Kind mapped = RoadPlace::Kind::Trailhead;
      bool keep = false;
      if (p.kind == PlaceKind::Trailhead && !have_trailhead) {
        mapped = RoadPlace::Kind::Trailhead;
        have_trailhead = true;
        keep = true;
      } else if (p.kind == PlaceKind::Harbor && !have_landing) {
        mapped = RoadPlace::Kind::Landing;
        have_landing = true;
        keep = true;
      } else if (p.kind == PlaceKind::LakeOutlet) {
        mapped = RoadPlace::Kind::LakeOutlet;
        keep = true;
      } else if (p.kind == PlaceKind::Sanctuary) {
        mapped = RoadPlace::Kind::Sanctuary;
        keep = true;
      }
      if (!keep)
        continue;
      place_map[i] = out.places.size ();
      out.places.push_back ({ .kind = mapped,
                              .at = p.at,
                              .height = p.height,
                              .founded = p.founded,
                              .abandoned = p.abandoned });
    }
    for (const auto& [a, b] : graph.sightlines) {
      if (a < place_map.size () && b < place_map.size () &&
          place_map[a] < out.places.size () &&
          place_map[b] < out.places.size ())
        out.sightlines.push_back ({ place_map[a], place_map[b] });
    }

    // Order ways by loop first, then tier hierarchy (Highway -> CountryRoad
    // -> ForestTrack -> Trail -> FaintPath) so road formation pins arteries
    // before subsidiary branches.
    std::vector<std::size_t> order (graph.ways.size ());
    for (std::size_t i = 0; i < graph.ways.size (); ++i)
      order[i] = i;
    std::ranges::stable_sort (std::span (order).subspan (graph.circuit_ways),
                              [&] (std::size_t a, std::size_t b) {
                                const RouteWay& wa = graph.ways[a];
                                const RouteWay& wb = graph.ways[b];
                                if (wa.loop != wb.loop)
                                  return wa.loop;
                                if (wa.tier != wb.tier)
                                  return static_cast<std::uint8_t> (wa.tier) <
                                         static_cast<std::uint8_t> (wb.tier);
                                return wa.flux > wb.flux;
                              });

    out.roads.reserve (order.size ());
    for (const std::size_t wi : order) {
      const RouteWay& w = graph.ways[wi];
      if (w.points.size () < 2)
        continue;
      const bool built = w.tier == WayTier::Highway ||
                         w.tier == WayTier::CountryRoad ||
                         w.tier == WayTier::ForestTrack;
      const auto traffic =
        std::max<std::uint32_t> (1u,
                                 static_cast<std::uint32_t> (std::lround (
                                   w.flux.numerical_value_in (one) * 4.0f)));
      if (wi > 0 && wi < graph.circuit_ways) {
        // Each arc starts in the base tile. Translate the whole arc to
        // the previous junction's image, omitting the shared sample.
        Road& loop = out.roads.front ();
        const auto shift = loop.points.back () - w.points.front ();
        for (std::size_t i = 1; i < w.points.size (); ++i)
          loop.points.push_back (w.points[i] + shift);
        loop.heights.insert (
          loop.heights.end (), w.heights.begin () + 1, w.heights.end ());
        loop.traffic = std::max (loop.traffic, traffic);
        loop.age = std::max (loop.age, w.age);
        continue;
      }
      Road r;
      r.kind = built ? Road::Kind::Road : Road::Kind::Footpath;
      r.tier = w.tier;
      r.points = w.points;
      r.heights = w.heights;
      r.traffic = traffic;
      r.age = w.age;
      r.abandoned = w.abandoned;
      r.loop = w.loop || wi < graph.circuit_ways;
      out.roads.push_back (std::move (r));
    }
    return out;
  }

  RouteGraph
  enrich_convivial_route_graph (const TerrainDomain& domain,
                                std::span<const SurfaceElevation> elevations,
                                const FloodField& flood,
                                const DrainageGraph& drainage,
                                const RiverNetwork& rivers,
                                const RoadGround& ground,
                                const RoadNetwork& roads,
                                square_meters_t river_area,
                                SurfaceElevation sea_level,
                                std::uint32_t seed) {
    MOPPE_PROFILE_ZONE ("enrich_convivial_route_graph");
    using namespace rg;
    const SourceGround src {
      .domain = domain,
      .heights = elevations,
      .flood = flood,
      .drainage = drainage,
      .cover = ground,
      .w = static_cast<int> (domain.width ()),
      .h = static_cast<int> (domain.height ()),
      .sx = domain.spacing_x (),
      .sz = domain.spacing_z (),
      .period = plan_extent (domain.period_x (), domain.period_z ()),
    };

    RouteGraph graph;
    graph.period = src.period;
    const MacroLattice lat =
      build_macro_lattice (src, river_area, sea_level, 256);
    const scale_factor_t wscale = world_scale (src.period);
    const scale_factor_t sscale = spacing_scale (wscale);
    const auto wscale_f = wscale.numerical_value_in (one);
    const auto sscale_f = sscale.numerical_value_in (one);
    const meters_t vista_reach =
      std::min (6500.0f * u::m, 3200.0f * u::m * sscale_f);
    const VistaTable vista_table (lat, vista_reach);

    const std::vector<bool> paved = paved_roads (roads);

    // 1. Copy existing RoadNetwork places into RouteGraph.
    for (std::size_t i = 0; i < roads.places.size (); ++i) {
      const RoadPlace& rp = roads.places[i];
      PlaceKind pk = PlaceKind::Trailhead;
      if (rp.kind == RoadPlace::Kind::Landing)
        pk = PlaceKind::Harbor;
      else if (rp.kind == RoadPlace::Kind::LakeOutlet)
        pk = PlaceKind::LakeOutlet;
      else if (rp.kind == RoadPlace::Kind::Sanctuary)
        pk = PlaceKind::Sanctuary;
      const std::uint32_t pid =
        static_cast<std::uint32_t> (graph.places.size ());
      const std::uint32_t nid =
        static_cast<std::uint32_t> (graph.nodes.size ());
      RoutePlace p;
      p.kind = pk;
      p.scale = default_place_scale (pk);
      p.at = rp.at;
      p.height = rp.height;
      p.founded = rp.founded;
      p.abandoned = rp.abandoned;
      p.attraction = 2.5f * scale_factor[one];
      p.node = nid;
      if (pk == PlaceKind::Sanctuary) {
        const VistaReading vr =
          evaluate_vista (lat, vista_table, lat.nearest_node (p.at), true);
        p.regard = vr.regard;
        p.facing = vr.best_dir;
        p.has_facing = vr.has_vista;
      }
      graph.places.push_back (p);
      graph.nodes.push_back ({ pk == PlaceKind::Trailhead
                                 ? RouteNodeKind::Trailhead
                                 : RouteNodeKind::Place,
                               p.at,
                               p.height,
                               pid });
    }
    for (const auto& [a, b] : roads.sightlines)
      graph.sightlines.push_back (
        { static_cast<std::uint32_t> (a), static_cast<std::uint32_t> (b) });

    // 2. Copy existing RoadNetwork ways.
    for (std::size_t ri = 0; ri < roads.roads.size (); ++ri) {
      const Road& r = roads.roads[ri];
      if (r.points.size () < 2)
        continue;
      const std::uint32_t from_n =
        static_cast<std::uint32_t> (graph.nodes.size ());
      graph.nodes.push_back ({ RouteNodeKind::Junction,
                               r.points.front (),
                               r.heights.empty ()
                                 ? src.elevation_at (r.points.front ())
                                 : r.heights.front (),
                               no_route_place });
      const std::uint32_t to_n =
        static_cast<std::uint32_t> (graph.nodes.size ());
      graph.nodes.push_back ({ RouteNodeKind::Junction,
                               r.points.back (),
                               r.heights.empty ()
                                 ? src.elevation_at (r.points.back ())
                                 : r.heights.back (),
                               no_route_place });
      RouteWay w;
      w.from = from_n;
      w.to = to_n;
      if (r.tier != WayTier::Count)
        w.tier = r.tier;
      else if (r.kind == Road::Kind::Footpath)
        w.tier = WayTier::Trail;
      else
        w.tier = (r.loop || (ri < paved.size () && paved[ri]))
                   ? WayTier::Highway
                   : WayTier::CountryRoad;
      w.loop = r.loop;
      w.flux = std::max (0.5f, static_cast<float> (r.traffic) * 0.25f) *
               scale_factor[one];
      w.age = r.age;
      w.abandoned = r.abandoned;
      w.points = r.points;
      w.heights = r.heights;
      graph.ways.push_back (std::move (w));
    }

    // 3. Oriented ViewBenches along existing roads and footpaths.
    {
      struct BenchCand {
        plan_position_t at;
        std::size_t lnode;
        VistaReading vista;
        PlanningScore score;
      };
      std::vector<std::pair<plan_position_t, std::size_t>> probes;
      for (const RouteWay& w : graph.ways) {
        if (w.points.size () < 4)
          continue;
        meters_t accum = 0.0f * u::m;
        const meters_t stride_m =
          w.tier == WayTier::Trail ? 220.0f * u::m : 360.0f * u::m;
        for (std::size_t i = 1; i + 1 < w.points.size (); ++i) {
          accum += hypot (w.points[i] - w.points[i - 1]);
          if (accum < stride_m)
            continue;
          accum = 0.0f * u::m;
          const std::size_t ln = lat.nearest_node (w.points[i]);
          if (!lat.dry (ln) || lat.steepness[ln] > 0.22f * terrain_slope[one])
            continue;
          if (above_m (lat.elevation[ln], sea_level) < 12.0f * u::m)
            continue;
          probes.push_back ({ w.points[i], ln });
        }
      }
      if (probes.size () > 240) {
        std::vector<std::pair<plan_position_t, std::size_t>> thinned;
        const std::size_t step = probes.size () / 240;
        for (std::size_t i = 0; i < probes.size ();
             i += std::max<std::size_t> (1, step))
          thinned.push_back (probes[i]);
        probes = std::move (thinned);
      }
      std::vector<BenchCand> cands (probes.size ());
      parallel_for (probes.size (), 4, [&] (std::size_t b0, std::size_t b1) {
        for (std::size_t i = b0; i < b1; ++i) {
          const VistaReading vr =
            evaluate_vista (lat, vista_table, probes[i].second, true);
          const meters_t elev_b =
            above_m (lat.elevation[probes[i].second], sea_level);
          cands[i] = { probes[i].first,
                       probes[i].second,
                       vr,
                       (vr.regard.numerical_value_in (one) *
                        (1.0f +
                         static_cast<float> (elev_b / (300.0f * u::m)))) *
                         planning_score[one] };
        }
      });
      std::sort (cands.begin (),
                 cands.end (),
                 [] (const BenchCand& a, const BenchCand& b) {
                   return a.score != b.score ? a.score > b.score
                                             : a.lnode < b.lnode;
                 });
      const std::size_t limit = std::clamp<std::size_t> (
        static_cast<std::size_t> (std::lround (10.0f * wscale_f)), 4, 32);
      const meters_t sep = 600.0f * u::m * sscale_f;
      std::size_t kept = 0;
      for (const BenchCand& bc : cands) {
        if (kept >= limit)
          break;
        if (!bc.vista.has_vista || bc.score <= 0.02f * planning_score[one])
          break;
        if (too_close (
              graph.places, bc.at, src.period, sep, [] (const RoutePlace& p) {
                return p.kind == PlaceKind::ViewBench;
              }))
          continue;
        const plan_position_t perch =
          bc.at + along (bc.vista.best_dir, 5.2f * u::m);
        if (src.water_depth_at (perch) > 1e-3f * u::m ||
            src.slope_at (perch) > 0.24f * terrain_slope[one])
          continue;
        RoutePlace bp;
        bp.kind = PlaceKind::ViewBench;
        bp.scale = PlaceScale::Micro;
        bp.at = perch;
        bp.height = src.elevation_at (perch);
        bp.facing = bc.vista.best_dir;
        bp.has_facing = true;
        bp.attraction = 0.85f * scale_factor[one];
        bp.regard = bc.vista.regard;
        bp.emergent = true;
        graph.places.push_back (bp);
        ++kept;
      }
    }

    // 4. Gardens & Fountains near living Harbors and LakeOutlets.
    const std::size_t base_places = graph.places.size ();
    for (std::size_t pi = 0; pi < base_places; ++pi) {
      const RoutePlace& hub = graph.places[pi];
      if (hub.kind != PlaceKind::Harbor && hub.kind != PlaceKind::LakeOutlet &&
          hub.kind != PlaceKind::Trailhead)
        continue;
      if (hub.abandoned > 0.0f * k_years)
        continue;
      // Fountain near the hub square.
      for (int a = 0; a < 8; ++a) {
        const radians_t ang =
          (2.0f * std::numbers::pi_v<float> * static_cast<float> (a) / 8.0f) *
          si::radian;
        const plan_position_t fp =
          hub.at +
          plan_displacement (
            cr::cos (ang.numerical_value_in (si::radian)) * 18.0f * u::m,
            cr::sin (ang.numerical_value_in (si::radian)) * 18.0f * u::m);
        if (src.water_depth_at (fp) <= 1e-3f * u::m &&
            src.slope_at (fp) <= 0.10f * terrain_slope[one]) {
          RoutePlace f;
          f.kind = PlaceKind::Fountain;
          f.scale = PlaceScale::Micro;
          f.at = fp;
          f.height = src.elevation_at (fp);
          f.attraction = 1.05f * scale_factor[one];
          f.emergent = true;
          graph.places.push_back (f);
          break;
        }
      }
      // Garden in a flat sunny pocket 45..110 m away.
      plan_position_t best_g = hub.at;
      PlanningScore best_g_score = -1.0f * planning_score[one];
      for (int a = 0; a < 12; ++a) {
        const radians_t ang =
          (2.0f * std::numbers::pi_v<float> * static_cast<float> (a) / 12.0f) *
          si::radian;
        const auto ca = cr::cos (ang.numerical_value_in (si::radian));
        const auto sa = cr::sin (ang.numerical_value_in (si::radian));
        for (const meters_t r : { 50.0f * u::m, 85.0f * u::m, 115.0f * u::m }) {
          const plan_position_t cand =
            hub.at + plan_displacement (ca * r, sa * r);
          if (src.water_depth_at (cand) > 1e-3f * u::m)
            continue;
          const slope_t sl = src.slope_at (cand);
          if (sl > 0.08f * terrain_slope[one])
            continue;
          const std::size_t ln = lat.nearest_node (cand);
          if (lat.mire[ln] > 0.15f * map::sphagnum_abundance[one])
            continue;
          const PlanningScore sc =
            ((1.0f - sl.numerical_value_in (one) / 0.08f) +
             0.7f * (1.0f - lat.forest[ln].numerical_value_in (one))) *
            planning_score[one];
          if (sc > best_g_score) {
            best_g_score = sc;
            best_g = cand;
          }
        }
      }
      if (best_g_score > 0.0f * planning_score[one]) {
        RoutePlace g;
        g.kind = PlaceKind::Garden;
        g.scale = PlaceScale::Meso;
        g.at = best_g;
        g.height = src.elevation_at (best_g);
        g.attraction = 1.25f * scale_factor[one];
        g.emergent = true;
        graph.places.push_back (g);
      }
    }

    // 5. Sheltered Campsites near water along footpaths and remote valleys.
    {
      const std::size_t camp_limit = std::clamp<std::size_t> (
        static_cast<std::size_t> (std::lround (4.0f * wscale_f)), 2, 12);
      const meters_t camp_sep = 1100.0f * u::m * sscale_f;
      std::size_t camps = 0;
      for (const RouteWay& w : graph.ways) {
        if (camps >= camp_limit)
          break;
        if (w.tier != WayTier::Trail || w.points.size () < 6)
          continue;
        for (std::size_t i = 3; i + 3 < w.points.size () && camps < camp_limit;
             i += std::max<std::size_t> (4, w.points.size () / 5)) {
          const plan_position_t cand = w.points[i];
          const std::size_t ln = lat.nearest_node (cand);
          if (!lat.dry (ln) || lat.steepness[ln] > 0.09f * terrain_slope[one] ||
              lat.mire[ln] > 0.15f * map::sphagnum_abundance[one])
            continue;
          if (too_close (graph.places,
                         cand,
                         src.period,
                         camp_sep,
                         [] (const RoutePlace& p) {
                           return p.kind == PlaceKind::Campsite ||
                                  p.scale == PlaceScale::Macro;
                         }))
            continue;
          const VistaReading vr = evaluate_vista (lat, vista_table, ln, true);
          RoutePlace cp;
          cp.kind = PlaceKind::Campsite;
          cp.scale = PlaceScale::Micro;
          cp.at = cand + along (vr.best_dir, 8.0f * u::m);
          if (src.water_depth_at (cp.at) > 1e-3f * u::m ||
              src.slope_at (cp.at) > 0.11f * terrain_slope[one])
            continue;
          cp.height = src.elevation_at (cp.at);
          cp.facing = vr.best_dir;
          cp.has_facing = vr.has_vista;
          cp.attraction = 1.3f * scale_factor[one];
          cp.regard = vr.regard;
          cp.emergent = true;
          graph.places.push_back (cp);
          ++camps;
        }
      }
    }

    // 6. Waterfalls from RiverNetwork.
    {
      const std::size_t wf_limit = std::clamp<std::size_t> (
        static_cast<std::size_t> (std::lround (3.0f * wscale_f)), 2, 16);
      const meters_t wf_sep = 900.0f * u::m * sscale_f;
      std::size_t wfs = 0;
      for (const Waterfall& wf : rivers.waterfalls) {
        if (wfs >= wf_limit)
          break;
        const int fx = static_cast<int> (wf.foot_cell.value % domain.width ());
        const int fz = static_cast<int> (wf.foot_cell.value / domain.width ());
        const plan_position_t wf_pos = plan_position (fx * src.sx, fz * src.sz);
        if (too_close (graph.places,
                       wf_pos,
                       src.period,
                       wf_sep,
                       [] (const RoutePlace& p) {
                         return p.kind == PlaceKind::Waterfall;
                       }))
          continue;
        RoutePlace wp;
        wp.kind = PlaceKind::Waterfall;
        wp.scale = PlaceScale::Meso;
        wp.at = wf_pos;
        wp.height = src.elevation_at (wf_pos);
        wp.attraction = 1.9f * scale_factor[one];
        graph.places.push_back (wp);
        ++wfs;
      }
    }

    graph.rebuild_incidence ();
    for (std::uint32_t pi = 0; pi < graph.places.size (); ++pi)
      if (graph.places[pi].founded == 0.0f * k_years)
        roll_place_history (graph.places[pi], pi, seed ^ 0x4c17u);
    return graph;
  }
}
