#include <moppe/correct_math.hh>
#include <moppe/environment.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/tile_refinement.hh>
#include <moppe/terrain/world_recipe.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numbers>
#include <vector>

using namespace moppe;
using namespace moppe::terrain;

namespace {
  struct SlopeSummary {
    degrees_t mean = 0.0f * u::deg;
    degrees_t p50 = 0.0f * u::deg;
    degrees_t p90 = 0.0f * u::deg;
    degrees_t p95 = 0.0f * u::deg;
    meters_t relief = 0.0f * u::m;
  };

  SlopeSummary measure_slopes (const TerrainDomain& domain,
                               std::span<const SurfaceElevation> heights) {
    const std::size_t width = domain.width ();
    const std::size_t height = domain.height ();
    const meters_t two_dx = 2.0f * domain.spacing_x ();
    const meters_t two_dz = 2.0f * domain.spacing_z ();
    std::vector<degrees_t> slopes;
    slopes.reserve (domain.size ());
    SurfaceElevation min_h = heights.front ();
    SurfaceElevation max_h = heights.front ();
    double sum_deg = 0.0;
    for (std::size_t z = 0; z < height; ++z) {
      const std::size_t zn = (z + height - 1) % height;
      const std::size_t zs = (z + 1) % height;
      for (std::size_t x = 0; x < width; ++x) {
        const std::size_t xw = (x + width - 1) % width;
        const std::size_t xe = (x + 1) % width;
        const SurfaceElevation h = heights[z * width + x];
        min_h = std::min (min_h, h);
        max_h = std::max (max_h, h);
        const grade_t gx =
          ((heights[z * width + xe] - heights[z * width + xw]) / two_dx)
            .numerical_value_in (one) *
          grade[one];
        const grade_t gz =
          ((heights[zs * width + x] - heights[zn * width + x]) / two_dz)
            .numerical_value_in (one) *
          grade[one];
        const float mag =
          cr::hypot (gx.numerical_value_in (one), gz.numerical_value_in (one));
        const degrees_t deg =
          cr::atan2 (mag, 1.0f) * (180.0f / std::numbers::pi_v<float>)*u::deg;
        slopes.push_back (deg);
        sum_deg += static_cast<double> (deg.numerical_value_in (u::deg));
      }
    }
    std::sort (slopes.begin (), slopes.end ());
    const auto quantile = [&slopes] (std::size_t permille) {
      return slopes[(slopes.size () - 1) * permille / 1000];
    };
    return {
      .mean =
        static_cast<float> (sum_deg / static_cast<double> (slopes.size ())) *
        u::deg,
      .p50 = quantile (500),
      .p90 = quantile (900),
      .p95 = quantile (950),
      .relief = quantity_cast<isq::length> (max_h - min_h),
    };
  }

  meters_t measure_rmse (std::span<const SurfaceElevation> a,
                         std::span<const SurfaceElevation> b) {
    double sum_sq = 0.0;
    for (std::size_t i = 0; i < a.size (); ++i) {
      const double diff =
        meters_f64_t (quantity_cast<isq::length> (a[i] - b[i]))
          .numerical_value_in (u::m);
      sum_sq += diff * diff;
    }
    return static_cast<float> (
             std::sqrt (sum_sq / static_cast<double> (a.size ()))) *
           u::m;
  }

  // Mean periodic lateral distance from each refined main-channel cell (top
  // 2% contributing area) to the nearest ground-truth main-channel cell.
  meters_t measure_channel_offset (const TerrainDomain& domain,
                                   const DrainageGraph& truth_drainage,
                                   const DrainageGraph& refined_drainage) {
    const std::size_t n = domain.size ();
    const std::size_t width = domain.width ();
    const std::size_t height = domain.height ();
    std::vector<square_meters_t> truth_areas (n);
    std::vector<square_meters_t> refined_areas (n);
    for (std::size_t i = 0; i < n; ++i) {
      truth_areas[i] = truth_drainage.contributing_area_at (i);
      refined_areas[i] = refined_drainage.contributing_area_at (i);
    }
    const std::size_t cut = (n - 1) * 980 / 1000;
    std::nth_element (
      truth_areas.begin (), truth_areas.begin () + cut, truth_areas.end ());
    std::nth_element (refined_areas.begin (),
                      refined_areas.begin () + cut,
                      refined_areas.end ());
    const square_meters_t truth_cut = truth_areas[cut];
    const square_meters_t refined_cut = refined_areas[cut];

    std::vector<std::pair<std::size_t, std::size_t>> truth_cells;
    for (std::size_t z = 0; z < height; ++z)
      for (std::size_t x = 0; x < width; ++x)
        if (truth_drainage.contributing_area_at (z * width + x) >= truth_cut)
          truth_cells.emplace_back (x, z);

    double total_m = 0.0;
    std::size_t count = 0;
    const meters_t sx = domain.spacing_x ();
    const meters_t sz = domain.spacing_z ();
    for (std::size_t z = 0; z < height; ++z)
      for (std::size_t x = 0; x < width; ++x) {
        if (refined_drainage.contributing_area_at (z * width + x) < refined_cut)
          continue;
        meters_t best = 1.0e9f * u::m;
        for (const auto& [tx, tz] : truth_cells) {
          const std::size_t dx_raw = x > tx ? x - tx : tx - x;
          const std::size_t dz_raw = z > tz ? z - tz : tz - z;
          const std::size_t dx = std::min (dx_raw, width - dx_raw);
          const std::size_t dz = std::min (dz_raw, height - dz_raw);
          const meters_t dist =
            cr::hypot (static_cast<float> (dx) * meters_value (sx),
                       static_cast<float> (dz) * meters_value (sz)) *
            u::m;
          best = std::min (best, dist);
        }
        total_m += static_cast<double> (meters_value (best));
        ++count;
      }
    return count > 0
             ? static_cast<float> (total_m / static_cast<double> (count)) * u::m
             : 0.0f * u::m;
  }
}

MOPPE_TEST (tile_refinement_preserves_linear_ramp_with_zero_phase_shift) {
  constexpr std::size_t fine_n = 64;
  constexpr std::size_t factor = 4;
  constexpr meters_t spacing = 2.44140625f * u::m;
  const TerrainDomain fine_domain (fine_n, fine_n, spacing, spacing);
  spatial::LargeVector<SurfaceElevation> ramp (fine_domain.size ());
  for (std::size_t z = 0; z < fine_n; ++z)
    for (std::size_t x = 0; x < fine_n; ++x) {
      // Smooth periodic ridge/valley wave with non-zero local slope.
      const float phase_x =
        2.0f * std::numbers::pi_v<float> * static_cast<float> (x) / fine_n;
      const float phase_z =
        2.0f * std::numbers::pi_v<float> * static_cast<float> (z) / fine_n;
      ramp[z * fine_n + x] = surface_elevation_point (
        (100.0f + 12.0f * cr::sin (phase_x) + 8.0f * cr::cos (phase_z)) * u::m);
    }
  const ElevationMap fine_map (fine_domain, std::move (ramp));
  const ElevationMap coarse_map = downsample_elevation (fine_map, factor);
  const auto& coarse_h = spatial::get<surface_elevation> (coarse_map);

  // Zero-step refinement verifies exact honesty projection and pinned seams
  // directly on the bicubic surface.
  TileRefinementParameters params;
  params.factor = factor;
  params.steps = iteration_count (0);
  const TileBounds left { 0, 0, 8, 16 };
  const TileBounds right { 8, 0, 8, 16 };
  const TileRefinementResult a =
    refine_tile (coarse_map.domain (), coarse_h, left, params);
  const TileRefinementResult b =
    refine_tile (coarse_map.domain (), coarse_h, right, params);

  MOPPE_CHECK (a.max_honesty_error < 1e-4f * u::m);
  MOPPE_CHECK (b.max_honesty_error < 1e-4f * u::m);
  MOPPE_CHECK (a.max_edge_pin_error < 1e-5f * u::m);
  MOPPE_CHECK (b.max_edge_pin_error < 1e-5f * u::m);
  // Across the seam between tile A (last column) and tile B (first column),
  // heights agree with the smooth shared bicubic curve to floating precision.
  const std::size_t fine_w = left.coarse_width * factor;
  const std::size_t fine_h = left.coarse_height * factor;
  for (std::size_t z = 0; z < fine_h; ++z) {
    const meters_t actual_step = quantity_cast<isq::length> (
      b.heights[z * fine_w] - a.heights[z * fine_w + (fine_w - 1)]);
    const meters_t bicubic_step = quantity_cast<isq::length> (
      b.bicubic_baseline[z * fine_w] -
      a.bicubic_baseline[z * fine_w + (fine_w - 1)]);
    MOPPE_CHECK (mp_units::abs (actual_step - bicubic_step) < 1e-5f * u::m);
  }
}

MOPPE_TEST (tile_refinement_stays_bounded_and_spike_free_on_sheer_cliff) {
  constexpr std::size_t coarse_n = 32;
  constexpr std::size_t factor = 4;
  constexpr meters_t spacing = 78.125f * u::m;
  const TerrainDomain coarse_domain (coarse_n, coarse_n, spacing, spacing);
  std::vector<SurfaceElevation> coarse_h (coarse_domain.size ());
  for (std::size_t z = 0; z < coarse_n; ++z)
    for (std::size_t x = 0; x < coarse_n; ++x) {
      // Sheer 260 m escarpment & deep slot canyon running right into a tile
      // corner to stress-test honesty projection against egg-carton spikes.
      const bool high_plateau = x < 16 && z < 16;
      const bool canyon = x == 15 || z == 15;
      const float h = canyon ? 100.0f : (high_plateau ? 360.0f : 100.0f);
      coarse_h[z * coarse_n + x] = surface_elevation_point (h * u::m);
    }

  TileRefinementParameters params;
  params.factor = factor;
  params.steps = iteration_count (4);
  params.pin_edges = true;
  const TileBounds bounds { 0, 0, 16, 16 };
  const TileRefinementResult tile =
    refine_tile (coarse_domain, coarse_h, bounds, params);

  MOPPE_CHECK (tile.max_honesty_error < 1e-4f * u::m);
  MOPPE_CHECK (tile.max_edge_pin_error < 1e-5f * u::m);
  const std::size_t fine_n = bounds.coarse_width * factor;
  for (std::size_t z = 0; z < fine_n; ++z)
    for (std::size_t x = 0; x < fine_n; ++x) {
      const float m = surface_elevation_value (tile.heights[z * fine_n + x]);
      MOPPE_CHECK (std::isfinite (m));
      // Pinned tile-corner cells on a 260 m sheer double escarpment have an
      // exact mathematical lower bound of ~435 m on the 9 free cells to keep
      // the 16-cell mean at 360 m; interior cells stay tightly inside the
      // local 3x3 relief envelope [79.2, 380.8].
      MOPPE_CHECK (m >= 75.0f && m <= 440.0f);
      if (x >= factor && z >= factor && x + factor < fine_n &&
          z + factor < fine_n)
        MOPPE_CHECK (m >= 75.0f && m <= 385.0f);
    }
}

MOPPE_TEST (tile_refinement_experiment_2_ground_truth_fidelity) {
  // Large-World Experiment 2 (docs/large-world.md):
  // Generate a fine-resolution 625 m x 625 m patch at 2.44140625 m spacing
  // (256^2 cells, matching the 4096^2 10 km desktop spacing), downsample 4x4
  // to 9.765625 m coarse cells (64^2), refine back independently in 2x2
  // tiles with pinned seams and the honesty rule, and verify invariants and
  // geomorphic fidelity against the fine ground truth.
  constexpr std::size_t fine_n = 256;
  constexpr std::size_t factor = 4;
  constexpr meters_t patch_side = 625.0f * u::m;
  constexpr meters_t sea_m = 50.0f * u::m;
  const SurfaceElevation sea = surface_elevation_point (sea_m);

  WorldRecipe recipe = make_world_recipe (
    spatial_extent_in_metres (
      Vec3 (meters_value (patch_side), 320.0f, meters_value (patch_side))),
    static_cast<int> (fine_n),
    Seed { 123 },
    sea_m,
    TerrainGenerationProfile::Research);
  StreamPowerEvolution evolution = recipe.evolution ();
  // 12 geological steps (600,000 yr, 250,000 yr uplift) develops crisp fluvial
  // valleys and interfluve slopes while keeping ctest under a few seconds.
  evolution.duration = 600000.0f * moppe::astronomy::Julian_year;

  const TerrainDomain fine_domain (fine_n, fine_n, recipe.extent ());
  map::SurfaceGeometry surface (fine_domain);
  const auto uplift =
    map::initialize_terrain (surface, recipe.seed (), recipe.water_datum ());
  (void)map::evolve_terrain (surface, uplift, evolution);

  const auto& truth_col = spatial::get<surface_elevation> (surface);
  const ElevationMap truth_map (fine_domain,
                                spatial::LargeVector<SurfaceElevation> (
                                  truth_col.begin (), truth_col.end ()));
  const ElevationMap coarse_map = downsample_elevation (truth_map, factor);
  const TerrainDomain& coarse_domain = coarse_map.domain ();
  const auto& coarse_h = spatial::get<surface_elevation> (coarse_map);

  // Solve global coarse hydrology to supply upstream catchment inflows at
  // tile boundaries.
  const FloodField coarse_flood = analyze_standing_water (coarse_map, sea);
  const LakeCensus coarse_lakes = census_lakes (coarse_flood);
  const DrainageGraph coarse_drainage =
    analyze_wet_drainage (coarse_flood, coarse_lakes);
  std::vector<square_meters_t> coarse_areas (coarse_domain.size ());
  for (std::size_t i = 0; i < coarse_domain.size (); ++i)
    coarse_areas[i] = coarse_drainage.contributing_area_at (i);

  // Refine independently in 2 x 2 tiles of 32 x 32 coarse cells (128 x 128
  // fine cells each) and stitch into the 256 x 256 fine domain.
  constexpr std::size_t tile_coarse = 32;
  constexpr std::size_t tile_fine = tile_coarse * factor;
  TileRefinementParameters params;
  params.factor = factor;
  params.steps = iteration_count (6);
  params.time_step = 15000.0f * moppe::astronomy::Julian_year;
  params.reference_incision_rate = evolution.reference_incision_rate;
  params.reference_area = evolution.reference_area;
  params.area_exponent = evolution.area_exponent;
  params.diffusivity = 2.5e-4f * u::m2 / moppe::astronomy::Julian_year;
  params.sea_level = sea;
  params.lithology = evolution.lithology;
  params.pin_edges = true;

  std::vector<SurfaceElevation> stitched_refined (fine_domain.size ());
  std::vector<SurfaceElevation> stitched_bicubic (fine_domain.size ());
  std::vector<TileRefinementResult> tiles;
  tiles.reserve (4);
  meters_t worst_honesty = 0.0f * u::m;
  meters_t worst_edge_pin = 0.0f * u::m;

  for (std::size_t tz = 0; tz < 2; ++tz)
    for (std::size_t tx = 0; tx < 2; ++tx) {
      const TileBounds bounds {
        tx * tile_coarse, tz * tile_coarse, tile_coarse, tile_coarse
      };
      TileRefinementResult tile =
        refine_tile (coarse_domain, coarse_h, bounds, params, coarse_areas);
      worst_honesty = std::max (worst_honesty, tile.max_honesty_error);
      worst_edge_pin = std::max (worst_edge_pin, tile.max_edge_pin_error);
      for (std::size_t lz = 0; lz < tile_fine; ++lz)
        for (std::size_t lx = 0; lx < tile_fine; ++lx) {
          const std::size_t gx = tx * tile_fine + lx;
          const std::size_t gz = tz * tile_fine + lz;
          stitched_refined[gz * fine_n + gx] =
            tile.heights[lz * tile_fine + lx];
          stitched_bicubic[gz * fine_n + gx] =
            tile.bicubic_baseline[lz * tile_fine + lx];
        }
      tiles.push_back (std::move (tile));
    }

  // 1. Determinism: re-running tile (0, 0) yields bit-identical heights.
  const TileRefinementResult repeat =
    refine_tile (coarse_domain,
                 coarse_h,
                 TileBounds { 0, 0, tile_coarse, tile_coarse },
                 params,
                 coarse_areas);
  MOPPE_CHECK (repeat.heights == tiles[0].heights);

  // 2. Honesty invariant: box-averaging the stitched refined terrain back to
  // 10 m matches the coarse cells exactly across every cell of all 4 tiles.
  MOPPE_CHECK (worst_honesty < 1e-4f * u::m);
  const ElevationMap refined_map (
    fine_domain,
    spatial::LargeVector<SurfaceElevation> (stitched_refined.begin (),
                                            stitched_refined.end ()));
  const ElevationMap re_downsampled =
    downsample_elevation (refined_map, factor);
  const auto& re_h = spatial::get<surface_elevation> (re_downsampled);
  meters_t stitched_honesty = 0.0f * u::m;
  for (std::size_t i = 0; i < coarse_domain.size (); ++i)
    stitched_honesty = std::max<meters_t> (
      stitched_honesty,
      mp_units::abs (quantity_cast<isq::length> (re_h[i] - coarse_h[i])));
  MOPPE_CHECK (stitched_honesty < 1e-4f * u::m);

  // 3. Boundary seam continuity: pinned edges match the shared coarse bicubic
  // surface identically, so adjacent tiles cross every seam without cliffs.
  MOPPE_CHECK (worst_edge_pin < 1e-5f * u::m);
  meters_t max_seam_discrepancy = 0.0f * u::m;
  for (std::size_t z = 0; z < fine_n; ++z) {
    const meters_t refined_step =
      quantity_cast<isq::length> (stitched_refined[z * fine_n + tile_fine] -
                                  stitched_refined[z * fine_n + tile_fine - 1]);
    const meters_t bicubic_step =
      quantity_cast<isq::length> (stitched_bicubic[z * fine_n + tile_fine] -
                                  stitched_bicubic[z * fine_n + tile_fine - 1]);
    max_seam_discrepancy = std::max (
      max_seam_discrepancy, mp_units::abs (refined_step - bicubic_step));
  }
  for (std::size_t x = 0; x < fine_n; ++x) {
    const meters_t refined_step = quantity_cast<isq::length> (
      stitched_refined[tile_fine * fine_n + x] -
      stitched_refined[(tile_fine - 1) * fine_n + x]);
    const meters_t bicubic_step = quantity_cast<isq::length> (
      stitched_bicubic[tile_fine * fine_n + x] -
      stitched_bicubic[(tile_fine - 1) * fine_n + x]);
    max_seam_discrepancy = std::max (
      max_seam_discrepancy, mp_units::abs (refined_step - bicubic_step));
  }
  MOPPE_CHECK (max_seam_discrepancy < 1e-5f * u::m);

  // 4. Geomorphic fidelity against fine ground truth: slopes, 625 m relief,
  // elevation RMSE, and river channel alignment.
  const SlopeSummary truth_stats = measure_slopes (fine_domain, truth_col);
  const SlopeSummary bicubic_stats =
    measure_slopes (fine_domain, stitched_bicubic);
  const SlopeSummary refined_stats =
    measure_slopes (fine_domain, stitched_refined);
  const meters_t bicubic_rmse = measure_rmse (stitched_bicubic, truth_col);
  const meters_t refined_rmse = measure_rmse (stitched_refined, truth_col);

  const FloodField truth_flood = analyze_standing_water (truth_map, sea);
  const DrainageGraph truth_drainage =
    analyze_wet_drainage (truth_flood, census_lakes (truth_flood));
  const FloodField refined_flood = analyze_standing_water (refined_map, sea);
  const DrainageGraph refined_drainage =
    analyze_wet_drainage (refined_flood, census_lakes (refined_flood));
  const meters_t channel_offset =
    measure_channel_offset (fine_domain, truth_drainage, refined_drainage);

  if (environment ("MOPPE_EXPERIMENT2_REPORT")) {
    std::cerr << std::fixed << std::setprecision (3) << "exp2: truth   mean="
              << truth_stats.mean.numerical_value_in (u::deg)
              << " p50=" << truth_stats.p50.numerical_value_in (u::deg)
              << " p90=" << truth_stats.p90.numerical_value_in (u::deg)
              << " p95=" << truth_stats.p95.numerical_value_in (u::deg)
              << " relief=" << meters_value (truth_stats.relief) << " m\n"
              << "exp2: bicubic mean="
              << bicubic_stats.mean.numerical_value_in (u::deg)
              << " p50=" << bicubic_stats.p50.numerical_value_in (u::deg)
              << " p90=" << bicubic_stats.p90.numerical_value_in (u::deg)
              << " p95=" << bicubic_stats.p95.numerical_value_in (u::deg)
              << " relief=" << meters_value (bicubic_stats.relief)
              << " m rmse=" << meters_value (bicubic_rmse) << " m\n"
              << "exp2: refined mean="
              << refined_stats.mean.numerical_value_in (u::deg)
              << " p50=" << refined_stats.p50.numerical_value_in (u::deg)
              << " p90=" << refined_stats.p90.numerical_value_in (u::deg)
              << " p95=" << refined_stats.p95.numerical_value_in (u::deg)
              << " relief=" << meters_value (refined_stats.relief)
              << " m rmse=" << meters_value (refined_rmse) << " m\n"
              << "exp2: honesty=" << std::setprecision (6)
              << meters_value (stitched_honesty)
              << " m seam=" << meters_value (max_seam_discrepancy)
              << " m channel_offset=" << std::setprecision (2)
              << meters_value (channel_offset) << " m\n";
  }

  // Constrained refinement must keep 625 m relief close to ground truth (no
  // +50% unconstrained multigrid overshoot), genuinely recover lost slope
  // energy and relief relative to coarse-only bicubic, reduce elevation RMSE
  // against the 2.44 m ground truth, and keep main channels tightly aligned.
  const proportion_t relief_ratio =
    quantity_cast<proportion> (refined_stats.relief / truth_stats.relief);
  MOPPE_CHECK (relief_ratio > 0.95f * proportion[one]);
  MOPPE_CHECK (relief_ratio < 1.05f * proportion[one]);
  MOPPE_CHECK (mp_units::abs (refined_stats.relief - truth_stats.relief) <
               mp_units::abs (bicubic_stats.relief - truth_stats.relief));

  const proportion_t mean_slope_ratio =
    quantity_cast<proportion> (refined_stats.mean / truth_stats.mean);
  MOPPE_CHECK (mean_slope_ratio > 0.95f * proportion[one]);
  MOPPE_CHECK (mean_slope_ratio < 1.05f * proportion[one]);
  MOPPE_CHECK (mp_units::abs (refined_stats.mean - truth_stats.mean) <
               mp_units::abs (bicubic_stats.mean - truth_stats.mean));

  const proportion_t p90_slope_ratio =
    quantity_cast<proportion> (refined_stats.p90 / truth_stats.p90);
  MOPPE_CHECK (p90_slope_ratio > 0.95f * proportion[one]);
  MOPPE_CHECK (p90_slope_ratio < 1.05f * proportion[one]);

  MOPPE_CHECK (refined_rmse < bicubic_rmse);
  MOPPE_CHECK (refined_rmse < 1.0f * u::m);
  MOPPE_CHECK (channel_offset < 5.0f * u::m);
}

MOPPE_TEST (fine_height_keeps_subcell_fraction_across_an_80km_lap) {
  const meters_t spacing = 80000.f * u::m / 4096.f;
  FineTerrainSnapshot fine (TerrainDomain (4096, 4096, spacing, spacing));
  fine.tiles_x = fine.tiles_z = 64;
  fine.window_x = fine.window_z = FineTerrainSnapshot::window_tiles;
  fine.has_origin = true;
  constexpr auto side = FineTerrainSnapshot::tile_fine;
  auto heights = std::make_shared<std::vector<SurfaceElevation>> (
    side * side, surface_elevation_point (0.f * u::m));
  for (std::size_t row = 0; row < side; ++row)
    (*heights)[row * side + 2] = surface_elevation_point (1.f * u::m);
  fine.slots[0] = { .tx = 0, .tz = 0, .heights = heights };

  // The seam is halfway between columns 1 and 2. One metre west
  // subtracts 16384 / 80000 of a fine cell from that fraction.
  for (meters_t x : { -1.f * u::m, 79999.f * u::m }) {
    const auto height = fine.sample_height (plan_position (x, 0.f * u::m));
    MOPPE_CHECK (height.has_value ());
    MOPPE_CHECK_NEAR (surface_elevation_value (*height), 0.2952f, 1e-6f);
  }
}

MOPPE_TEST (refined_grading_stays_under_its_site_across_the_world_seam) {
  const TerrainDomain domain (512, 512, 24.f * u::m, 16.f * u::m);
  const auto field = surface_elevation_point (80.f * u::m);
  const auto slab = field - 2.f * u::m;
  std::vector<SurfaceElevation> heights (domain.size (), field);
  SiteEarthworks pads (plan_extent (domain.period_x (), domain.period_z ()));
  // The four fine samples bracketing the coarse node are at ±3 m, ±2 m.
  const auto center = plan_position (0.f * u::m, 1024.f * u::m);
  pads.add ({ .center = center,
              .half_x = 4.f * u::m,
              .half_z = 3.f * u::m,
              .elevation = slab });
  TileRefinementParameters params;
  params.steps = iteration_count (1);
  FineTerrainCache cache (domain, heights, params);
  // The host finishes grading after cache construction. Tile (3, 3) lies
  // beyond the synchronous prime and must see the final coarse input too.
  heights[224 * domain.width () + 224] = slab;
  cache.set_earthworks (pads);
  // Fit the site before the player gets here. Sample both sides of the
  // seam without changing residency or sending tiles for upload.
  const auto cold = cache.snapshot ();
  const auto site = cache.snapshot_around (center, 15.f * u::m);
  MOPPE_CHECK (site && site->sample_height (center) == slab);
  MOPPE_CHECK (cache.snapshot () == cold);
  MOPPE_CHECK (!cache.sample_height (center));
  FineTerrainCache::ReadyTile first;
  MOPPE_CHECK (!cache.pop_ready_gpu_tile (first));
  cache.prime_around (center, 1);
  MOPPE_CHECK (cache.sample_height (center) == slab);
  MOPPE_CHECK (cache.sample_height (
                 plan_position (domain.period_x (), 1024.f * u::m)) == slab);
  // Half a coarse cell southwest, outside even the batter.
  const auto outside = plan_position (-12.f * u::m, 1016.f * u::m);
  MOPPE_CHECK (cache.sample_height (outside) == field);
  MOPPE_CHECK (site->sample_height (outside) == field);

  // Even when the whole world fits the window, upload the view first.
  MOPPE_CHECK (cache.pop_ready_gpu_tile (first));
  MOPPE_CHECK (first.tx == 0 && first.tz == 1);
  MOPPE_CHECK ((*first.heights)[256 + 1] == slab);
  cache.wait_idle ();
  const auto primed = cache.snapshot ();
  const auto& streamed = primed->slots[3 * FineTerrainCache::window_tiles + 3];
  MOPPE_CHECK (streamed.heights != nullptr);
  MOPPE_CHECK (*streamed.heights == FineTerrainCache::refine_tile_at (
                                      domain, heights, params, {}, 3, 3));
  const auto slot =
    first.slot_z * FineTerrainCache::window_tiles + first.slot_x;
  MOPPE_CHECK (primed->slots[slot].heights == first.heights);
  const auto warm = cache.snapshot_around (center, 15.f * u::m);
  MOPPE_CHECK (warm->slots[slot].heights == first.heights);
  MOPPE_CHECK (*site->slots[slot].heights == *first.heights);
  cache.update_focus (center);
  cache.wait_idle ();
  MOPPE_CHECK (cache.snapshot ()->revision == primed->revision);
  cache.set_earthworks ({});
  cache.update_focus (center);
  cache.wait_idle ();
  MOPPE_CHECK (cache.snapshot ()->slots[slot].heights != first.heights);
  MOPPE_CHECK ((*cache.snapshot ()->slots[slot].heights)[256 + 1] == field);
  MOPPE_CHECK ((*first.heights)[256 + 1] == slab);
}

MOPPE_TEST (rock_shelves_preserve_ridges_and_leave_the_tread_alone) {
  constexpr auto side = FineTerrainCache::tile_coarse;
  constexpr auto fine = FineTerrainCache::tile_fine;
  constexpr auto factor = FineTerrainCache::factor;
  const TerrainDomain domain (side, side, 20.f * u::m, 20.f * u::m);
  std::vector<SurfaceElevation> heights (domain.size ());
  map::SurfaceReadings readings (domain);
  for (std::size_t z = 0; z < side; ++z)
    for (std::size_t x = 0; x < side; ++x) {
      const auto i = z * side + x;
      heights[i] = surface_elevation_point (
        (90.f + 2.4f * static_cast<float> (std::min (x, side - x))) * u::m);
      spatial::get<map::waterline_distance> (readings)[i] =
        (x == 13 ? 3.f : 8.f) * map::waterline_distance[u::m];
      spatial::get<map::trail_influence> (readings)[i] =
        (x == 20 ? 1.f : 0.f) * map::trail_influence[one];
      spatial::get<map::home_base_influence> (readings)[i] =
        (x == 26 ? 1.f : 0.f) * map::home_base_influence[one];
      spatial::get<map::surface_moisture> (readings)[i] =
        (x == 43 ? 0.9f : 0.15f) * map::surface_moisture[one];
      spatial::get<map::alvar_abundance> (readings)[i] =
        (x < 32 ? 0.7f : 0.f) * map::alvar_abundance[one];
      spatial::get<map::bedrock_exposure> (readings)[i] =
        (x >= 36 ? 0.75f : 0.f) * map::bedrock_exposure[one];
    }
  TileRefinementParameters params;
  params.steps = iteration_count (1);
  const auto base =
    FineTerrainCache::refine_tile_at (domain, heights, params, {}, 0, 0);
  const auto at = plan_position (215.f * u::m, 134.f * u::m);
  FineTerrainCache cache (
    domain,
    heights,
    params,
    {},
    RockShelves (
      readings, map::SurfaceGeometry (domain), WaterSheets (domain), 123));
  const auto offline = cache.snapshot_around (at, 10.f * u::m);
  cache.prime_around (at, 0);
  FineTerrainCache::ReadyTile gpu;
  MOPPE_CHECK (cache.pop_ready_gpu_tile (gpu));
  MOPPE_CHECK (cache.snapshot ()->slots[0].heights == gpu.heights);
  MOPPE_CHECK (*offline->slots[0].heights == *gpu.heights);
  const auto& shaped = *gpu.heights;
  std::size_t ledges = 0, granite = 0;
  for (std::size_t z = 0; z < side; ++z)
    for (std::size_t x = 0; x < side; ++x) {
      meters_t sum {};
      for (std::size_t j = 0; j < factor; ++j)
        for (std::size_t k = 0; k < factor; ++k) {
          const auto fx = x * factor + k;
          const auto fz = z * factor + j;
          const auto i = fz * fine + fx;
          sum += meters_t (shaped[i] - heights[z * side + x]);
          if (!fx || !fz || fx == fine - 1 || fz == fine - 1 || x == 13 ||
              x == 20 || x == 26 || x == 43 || (x >= 32 && x < 36))
            MOPPE_CHECK (shaped[i] == base[i]);
          if (shaped[i] > base[i] + 0.4f * u::m)
            ++(x < 32 ? ledges : granite);
        }
      MOPPE_CHECK (abs (sum) < 0.001f * u::m);
    }
  MOPPE_CHECK (ledges > 100 && granite > 100);
}

MOPPE_TEST (wind_ribs_keep_the_water_and_coarse_surface) {
  const TerrainDomain domain (512, 512, 156.25f * u::m, 156.25f * u::m);
  const TileBounds tile { 400, 232, 8, 8 };
  map::SurfaceGeometry ground (domain);
  map::SurfaceReadings readings (domain);
  WaterSheets water (domain);
  // The honesty projection forbids relief on a perfectly flat plane.
  auto& coarse = spatial::get<surface_elevation> (ground);
  for (std::size_t i = 0; i < domain.size (); ++i) {
    const auto x = domain.index (i).column;
    coarse[i] = surface_elevation_point (float (x) * u::m);
    spatial::get<waterline_distance> (readings)[i] =
      (x == 403 ? 10.f : 120.f) * waterline_distance[u::m];
    spatial::get<surface_elevation> (water)[i] =
      x == 402 ? coarse[i] + 1.f * u::m : coarse[i];
  }
  RockShelves shelves (readings, ground, water, 123);
  std::vector<SurfaceElevation> fine (32 * 32);
  for (std::size_t i = 0; i < fine.size (); ++i)
    fine[i] = coarse[tile.origin_x + (i % 32) / 4];
  shelves.shape (domain, coarse, tile, 4, fine);
  std::size_t raised = 0;
  for (std::size_t z = 0; z < 32; z += 4)
    for (std::size_t x = 0; x < 32; x += 4) {
      const auto bed = coarse[tile.origin_x + x / 4];
      meters_t sum {};
      for (std::size_t j = z; j < z + 4; ++j)
        for (std::size_t k = x; k < x + 4; ++k) {
          const auto h = fine[j * 32 + k];
          if (k == 0 || k == 31 || j == 0 || j == 31 || x == 8 || x == 12)
            MOPPE_CHECK (h == bed);
          sum += meters_t (h - bed);
          raised += h > bed + .1f * u::m;
        }
      MOPPE_CHECK (abs (sum) < .001f * u::m);
    }
  MOPPE_CHECK (raised > 0);
}

MOPPE_TEST (regional_settling_changes_local_relief_without_moving_the_rim) {
  const TerrainDomain grid (512, 512, 156.25f * u::m, 156.25f * u::m);
  std::vector<SurfaceElevation> bed (grid.size ());
  // Repeat exactly the same asymmetric hills in all three climates.
  for (std::size_t i = 0; i < bed.size (); ++i) {
    const auto [x, z] = grid.index (i);
    bed[i] = surface_elevation_point (
      (200.f + float ((x % 8) * (z % 8) + x % 4)) * u::m);
  }
  const auto north = refine_tile (grid, bed, { 64, 320, 8, 8 });
  for (const auto tile :
       { TileBounds { 120, 48, 8, 8 }, TileBounds { 400, 232, 8, 8 } }) {
    const auto local = refine_tile (grid, bed, tile);
    MOPPE_CHECK (local.bicubic_baseline == north.bicubic_baseline);
    MOPPE_CHECK (local.heights != north.heights);
    MOPPE_CHECK (local.max_edge_pin_error == meters_t {});
    MOPPE_CHECK (local.max_honesty_error < .001f * u::m);
  }
}

MOPPE_TEST (fine_terrain_cache_streams_and_reloads) {
  // 1024 x 1024 coarse grid (16 x 16 tiles of 64x64 coarse -> 256x256 fine)
  // at 10 m spacing (~10.24 km torus), larger than the 8x8 toroidal window
  // so moving focus forces genuine eviction and deterministic reload.
  constexpr std::size_t coarse_n = 1024;
  const meters_t spacing = 10.0f * u::m;
  const TerrainDomain coarse_domain (coarse_n, coarse_n, spacing, spacing);
  MOPPE_CHECK (wants_fine_terrain_refinement (coarse_domain));

  const TerrainDomain fine_10km (
    4096, 4096, 2.44140625f * u::m, 2.44140625f * u::m);
  if (!environment ("MOPPE_FINE_TERRAIN"))
    MOPPE_CHECK (!wants_fine_terrain_refinement (fine_10km));

  map::SurfaceGeometry surface (coarse_domain);
  auto& hcol = spatial::get<surface_elevation> (surface);
  const radians_t two_pi = 2.0f * std::numbers::pi_v<float> * u::rad;
  for (std::size_t z = 0; z < coarse_n; ++z)
    for (std::size_t x = 0; x < coarse_n; ++x) {
      const proportion_t fx = (float (x) / float (coarse_n)) * proportion[one];
      const proportion_t fz = (float (z) / float (coarse_n)) * proportion[one];
      const meters_t h =
        (120.0f +
         45.0f * cr::sin ((two_pi * 3.0f * fx).numerical_value_in (u::rad)) *
           cr::cos ((two_pi * 2.0f * fz).numerical_value_in (u::rad)) +
         18.0f *
           cr::sin (
             (two_pi * (7.0f * fx + 5.0f * fz)).numerical_value_in (u::rad))) *
        u::m;
      hcol[z * coarse_n + x] = surface_elevation_point (h);
    }

  // Test compact log2 drainage encoding round-trip.
  const square_meters_t cell_area = coarse_domain.cell_area ();
  const std::uint8_t c1 = encode_coarse_drainage_log2 (cell_area, cell_area);
  MOPPE_CHECK (c1 == 0);
  const std::uint8_t c1000 =
    encode_coarse_drainage_log2 (1024.0f * cell_area, cell_area);
  const square_meters_t dec1000 =
    decode_coarse_drainage_log2 (c1000, cell_area);
  MOPPE_CHECK (mp_units::abs (dec1000 - 1024.0f * cell_area) <
               80.0f * cell_area);

  TileRefinementParameters params;
  params.steps = iteration_count (3);
  FineTerrainCache cache (coarse_domain, hcol, params);
  MOPPE_CHECK (cache.active ());

  const plan_position_t focus_a = plan_position (320.0f * u::m, 320.0f * u::m);
  cache.prime_around (focus_a, 1);

  // Drain all ready tiles from prime_around (3x3 = 9 tiles) and verify
  // window valid mask marks them active.
  FineTerrainCache::ReadyTile ready;
  int uploaded = 0;
  std::vector<SurfaceElevation> tile00_first;
  while (cache.pop_ready_gpu_tile (ready)) {
    if (uploaded == 0)
      MOPPE_CHECK (ready.tx == 0 && ready.tz == 0);
    ++uploaded;
    if (ready.tx == 0 && ready.tz == 0)
      tile00_first = *ready.heights;
  }
  MOPPE_CHECK (uploaded >= 9);
  MOPPE_CHECK (tile00_first.size () ==
               FineTerrainCache::tile_fine * FineTerrainCache::tile_fine);
  const auto win_a = cache.window_state ();
  MOPPE_CHECK (win_a.window_side == FineTerrainCache::window_tiles);
  const int set_bits =
    std::popcount (win_a.valid_mask[0]) + std::popcount (win_a.valid_mask[1]) +
    std::popcount (win_a.valid_mask[2]) + std::popcount (win_a.valid_mask[3]);
  MOPPE_CHECK (set_bits >= 9);

  // Verify exact centroid-aligned sample_height matches tile (0, 0) texels
  // and matches mov::ground_height / mov::ground_normal when attached.
  const plan_position_t probe = plan_position (205.0f * u::m, 185.0f * u::m);
  const auto sampled_a = cache.sample_height (probe);
  MOPPE_CHECK (sampled_a.has_value ());
  const auto normal_a = cache.sample_normal (probe);
  MOPPE_CHECK (normal_a.has_value ());
  MOPPE_CHECK (std::abs (length (normal_a->numerical_value_in (one)) - 1.0f) <
               1e-4f);

  mov::attach_refinement (surface, &cache);
  const SurfaceElevation phys_h = surface_elevation_point (
    mov::ground_height (surface, 205.0f, 185.0f) * u::m);
  const TerrainNormal phys_n =
    mov::ground_normal (surface, 205.0f, 185.0f) * terrain_normal[one];
  mov::attach_refinement (surface, nullptr);
  MOPPE_CHECK (mp_units::abs (quantity_cast<isq::length> (
                 phys_h - *sampled_a)) < 1e-4f * u::m);
  MOPPE_CHECK (length (phys_n.numerical_value_in (one) -
                       normal_a->numerical_value_in (one)) < 1e-4f);

  // Move focus half a torus away to evict tile (0, 0), then return and verify
  // bit-identical reload.
  const plan_position_t far_away =
    plan_position (5120.0f * u::m, 5120.0f * u::m);
  cache.update_focus (far_away);
  MOPPE_CHECK (!cache.sample_height (probe).has_value ());

  cache.prime_around (focus_a, 1);
  std::vector<SurfaceElevation> tile00_reloaded;
  while (cache.pop_ready_gpu_tile (ready)) {
    if (ready.tx == 0 && ready.tz == 0)
      tile00_reloaded = *ready.heights;
  }
  MOPPE_CHECK (tile00_reloaded == tile00_first);
  const auto sampled_reloaded = cache.sample_height (probe);
  MOPPE_CHECK (sampled_reloaded.has_value ());
  MOPPE_CHECK (*sampled_reloaded == *sampled_a);

  // Seam-wrap and non-finite coordinates must stay in bounds: negative
  // epsilon near the fine-grid centroid offset (-3.75 m = -1.5 fine cells)
  // can round fx to fine_w after floor-modulo; NaN/Inf must return nullopt.
  const plan_position_t seam_probe =
    plan_position (-3.75f * u::m - 1e-6f * u::m, 185.0f * u::m);
  const auto sampled_seam = cache.sample_height (seam_probe);
  MOPPE_CHECK (sampled_seam.has_value ());
  MOPPE_CHECK (
    std::isfinite (sampled_seam->delta_from_zero ().numerical_value_in (u::m)));
  const plan_position_t nan_probe = plan_position (
    std::numeric_limits<float>::quiet_NaN () * u::m, 185.0f * u::m);
  MOPPE_CHECK (!cache.sample_height (nan_probe).has_value ());
  MOPPE_CHECK (!cache.sample_normal (nan_probe).has_value ());
  cache.update_focus (nan_probe);
  MOPPE_CHECK (cache.sample_height (probe).has_value ());
}
