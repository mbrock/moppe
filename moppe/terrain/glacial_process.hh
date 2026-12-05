#ifndef MOPPE_TERRAIN_GLACIAL_PROCESS_HH
#define MOPPE_TERRAIN_GLACIAL_PROCESS_HH

#include <moppe/quantities.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/lithology.hh>
#include <moppe/terrain/sediment_transport.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace moppe::terrain {
  // Coupled 2D Shallow-Ice Approximation (SIA) glacial erosion and till /
  // meltwater sediment transport. Runs on a periodic coarse ice grid during
  // the late-orogeny glacial epoch, carving warm-based U-troughs, hanging
  // valleys, aspect-asymmetric headwall cirques, and periglacial alpine
  // aretes while conserving bedrock + till + glaciofluvial washload mass.
  struct GlacialEvolution {
    bool enabled = false;
    julian_years_t start_time = 1400000.0f * moppe::astronomy::Julian_year;
    julian_years_t end_time = 1800000.0f * moppe::astronomy::Julian_year;
    // Equilibrium-line altitude (ELA) as a share of pre-glacial p99.5 dry
    // relief during onset cirque (first quarter), valley maximum (middle
    // half), and recessional alpine (final quarter) stages.
    proportion_t cirque_ela_share = 0.62f * proportion[mp_units::one];
    proportion_t valley_ela_share = 0.42f * proportion[mp_units::one];
    proportion_t recessional_ela_share = 0.56f * proportion[mp_units::one];
    // Insolation ELA shift between sun-facing (SSW) and shaded (NNE) slopes.
    meters_t aspect_ela_shift = 155.0f * mp_units::si::metre;
    // Warm-based basal sliding abrasion/quarrying rate at reference shear
    // stress index (h * S = 14 m).
    meters_per_julian_year_t erosion_rate =
      6.5e-5f * mp_units::si::metre / moppe::astronomy::Julian_year;
    // Fraction of eroded glacial rock transported as basal till/moraine; the
    // remainder (1 - till_retention) enters glaciofluvial meltwater routing.
    proportion_t till_retention = 0.18f * proportion[mp_units::one];
    // Maximum coarse ice-solver lattice extent along each axis.
    std::uint32_t max_ice_grid = 512;
  };

  struct GlacialGrid {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    meters_t dx = 0.0f * mp_units::si::metre;
    meters_t dz = 0.0f * mp_units::si::metre;
  };

  struct GlacialSubsteps {
    julian_years_t dt_ice = 0.0f * moppe::astronomy::Julian_year;
    square_meters_per_julian_year_t diffusivity_cap =
      0.0f * mp_units::si::metre * mp_units::si::metre /
      moppe::astronomy::Julian_year;
    std::uint32_t substeps = 0;
  };

  struct GlacialIceState {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<meters_t> ice_thickness;
    std::optional<meters_t> relief;
  };

  struct GlacialStepReport {
    SedimentVolume eroded = SedimentVolume::zero ();
    SedimentVolume till_deposited = SedimentVolume::zero ();
    SedimentVolume meltwater_supplied = SedimentVolume::zero ();
    SedimentVolume smoothed_transferred = SedimentVolume::zero ();
  };

  void validate_glacial_evolution (const GlacialEvolution& parameters);

  GlacialGrid glacial_ice_grid (const TerrainDomain& domain,
                                std::uint32_t max_ice_grid) noexcept;

  bool glacial_step_active (const GlacialEvolution& parameters,
                            julian_years_f64_t elapsed) noexcept;

  proportion_t glacial_ela_share (const GlacialEvolution& parameters,
                                  julian_years_f64_t elapsed) noexcept;

  GlacialSubsteps glacial_sia_schedule (const GlacialGrid& ice_grid) noexcept;

  meters_t
  measure_glacial_relief (std::span<const SurfaceElevation> coarse_heights,
                          SurfaceElevation sea_level);

  GlacialStepReport
  run_glacial_step_cpu (const TerrainDomain& domain,
                        std::span<SurfaceElevation> elevations,
                        std::span<SedimentThickness> mobile_sediment,
                        std::span<SedimentThickness> eroded_thickness,
                        std::span<SedimentThickness> deposited_thickness,
                        std::span<const std::uint8_t> ocean,
                        std::span<const meters_per_julian_year_t> uplift_rate,
                        julian_years_f64_t elapsed,
                        julian_years_f64_t dt,
                        julian_years_f64_t remaining_uplift_after,
                        SurfaceElevation sea_level,
                        const Lithology& lithology,
                        const GlacialEvolution& parameters,
                        GlacialIceState& state,
                        std::vector<SedimentVolume>& meltwater_supply);
}

#endif
