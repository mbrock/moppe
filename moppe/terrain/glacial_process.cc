#include <moppe/correct_math.hh>
#include <moppe/parallel.hh>
#include <moppe/terrain/glacial_process.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include <mp-units/math.h>

namespace moppe::terrain {
  namespace {
    using moppe::astronomy::Julian_year;
    using mp_units::isfinite;
    using mp_units::one;

    constexpr auto glacial_cubic_metre = u::m * u::m * u::m;
    constexpr auto glacial_square_metre = u::m * u::m;
    constexpr meters_t calving_shelf_cutoff = 160.0f * u::m;
    constexpr meters_t maximum_step_till = 12.0f * u::m;
    constexpr std::uint32_t debris_advection_substeps = 120u;
    constexpr std::uint32_t trough_smoothing_passes = 8u;
    constexpr std::uint32_t periglacial_shatter_passes = 8u;

    using InverseSquareMetresF64 =
      mp_units::quantity<one / (u::m * u::m), double>;
    using MassBalanceLapse = mp_units::quantity<one / Julian_year, float>;
    using GlacialShearIndex = meters_t;
    using SpanCoordinate = mp_units::quantity<span_coordinate[one], float>;
    using ScaleF64 = mp_units::quantity<scale_factor[one], double>;
    using ProportionF64 = mp_units::quantity<proportion[one], double>;
    using WorkingArea = mp_units::quantity<u::m * u::m, double>;

    struct CoarseSurface {
      meters_t surface_elevation = 0.0f * u::m;
      slope_t surface_slope = 0.0f * terrain_slope[one];
      blend_weight_t ice_cover = 0.0f * blend_weight[one];
      proportion_t deposit_fraction = 0.0f * proportion[one];
    };

    struct AdvectionWeights {
      proportion_t plus_x = 0.0f * proportion[one];
      proportion_t minus_x = 0.0f * proportion[one];
      proportion_t plus_z = 0.0f * proportion[one];
      proportion_t minus_z = 0.0f * proportion[one];
    };

    template <mp_units::Quantity Q>
    blend_weight_t smoothstep_quantity (Q edge0, Q edge1, Q value) noexcept {
      const proportion_t t =
        std::clamp (
          ((value - edge0) / (edge1 - edge0)).numerical_value_in (one),
          0.0f,
          1.0f) *
        proportion[one];
      const proportion_t s = quantity_cast<proportion> (t * t);
      return (s.numerical_value_in (one) *
              (3.0f - 2.0f * t.numerical_value_in (one))) *
             blend_weight[one];
    }

    std::uint32_t wrap_axis (int coord, std::uint32_t size) noexcept {
      const int n = static_cast<int> (size);
      const int r = coord % n;
      return static_cast<std::uint32_t> (r < 0 ? r + n : r);
    }

    std::size_t coarse_index (std::uint32_t x,
                              std::uint32_t z,
                              std::uint32_t width) noexcept {
      return static_cast<std::size_t> (z) * width + x;
    }

    std::uint32_t glacial_axis_size (std::uint32_t fine_size,
                                     std::uint32_t max_ice_grid) noexcept {
      if (fine_size <= max_ice_grid)
        return fine_size;
      const std::uint32_t min_block =
        (fine_size + max_ice_grid - 1u) / max_ice_grid;
      for (std::uint32_t block = min_block; block <= fine_size; ++block) {
        if (fine_size % block == 0u) {
          const std::uint32_t coarse = fine_size / block;
          if (coarse >= 32u)
            return coarse;
          break;
        }
      }
      return fine_size;
    }

    // Symmetric staggered-face SIA ice flux [m^2 / yr] from cell a to cell b.
    // Identical argument ordering ensures q(a->b) on cell a equals q(a->b) on
    // cell b to the last bit.
    square_meters_per_julian_year_t
    sia_face_flux (meters_t ha,
                   meters_t hb,
                   meters_t surface_a,
                   meters_t surface_b,
                   meters_t surface_a_minus,
                   meters_t surface_a_plus,
                   meters_t surface_b_minus,
                   meters_t surface_b_plus,
                   meters_t d_main,
                   meters_t d_cross,
                   square_meters_per_julian_year_t diffusivity_cap) noexcept {
      constexpr scale_factor_t a_def = 3.0e-5f * scale_factor[one];
      constexpr scale_factor_t a_slide = 4.2e-3f * scale_factor[one];

      const meters_t hf = 0.5f * (ha + hb);
      const bool has_ice =
        surface_a >= surface_b ? (ha > 1e-3f * u::m) : (hb > 1e-3f * u::m);
      if (!has_ice)
        return 0.0f * glacial_square_metre / Julian_year;

      const grade_t dh_main =
        quantity_cast<grade> ((surface_b - surface_a) / d_main);
      const grade_t dh_cross =
        quantity_cast<grade> (0.25f *
                              ((surface_a_plus - surface_a_minus) +
                               (surface_b_plus - surface_b_minus)) /
                              d_cross);
      const slope_t slope =
        std::min (1.0f,
                  std::sqrt (dh_main.numerical_value_in (one) *
                               dh_main.numerical_value_in (one) +
                             dh_cross.numerical_value_in (one) *
                               dh_cross.numerical_value_in (one))) *
        terrain_slope[one];
      const GlacialShearIndex shear = hf * slope.numerical_value_in (one);
      const blend_weight_t warm =
        (smoothstep_quantity (22.0f * u::m, 90.0f * u::m, hf)
           .numerical_value_in (one) *
         smoothstep_quantity (1.4f * u::m, 9.0f * u::m, shear)
           .numerical_value_in (one)) *
        blend_weight[one];
      const scale_factor_t hf_s = meters_value (hf) * scale_factor[one];
      const scale_factor_t hf2 = quantity_cast<scale_factor> (hf_s * hf_s);
      const scale_factor_t hf3 = quantity_cast<scale_factor> (hf2 * hf_s);
      const scale_factor_t hf5 = quantity_cast<scale_factor> (hf3 * hf2);
      const scale_factor_t s_s =
        slope.numerical_value_in (one) * scale_factor[one];
      const square_meters_per_julian_year_t raw_diff =
        (a_def.numerical_value_in (one) * hf5.numerical_value_in (one) *
           s_s.numerical_value_in (one) * s_s.numerical_value_in (one) +
         a_slide.numerical_value_in (one) * warm.numerical_value_in (one) *
           hf3.numerical_value_in (one) * s_s.numerical_value_in (one)) *
        glacial_square_metre / Julian_year;
      const square_meters_per_julian_year_t eff_diff =
        std::min (diffusivity_cap, raw_diff);
      return -eff_diff * dh_main.numerical_value_in (one);
    }

    struct BilinearStencil {
      std::size_t i00 = 0;
      std::size_t i10 = 0;
      std::size_t i01 = 0;
      std::size_t i11 = 0;
      blend_weight_t wx = 0.0f * blend_weight[one];
      blend_weight_t wz = 0.0f * blend_weight[one];
    };

    BilinearStencil
    periodic_bilinear_stencil (std::uint32_t fx,
                               std::uint32_t fz,
                               std::uint32_t fine_w,
                               std::uint32_t fine_h,
                               std::uint32_t coarse_w,
                               std::uint32_t coarse_h) noexcept {
      const scale_factor_t bx =
        (static_cast<float> (fine_w) / static_cast<float> (coarse_w)) *
        scale_factor[one];
      const scale_factor_t bz =
        (static_cast<float> (fine_h) / static_cast<float> (coarse_h)) *
        scale_factor[one];
      const SpanCoordinate ux =
        ((static_cast<float> (fx) + 0.5f) / bx.numerical_value_in (one) -
         0.5f) *
        span_coordinate[one];
      const SpanCoordinate uz =
        ((static_cast<float> (fz) + 0.5f) / bz.numerical_value_in (one) -
         0.5f) *
        span_coordinate[one];
      const SpanCoordinate x0f =
        std::floor (ux.numerical_value_in (one)) * span_coordinate[one];
      const SpanCoordinate z0f =
        std::floor (uz.numerical_value_in (one)) * span_coordinate[one];
      const int x0 = static_cast<int> (x0f.numerical_value_in (one));
      const int z0 = static_cast<int> (z0f.numerical_value_in (one));
      const std::uint32_t ix0 = wrap_axis (x0, coarse_w);
      const std::uint32_t ix1 = wrap_axis (x0 + 1, coarse_w);
      const std::uint32_t iz0 = wrap_axis (z0, coarse_h);
      const std::uint32_t iz1 = wrap_axis (z0 + 1, coarse_h);
      return {
        .i00 = coarse_index (ix0, iz0, coarse_w),
        .i10 = coarse_index (ix1, iz0, coarse_w),
        .i01 = coarse_index (ix0, iz1, coarse_w),
        .i11 = coarse_index (ix1, iz1, coarse_w),
        .wx = (ux - x0f).numerical_value_in (one) * blend_weight[one],
        .wz = (uz - z0f).numerical_value_in (one) * blend_weight[one],
      };
    }

    template <typename QuantityT>
    QuantityT sample_bilinear (std::span<const QuantityT> field,
                               const BilinearStencil& st) noexcept {
      const blend_weight_t tx = st.wx;
      const blend_weight_t tz = st.wz;
      const QuantityT top = field[st.i00] + (field[st.i10] - field[st.i00]) *
                                              tx.numerical_value_in (one);
      const QuantityT bot = field[st.i01] + (field[st.i11] - field[st.i01]) *
                                              tx.numerical_value_in (one);
      return top + (bot - top) * tz.numerical_value_in (one);
    }

    CoarseSurface sample_surface_bilinear (std::span<const CoarseSurface> field,
                                           const BilinearStencil& st) noexcept {
      const blend_weight_t tx = st.wx;
      const blend_weight_t tz = st.wz;
      auto blend = [&] (auto proj) {
        const auto a0 = proj (field[st.i00]);
        const auto a1 = proj (field[st.i10]);
        const auto b0 = proj (field[st.i01]);
        const auto b1 = proj (field[st.i11]);
        const auto top = a0 + (a1 - a0) * tx.numerical_value_in (one);
        const auto bot = b0 + (b1 - b0) * tx.numerical_value_in (one);
        return top + (bot - top) * tz.numerical_value_in (one);
      };
      return {
        .surface_elevation =
          blend ([] (const CoarseSurface& s) { return s.surface_elevation; }),
        .surface_slope =
          blend ([] (const CoarseSurface& s) { return s.surface_slope; }),
        .ice_cover =
          blend ([] (const CoarseSurface& s) { return s.ice_cover; }),
        .deposit_fraction = 0.0f * proportion[one],
      };
    }

    SedimentVolume volume_from_meters (meters_f64_t sum_meters,
                                       square_meters_t cell_area) noexcept {
      return (sum_meters * WorkingArea (cell_area))
               .numerical_value_in (glacial_cubic_metre) *
             sediment_volume[glacial_cubic_metre];
    }
  }

  void validate_glacial_evolution (const GlacialEvolution& p) {
    if (!isfinite (p.start_time) || p.start_time < 0 * Julian_year ||
        !isfinite (p.end_time) || p.end_time < p.start_time ||
        !isfinite (p.cirque_ela_share) ||
        p.cirque_ela_share < 0.0f * proportion[one] ||
        p.cirque_ela_share > 1.5f * proportion[one] ||
        !isfinite (p.valley_ela_share) ||
        p.valley_ela_share < 0.0f * proportion[one] ||
        p.valley_ela_share > 1.5f * proportion[one] ||
        !isfinite (p.recessional_ela_share) ||
        p.recessional_ela_share < 0.0f * proportion[one] ||
        p.recessional_ela_share > 1.5f * proportion[one] ||
        !isfinite (p.aspect_ela_shift) || p.aspect_ela_shift < 0.0f * u::m ||
        !isfinite (p.erosion_rate) ||
        p.erosion_rate < 0.0f * u::m / Julian_year ||
        !isfinite (p.till_retention) ||
        p.till_retention < 0.0f * proportion[one] ||
        p.till_retention > 1.0f * proportion[one] || p.max_ice_grid < 16u)
      throw std::invalid_argument ("invalid glacial evolution parameters");
  }

  GlacialGrid glacial_ice_grid (const TerrainDomain& domain,
                                std::uint32_t max_ice_grid) noexcept {
    const std::uint32_t fine_w = static_cast<std::uint32_t> (domain.width ());
    const std::uint32_t fine_h = static_cast<std::uint32_t> (domain.height ());
    const std::uint32_t gx = glacial_axis_size (fine_w, max_ice_grid);
    const std::uint32_t gz = glacial_axis_size (fine_h, max_ice_grid);
    const meters_t dx =
      domain.period_x () / static_cast<float> (std::max (1u, gx));
    const meters_t dz =
      domain.period_z () / static_cast<float> (std::max (1u, gz));
    return { .width = gx, .height = gz, .dx = dx, .dz = dz };
  }

  bool glacial_step_active (const GlacialEvolution& parameters,
                            julian_years_f64_t elapsed) noexcept {
    if (!parameters.enabled)
      return false;
    return elapsed >= julian_years_f64_t (parameters.start_time) &&
           elapsed < julian_years_f64_t (parameters.end_time);
  }

  proportion_t glacial_ela_share (const GlacialEvolution& parameters,
                                  julian_years_f64_t elapsed) noexcept {
    const julian_years_f64_t span = julian_years_f64_t (parameters.end_time) -
                                    julian_years_f64_t (parameters.start_time);
    if (span <= julian_years_f64_t::zero ())
      return parameters.valley_ela_share;
    const ProportionF64 phase =
      ((elapsed - julian_years_f64_t (parameters.start_time)) / span)
        .numerical_value_in (one) *
      proportion[one];
    if (phase < 0.25 * proportion[one])
      return parameters.cirque_ela_share;
    if (phase < 0.75 * proportion[one])
      return parameters.valley_ela_share;
    return parameters.recessional_ela_share;
  }

  GlacialSubsteps glacial_sia_schedule (const GlacialGrid& ice_grid) noexcept {
    const meters_f64_t dx = meters_f64_t (ice_grid.dx);
    const meters_f64_t dz = meters_f64_t (ice_grid.dz);
    const InverseSquareMetresF64 inv_d2 =
      (1.0 * one) / (dx * dx) + (1.0 * one) / (dz * dz);
    // Strict 2D explicit diffusion CFL limit is 0.25 / (D * inv_d2); keep at
    // 0.22 for unconditional stability across every grid aspect ratio.
    using DiffF64 =
      mp_units::quantity<glacial_square_metre / Julian_year, double>;
    const DiffF64 min_cap =
      std::min (3.5e4 * glacial_square_metre / Julian_year,
                (0.22 * one) / (0.015 * Julian_year * inv_d2));
    const DiffF64 d_cap =
      std::clamp ((0.22 * one) / (0.04 * Julian_year * inv_d2),
                  min_cap,
                  1.6e5 * glacial_square_metre / Julian_year);
    const julian_years_f64_t dt_ice =
      std::min (0.35 * Julian_year, (0.22 * one) / (d_cap * inv_d2));
    const std::uint32_t substeps = static_cast<std::uint32_t> (std::clamp (
      std::llround ((50.0 * Julian_year / dt_ice).numerical_value_in (one)),
      250ll,
      700ll));
    return {
      .dt_ice = mp_units::value_cast<float> (dt_ice),
      .diffusivity_cap = mp_units::value_cast<float> (d_cap),
      .substeps = substeps,
    };
  }

  meters_t
  measure_glacial_relief (std::span<const SurfaceElevation> coarse_heights,
                          SurfaceElevation sea_level) {
    std::vector<meters_t> dry_relief;
    dry_relief.reserve (coarse_heights.size ());
    for (const SurfaceElevation z : coarse_heights) {
      if (z > sea_level)
        dry_relief.push_back (quantity_cast<isq::length> (z - sea_level));
    }
    if (dry_relief.empty ())
      return 0.0f * u::m;
    const std::size_t rank =
      std::min (dry_relief.size () - 1,
                static_cast<std::size_t> (
                  0.995 * static_cast<double> (dry_relief.size () - 1)));
    std::nth_element (dry_relief.begin (),
                      dry_relief.begin () + static_cast<std::ptrdiff_t> (rank),
                      dry_relief.end ());
    return dry_relief[rank];
  }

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
                        std::vector<SedimentVolume>& meltwater_supply) {
    const std::size_t count = domain.size ();
    meltwater_supply.assign (count, SedimentVolume::zero ());
    GlacialStepReport report {};

    const GlacialGrid ice_grid =
      glacial_ice_grid (domain, parameters.max_ice_grid);
    const std::uint32_t fine_w = static_cast<std::uint32_t> (domain.width ());
    const std::uint32_t fine_h = static_cast<std::uint32_t> (domain.height ());
    const std::uint32_t gx = ice_grid.width;
    const std::uint32_t gz = ice_grid.height;
    const std::uint32_t bx = fine_w / gx;
    const std::uint32_t bz = fine_h / gz;
    const std::size_t coarse_count = static_cast<std::size_t> (gx) * gz;
    const meters_t sea_m = surface_elevation_value (sea_level) * u::m;

    // 1. Exact block-average coarse bed elevation z_c.
    std::vector<SurfaceElevation> z_coarse (coarse_count, sea_level);
    const scale_factor_t inv_block =
      (1.0f / static_cast<float> (bx * bz)) * scale_factor[one];
    parallel_for (gz, 16, [&] (std::size_t z0, std::size_t z1) {
      for (std::size_t cz = z0; cz < z1; ++cz) {
        for (std::uint32_t cx = 0; cx < gx; ++cx) {
          meters_t sum = 0.0f * u::m;
          for (std::uint32_t dz_i = 0; dz_i < bz; ++dz_i) {
            const std::size_t row =
              (cz * bz + dz_i) * static_cast<std::size_t> (fine_w) + cx * bx;
            for (std::uint32_t dx_i = 0; dx_i < bx; ++dx_i)
              sum += surface_elevation_value (elevations[row + dx_i]) * u::m;
          }
          z_coarse[cz * gx + cx] =
            surface_elevation_point (sum * inv_block.numerical_value_in (one));
        }
      }
    });

    if (!state.relief)
      state.relief = measure_glacial_relief (z_coarse, sea_level);
    if (*state.relief <= 1.0f * u::m)
      return report;

    if (state.width != gx || state.height != gz ||
        state.ice_thickness.size () != coarse_count) {
      state.width = gx;
      state.height = gz;
      state.ice_thickness.assign (coarse_count, 0.0f * u::m);
    }

    // 2. Aspect-shifted effective ELA (shaded NNE lower than warm SSW).
    const proportion_t ela_share = glacial_ela_share (parameters, elapsed);
    const meters_t ela_base =
      sea_m + ela_share.numerical_value_in (one) * (*state.relief);
    std::vector<meters_t> ela_eff (coarse_count, ela_base);
    const meters_t two_dx = 2.0f * ice_grid.dx;
    const meters_t two_dz = 2.0f * ice_grid.dz;
    parallel_for (gz, 16, [&] (std::size_t z0, std::size_t z1) {
      for (std::size_t cz = z0; cz < z1; ++cz) {
        const std::uint32_t cz_u = static_cast<std::uint32_t> (cz);
        const std::uint32_t zm = wrap_axis (static_cast<int> (cz_u) - 1, gz);
        const std::uint32_t zp = wrap_axis (static_cast<int> (cz_u) + 1, gz);
        for (std::uint32_t cx = 0; cx < gx; ++cx) {
          const std::uint32_t xm = wrap_axis (static_cast<int> (cx) - 1, gx);
          const std::uint32_t xp = wrap_axis (static_cast<int> (cx) + 1, gx);
          const grade_t dz_dx = quantity_cast<grade> (
            mp_units::isq::height (z_coarse[coarse_index (xp, cz_u, gx)] -
                                   z_coarse[coarse_index (xm, cz_u, gx)]) /
            two_dx);
          const grade_t dz_dz = quantity_cast<grade> (
            mp_units::isq::height (z_coarse[coarse_index (cx, zp, gx)] -
                                   z_coarse[coarse_index (cx, zm, gx)]) /
            two_dz);
          const scale_factor_t inv_n =
            (1.0f / std::sqrt (1.0f +
                               dz_dx.numerical_value_in (one) *
                                 dz_dx.numerical_value_in (one) +
                               dz_dz.numerical_value_in (one) *
                                 dz_dz.numerical_value_in (one))) *
            scale_factor[one];
          const SpanCoordinate warm_aspect =
            (-0.50f * (-dz_dx.numerical_value_in (one) *
                       inv_n.numerical_value_in (one)) +
             0.8660254f * (-dz_dz.numerical_value_in (one) *
                           inv_n.numerical_value_in (one))) *
            span_coordinate[one];
          ela_eff[coarse_index (cx, cz_u, gx)] =
            ela_base +
            parameters.aspect_ela_shift * warm_aspect.numerical_value_in (one);
        }
      }
    });

    // 3. Coupled 2D SIA ice-flow spin-up with marine tidewater calving.
    const GlacialSubsteps schedule = glacial_sia_schedule (ice_grid);
    constexpr MassBalanceLapse gamma_mb = 0.0065f * one / Julian_year;
    constexpr meters_per_julian_year_t b_acc_max = 1.5f * u::m / Julian_year;
    constexpr meters_per_julian_year_t b_abl_max = 8.0f * u::m / Julian_year;
    constexpr meters_per_julian_year_t b_calve = -25.0f * u::m / Julian_year;

    std::vector<meters_t> ice_next (coarse_count, 0.0f * u::m);
    std::vector<meters_t> z_c_m (coarse_count, 0.0f * u::m);
    for (std::size_t c = 0; c < coarse_count; ++c)
      z_c_m[c] = surface_elevation_value (z_coarse[c]) * u::m;

    for (std::uint32_t sub = 0; sub < schedule.substeps; ++sub) {
      const auto& h_in = state.ice_thickness;
      parallel_for (gz, 16, [&] (std::size_t z0, std::size_t z1) {
        for (std::size_t cz = z0; cz < z1; ++cz) {
          const std::uint32_t cz_u = static_cast<std::uint32_t> (cz);
          const std::uint32_t zm = wrap_axis (static_cast<int> (cz_u) - 1, gz);
          const std::uint32_t zp = wrap_axis (static_cast<int> (cz_u) + 1, gz);
          for (std::uint32_t cx = 0; cx < gx; ++cx) {
            const std::uint32_t xm = wrap_axis (static_cast<int> (cx) - 1, gx);
            const std::uint32_t xp = wrap_axis (static_cast<int> (cx) + 1, gx);

            auto surf = [&] (std::uint32_t x, std::uint32_t z) {
              const std::size_t idx = coarse_index (x, z, gx);
              return z_c_m[idx] + h_in[idx];
            };

            const std::size_t c = coarse_index (cx, cz_u, gx);
            const meters_t zc = z_c_m[c];
            const meters_t hc = h_in[c];
            const meters_t h_clim = zc + 0.25f * hc;
            meters_per_julian_year_t b = std::clamp (
              gamma_mb * (h_clim - ela_eff[c]), -b_abl_max, b_acc_max);
            if (zc < sea_m) {
              const meters_t h_float =
                1.12f * std::max (0.0f * u::m, sea_m - zc);
              if (hc < h_float)
                b = b_calve;
            }

            const meters_t sc = zc + hc;
            const meters_t sxp = surf (xp, cz_u);
            const meters_t sxm = surf (xm, cz_u);
            const meters_t szp = surf (cx, zp);
            const meters_t szm = surf (cx, zm);

            const auto qx_r = sia_face_flux (hc,
                                             h_in[coarse_index (xp, cz_u, gx)],
                                             sc,
                                             sxp,
                                             szm,
                                             szp,
                                             surf (xp, zm),
                                             surf (xp, zp),
                                             ice_grid.dx,
                                             ice_grid.dz,
                                             schedule.diffusivity_cap);
            const auto qx_l = sia_face_flux (h_in[coarse_index (xm, cz_u, gx)],
                                             hc,
                                             sxm,
                                             sc,
                                             surf (xm, zm),
                                             surf (xm, zp),
                                             szm,
                                             szp,
                                             ice_grid.dx,
                                             ice_grid.dz,
                                             schedule.diffusivity_cap);
            const auto qz_d = sia_face_flux (hc,
                                             h_in[coarse_index (cx, zp, gx)],
                                             sc,
                                             szp,
                                             sxm,
                                             sxp,
                                             surf (xm, zp),
                                             surf (xp, zp),
                                             ice_grid.dz,
                                             ice_grid.dx,
                                             schedule.diffusivity_cap);
            const auto qz_u = sia_face_flux (h_in[coarse_index (cx, zm, gx)],
                                             hc,
                                             szm,
                                             sc,
                                             surf (xm, zm),
                                             surf (xp, zm),
                                             sxm,
                                             sxp,
                                             ice_grid.dz,
                                             ice_grid.dx,
                                             schedule.diffusivity_cap);
            const meters_per_julian_year_t div_q =
              (qx_r - qx_l) / ice_grid.dx + (qz_d - qz_u) / ice_grid.dz;
            ice_next[c] =
              std::max (0.0f * u::m, hc + schedule.dt_ice * (b - div_q));
          }
        }
      });
      state.ice_thickness.swap (ice_next);
    }

    // 4. Coarse ice surface geometry, ablation deposition share, and upwind
    // flow.
    std::vector<CoarseSurface> coarse_surf (coarse_count);
    std::vector<AdvectionWeights> advect_w (coarse_count);
    parallel_for (gz, 16, [&] (std::size_t z0, std::size_t z1) {
      for (std::size_t cz = z0; cz < z1; ++cz) {
        const std::uint32_t cz_u = static_cast<std::uint32_t> (cz);
        const std::uint32_t zm = wrap_axis (static_cast<int> (cz_u) - 1, gz);
        const std::uint32_t zp = wrap_axis (static_cast<int> (cz_u) + 1, gz);
        for (std::uint32_t cx = 0; cx < gx; ++cx) {
          const std::uint32_t xm = wrap_axis (static_cast<int> (cx) - 1, gx);
          const std::uint32_t xp = wrap_axis (static_cast<int> (cx) + 1, gx);
          const std::size_t c = coarse_index (cx, cz_u, gx);
          const meters_t zc = z_c_m[c];
          const meters_t hc = state.ice_thickness[c];
          const meters_t sc = zc + hc;
          const meters_t sxp = z_c_m[coarse_index (xp, cz_u, gx)] +
                               state.ice_thickness[coarse_index (xp, cz_u, gx)];
          const meters_t sxm = z_c_m[coarse_index (xm, cz_u, gx)] +
                               state.ice_thickness[coarse_index (xm, cz_u, gx)];
          const meters_t szp = z_c_m[coarse_index (cx, zp, gx)] +
                               state.ice_thickness[coarse_index (cx, zp, gx)];
          const meters_t szm = z_c_m[coarse_index (cx, zm, gx)] +
                               state.ice_thickness[coarse_index (cx, zm, gx)];
          const grade_t dhx = quantity_cast<grade> ((sxp - sxm) / two_dx);
          const grade_t dhz = quantity_cast<grade> ((szp - szm) / two_dz);
          const slope_t grad =
            std::sqrt (
              dhx.numerical_value_in (one) * dhx.numerical_value_in (one) +
              dhz.numerical_value_in (one) * dhz.numerical_value_in (one)) *
            terrain_slope[one];
          const slope_t s_h = std::min (0.65f * terrain_slope[one], grad);
          const blend_weight_t ice_cov =
            smoothstep_quantity (2.0f * u::m, 20.0f * u::m, hc);

          const meters_per_julian_year_t b_now = std::clamp (
            gamma_mb * (zc + 0.25f * hc - ela_eff[c]), -b_abl_max, b_acc_max);
          const blend_weight_t ablation_w = smoothstep_quantity (
            -0.1f * u::m / Julian_year, -2.2f * u::m / Julian_year, b_now);
          const blend_weight_t margin_w =
            1.0f * blend_weight[one] -
            smoothstep_quantity (5.0f * u::m, 40.0f * u::m, hc);
          const blend_weight_t melt_on = smoothstep_quantity (
            0.0f * u::m / Julian_year, -0.4f * u::m / Julian_year, b_now);
          const proportion_t dep_f =
            zc < sea_m - 40.0f * u::m
              ? 0.0f * proportion[one]
              : std::clamp (0.12f * ablation_w.numerical_value_in (one) +
                              0.18f * margin_w.numerical_value_in (one) *
                                melt_on.numerical_value_in (one),
                            0.0f,
                            0.45f) *
                  proportion[one];
          coarse_surf[c] = {
            .surface_elevation = sc,
            .surface_slope = s_h,
            .ice_cover = ice_cov,
            .deposit_fraction = dep_f,
          };

          const slope_t vel_mag = grad + 1e-8f * terrain_slope[one];
          const SpanCoordinate ux =
            (-dhx.numerical_value_in (one) / vel_mag.numerical_value_in (one)) *
            span_coordinate[one];
          const SpanCoordinate uz =
            (-dhz.numerical_value_in (one) / vel_mag.numerical_value_in (one)) *
            span_coordinate[one];
          const proportion_t w_px =
            std::max (0.0f, ux.numerical_value_in (one)) * proportion[one];
          const proportion_t w_mx =
            std::max (0.0f, -ux.numerical_value_in (one)) * proportion[one];
          const proportion_t w_pz =
            std::max (0.0f, uz.numerical_value_in (one)) * proportion[one];
          const proportion_t w_mz =
            std::max (0.0f, -uz.numerical_value_in (one)) * proportion[one];
          const proportion_t w_sum =
            std::max (1e-8f * proportion[one], w_px + w_mx + w_pz + w_mz);
          const proportion_t move =
            (smoothstep_quantity (2.0f * u::m, 22.0f * u::m, hc)
               .numerical_value_in (one) *
             0.72f) *
            proportion[one];
          const scale_factor_t move_scale =
            (move / w_sum).numerical_value_in (one) * scale_factor[one];
          advect_w[c] = {
            .plus_x = w_px * move_scale.numerical_value_in (one),
            .minus_x = w_mx * move_scale.numerical_value_in (one),
            .plus_z = w_pz * move_scale.numerical_value_in (one),
            .minus_z = w_mz * move_scale.numerical_value_in (one),
          };
        }
      }
    });

    // 5. Fine-grid warm-based sliding abrasion & quarrying.
    std::vector<meters_t> cut_fine (count, 0.0f * u::m);
    // Positive values carry subglacial trough smoothing weight; -1 marks
    // exposed alpine nunataks above ELA for periglacial frost-shattering.
    std::vector<SpanCoordinate> smooth_mask (count,
                                             0.0f * span_coordinate[one]);
    const julian_years_t dt_yr = mp_units::value_cast<float> (dt);
    const meters_t calving_floor = sea_m - calving_shelf_cutoff;
    const meters_t nunatak_floor = ela_base - 80.0f * u::m;

    parallel_for (fine_h, 16, [&] (std::size_t z0, std::size_t z1) {
      for (std::size_t fz = z0; fz < z1; ++fz) {
        for (std::uint32_t fx = 0; fx < fine_w; ++fx) {
          const std::size_t i = fz * static_cast<std::size_t> (fine_w) + fx;
          const BilinearStencil st = periodic_bilinear_stencil (
            fx, static_cast<std::uint32_t> (fz), fine_w, fine_h, gx, gz);
          const CoarseSurface s = sample_surface_bilinear (coarse_surf, st);
          const meters_t hi = surface_elevation_value (elevations[i]) * u::m;
          const meters_t h_fine =
            std::max (0.0f * u::m, s.surface_elevation - hi) *
            s.ice_cover.numerical_value_in (one);
          const GlacialShearIndex tau =
            h_fine * s.surface_slope.numerical_value_in (one);
          const blend_weight_t w_warm =
            (smoothstep_quantity (20.0f * u::m, 85.0f * u::m, h_fine)
               .numerical_value_in (one) *
             smoothstep_quantity (1.5f * u::m, 9.0f * u::m, tau)
               .numerical_value_in (one)) *
            blend_weight[one];

          scale_factor_t glac_k = 1.0f * scale_factor[one];
          if (lithology.enabled && w_warm > 0.0f * blend_weight[one] &&
              !ocean[i]) {
            const auto lap = domain.lap_position (domain.index (i));
            const ScaleF64 rock_uf =
              static_cast<double> (
                lithology.uplift_factor_at (lap).numerical_value_in (one)) *
              scale_factor[one];
            const meters_f64_t bed_m =
              mp_units::isq::height (elevations[i].delta_from_zero ()) -
              meters_f64_t (mobile_sediment[i]) +
              remaining_uplift_after *
                (rock_uf.numerical_value_in (one) * uplift_rate[i]);
            const SurfaceElevation rock_z =
              surface_elevation_point (mp_units::value_cast<float> (bed_m));
            const ErodibilityFactor rock_k =
              lithology.sample (lap, rock_z, mobile_sediment[i]).erodibility;
            glac_k =
              std::clamp (
                std::sqrt (std::max (0.0f, rock_k.numerical_value_in (one))),
                0.55f,
                1.60f) *
              scale_factor[one];
          }

          meters_t cut = 0.0f * u::m;
          if (!ocean[i] && hi >= calving_floor &&
              w_warm > 0.0f * blend_weight[one] && tau > 1e-6f * u::m) {
            const scale_factor_t shear_gain =
              cr::pow ((tau / (14.0f * u::m)).numerical_value_in (one), 1.35f) *
              scale_factor[one];
            const meters_per_julian_year_t rate =
              parameters.erosion_rate * glac_k.numerical_value_in (one) *
              w_warm.numerical_value_in (one) *
              shear_gain.numerical_value_in (one);
            cut = std::min (rate * dt_yr, 0.30f * h_fine);
          }

          const meters_t post_h = hi - cut;
          elevations[i] = surface_elevation_point (post_h);
          mobile_sediment[i] = std::max (
            0.0f * sediment_thickness[u::m],
            mobile_sediment[i] - quantity_cast<sediment_thickness> (cut));
          eroded_thickness[i] += quantity_cast<sediment_thickness> (cut);
          cut_fine[i] = cut;

          const blend_weight_t trough_w =
            (smoothstep_quantity (32.0f * u::m, 100.0f * u::m, h_fine)
               .numerical_value_in (one) *
             w_warm.numerical_value_in (one)) *
            blend_weight[one];
          if (trough_w > 0.0f * blend_weight[one])
            smooth_mask[i] =
              trough_w.numerical_value_in (one) * span_coordinate[one];
          else if (!ocean[i] && h_fine < 12.0f * u::m && post_h > nunatak_floor)
            smooth_mask[i] = -1.0f * span_coordinate[one];
        }
      }
    });

    // 6. Gather coarse basal till (till_retention * cut) and advect/deposit.
    const proportion_t till_share = parameters.till_retention;
    std::vector<meters_t> debris (coarse_count, 0.0f * u::m);
    std::vector<meters_t> debris_next (coarse_count, 0.0f * u::m);
    std::vector<meters_t> deposited_c (coarse_count, 0.0f * u::m);
    parallel_for (gz, 16, [&] (std::size_t z0, std::size_t z1) {
      for (std::size_t cz = z0; cz < z1; ++cz) {
        for (std::uint32_t cx = 0; cx < gx; ++cx) {
          meters_t sum = 0.0f * u::m;
          for (std::uint32_t dz_i = 0; dz_i < bz; ++dz_i) {
            const std::size_t row =
              (cz * bz + dz_i) * static_cast<std::size_t> (fine_w) + cx * bx;
            for (std::uint32_t dx_i = 0; dx_i < bx; ++dx_i)
              sum += cut_fine[row + dx_i];
          }
          debris[cz * gx + cx] = sum * till_share.numerical_value_in (one) *
                                 inv_block.numerical_value_in (one);
        }
      }
    });

    for (std::uint32_t sub = 0; sub < debris_advection_substeps; ++sub) {
      parallel_for (gz, 16, [&] (std::size_t z0, std::size_t z1) {
        for (std::size_t cz = z0; cz < z1; ++cz) {
          const std::uint32_t cz_u = static_cast<std::uint32_t> (cz);
          const std::uint32_t zm = wrap_axis (static_cast<int> (cz_u) - 1, gz);
          const std::uint32_t zp = wrap_axis (static_cast<int> (cz_u) + 1, gz);
          for (std::uint32_t cx = 0; cx < gx; ++cx) {
            const std::uint32_t xm = wrap_axis (static_cast<int> (cx) - 1, gx);
            const std::uint32_t xp = wrap_axis (static_cast<int> (cx) + 1, gx);
            const std::size_t c = coarse_index (cx, cz_u, gx);
            const std::size_t cl = coarse_index (xm, cz_u, gx);
            const std::size_t cr_i = coarse_index (xp, cz_u, gx);
            const std::size_t cu = coarse_index (cx, zm, gx);
            const std::size_t cd = coarse_index (cx, zp, gx);

            const meters_t dc = debris[c];
            const AdvectionWeights& wc = advect_w[c];
            const proportion_t out_frac =
              wc.plus_x + wc.minus_x + wc.plus_z + wc.minus_z;
            const meters_t inflow =
              debris[cl] * advect_w[cl].plus_x.numerical_value_in (one) +
              debris[cr_i] * advect_w[cr_i].minus_x.numerical_value_in (one) +
              debris[cu] * advect_w[cu].plus_z.numerical_value_in (one) +
              debris[cd] * advect_w[cd].minus_z.numerical_value_in (one);
            const meters_t advected =
              (dc - dc * out_frac.numerical_value_in (one)) + inflow;
            const meters_t room =
              std::max (0.0f * u::m, maximum_step_till - deposited_c[c]);
            const meters_t dep_now = std::min (
              advected *
                coarse_surf[c].deposit_fraction.numerical_value_in (one),
              room);
            deposited_c[c] += dep_now;
            debris_next[c] = advected - dep_now;
          }
        }
      });
      debris.swap (debris_next);
    }

    // 7. Sum-preserving bilinear till application + meltwater washload handoff.
    const WorkingArea cell_area_f64 = WorkingArea (domain.cell_area ());
    const proportion_t wash_share = 1.0f * proportion[one] - till_share;
    parallel_for (fine_h, 16, [&] (std::size_t z0, std::size_t z1) {
      for (std::size_t fz = z0; fz < z1; ++fz) {
        for (std::uint32_t fx = 0; fx < fine_w; ++fx) {
          const std::size_t i = fz * static_cast<std::size_t> (fine_w) + fx;
          const BilinearStencil st = periodic_bilinear_stencil (
            fx, static_cast<std::uint32_t> (fz), fine_w, fine_h, gx, gz);
          const meters_t dep_fine = sample_bilinear<meters_t> (deposited_c, st);
          const meters_t rem_fine = sample_bilinear<meters_t> (debris, st);
          const meters_t hi = surface_elevation_value (elevations[i]) * u::m;
          const meters_t dep_applied =
            ocean[i] ? std::min (dep_fine, std::max (0.0f * u::m, sea_m - hi))
                     : dep_fine;
          const meters_t dep_overflow = dep_fine - dep_applied;

          elevations[i] = surface_elevation_point (hi + dep_applied);
          mobile_sediment[i] += quantity_cast<sediment_thickness> (dep_applied);
          deposited_thickness[i] +=
            quantity_cast<sediment_thickness> (dep_applied);

          const meters_t melt_depth =
            wash_share.numerical_value_in (one) * cut_fine[i] + rem_fine +
            dep_overflow;
          meltwater_supply[i] = (meters_f64_t (melt_depth) * cell_area_f64)
                                  .numerical_value_in (glacial_cubic_metre) *
                                sediment_volume[glacial_cubic_metre];
        }
      }
    });

    // 8. Conservative subglacial lateral U-trough smoothing & periglacial
    // nunatak frost-shattering. Every non-ocean face exchanges equal and
    // opposite volume.
    std::vector<SurfaceElevation> smoothed (count, sea_level);
    meters_f64_t smoothed_transfer = 0.0 * u::m;
    auto run_conservative_passes = [&] (std::uint32_t passes,
                                        bool periglacial_mode) {
      const meters_t dx_fine = domain.spacing_x ();
      const meters_t dz_fine = domain.spacing_z ();
      for (std::uint32_t pass = 0; pass < passes; ++pass) {
        parallel_for (fine_h, 16, [&] (std::size_t z0, std::size_t z1) {
          for (std::size_t fz = z0; fz < z1; ++fz) {
            const std::uint32_t fz_u = static_cast<std::uint32_t> (fz);
            const std::uint32_t zm =
              wrap_axis (static_cast<int> (fz_u) - 1, fine_h);
            const std::uint32_t zp =
              wrap_axis (static_cast<int> (fz_u) + 1, fine_h);
            for (std::uint32_t fx = 0; fx < fine_w; ++fx) {
              const std::size_t i = fz * static_cast<std::size_t> (fine_w) + fx;
              const meters_t hi =
                surface_elevation_value (elevations[i]) * u::m;
              if (ocean[i]) {
                smoothed[i] = elevations[i];
                continue;
              }
              const std::uint32_t xm =
                wrap_axis (static_cast<int> (fx) - 1, fine_w);
              const std::uint32_t xp =
                wrap_axis (static_cast<int> (fx) + 1, fine_w);
              const std::array<std::pair<std::size_t, meters_t>, 4> nbrs { {
                { static_cast<std::size_t> (fz_u) * fine_w + xp, dx_fine },
                { static_cast<std::size_t> (zp) * fine_w + fx, dz_fine },
                { static_cast<std::size_t> (fz_u) * fine_w + xm, dx_fine },
                { static_cast<std::size_t> (zm) * fine_w + fx, dz_fine },
              } };
              const SpanCoordinate mi = smooth_mask[i];
              meters_t cut = 0.0f * u::m;
              meters_t fill = 0.0f * u::m;
              for (const auto& [j, d_m] : nbrs) {
                if (ocean[j])
                  continue;
                const meters_t hj =
                  surface_elevation_value (elevations[j]) * u::m;
                const meters_t dh = hj - hi;
                meters_t change = 0.0f * u::m;
                const square_meters_t d_sq = d_m * d_m;
                if (!periglacial_mode) {
                  const blend_weight_t wi =
                    std::max (0.0f, mi.numerical_value_in (one)) *
                    blend_weight[one];
                  const blend_weight_t wj =
                    std::max (0.0f, smooth_mask[j].numerical_value_in (one)) *
                    blend_weight[one];
                  const proportion_t trough_c =
                    std::min (0.11f,
                              (135.0f * glacial_square_metre / d_sq)
                                .numerical_value_in (one)) *
                    proportion[one];
                  change = (trough_c.numerical_value_in (one) * 0.5f *
                            (wi + wj).numerical_value_in (one)) *
                           dh;
                } else {
                  const bool exp_i = mi < -0.5f * span_coordinate[one];
                  const bool exp_j =
                    smooth_mask[j] < -0.5f * span_coordinate[one];
                  if ((exp_i || exp_j) && hi > sea_m && hj > sea_m) {
                    const slope_t grad =
                      (mp_units::abs (dh) / d_m).numerical_value_in (one) *
                      terrain_slope[one];
                    const proportion_t peri_c =
                      std::min (0.045f,
                                (40.0f * glacial_square_metre / d_sq)
                                  .numerical_value_in (one)) *
                      proportion[one];
                    change = (peri_c.numerical_value_in (one) *
                              smoothstep_quantity (0.35f * terrain_slope[one],
                                                   0.78f * terrain_slope[one],
                                                   grad)
                                .numerical_value_in (one)) *
                             dh;
                  }
                }
                if (change < 0.0f * u::m)
                  cut -= change;
                else
                  fill += change;
              }
              smoothed[i] = surface_elevation_point (hi + fill - cut);
              mobile_sediment[i] =
                std::max (0.0f * sediment_thickness[u::m],
                          mobile_sediment[i] -
                            quantity_cast<sediment_thickness> (cut)) +
                quantity_cast<sediment_thickness> (fill);
              eroded_thickness[i] += quantity_cast<sediment_thickness> (cut);
              deposited_thickness[i] +=
                quantity_cast<sediment_thickness> (fill);
            }
          }
        });
        for (std::size_t i = 0; i < count; ++i) {
          const meters_f64_t delta =
            meters_f64_t (surface_elevation_value (smoothed[i]) * u::m) -
            meters_f64_t (surface_elevation_value (elevations[i]) * u::m);
          if (delta > 0.0 * u::m)
            smoothed_transfer += delta;
          elevations[i] = smoothed[i];
        }
      }
    };

    run_conservative_passes (trough_smoothing_passes, false);
    run_conservative_passes (periglacial_shatter_passes, true);

    meters_f64_t eroded_m = 0.0 * u::m;
    SedimentVolume melt_total = SedimentVolume::zero ();
    for (std::size_t i = 0; i < count; ++i) {
      eroded_m += meters_f64_t (cut_fine[i]);
      melt_total += meltwater_supply[i];
    }
    report.eroded = volume_from_meters (eroded_m, domain.cell_area ());
    report.meltwater_supplied = melt_total;
    report.till_deposited = std::max (
      SedimentVolume::zero (), report.eroded - report.meltwater_supplied);
    report.smoothed_transferred =
      volume_from_meters (smoothed_transfer, domain.cell_area ());
    return report;
  }
}
