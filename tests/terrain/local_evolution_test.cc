#include <tests/test.hh>

#include <moppe/environment.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/local_evolution.hh>
#include <moppe/terrain/world_recipe.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>

namespace {
  using namespace moppe;
  using namespace moppe::terrain;

  struct Landscape {
    std::array<float, 3> elevation;
    float dry_fraction;
    float largest_catchment;
    size_t large_mouths;
    std::array<meters_t, 2> local_relief;
  };

  Landscape measure (const map::SurfaceGeometry& surface,
                     SurfaceElevation sea) {
    const auto flood = analyze_standing_water (surface, sea);
    const auto drainage = analyze_wet_drainage (flood, census_lakes (flood));
    auto heights = spatial::get<surface_elevation> (surface);
    // Eight sites span about 625 m on the 129-sample, 10 km fixture.
    // Measure complete windows so a narrow remainder cannot bias relief.
    const auto& domain = surface.domain ();
    std::vector<meters_t> relief;
    for (size_t z = 0; z + 8 <= domain.height (); z += 8)
      for (size_t x = 0; x + 8 <= domain.width (); x += 8) {
        auto low = heights[z * domain.width () + x], high = low;
        for (size_t j = z; j < z + 8; ++j)
          for (size_t i = x; i < x + 8; ++i) {
            auto elevation = heights[j * domain.width () + i];
            low = std::min (low, elevation);
            high = std::max (high, elevation);
          }
        relief.push_back ((high - low).numerical_value_in (u::m) * u::m);
      }
    std::ranges::sort (relief);
    std::ranges::sort (heights);
    auto percentile = [&] (float fraction) {
      return surface_elevation_value (
        heights[size_t ((heights.size () - 1) * fraction)]);
    };
    Landscape result {
      { percentile (.1f), percentile (.5f), percentile (.9f) },
      float (heights.end () -
             std::upper_bound (heights.begin (), heights.end (), sea)) /
        heights.size (),
      0,
      0,
      { relief[relief.size () / 2], relief[9 * relief.size () / 10] }
    };
    for (size_t i = 0; i < heights.size (); ++i) {
      auto j = drainage.receiver[i].value;
      if (flood.ocean[i] || !flood.ocean[j])
        continue;
      auto area =
        drainage.contributing_area_at (i).numerical_value_in (u::m * u::m);
      result.largest_catchment = std::max (result.largest_catchment, area);
      if (area > 100000)
        ++result.large_mouths;
    }
    return result;
  }

  std::uint64_t hash_surface_land (const map::SurfaceGeometry& surface) {
    std::uint64_t hash = 14695981039346656037ULL;
    const auto mix_column = [&] (auto span) {
      for (const std::byte b : std::as_bytes (span)) {
        hash ^= std::to_integer<std::uint8_t> (b);
        hash *= 1099511628211ULL;
      }
    };
    mix_column (std::span (spatial::get<surface_elevation> (surface)));
    mix_column (std::span (spatial::get<sediment_thickness> (surface)));
    mix_column (
      std::span (spatial::get<map::eroded_surface_material> (surface)));
    mix_column (
      std::span (spatial::get<map::deposited_surface_material> (surface)));
    return hash;
  }
}

MOPPE_TEST (gpu_flow_preserves_relief_watersheds_and_material_balance) {
  if (!gpu_evolution_available ())
    return;
  for (unsigned seed : { 123u, 731u }) {
    auto extent = spatial_extent_in_metres (Vec3 (10000, 320, 10000));
    auto recipe = make_world_recipe (
      extent, 129, { seed }, 50 * u::m, TerrainGenerationProfile::Fast);
    map::SurfaceGeometry cpu (TerrainDomain (129, 129, extent));
    auto uplift =
      map::initialize_terrain (cpu, recipe.seed (), recipe.water_datum ());
    auto gpu = cpu;
    auto p = recipe.evolution ();
    evolve_local (cpu, uplift, p, EvolutionBackend::Cpu);
    auto budget = evolve_local (gpu, uplift, p, EvolutionBackend::Gpu);
    auto a = measure (cpu, p.sea_level), b = measure (gpu, p.sea_level);
    for (size_t i = 0; i < a.elevation.size (); ++i)
      MOPPE_CHECK (std::abs (a.elevation[i] - b.elevation[i]) < 8.f);
    for (size_t i = 0; i < a.local_relief.size (); ++i)
      MOPPE_CHECK (abs (a.local_relief[i] - b.local_relief[i]) <
                   3.f * u::m + .2f * a.local_relief[i]);
    MOPPE_CHECK (std::abs (a.dry_fraction - b.dry_fraction) < .05f);
    MOPPE_CHECK (b.large_mouths > 0 && a.large_mouths > 0);
    MOPPE_CHECK (b.large_mouths >= a.large_mouths / 2 &&
                 b.large_mouths <= 2 * a.large_mouths);
    MOPPE_CHECK (b.largest_catchment > .4f * a.largest_catchment &&
                 b.largest_catchment < 2.5f * a.largest_catchment);
    MOPPE_CHECK (budget.drainage_area_error.value () == 0 * u::m * u::m);
    MOPPE_CHECK (budget.exported_sediment > 0 * u::m * u::m * u::m);
    MOPPE_CHECK (abs (budget.balance_error) < 1e-5 * budget.tectonic_uplift);
  }
}

MOPPE_TEST (gpu_routes_closed_flat_torus_to_its_minimum) {
  if (!gpu_evolution_available ())
    return;
  TerrainDomain d (33, 21, 5 * u::m, 7 * u::m);
  map::SurfaceGeometry surface (d);
  auto& h = spatial::get<surface_elevation> (surface);
  std::ranges::fill (h, surface_elevation_point (65 * u::m));
  h[35] = surface_elevation_point (60 * u::m);
  std::vector<meters_per_julian_year_t> uplift (d.size ());
  StreamPowerEvolution p;
  p.duration = p.time_step;
  auto report = evolve_local (surface, uplift, p, EvolutionBackend::Gpu);
  MOPPE_CHECK (report.drainage_area_error.value () == 0 * u::m * u::m);
  MOPPE_CHECK (abs (report.balance_error) < 1 * u::m * u::m * u::m);
}

MOPPE_TEST (gpu_lake_overflow_fills_wet_neighbors_up_to_the_spill) {
  if (!gpu_evolution_available ())
    return;
  TerrainDomain d (7, 7, 5 * u::m, 5 * u::m);
  map::SurfaceGeometry surface (d);
  auto& h = spatial::get<surface_elevation> (surface);
  std::ranges::fill (h, surface_elevation_point (0 * u::m));
  for (int z = 1; z <= 4; ++z)
    for (int x = 1; x <= 4; ++x)
      h[z * 7 + x] = surface_elevation_point (110 * u::m);
  // A steep inlet drains straight into the pit. The two side cells
  // have no supply of their own. One has less room than the 0.5 m cap.
  h[3 * 7 + 2] = surface_elevation_point (100 * u::m);
  h[3 * 7 + 3] = surface_elevation_point (51 * u::m);
  h[3 * 7 + 4] = surface_elevation_point (60 * u::m);
  h[2 * 7 + 2] = surface_elevation_point (52 * u::m);
  h[2 * 7 + 3] = surface_elevation_point (59.75f * u::m);
  map::SurfaceGeometry limited (d);
  auto& bed = spatial::get<surface_elevation> (limited);
  std::ranges::copy (h, bed.begin ());
  std::vector<meters_per_julian_year_t> uplift (d.size ());
  StreamPowerEvolution p;
  p.duration = p.time_step;
  auto budget = evolve_local (surface, uplift, p, EvolutionBackend::Gpu);
  const auto& cover = spatial::get<sediment_thickness> (surface);
  MOPPE_CHECK (h[2 * 7 + 2] == surface_elevation_point (52.5f * u::m));
  MOPPE_CHECK (h[2 * 7 + 3] == surface_elevation_point (60 * u::m));
  MOPPE_CHECK (cover[2 * 7 + 3] == 0.25f * sediment_thickness[u::m]);
  MOPPE_CHECK (abs (budget.balance_error) < 0.01 * u::m * u::m * u::m);

  // Weight 1.25 / 5 cuts a fifth of the drop. The outlet falls from
  // 60 to 58 m above a 50 m sea, so the inlet supplies 4.375 / 5 m.
  // After the pit takes 0.5 m, both sides should fill halfway.
  p.area_exponent = 0.f * stream_power_exponent[one];
  p.reference_incision_rate = 1.25f * u::m / p.time_step;
  bed[3 * 7 + 2] = surface_elevation_point (62.375f * u::m);
  evolve_local (limited, uplift, p, EvolutionBackend::Gpu);
  MOPPE_CHECK_NEAR (surface_elevation_value (bed[3 * 7 + 2]), 61.5f, 1e-5f);
  MOPPE_CHECK_NEAR (surface_elevation_value (bed[2 * 7 + 2]), 52.25f, 1e-5f);
  MOPPE_CHECK_NEAR (surface_elevation_value (bed[2 * 7 + 3]), 59.875f, 1e-5f);
}

MOPPE_TEST (gpu_excess_load_builds_low_banks_only_to_the_channel_bed) {
  if (!gpu_evolution_available ())
    return;
  TerrainDomain d (7, 7, 5 * u::m, 5 * u::m);
  map::SurfaceGeometry surface (d);
  auto& h = spatial::get<surface_elevation> (surface);
  std::ranges::fill (h, surface_elevation_point (0 * u::m));
  // A two-cell headwater feeds a nearly level mouth. A single-cell
  // bank is below channel initiation and has no sediment of its own.
  for (int center : { 16, 24, 31, 32 })
    for (int z = -1; z <= 1; ++z)
      for (int x = -1; x <= 1; ++x)
        h[center + z * 7 + x] = surface_elevation_point (110 * u::m);
  h[24] = surface_elevation_point (100 * u::m);
  h[31] = surface_elevation_point (50.0625f * u::m);
  h[32] = surface_elevation_point (50.25f * u::m);
  h[37] = surface_elevation_point (0 * u::m);
  std::vector<meters_per_julian_year_t> uplift (d.size ());
  StreamPowerEvolution p;
  p.duration = p.time_step;
  p.channel_initiation_area = 50.f * u::m2;
  const auto budget = evolve_local (surface, uplift, p, EvolutionBackend::Gpu);
  MOPPE_CHECK_NEAR (surface_elevation_value (h[31]), 50.5625f, 1e-5f);
  MOPPE_CHECK_NEAR (surface_elevation_value (h[32]), 50.5625f, 1e-5f);
  MOPPE_CHECK (abs (budget.balance_error) < 0.01 * u::m * u::m * u::m);
}

MOPPE_TEST (gpu_creep_uses_the_full_grade_on_a_diagonal_slope) {
  if (!gpu_evolution_available ())
    return;
  TerrainDomain d (7, 7, 5 * u::m, 10 * u::m);
  map::SurfaceGeometry surface (d);
  auto& h = spatial::get<surface_elevation> (surface);
  for (std::size_t i = 0; i < d.size (); ++i) {
    const auto [x, z] = d.index (i);
    h[i] = surface_elevation_point ((60.f + 1.5f * x + 4.f * z) * u::m);
  }
  std::vector<meters_per_julian_year_t> uplift (d.size ());
  StreamPowerEvolution p;
  p.duration = p.time_step;
  p.reference_incision_rate = meters_per_julian_year_t::zero ();
  p.diffusivity = 0.1f * u::m2 / p.time_step;
  p.critical_hillslope_gradient = 0.5f * proportion[one];
  p.maximum_hillslope_diffusivity_multiplier = 4.f * proportion[one];
  evolve_local (surface, uplift, p, EvolutionBackend::Gpu);
  // Grades 0.3 and 0.4 together reach the critical 0.5 on both faces.
  // One sweep moves 0.1 * 4 * (0.3 / 5 + 0.4 / 10) metres downhill.
  const auto& cut = spatial::get<map::eroded_surface_material> (surface);
  MOPPE_CHECK_NEAR (cut[24].numerical_value_in (u::m), 0.04f, 1e-6f);
}

MOPPE_TEST (gpu_multigrid_transfer_preserves_the_final_volume) {
  if (!gpu_evolution_available ())
    return;
  auto extent = spatial_extent_in_metres (Vec3 (10000, 320, 10000));
  auto recipe = make_world_recipe (
    extent, 1024, { 123 }, 50 * u::m, TerrainGenerationProfile::Fast);
  map::SurfaceGeometry surface (TerrainDomain (1024, 1024, extent));
  const auto uplift =
    map::initialize_terrain (surface, recipe.seed (), recipe.water_datum ());
  const auto initial = spatial::get<surface_elevation> (surface);
  const auto budget = evolve_local (
    surface, uplift, recipe.evolution (), EvolutionBackend::GpuMultigrid);
  const auto& heights = spatial::get<surface_elevation> (surface);
  double change_m = 0;
  for (size_t i = 0; i < heights.size (); ++i)
    change_m += double (surface_elevation_value (heights[i])) -
                double (surface_elevation_value (initial[i]));
  const auto change = change_m * u::m * surface.domain ().cell_area ();
  MOPPE_CHECK (budget.drainage_area_error.value () == 0 * u::m * u::m);
  MOPPE_CHECK (budget.exported_sediment > 0 * u::m * u::m * u::m);
  MOPPE_CHECK (abs (change + budget.exported_sediment -
                    budget.tectonic_uplift) < 1e-5 * budget.tectonic_uplift);
}

MOPPE_TEST (gpu_evolution_is_bit_deterministic) {
  if (!gpu_evolution_available ())
    return;
  const auto extent = spatial_extent_in_metres (Vec3 (10000, 320, 10000));
  const auto run_hash = [&] (int res,
                             TerrainGenerationProfile profile,
                             EvolutionBackend backend) {
    const auto recipe =
      make_world_recipe (extent, res, { 123u }, 50 * u::m, profile);
    map::SurfaceGeometry surface (TerrainDomain (res, res, extent));
    const auto uplift =
      map::initialize_terrain (surface, recipe.seed (), recipe.water_datum ());
    evolve_local (surface, uplift, recipe.evolution (), backend);
    return hash_surface_land (surface);
  };
  // Bump the GPU cache suffix in world_loading.cc whenever an intentional
  // shader change updates these.
  // These Vulkan devices also differed on v2. Pin whole pairs so a
  // change in only one solver cannot switch to the other baseline.
  using Hashes = std::array<std::uint64_t, 2>;
  constexpr Hashes lavapipe { 0x1114d0c166b7838fULL, 0xdb37957576a090f4ULL };
  constexpr Hashes radeon { 0x1b84b4c8183282a6ULL, 0x3aecb89da0709fb2ULL };
  const std::uint64_t a =
    run_hash (129, TerrainGenerationProfile::Fast, EvolutionBackend::Gpu);
  const std::uint64_t b =
    run_hash (129, TerrainGenerationProfile::Fast, EvolutionBackend::Gpu);
  const std::uint64_t mg = run_hash (
    1024, TerrainGenerationProfile::Fast, EvolutionBackend::GpuMultigrid);
  if (moppe::environment ("MOPPE_PRINT_METAL_HASH") ||
      moppe::environment ("MOPPE_PRINT_GPU_HASH")) {
    std::cout << "gpu_129_fast=0x" << std::hex << std::setw (16)
              << std::setfill ('0') << a << " gpu_1024_mg=0x" << std::setw (16)
              << mg << std::dec << "\n";
  }
  MOPPE_CHECK (a == b);
  MOPPE_CHECK (mg == run_hash (1024,
                               TerrainGenerationProfile::Fast,
                               EvolutionBackend::GpuMultigrid));
  const Hashes actual { a, mg };
  MOPPE_CHECK (actual == lavapipe || actual == radeon);
}

MOPPE_TEST (gpu_macro_glaciation_conserves_volume_and_is_deterministic) {
  if (!gpu_evolution_available ())
    return;
  const auto extent = spatial_extent_in_metres (Vec3 (40000, 320, 40000));
  const auto recipe = make_world_recipe (
    extent, 256, { 123u }, 50 * u::m, TerrainGenerationProfile::Research);
  MOPPE_CHECK (recipe.evolution ().glaciation.enabled);

  auto run = [&] (const StreamPowerEvolution& model) {
    map::SurfaceGeometry surface (TerrainDomain (256, 256, extent));
    const auto uplift =
      map::initialize_terrain (surface, recipe.seed (), recipe.water_datum ());
    const auto initial = spatial::get<surface_elevation> (surface);
    const auto budget =
      evolve_local (surface, uplift, model, EvolutionBackend::Gpu);
    const auto& heights = spatial::get<surface_elevation> (surface);
    meters_f64_t change_m = 0.0 * u::m;
    for (std::size_t i = 0; i < heights.size (); ++i)
      change_m += meters_f64_t (surface_elevation_value (heights[i]) * u::m) -
                  meters_f64_t (surface_elevation_value (initial[i]) * u::m);
    const cubic_meters_f64_t change = change_m * surface.domain ().cell_area ();
    return std::tuple { hash_surface_land (surface), budget, change };
  };

  const auto [hash_a, budget_a, change_a] = run (recipe.evolution ());
  const auto [hash_b, budget_b, change_b] = run (recipe.evolution ());
  StreamPowerEvolution unglaciated = recipe.evolution ();
  unglaciated.glaciation.enabled = false;
  const auto [hash_plain, budget_plain, change_plain] = run (unglaciated);

  MOPPE_CHECK (hash_a == hash_b);
  MOPPE_CHECK (hash_a != hash_plain);
  MOPPE_CHECK (budget_a.drainage_area_error.value () == 0 * u::m * u::m);
  MOPPE_CHECK (budget_a.exported_sediment > 0 * u::m * u::m * u::m);
  MOPPE_CHECK (abs (budget_a.balance_error) < 1e-5 * budget_a.tectonic_uplift);
  MOPPE_CHECK (
    abs (change_a + budget_a.exported_sediment - budget_a.tectonic_uplift) <
    1e-5 * budget_a.tectonic_uplift);
  (void)budget_b;
  (void)change_b;
  (void)budget_plain;
  (void)change_plain;
}

MOPPE_TEST (a_preview_includes_the_last_uneven_row_and_column) {
  TerrainDomain d (5, 3, 5 * u::m, 7 * u::m);
  std::array<SurfaceElevation, 15> source {};
  source.back () = surface_elevation_point (60 * u::m);
  std::array<SurfaceElevation, 4> reduced;
  reduce_elevations (source, d, reduced, 2);
  MOPPE_CHECK (reduced[2] == surface_elevation_point (0 * u::m));
  MOPPE_CHECK (reduced[3] == surface_elevation_point (10 * u::m));
}

MOPPE_TEST (preview_can_skip_steps_and_agrees_with_the_finished_elevations) {
  const auto extent = spatial_extent_in_metres (Vec3 (10000, 320, 10000));
  const auto recipe = make_world_recipe (
    extent, 128, { 123u }, 50 * u::m, TerrainGenerationProfile::Fast);
  for (auto backend : { EvolutionBackend::Cpu, EvolutionBackend::Gpu }) {
    if (backend == EvolutionBackend::Gpu && !gpu_evolution_available ())
      continue;
    const TerrainDomain domain (128, 128, extent);
    map::SurfaceGeometry surface (domain);
    const auto uplift =
      map::initialize_terrain (surface, recipe.seed (), recipe.water_datum ());
    auto model = recipe.evolution ();
    model.duration = 3 * model.time_step;
    int seen = 0;
    std::array<SurfaceElevation, 16 * 16> last, reference;
    evolve_local (surface,
                  uplift,
                  model,
                  backend,
                  { .side = 16,
                    .step =
                      [&] (IterationCount step,
                           IterationCount total,
                           const EvolutionPreview::Copy& read) {
                        ++seen;
                        MOPPE_CHECK (step == seen * iteration_count[one]);
                        MOPPE_CHECK (total == 3 * iteration_count[one] && read);
                        if (step == total)
                          read (last);
                      },
                    .interactive = true });
    MOPPE_CHECK (seen == 3);
    reduce_elevations (
      spatial::get<surface_elevation> (surface), domain, reference, 16);
    for (std::size_t i = 0; i < last.size (); ++i)
      MOPPE_CHECK_NEAR (surface_elevation_value (last[i]),
                        surface_elevation_value (reference[i]),
                        .001f);
    map::SurfaceGeometry plain (domain);
    const auto original =
      map::initialize_terrain (plain, recipe.seed (), recipe.water_datum ());
    evolve_local (plain, original, model, backend);
    MOPPE_CHECK (hash_surface_land (plain) == hash_surface_land (surface));
  }
}
