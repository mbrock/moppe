#include <moppe/correct_math.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/terrain/geological.hh>

#include <moppe/terrain/noise.hh>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>

namespace moppe::terrain {
  namespace {
    struct GeologicalSeeds {
      Seed base;
      Seed ridge;
      Seed warp;
    };

    GeologicalSeeds derive_seeds (Seed root) {
      std::mt19937 rng (root.value);
      // mt19937 yields 32-bit values, but its result_type is wider on Linux.
      auto next = [&rng] { return static_cast<std::uint32_t> (rng ()); };
      return { Seed { next () }, Seed { next () }, Seed { next () } };
    }

    // Cycles are counted across the original five-kilometre domain. At ten
    // kilometres the finest mountain octave uses all 256 lattice entries.
    constexpr meters_t ordinary_period = 5000.0f * u::m;
    constexpr meters_t legacy_maximum_period = 10000.0f * u::m;
    constexpr NoiseShape ordinary_warp_shape { 3, 4, 2, 0.5f };
    constexpr NoiseShape ordinary_continent_shape { 3, 4, 2, 0.5f };
    constexpr NoiseShape ordinary_plains_shape { 12, 4, 2, 0.5f };
    constexpr NoiseShape ordinary_mountain_shape { 4, 6, 2, 0.55f };

    // Macro tectonic noise shapes for very large worlds (> 10 km): full
    // spectral reach up to the 256-entry periodic lattice, combining
    // incommensurate (2 and 3 cycle) warped tectonic plates so 20–160 km worlds
    // form organic multi-range mountain belts, rolling foreland basins, and
    // deeply indented coastal bays with zero periodic striping.
    constexpr NoiseShape macro_warp_shape { 2, 5, 2, 0.52f };
    constexpr NoiseShape macro_continent_a_shape { 2, 7, 2, 0.52f };
    constexpr NoiseShape macro_continent_b_shape { 3, 6, 2, 0.50f };
    constexpr NoiseShape macro_plains_shape { 6, 5, 2, 0.52f };
    constexpr NoiseShape macro_mountain_a_shape { 2, 7, 2, 0.56f };
    constexpr NoiseShape macro_mountain_b_shape { 3, 6, 2, 0.55f };

    // A wider world holds more country rather than the same country
    // stretched: each shape keeps its length on the ground, to the nearest
    // whole cycle, which a periodic world needs. The lattice wraps at 256,
    // so the finest octave bounds how wide that can go.
    NoiseShape across (NoiseShape shape, scale_factor_t scale) {
      shape.cycles = std::max (
        1,
        static_cast<int> (std::lround (static_cast<float> (shape.cycles) *
                                       scale.numerical_value_in (one))));
      int finest = shape.cycles;
      for (int octave = 1; octave < shape.octaves; ++octave)
        finest *= shape.lacunarity;
      if (finest > 256)
        throw std::invalid_argument ("the world is too wide for its geology");
      return shape;
    }

    // Scale-aware macro tectonic calibration for 20–160 km worlds.
    struct MacroTectonics {
      scale_factor_t peak_boost = 1.0f * scale_factor[one];
      scale_factor_t shield_boost = 1.0f * scale_factor[one];
      proportion_t warp_reach = 0.18f * proportion[one];
      proportion_t ridge_warp_reach = 0.06f * proportion[one];
      proportion_t phase_u = 0.0f * proportion[one];
      proportion_t phase_v = 0.0f * proportion[one];
      proportion_t macro_complexity = 0.0f * proportion[one];
    };

    MacroTectonics make_macro_tectonics (Seed seed, meters_t period) {
      std::mt19937 rng (seed.value ^ 0x51a9d0e3u);
      const auto unit = [&rng] {
        return static_cast<float> (rng () >> 8) * (1.0f / 16777216.0f);
      };
      const scale_factor_t extent_ratio =
        quantity_cast<scale_factor> (period / legacy_maximum_period);
      const float ratio_v =
        std::max (1.0f, extent_ratio.numerical_value_in (one));
      const float log2_ratio = cr::log2 (ratio_v);
      // Smoothly grow peak relief from ~1,100 m (20 km) to ~1,550 m (40 km),
      // ~1,850 m (80 km), and ~2,150 m (160 km) while keeping foreland plains
      // low enough for long, gently graded navigable rivers.
      const scale_factor_t peak_boost =
        (1.45f + 0.65f * log2_ratio) * scale_factor[one];
      const scale_factor_t shield_boost =
        (0.58f + 0.12f * log2_ratio) * scale_factor[one];
      // Larger worlds (>= 80 km) shift slightly more weight into the 3-cycle
      // plate mode so 160 km holds richer multi-range country rather than a
      // rubber-stretched 40 km world.
      const proportion_t complexity =
        std::clamp ((log2_ratio - 1.0f) / 3.0f, 0.0f, 1.0f) * proportion[one];
      return {
        .peak_boost = peak_boost,
        .shield_boost = shield_boost,
        .warp_reach = 0.19f * proportion[one],
        .ridge_warp_reach = 0.055f * proportion[one],
        .phase_u = unit () * proportion[one],
        .phase_v = unit () * proportion[one],
        .macro_complexity = complexity,
      };
    }

    // A place as a share of the lap, on the lattice of a shape whose
    // coarsest octave repeats `cycles` times around it.
    float on_lattice (proportion_t along, int cycles) {
      return along.numerical_value_in (one) * static_cast<float> (cycles);
    }

    // A signal of -1..1 folded onto 0..1.
    float folded (noise_signal_t signal) {
      return std::fma (signal.numerical_value_in (one), 0.5f, 0.5f);
    }

    // A place on the lap moved by `reach` times a warp signal, fused as
    // one fma. The warp's sample becomes a share of the lap here.
    proportion_t
    warped (proportion_t reach, noise_signal_t signal, proportion_t place) {
      return quantity_cast<proportion> (
        fma (quantity_cast<dimensionless> (reach),
             quantity_cast<dimensionless> (signal),
             quantity_cast<dimensionless> (place)));
    }
  }

  GeologicalSections generate_geology (TerrainDomain domain,
                                       Seed seed,
                                       const GeologicalProgress& progress,
                                       std::stop_token stop) {
    GeologicalSections result (std::move (domain));
    auto& continent_column = spatial::get<continent_shape> (result);
    auto& uplift_column = spatial::get<uplift_weight> (result);

    const GeologicalSeeds seeds = derive_seeds (seed);
    const PeriodicNoise base (seeds.base.value);
    const PeriodicNoise ridge (seeds.ridge.value);
    const PeriodicNoise warp (seeds.warp.value);
    const std::size_t width = result.domain ().width ();
    const std::size_t height = result.domain ().height ();
    const meters_t period =
      std::max (result.domain ().period_x (), result.domain ().period_z ());
    const bool macro_world = period > legacy_maximum_period;
    const MacroTectonics tectonics = make_macro_tectonics (seeds.ridge, period);
    // Only a wider world: a narrower one, as the tests and laboratories
    // make them, is the ordinary country in small. In quarters, so a
    // period that does not divide evenly by its samples still counts as
    // the round number it was meant as.
    const scale_factor_t scale =
      std::max (
        1.0f,
        std::round ((result.domain ().period_x () / (0.25f * ordinary_period))
                      .numerical_value_in (one)) *
          0.25f) *
      scale_factor[one];
    const NoiseShape warp_shape =
      macro_world ? macro_warp_shape : across (ordinary_warp_shape, scale);
    const NoiseShape continent_noise_shape =
      macro_world ? macro_continent_a_shape
                  : across (ordinary_continent_shape, scale);
    const NoiseShape plains_shape =
      macro_world ? macro_plains_shape : across (ordinary_plains_shape, scale);
    const NoiseShape mountain_shape =
      macro_world ? macro_mountain_a_shape
                  : across (ordinary_mountain_shape, scale);
    // The warp reaches as far over the ground as it ever did.
    const proportion_t warp_reach =
      macro_world ? tectonics.warp_reach
                  : (0.15f / scale.numerical_value_in (one)) * proportion[one];
    // The share of the lap one sample spans, across and down.
    const proportion_t inv_width =
      1.0f / static_cast<float> (width) * proportion[one];
    const proportion_t inv_height =
      1.0f / static_cast<float> (height) * proportion[one];
    std::atomic<std::size_t> next_row = 0;
    std::atomic<std::size_t> completed_rows = 0;

    const auto generate_rows = [&] {
      for (;;) {
        const std::size_t row =
          next_row.fetch_add (1, std::memory_order_relaxed);
        if (row >= height || stop.stop_requested ())
          break;
        const proportion_t v = static_cast<float> (row) * inv_height;
        for (std::size_t column = 0; column < width; ++column) {
          const proportion_t u = static_cast<float> (column) * inv_width;
          const int warp_cycles = warp_shape.cycles;
          const noise_signal_t warp_x =
            warp.fbm (on_lattice (u, warp_cycles) + 11.3f,
                      on_lattice (v, warp_cycles) + 7.7f,
                      warp_shape);
          const noise_signal_t warp_y =
            warp.fbm (on_lattice (u, warp_cycles) + 91.1f,
                      on_lattice (v, warp_cycles) + 33.9f,
                      warp_shape);
          const proportion_t warped_x = warped (warp_reach, warp_x, u);
          const proportion_t warped_y = warped (warp_reach, warp_y, v);

          const int continent_cycles = continent_noise_shape.cycles;
          ContinentShape continent =
            folded (base.fbm (on_lattice (warped_x, continent_cycles),
                              on_lattice (warped_y, continent_cycles),
                              continent_noise_shape)) *
            continent_shape[one];
          const int plains_cycles = plains_shape.cycles;
          const proportion_t plains =
            folded (base.fbm (on_lattice (warped_x, plains_cycles),
                              on_lattice (warped_y, plains_cycles),
                              plains_shape)) *
            proportion[one];
          const int mountain_cycles = mountain_shape.cycles;
          const noise_signal_t mountains =
            ridge.ridged (on_lattice (warped_x, mountain_cycles),
                          on_lattice (warped_y, mountain_cycles),
                          mountain_shape);

          const std::size_t offset = row * width + column;
          if (!macro_world) {
            // The share of the ground the mountains stand on.
            const proportion_t mountain_mask =
              smoothstep (0.55f, 0.82f, continent.numerical_value_in (one)) *
              proportion[one];
            const UpliftWeight lowland =
              quantity_cast<uplift_weight> (quantity_cast<dimensionless> (
                plains * 0.12f * (1.0f * proportion[one] - mountain_mask)));
            const UpliftWeight combined = quantity_cast<uplift_weight> (
              fma (quantity_cast<dimensionless> (mountains * 0.45f),
                   quantity_cast<dimensionless> (mountain_mask),
                   quantity_cast<uplift_weight> (
                     fma (continent, 0.55f * one, lowland))));
            continent_column[offset] = continent;
            uplift_column[offset] =
              smoothstep (0.0f, 1.0f, combined.numerical_value_in (one)) *
              uplift_weight[one];
          } else {
            // Pure 2D warped multi-plate tectonics (no plane waves or ovals):
            // combine incommensurate 2-cycle and 3-cycle domain-warped
            // continental plates with a second-stage warped ridged suture so
            // sinuous mountain chains, high cols, rolling shield hills, long
            // low-gradient foreland river basins, and deeply indented bays /
            // archipelagos emerge organically at every extent from 20–160 km.
            const proportion_t comp = tectonics.macro_complexity;
            const proportion_t shift_u =
              (warped_x.numerical_value_in (one) +
               tectonics.phase_u.numerical_value_in (one)) *
              proportion[one];
            const proportion_t shift_v =
              (warped_y.numerical_value_in (one) +
               tectonics.phase_v.numerical_value_in (one)) *
              proportion[one];
            const proportion_t cont_a =
              continent.numerical_value_in (one) * proportion[one];
            const proportion_t cont_b =
              folded (
                base.fbm (on_lattice (shift_u, macro_continent_b_shape.cycles),
                          on_lattice (shift_v, macro_continent_b_shape.cycles),
                          macro_continent_b_shape)) *
              proportion[one];
            const blend_weight_t w_b =
              (0.30f + 0.28f * comp.numerical_value_in (one)) *
              blend_weight[one];
            const proportion_t plate =
              ((1.0f - w_b.numerical_value_in (one)) *
                 cont_a.numerical_value_in (one) +
               w_b.numerical_value_in (one) * cont_b.numerical_value_in (one)) *
              proportion[one];

            // Secondary finer domain warp gives branching range sutures and
            // serrated alpine ridges without affecting the broad sea/land
            // shape.
            const noise_signal_t rwx =
              warp.fbm (on_lattice (warped_x, 3) + 27.4f,
                        on_lattice (warped_y, 3) + 51.2f,
                        { 3, 4, 2, 0.5f });
            const noise_signal_t rwy =
              warp.fbm (on_lattice (warped_x, 3) + 63.8f,
                        on_lattice (warped_y, 3) + 19.6f,
                        { 3, 4, 2, 0.5f });
            const proportion_t ridge_x =
              warped (tectonics.ridge_warp_reach, rwx, warped_x);
            const proportion_t ridge_y =
              warped (tectonics.ridge_warp_reach, rwy, warped_y);

            const proportion_t ridge_a =
              std::clamp (mountains.numerical_value_in (one), 0.0f, 1.0f) *
              proportion[one];
            const proportion_t ridge_b =
              std::clamp (
                ridge
                  .ridged (
                    on_lattice (ridge_x, macro_mountain_b_shape.cycles) + 17.3f,
                    on_lattice (ridge_y, macro_mountain_b_shape.cycles) + 41.9f,
                    macro_mountain_b_shape)
                  .numerical_value_in (one),
                0.0f,
                1.0f) *
              proportion[one];
            const blend_weight_t ridge_w =
              (0.35f + 0.25f * comp.numerical_value_in (one)) *
              blend_weight[one];
            const proportion_t ridge_mix =
              ((1.0f - ridge_w.numerical_value_in (one)) *
                 ridge_a.numerical_value_in (one) +
               ridge_w.numerical_value_in (one) *
                 ridge_b.numerical_value_in (one)) *
              proportion[one];

            // Perlin fBm clusters around 0.5 with ~0.09 std dev; expand its
            // contrast around 0.5 so ~20–26% of the torus sits below
            // coastline (0.40) as deeply indented seas, bays, and archipelagos
            // while ~74–80% forms a connected landmass with huge basins.
            const proportion_t shaped_land =
              std::clamp (0.485f +
                            1.95f * (plate.numerical_value_in (one) - 0.5f) +
                            0.08f * (ridge_mix.numerical_value_in (one) - 0.5f),
                          0.0f,
                          1.0f) *
              proportion[one];
            continent =
              shaped_land.numerical_value_in (one) * continent_shape[one];

            // Convex Fennoscandian hypsometry:
            //   - Coastal & lowland foreland (50..~220 m): gentle tilted shield
            //     with rolling boreal hills and broad navigable river valleys.
            //   - Piedmont & plateau belt (~220..650 m): secondary ranges,
            //     limestone tablelands, and dissected uplands.
            //   - Sinuous alpine mountain belts (~650..2,200 m): multi-peaked
            //     ranges rising along the highest tectonic culminations.
            const blend_weight_t above_coast =
              smoothstep (0.39f, 0.58f, shaped_land.numerical_value_in (one)) *
              blend_weight[one];
            const blend_weight_t foothill_mask =
              smoothstep (0.52f, 0.76f, shaped_land.numerical_value_in (one)) *
              blend_weight[one];
            const blend_weight_t alpine_raw =
              smoothstep (0.58f, 0.90f, shaped_land.numerical_value_in (one)) *
              blend_weight[one];
            const blend_weight_t alpine_mask =
              (alpine_raw.numerical_value_in (one) *
               alpine_raw.numerical_value_in (one)) *
              blend_weight[one];
            const proportion_t plains_val =
              plains.numerical_value_in (one) * proportion[one];

            const UpliftWeight shield_uplift =
              (above_coast.numerical_value_in (one) *
               tectonics.shield_boost.numerical_value_in (one) *
               (0.08f + 0.24f * plains_val.numerical_value_in (one) +
                0.26f * foothill_mask.numerical_value_in (one) *
                  ridge_mix.numerical_value_in (one))) *
              uplift_weight[one];
            const UpliftWeight foothill_uplift =
              (foothill_mask.numerical_value_in (one) *
               tectonics.peak_boost.numerical_value_in (one) *
               (0.08f + 0.26f * ridge_mix.numerical_value_in (one) *
                          ridge_mix.numerical_value_in (one))) *
              uplift_weight[one];
            const UpliftWeight alpine_uplift =
              (alpine_mask.numerical_value_in (one) *
               tectonics.peak_boost.numerical_value_in (one) *
               (0.28f + 1.05f * ridge_mix.numerical_value_in (one))) *
              uplift_weight[one];

            continent_column[offset] = continent;
            uplift_column[offset] =
              std::max (0.0f * uplift_weight[one],
                        shield_uplift + foothill_uplift + alpine_uplift);
          }
        }
        const std::size_t completed =
          completed_rows.fetch_add (1, std::memory_order_relaxed) + 1;
        if (progress && (completed % 8 == 0 || completed == height))
          progress (completed, height);
      }
    };

    const std::size_t hardware_threads =
      std::max (1u, std::thread::hardware_concurrency ());
    const std::size_t available_threads = std::min (
      parallel_width (), hardware_threads > 1 ? hardware_threads - 1 : 1);
    const std::size_t worker_count =
      result.size () < 65536 ? 1 : std::min (height, available_threads);
    if (worker_count == 1) {
      generate_rows ();
    } else {
      std::vector<std::jthread> workers;
      workers.reserve (worker_count - 1);
      for (std::size_t worker = 1; worker < worker_count; ++worker)
        workers.emplace_back (generate_rows);
      generate_rows ();
    }

    if (stop.stop_requested ())
      throw std::runtime_error ("Geological survey stopped");
    return result;
  }
}
