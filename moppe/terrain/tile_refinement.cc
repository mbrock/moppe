#include <moppe/correct_math.hh>
#include <moppe/environment.hh>
#include <moppe/terrain/biomes.hh>
#include <moppe/terrain/tile_refinement.hh>

#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace moppe::terrain {
  namespace {
    using ElevationF64 =
      mp_units::quantity_point<surface_elevation[u::m],
                               mp_units::default_point_origin (
                                 surface_elevation[u::m]),
                               double>;
    using ElevationChangeF64 =
      mp_units::quantity<surface_elevation[u::m], double>;
    using ProportionF64 = mp_units::quantity<proportion[one], double>;
    using ScaleF64 = mp_units::quantity<scale_factor[one], double>;

    constexpr std::array<int, 8> d8_dx { 1, 1, 0, -1, -1, -1, 0, 1 };
    constexpr std::array<int, 8> d8_dz { 0, 1, 1, 1, 0, -1, -1, -1 };

    ElevationChangeF64 catmull_rom (ElevationChangeF64 p0,
                                    ElevationChangeF64 p1,
                                    ElevationChangeF64 p2,
                                    ElevationChangeF64 p3,
                                    ProportionF64 t) {
      const ProportionF64 t2 = quantity_cast<proportion> (t * t);
      const ProportionF64 t3 = quantity_cast<proportion> (t2 * t);
      return 0.5 *
             ((2.0 * p1) + (-p0 + p2) * t.numerical_value_in (one) +
              (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) *
                t2.numerical_value_in (one) +
              (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3.numerical_value_in (one));
    }

    bool is_edge_cell (std::size_t x,
                       std::size_t z,
                       std::size_t width,
                       std::size_t height) noexcept {
      return x == 0 || z == 0 || x + 1 == width || z + 1 == height;
    }

    proportion_t edge_blend_weight (std::size_t x,
                                    std::size_t z,
                                    std::size_t width,
                                    std::size_t height,
                                    std::size_t factor,
                                    bool pin_edges) noexcept {
      if (!pin_edges)
        return 1.0f * proportion[one];
      const std::size_t dist_x = std::min (x, width - 1 - x);
      const std::size_t dist_z = std::min (z, height - 1 - z);
      const std::size_t dist = std::min (dist_x, dist_z);
      if (dist == 0)
        return 0.0f * proportion[one];
      if (dist >= factor)
        return 1.0f * proportion[one];
      return smoothstep (
               0.0f, static_cast<float> (factor), static_cast<float> (dist)) *
             proportion[one];
    }

    void validate_tile_inputs (const TerrainDomain& coarse_domain,
                               std::span<const SurfaceElevation> coarse_heights,
                               const TileBounds& bounds,
                               std::size_t factor) {
      if (coarse_heights.size () != coarse_domain.size ())
        throw std::invalid_argument ("coarse heights do not match domain");
      if (factor < 2)
        throw std::invalid_argument ("tile refinement factor must be >= 2");
      if (bounds.coarse_width == 0 || bounds.coarse_height == 0)
        throw std::invalid_argument ("tile bounds must be non-empty");
    }

    ElevationChangeF64
    coarse_delta_wrapped (const TerrainDomain& domain,
                          std::span<const SurfaceElevation> heights,
                          long x,
                          long z) noexcept {
      const std::size_t wx = static_cast<std::size_t> (
        wrap_index (static_cast<int> (x), static_cast<int> (domain.width ())));
      const std::size_t wz = static_cast<std::size_t> (
        wrap_index (static_cast<int> (z), static_cast<int> (domain.height ())));
      return ElevationF64 (heights[wz * domain.width () + wx])
        .delta_from_zero ();
    }
  }

  ElevationMap downsample_elevation (const ElevationMap& fine,
                                     std::size_t factor) {
    const TerrainDomain& fine_domain = fine.domain ();
    if (factor == 0 || fine_domain.width () % factor != 0 ||
        fine_domain.height () % factor != 0)
      throw std::invalid_argument (
        "downsample factor must divide fine domain dimensions");
    const std::size_t coarse_w = fine_domain.width () / factor;
    const std::size_t coarse_h = fine_domain.height () / factor;
    const TerrainDomain coarse_domain (
      coarse_w,
      coarse_h,
      fine_domain.spacing_x () * static_cast<float> (factor),
      fine_domain.spacing_z () * static_cast<float> (factor));
    const auto& fine_heights = spatial::get<surface_elevation> (fine);
    spatial::LargeVector<SurfaceElevation> coarse_heights (
      coarse_domain.size ());
    const ScaleF64 block_size =
      static_cast<double> (factor * factor) * scale_factor[one];
    for (std::size_t cz = 0; cz < coarse_h; ++cz)
      for (std::size_t cx = 0; cx < coarse_w; ++cx) {
        ElevationChangeF64 sum = 0.0 * surface_elevation[u::m];
        for (std::size_t dz = 0; dz < factor; ++dz)
          for (std::size_t dx = 0; dx < factor; ++dx) {
            const std::size_t fx = cx * factor + dx;
            const std::size_t fz = cz * factor + dz;
            sum +=
              fine_heights[fz * fine_domain.width () + fx].delta_from_zero ();
          }
        const ElevationChangeF64 mean =
          sum / block_size.numerical_value_in (one);
        coarse_heights[cz * coarse_w + cx] = surface_elevation_point (
          mp_units::value_cast<float> (quantity_cast<isq::length> (mean)));
      }
    return ElevationMap (coarse_domain, std::move (coarse_heights));
  }

  SurfaceElevation
  sample_coarse_bicubic (const TerrainDomain& coarse_domain,
                         std::span<const SurfaceElevation> coarse_heights,
                         std::size_t coarse_x,
                         std::size_t coarse_z,
                         std::size_t sub_x,
                         std::size_t sub_z,
                         std::size_t factor) {
    // Align fine subcells to the coarse box-average centroid so linear slopes
    // have zero phase shift and adjacent tiles meet C1-smoothly across seams.
    const ScaleF64 half_span =
      0.5 * static_cast<double> (factor - 1) * scale_factor[one];
    const ScaleF64 u =
      (static_cast<double> (coarse_x) +
       (static_cast<double> (sub_x) - half_span.numerical_value_in (one)) /
         static_cast<double> (factor)) *
      scale_factor[one];
    const ScaleF64 v =
      (static_cast<double> (coarse_z) +
       (static_cast<double> (sub_z) - half_span.numerical_value_in (one)) /
         static_cast<double> (factor)) *
      scale_factor[one];
    const long x1 = static_cast<long> (std::floor (u.numerical_value_in (one)));
    const long z1 = static_cast<long> (std::floor (v.numerical_value_in (one)));
    const ProportionF64 tx =
      (u.numerical_value_in (one) - static_cast<double> (x1)) * proportion[one];
    const ProportionF64 tz =
      (v.numerical_value_in (one) - static_cast<double> (z1)) * proportion[one];

    std::array<ElevationChangeF64, 4> rows {};
    for (int rz = 0; rz < 4; ++rz) {
      std::array<ElevationChangeF64, 4> cols {};
      for (int rx = 0; rx < 4; ++rx)
        cols[static_cast<std::size_t> (rx)] = coarse_delta_wrapped (
          coarse_domain, coarse_heights, x1 + rx - 1, z1 + rz - 1);
      rows[static_cast<std::size_t> (rz)] =
        catmull_rom (cols[0], cols[1], cols[2], cols[3], tx);
    }
    const ElevationChangeF64 value =
      catmull_rom (rows[0], rows[1], rows[2], rows[3], tz);
    return surface_elevation_point (
      mp_units::value_cast<float> (quantity_cast<isq::length> (value)));
  }

  static void apply_bilinear_macro_restore (
    const TerrainDomain& coarse_domain,
    std::span<const SurfaceElevation> coarse_heights,
    const TileBounds& bounds,
    std::size_t factor,
    bool pin_edges,
    std::span<SurfaceElevation> fine_heights) {
    const std::size_t cw = bounds.coarse_width;
    const std::size_t ch = bounds.coarse_height;
    const std::size_t fine_w = cw * factor;
    const std::size_t fine_h = ch * factor;
    const ScaleF64 inv_block =
      (1.0 / static_cast<double> (factor * factor)) * scale_factor[one];
    const ScaleF64 inv_factor =
      (1.0 / static_cast<double> (factor)) * scale_factor[one];

    std::vector<ElevationChangeF64> residual (cw * ch,
                                              0.0 * surface_elevation[u::m]);
    for (std::size_t bz = 0; bz < ch; ++bz) {
      const std::size_t cz = (bounds.origin_z + bz) % coarse_domain.height ();
      for (std::size_t bx = 0; bx < cw; ++bx) {
        const std::size_t cx = (bounds.origin_x + bx) % coarse_domain.width ();
        const ElevationChangeF64 target =
          ElevationF64 (coarse_heights[cz * coarse_domain.width () + cx])
            .delta_from_zero ();
        ElevationChangeF64 sum = 0.0 * surface_elevation[u::m];
        for (std::size_t dz = 0; dz < factor; ++dz) {
          const std::size_t row = (bz * factor + dz) * fine_w + bx * factor;
          for (std::size_t dx = 0; dx < factor; ++dx)
            sum += ElevationF64 (fine_heights[row + dx]).delta_from_zero ();
        }
        residual[bz * cw + bx] =
          target - sum * inv_block.numerical_value_in (one);
      }
    }

    constexpr ScaleF64 bilinear_gain = 0.85 * scale_factor[one];
    const ScaleF64 max_u = static_cast<double> (cw - 1) * scale_factor[one];
    const ScaleF64 max_v = static_cast<double> (ch - 1) * scale_factor[one];
    for (std::size_t fz = 0; fz < fine_h; ++fz) {
      const ScaleF64 v = std::clamp (((static_cast<double> (fz) + 0.5) *
                                        inv_factor.numerical_value_in (one) -
                                      0.5) *
                                       scale_factor[one],
                                     0.0 * scale_factor[one],
                                     max_v);
      const std::size_t z0 =
        static_cast<std::size_t> (v.numerical_value_in (one));
      const std::size_t z1 = std::min (z0 + 1, ch - 1);
      const ProportionF64 tz =
        (v.numerical_value_in (one) - static_cast<double> (z0)) *
        proportion[one];
      const std::size_t r0 = z0 * cw;
      const std::size_t r1 = z1 * cw;
      for (std::size_t fx = 0; fx < fine_w; ++fx) {
        if (pin_edges && is_edge_cell (fx, fz, fine_w, fine_h))
          continue;
        const ScaleF64 u = std::clamp (((static_cast<double> (fx) + 0.5) *
                                          inv_factor.numerical_value_in (one) -
                                        0.5) *
                                         scale_factor[one],
                                       0.0 * scale_factor[one],
                                       max_u);
        const std::size_t x0 =
          static_cast<std::size_t> (u.numerical_value_in (one));
        const std::size_t x1 = std::min (x0 + 1, cw - 1);
        const ProportionF64 tx =
          (u.numerical_value_in (one) - static_cast<double> (x0)) *
          proportion[one];
        const ElevationChangeF64 a =
          residual[r0 + x0] +
          (residual[r0 + x1] - residual[r0 + x0]) * tx.numerical_value_in (one);
        const ElevationChangeF64 b =
          residual[r1 + x0] +
          (residual[r1 + x1] - residual[r1 + x0]) * tx.numerical_value_in (one);
        const ElevationChangeF64 cur =
          ElevationF64 (fine_heights[fz * fine_w + fx]).delta_from_zero ();
        const ElevationChangeF64 shifted =
          cur + (a + (b - a) * tz.numerical_value_in (one)) *
                  bilinear_gain.numerical_value_in (one);
        fine_heights[fz * fine_w + fx] = surface_elevation_point (
          mp_units::value_cast<float> (quantity_cast<isq::length> (shifted)));
      }
    }
  }

  meters_t project_honesty (const TerrainDomain& coarse_domain,
                            std::span<const SurfaceElevation> coarse_heights,
                            const TileBounds& bounds,
                            std::size_t factor,
                            bool pin_edges,
                            std::span<SurfaceElevation> fine_heights) {
    validate_tile_inputs (coarse_domain, coarse_heights, bounds, factor);
    const std::size_t cw = bounds.coarse_width;
    const std::size_t ch = bounds.coarse_height;
    const std::size_t fine_w = cw * factor;
    const std::size_t fine_h = ch * factor;
    if (fine_heights.size () != fine_w * fine_h)
      throw std::invalid_argument ("fine tile heights do not match bounds");

    const std::size_t block_cells = factor * factor;
    const ScaleF64 inv_block =
      (1.0 / static_cast<double> (block_cells)) * scale_factor[one];
    const ScaleF64 inv_factor =
      (1.0 / static_cast<double> (factor)) * scale_factor[one];

    // Closed-form 2-pass monotone smooth honesty projection:
    // Pass 1 transfers 85% of each coarse block's residual via a single
    // convex bilinear field (no iteration, no deconvolution ringing, no
    // amplification at pinned borders). Pass 2 closes each coarse block's
    // remaining residual locally with a gentle interior dome weight so exact
    // coarse-cell means and pinned tile borders hold without overshoot or
    // checkerboard instability on sheer cliffs.
    std::vector<ElevationChangeF64> fine_m (fine_w * fine_h);
    for (std::size_t i = 0; i < fine_m.size (); ++i)
      fine_m[i] = ElevationF64 (fine_heights[i]).delta_from_zero ();

    std::vector<ElevationChangeF64> targets (cw * ch);
    std::vector<ElevationChangeF64> residual (cw * ch,
                                              0.0 * surface_elevation[u::m]);
    for (std::size_t bz = 0; bz < ch; ++bz) {
      const std::size_t cz = (bounds.origin_z + bz) % coarse_domain.height ();
      for (std::size_t bx = 0; bx < cw; ++bx) {
        const std::size_t cx = (bounds.origin_x + bx) % coarse_domain.width ();
        targets[bz * cw + bx] =
          ElevationF64 (coarse_heights[cz * coarse_domain.width () + cx])
            .delta_from_zero ();
        ElevationChangeF64 sum = 0.0 * surface_elevation[u::m];
        for (std::size_t dz = 0; dz < factor; ++dz) {
          const std::size_t row = (bz * factor + dz) * fine_w + bx * factor;
          for (std::size_t dx = 0; dx < factor; ++dx)
            sum += fine_m[row + dx];
        }
        residual[bz * cw + bx] =
          targets[bz * cw + bx] - sum * inv_block.numerical_value_in (one);
      }
    }

    // Compute local 3x3 coarse neighborhood elevation bounds [lo_cap, hi_cap]
    // for every coarse block so honesty projection stays strictly inside the
    // local relief envelope (box-constrained L2 water-filling: zero spikes,
    // zero cliff-edge lips/moats, zero deconvolution ringing).
    std::vector<ElevationChangeF64> block_lo (cw * ch);
    std::vector<ElevationChangeF64> block_hi (cw * ch);
    for (std::size_t bz = 0; bz < ch; ++bz)
      for (std::size_t bx = 0; bx < cw; ++bx) {
        ElevationChangeF64 lo = 1.0e30 * surface_elevation[u::m];
        ElevationChangeF64 hi = -1.0e30 * surface_elevation[u::m];
        for (int oz = -1; oz <= 1; ++oz) {
          const std::size_t cz =
            wrap_index (static_cast<long> (bounds.origin_z + bz) + oz,
                        coarse_domain.height ());
          for (int ox = -1; ox <= 1; ++ox) {
            const std::size_t cx =
              wrap_index (static_cast<long> (bounds.origin_x + bx) + ox,
                          coarse_domain.width ());
            const ElevationChangeF64 h =
              ElevationF64 (coarse_heights[cz * coarse_domain.width () + cx])
                .delta_from_zero ();
            lo = std::min (lo, h);
            hi = std::max (hi, h);
          }
        }
        const ElevationChangeF64 margin =
          (hi - lo) * 0.08 + 1.0e-3 * surface_elevation[u::m];
        block_lo[bz * cw + bx] = lo - margin;
        block_hi[bz * cw + bx] = hi + margin;
      }

    // Pass 1: single convex bilinear residual transfer, clamped to local 3x3
    // relief envelope so cliff edges cannot overshoot onto adjacent plateaus.
    constexpr ScaleF64 bilinear_gain = 0.85 * scale_factor[one];
    const ScaleF64 max_u = static_cast<double> (cw - 1) * scale_factor[one];
    const ScaleF64 max_v = static_cast<double> (ch - 1) * scale_factor[one];
    for (std::size_t fz = 0; fz < fine_h; ++fz) {
      const std::size_t bz = fz / factor;
      const ScaleF64 v = std::clamp (((static_cast<double> (fz) + 0.5) *
                                        inv_factor.numerical_value_in (one) -
                                      0.5) *
                                       scale_factor[one],
                                     0.0 * scale_factor[one],
                                     max_v);
      const std::size_t z0 =
        static_cast<std::size_t> (v.numerical_value_in (one));
      const std::size_t z1 = std::min (z0 + 1, ch - 1);
      const ProportionF64 tz =
        (v.numerical_value_in (one) - static_cast<double> (z0)) *
        proportion[one];
      const std::size_t r0 = z0 * cw;
      const std::size_t r1 = z1 * cw;
      for (std::size_t fx = 0; fx < fine_w; ++fx) {
        if (pin_edges && is_edge_cell (fx, fz, fine_w, fine_h))
          continue;
        const std::size_t bx = fx / factor;
        const ScaleF64 u = std::clamp (((static_cast<double> (fx) + 0.5) *
                                          inv_factor.numerical_value_in (one) -
                                        0.5) *
                                         scale_factor[one],
                                       0.0 * scale_factor[one],
                                       max_u);
        const std::size_t x0 =
          static_cast<std::size_t> (u.numerical_value_in (one));
        const std::size_t x1 = std::min (x0 + 1, cw - 1);
        const ProportionF64 tx =
          (u.numerical_value_in (one) - static_cast<double> (x0)) *
          proportion[one];
        const ElevationChangeF64 a =
          residual[r0 + x0] +
          (residual[r0 + x1] - residual[r0 + x0]) * tx.numerical_value_in (one);
        const ElevationChangeF64 b =
          residual[r1 + x0] +
          (residual[r1 + x1] - residual[r1 + x0]) * tx.numerical_value_in (one);
        const ElevationChangeF64 shifted =
          fine_m[fz * fine_w + fx] +
          (a + (b - a) * tz.numerical_value_in (one)) *
            bilinear_gain.numerical_value_in (one);
        fine_m[fz * fine_w + fx] =
          std::clamp (shifted, block_lo[bz * cw + bx], block_hi[bz * cw + bx]);
      }
    }

    // Pass 2: strictly local per-block box-constrained L2 projection
    // (water-filling): finds lambda such that mean(clamp(h + lambda, lo, hi))
    // equals the coarse target, keeping flat plateaus and canyon floors free
    // of overshoot while putting exact mean closure onto cells with headroom.
    for (std::size_t bz = 0; bz < ch; ++bz)
      for (std::size_t bx = 0; bx < cw; ++bx) {
        const std::size_t bidx = bz * cw + bx;
        const ElevationChangeF64 lo = block_lo[bidx];
        const ElevationChangeF64 hi = block_hi[bidx];
        const ElevationChangeF64 target_sum =
          targets[bidx] * static_cast<double> (block_cells);

        ElevationChangeF64 pinned_sum = 0.0 * surface_elevation[u::m];
        ElevationChangeF64 free_min_val = 1.0e30 * surface_elevation[u::m];
        ElevationChangeF64 free_max_val = -1.0e30 * surface_elevation[u::m];
        std::size_t free_count = 0;
        for (std::size_t dz = 0; dz < factor; ++dz) {
          const std::size_t fz = bz * factor + dz;
          const std::size_t row = fz * fine_w + bx * factor;
          for (std::size_t dx = 0; dx < factor; ++dx) {
            const std::size_t fx = bx * factor + dx;
            const ElevationChangeF64 h = fine_m[row + dx];
            if (pin_edges && is_edge_cell (fx, fz, fine_w, fine_h)) {
              pinned_sum += h;
            } else {
              free_min_val = std::min (free_min_val, h);
              free_max_val = std::max (free_max_val, h);
              ++free_count;
            }
          }
        }
        if (free_count == 0)
          continue;

        const ElevationChangeF64 desired_free_sum = target_sum - pinned_sum;
        const ElevationChangeF64 min_achievable =
          lo * static_cast<double> (free_count);
        const ElevationChangeF64 max_achievable =
          hi * static_cast<double> (free_count);

        if (desired_free_sum <= min_achievable) {
          const ElevationChangeF64 fill =
            desired_free_sum / static_cast<double> (free_count);
          for (std::size_t dz = 0; dz < factor; ++dz) {
            const std::size_t fz = bz * factor + dz;
            const std::size_t row = fz * fine_w + bx * factor;
            for (std::size_t dx = 0; dx < factor; ++dx)
              if (!pin_edges ||
                  !is_edge_cell (bx * factor + dx, fz, fine_w, fine_h))
                fine_m[row + dx] = fill;
          }
          continue;
        }
        if (desired_free_sum >= max_achievable) {
          const ElevationChangeF64 fill =
            desired_free_sum / static_cast<double> (free_count);
          for (std::size_t dz = 0; dz < factor; ++dz) {
            const std::size_t fz = bz * factor + dz;
            const std::size_t row = fz * fine_w + bx * factor;
            for (std::size_t dx = 0; dx < factor; ++dx)
              if (!pin_edges ||
                  !is_edge_cell (bx * factor + dx, fz, fine_w, fine_h))
                fine_m[row + dx] = fill;
          }
          continue;
        }

        ElevationChangeF64 lam_lo = lo - free_max_val;
        ElevationChangeF64 lam_hi = hi - free_min_val;
        for (int it = 0; it < 36; ++it) {
          const ElevationChangeF64 lam_mid = (lam_lo + lam_hi) * 0.5;
          ElevationChangeF64 s = 0.0 * surface_elevation[u::m];
          for (std::size_t dz = 0; dz < factor; ++dz) {
            const std::size_t fz = bz * factor + dz;
            const std::size_t row = fz * fine_w + bx * factor;
            for (std::size_t dx = 0; dx < factor; ++dx)
              if (!pin_edges ||
                  !is_edge_cell (bx * factor + dx, fz, fine_w, fine_h))
                s += std::clamp (fine_m[row + dx] + lam_mid, lo, hi);
          }
          if (s < desired_free_sum)
            lam_lo = lam_mid;
          else
            lam_hi = lam_mid;
        }
        const ElevationChangeF64 lam = (lam_lo + lam_hi) * 0.5;
        for (std::size_t dz = 0; dz < factor; ++dz) {
          const std::size_t fz = bz * factor + dz;
          const std::size_t row = fz * fine_w + bx * factor;
          for (std::size_t dx = 0; dx < factor; ++dx)
            if (!pin_edges ||
                !is_edge_cell (bx * factor + dx, fz, fine_w, fine_h))
              fine_m[row + dx] = std::clamp (fine_m[row + dx] + lam, lo, hi);
        }
      }

    for (std::size_t i = 0; i < fine_m.size (); ++i)
      fine_heights[i] = surface_elevation_point (
        mp_units::value_cast<float> (quantity_cast<isq::length> (fine_m[i])));

    ElevationChangeF64 worst_residual = 0.0 * surface_elevation[u::m];
    for (std::size_t bz = 0; bz < ch; ++bz)
      for (std::size_t bx = 0; bx < cw; ++bx) {
        ElevationChangeF64 check_sum = 0.0 * surface_elevation[u::m];
        for (std::size_t dz = 0; dz < factor; ++dz)
          for (std::size_t dx = 0; dx < factor; ++dx)
            check_sum +=
              ElevationF64 (
                fine_heights[(bz * factor + dz) * fine_w + bx * factor + dx])
                .delta_from_zero ();
        const ElevationChangeF64 block_mean =
          check_sum * inv_block.numerical_value_in (one);
        worst_residual = std::max (
          worst_residual, mp_units::abs (block_mean - targets[bz * cw + bx]));
      }
    return mp_units::value_cast<float> (
      quantity_cast<isq::length> (worst_residual));
  }

  bool wants_fine_terrain_refinement (const TerrainDomain& coarse_domain) {
    const char* env = moppe::environment ("MOPPE_FINE_TERRAIN");
    if (env && *env) {
      const std::string_view v (env);
      if (v == "0")
        return false;
      if (v == "1")
        return true;
    }
    return std::max (coarse_domain.spacing_x (), coarse_domain.spacing_z ()) >
           3.0f * u::m;
  }

  std::uint8_t encode_coarse_drainage_log2 (square_meters_t area,
                                            square_meters_t coarse_cell_area) {
    if (area <= coarse_cell_area || coarse_cell_area <= 0.0f * u::m2)
      return 0;
    const ScaleF64 ratio = quantity_cast<scale_factor> (
      mp_units::value_cast<double> (area / coarse_cell_area));
    if (!(ratio > 1.0 * scale_factor[one]))
      return 0;
    const ScaleF64 scaled =
      cr::log2 (ratio.numerical_value_in (one)) * 10.0 * scale_factor[one];
    return static_cast<std::uint8_t> (
      std::clamp (std::lround (scaled.numerical_value_in (one)), 1l, 255l));
  }

  square_meters_t
  decode_coarse_drainage_log2 (std::uint8_t code,
                               square_meters_t coarse_cell_area) {
    if (code == 0)
      return coarse_cell_area;
    const ScaleF64 mult =
      cr::pow (2.0, static_cast<double> (code) * 0.1) * scale_factor[one];
    return static_cast<float> (mult.numerical_value_in (one)) *
           coarse_cell_area;
  }

  TileRefinementResult
  refine_tile (const TerrainDomain& coarse_domain,
               std::span<const SurfaceElevation> coarse_heights,
               const TileBounds& bounds,
               const TileRefinementParameters& parameters,
               std::span<const square_meters_t> coarse_contributing_area,
               std::span<const std::uint8_t> coarse_drainage_log2) {
    validate_tile_inputs (
      coarse_domain, coarse_heights, bounds, parameters.factor);
    if (!coarse_contributing_area.empty () &&
        coarse_contributing_area.size () != coarse_domain.size ())
      throw std::invalid_argument (
        "coarse contributing area does not match coarse domain");
    if (!coarse_drainage_log2.empty () &&
        coarse_drainage_log2.size () != coarse_domain.size ())
      throw std::invalid_argument (
        "coarse drainage log2 does not match coarse domain");

    const std::size_t factor = parameters.factor;
    const std::size_t fine_w = bounds.coarse_width * factor;
    const std::size_t fine_h = bounds.coarse_height * factor;
    const std::size_t count = fine_w * fine_h;
    const meters_t fine_dx =
      coarse_domain.spacing_x () / static_cast<float> (factor);
    const meters_t fine_dz =
      coarse_domain.spacing_z () / static_cast<float> (factor);
    const TerrainDomain fine_domain (fine_w, fine_h, fine_dx, fine_dz);
    const square_meters_t fine_cell_area = fine_domain.cell_area ();
    const square_meters_t coarse_cell_area = coarse_domain.cell_area ();

    // Step 1: Bicubic upsampling aligned to coarse box-average centroids.
    std::vector<SurfaceElevation> bicubic (count);
    for (std::size_t bz = 0; bz < bounds.coarse_height; ++bz)
      for (std::size_t bx = 0; bx < bounds.coarse_width; ++bx)
        for (std::size_t dz = 0; dz < factor; ++dz)
          for (std::size_t dx = 0; dx < factor; ++dx) {
            const std::size_t fx = bx * factor + dx;
            const std::size_t fz = bz * factor + dz;
            bicubic[fz * fine_w + fx] =
              sample_coarse_bicubic (coarse_domain,
                                     coarse_heights,
                                     bounds.origin_x + bx,
                                     bounds.origin_z + bz,
                                     dx,
                                     dz,
                                     factor);
          }

    // Precompute local 3x3 coarse neighborhood elevation bounds for every
    // coarse block so fine erosion/diffusion can sharpen channels and ridges
    // without ever building spikes or pits outside local macro relief.
    std::vector<ElevationF64> block_min (bounds.coarse_width *
                                         bounds.coarse_height);
    std::vector<ElevationF64> block_max (bounds.coarse_width *
                                         bounds.coarse_height);
    for (std::size_t bz = 0; bz < bounds.coarse_height; ++bz)
      for (std::size_t bx = 0; bx < bounds.coarse_width; ++bx) {
        ElevationF64 lo (surface_elevation_point (1.0e30f * u::m));
        ElevationF64 hi (surface_elevation_point (-1.0e30f * u::m));
        for (int oz = -1; oz <= 1; ++oz) {
          const std::size_t cz =
            wrap_index (static_cast<long> (bounds.origin_z + bz) + oz,
                        coarse_domain.height ());
          for (int ox = -1; ox <= 1; ++ox) {
            const std::size_t cx =
              wrap_index (static_cast<long> (bounds.origin_x + bx) + ox,
                          coarse_domain.width ());
            const ElevationF64 h (
              coarse_heights[cz * coarse_domain.width () + cx]);
            lo = std::min (lo, h);
            hi = std::max (hi, h);
          }
        }
        const ElevationChangeF64 margin = (hi - lo) * 0.08;
        block_min[bz * bounds.coarse_width + bx] = lo - margin;
        block_max[bz * bounds.coarse_width + bx] = hi + margin;
      }

    // Start the settle loop from smooth bicubic heights (do not pre-inject a
    // per-block honesty jump on sheer cliffs before D8 routing runs).
    std::vector<SurfaceElevation> heights = bicubic;

    // Precompute neighbor run lengths and border taper weights.
    std::array<meters_t, 8> step_run {};
    const meters_t diag_run =
      cr::hypot (meters_value (fine_dx), meters_value (fine_dz)) * u::m;
    for (std::size_t dir = 0; dir < 8; ++dir) {
      if (d8_dx[dir] != 0 && d8_dz[dir] != 0)
        step_run[dir] = diag_run;
      else if (d8_dx[dir] != 0)
        step_run[dir] = fine_dx;
      else
        step_run[dir] = fine_dz;
    }

    std::vector<proportion_t> blend (count);
    for (std::size_t z = 0; z < fine_h; ++z)
      for (std::size_t x = 0; x < fine_w; ++x)
        blend[z * fine_w + x] = edge_blend_weight (
          x, z, fine_w, fine_h, factor, parameters.pin_edges);

    // Precompute global lithology erodibility per fine cell when enabled.
    std::vector<ErodibilityFactor> erodibility (count,
                                                1.0f * erodibility_factor[one]);
    if (parameters.lithology.enabled) {
      const meters_t period_x = coarse_domain.period_x ();
      const meters_t period_z = coarse_domain.period_z ();
      const ScaleF64 half_span =
        0.5 * static_cast<double> (factor - 1) * scale_factor[one];
      for (std::size_t bz = 0; bz < bounds.coarse_height; ++bz)
        for (std::size_t bx = 0; bx < bounds.coarse_width; ++bx)
          for (std::size_t dz = 0; dz < factor; ++dz)
            for (std::size_t dx = 0; dx < factor; ++dx) {
              const std::size_t fx = bx * factor + dx;
              const std::size_t fz = bz * factor + dz;
              const ScaleF64 gx = (static_cast<double> (bounds.origin_x + bx) +
                                   (static_cast<double> (dx) -
                                    half_span.numerical_value_in (one)) /
                                     static_cast<double> (factor)) *
                                  scale_factor[one];
              const ScaleF64 gz = (static_cast<double> (bounds.origin_z + bz) +
                                   (static_cast<double> (dz) -
                                    half_span.numerical_value_in (one)) /
                                     static_cast<double> (factor)) *
                                  scale_factor[one];
              const meters_t world_x =
                static_cast<float> (gx.numerical_value_in (one)) *
                coarse_domain.spacing_x ();
              const meters_t world_z =
                static_cast<float> (gz.numerical_value_in (one)) *
                coarse_domain.spacing_z ();
              const proportion_t lap_u =
                wrap_coordinate ((world_x / period_x).numerical_value_in (one),
                                 1.0f) *
                proportion[one];
              const proportion_t lap_v =
                wrap_coordinate ((world_z / period_z).numerical_value_in (one),
                                 1.0f) *
                proportion[one];
              const LithologySample rock =
                parameters.lithology.sample ({ lap_u, lap_v },
                                             bicubic[fz * fine_w + fx],
                                             0.0f * sediment_thickness[u::m]);
              erodibility[fz * fine_w + fx] = rock.erodibility;
            }
    }

    // Infiltration weakens small washes but leaves trunk streams intact.
    // Jointed chalk resists creep. Store the climate once per coarse cell.
    std::vector<Provinces> districts;
    if (has_provinces (coarse_domain)) {
      for (std::size_t z = 0; z < bounds.coarse_height; ++z)
        for (std::size_t x = 0; x < bounds.coarse_width; ++x) {
          const auto i = coarse_domain.offset (
            { (bounds.origin_x + x) % coarse_domain.width (),
              (bounds.origin_z + z) % coarse_domain.height () });
          districts.push_back (climate (coarse_domain, i));
        }
    }
    const auto district = [&] (std::size_t i) {
      return districts[(i / fine_w / factor) * bounds.coarse_width +
                       i % fine_w / factor];
    };

    // Seed upstream water entering the tile's perimeter from the coarse
    // drainage field, routed into the lowest fine perimeter cell of each
    // border coarse cell so entering rivers carry their global catchment.
    std::vector<square_meters_t> perimeter_inflow (count, 0.0f * u::m2);
    if (!coarse_contributing_area.empty () || !coarse_drainage_log2.empty ()) {
      for (std::size_t bz = 0; bz < bounds.coarse_height; ++bz)
        for (std::size_t bx = 0; bx < bounds.coarse_width; ++bx) {
          const bool border_coarse = bx == 0 || bz == 0 ||
                                     bx + 1 == bounds.coarse_width ||
                                     bz + 1 == bounds.coarse_height;
          if (!border_coarse)
            continue;
          const std::size_t cx =
            (bounds.origin_x + bx) % coarse_domain.width ();
          const std::size_t cz =
            (bounds.origin_z + bz) % coarse_domain.height ();
          const std::size_t coarse_idx = cz * coarse_domain.width () + cx;
          const square_meters_t coarse_area =
            !coarse_contributing_area.empty ()
              ? coarse_contributing_area[coarse_idx]
              : decode_coarse_drainage_log2 (coarse_drainage_log2[coarse_idx],
                                             coarse_cell_area);
          if (coarse_area <= coarse_cell_area)
            continue;
          std::size_t lowest_cell = count;
          SurfaceElevation lowest_h = surface_elevation_point (1.0e30f * u::m);
          for (std::size_t dz = 0; dz < factor; ++dz)
            for (std::size_t dx = 0; dx < factor; ++dx) {
              const std::size_t fx = bx * factor + dx;
              const std::size_t fz = bz * factor + dz;
              if (!is_edge_cell (fx, fz, fine_w, fine_h))
                continue;
              const std::size_t idx = fz * fine_w + fx;
              if (bicubic[idx] < lowest_h) {
                lowest_h = bicubic[idx];
                lowest_cell = idx;
              }
            }
          if (lowest_cell < count)
            perimeter_inflow[lowest_cell] = coarse_area - coarse_cell_area;
        }
    }

    std::vector<std::uint32_t> order (count);
    std::vector<std::uint32_t> sort_scratch (count);
    std::vector<std::uint32_t> sort_key (count);
    // Areas repeat across cells (every headwater cell has one cell's), and
    // the correctly rounded pow is dear, the more so in WebAssembly, which
    // emulates its fma: a small direct-mapped memo of area^exponent.
    constexpr std::size_t pow_memo_size = 4096;
    std::vector<std::uint64_t> pow_memo_key (pow_memo_size, ~std::uint64_t {});
    std::vector<ScaleF64> pow_memo_value (pow_memo_size);
    const ScaleF64 area_exponent =
      static_cast<double> (parameters.area_exponent.numerical_value_in (one)) *
      scale_factor[one];
    const auto area_power = [&] (ScaleF64 growth) {
      const std::uint64_t bits =
        std::bit_cast<std::uint64_t> (growth.numerical_value_in (one));
      const std::size_t slot =
        ((bits * 0x9e3779b97f4a7c15ull) >> 52) & (pow_memo_size - 1);
      if (pow_memo_key[slot] != bits) {
        pow_memo_key[slot] = bits;
        pow_memo_value[slot] =
          cr::pow (growth.numerical_value_in (one),
                   area_exponent.numerical_value_in (one)) *
          scale_factor[one];
      }
      return pow_memo_value[slot];
    };
    std::vector<std::int32_t> receiver (count, -1);
    std::vector<meters_t> receiver_run (count, fine_dx);
    std::vector<square_meters_t> area (count, fine_cell_area);
    std::vector<SurfaceElevation> next (count);

    const julian_years_f64_t dt = parameters.time_step;
    const meters_f64_t min_spacing = std::min (fine_dx, fine_dz);
    const ScaleF64 diffusion_cfl = quantity_cast<scale_factor> (
      (parameters.diffusivity * dt) / (min_spacing * min_spacing));
    const int diffusion_substeps =
      diffusion_cfl > 0.0 * scale_factor[one]
        ? std::max (1,
                    static_cast<int> (std::ceil (
                      diffusion_cfl.numerical_value_in (one) / 0.18)))
        : 0;
    const ProportionF64 sub_alpha =
      diffusion_substeps > 0 ? (diffusion_cfl.numerical_value_in (one) /
                                static_cast<double> (diffusion_substeps)) *
                                 proportion[one]
                             : 0.0 * proportion[one];

    // Step 2: Short constrained local stream-power + hillslope settle.
    for (IterationCount step = 0 * one; step < parameters.steps;
         step += 1 * one) {
      // 2a. Local D8 steepest-descent routing inside the tile.
      for (std::size_t z = 0; z < fine_h; ++z)
        for (std::size_t x = 0; x < fine_w; ++x) {
          const std::size_t idx = z * fine_w + x;
          const SurfaceElevation here = heights[idx];
          std::int32_t best_receiver = -1;
          meters_t best_run = fine_dx;
          slope_t best_slope = 0.0f * terrain_slope[one];
          for (std::size_t dir = 0; dir < 8; ++dir) {
            const long nx = static_cast<long> (x) + d8_dx[dir];
            const long nz = static_cast<long> (z) + d8_dz[dir];
            if (nx < 0 || nz < 0 || nx >= static_cast<long> (fine_w) ||
                nz >= static_cast<long> (fine_h))
              continue;
            const std::size_t nidx = static_cast<std::size_t> (nz) * fine_w +
                                     static_cast<std::size_t> (nx);
            if (heights[nidx] >= here)
              continue;
            const slope_t slope = quantity_cast<terrain_slope> (
              (here - heights[nidx]) / step_run[dir]);
            if (slope > best_slope) {
              best_slope = slope;
              best_receiver = static_cast<std::int32_t> (nidx);
              best_run = step_run[dir];
            }
          }
          receiver[idx] = best_receiver;
          receiver_run[idx] = best_run;
        }

      // 2b. Accumulate upstream contributing area from highest to lowest.
      // Highest first, ties by index: a stable radix sort of the indices
      // by descending height gives that order, at a fraction of a
      // comparison sort's cost.
      for (std::size_t i = 0; i < count; ++i) {
        // + 0 folds -0 into +0, which compare equal.
        std::uint32_t bits = std::bit_cast<std::uint32_t> (
          surface_elevation_value (heights[i]) + 0.0f);
        bits = (bits & 0x80000000u) ? ~bits : (bits | 0x80000000u);
        sort_key[i] = ~bits;
      }
      std::iota (order.begin (), order.end (), 0u);
      for (int shift = 0; shift < 32; shift += 8) {
        std::array<std::uint32_t, 257> start {};
        for (const std::uint32_t cell : order)
          ++start[((sort_key[cell] >> shift) & 0xffu) + 1];
        for (std::size_t b = 1; b < start.size (); ++b)
          start[b] += start[b - 1];
        for (const std::uint32_t cell : order)
          sort_scratch[start[(sort_key[cell] >> shift) & 0xffu]++] = cell;
        order.swap (sort_scratch);
      }
      for (std::size_t i = 0; i < count; ++i)
        area[i] = fine_cell_area + perimeter_inflow[i];
      for (const std::uint32_t cell : order) {
        const std::int32_t down = receiver[cell];
        if (down >= 0)
          area[static_cast<std::size_t> (down)] += area[cell];
      }

      // 2c. Implicit backward-Euler stream-power incision, lowest to highest.
      next = heights;
      for (auto it = order.rbegin (); it != order.rend (); ++it) {
        const std::size_t cell = *it;
        const proportion_t w = blend[cell];
        if (w <= 0.0f * proportion[one] ||
            heights[cell] <= parameters.sea_level)
          continue;
        const std::int32_t down = receiver[cell];
        if (down < 0)
          continue;
        const ScaleF64 area_growth =
          quantity_cast<scale_factor> (area[cell] / parameters.reference_area);
        auto incision_velocity =
          static_cast<double> (erodibility[cell].numerical_value_in (one)) *
          area_power (area_growth).numerical_value_in (one) *
          parameters.reference_incision_rate;
        if (!districts.empty ()) {
          const auto wash = band (200000.f * u::m2, 5000.f * u::m2, area[cell]);
          incision_velocity *=
            1. -
            .85 *
              portion (district (cell).desert, wash).numerical_value_in (one);
        }
        const auto implicit_weight =
          dt * (incision_velocity / receiver_run[cell]);
        const ElevationF64 current (heights[cell]);
        const ElevationF64 down_h (next[static_cast<std::size_t> (down)]);
        const ElevationF64 solved =
          down_h + (current - down_h) / (1.0 + implicit_weight);
        // Cap per-step incision relative to fine cell spacing so sheer
        // escarpments cannot dump 100+ m in one step and pump spires.
        const ElevationChangeF64 max_drop = ElevationChangeF64 (
          static_cast<double> (meters_value (receiver_run[cell])) * 0.35 *
          surface_elevation[u::m]);
        const ElevationF64 bounded = std::max (solved, current - max_drop);
        const ElevationF64 incised = std::min (bounded, current);
        const ElevationF64 blended =
          current + static_cast<double> (w.numerical_value_in (one)) *
                      (incised - current);
        next[cell] = mp_units::value_cast<float> (blended);
      }

      // 2d. Short conservative hillslope diffusion sweep on interior cells.
      heights.swap (next);
      for (int sub = 0; sub < diffusion_substeps; ++sub) {
        next = heights;
        for (std::size_t z = 1; z + 1 < fine_h; ++z)
          for (std::size_t x = 1; x + 1 < fine_w; ++x) {
            const std::size_t idx = z * fine_w + x;
            const proportion_t w = blend[idx];
            if (w <= 0.0f * proportion[one] ||
                heights[idx] <= parameters.sea_level)
              continue;
            const ElevationF64 center (heights[idx]);
            const auto flux = [&] (std::size_t j) {
              const auto delta = ElevationF64 (heights[j]) - center;
              if (districts.empty ())
                return delta;
              // Same conductance from both sides of a district boundary.
              const auto chalk =
                std::max (district (idx).chalk, district (j).chalk);
              return delta * (1. - .72 * chalk.numerical_value_in (one));
            };
            const ElevationChangeF64 laplacian =
              flux (idx - 1) + flux (idx + 1) + flux (idx - fine_w) +
              flux (idx + fine_w);
            const ElevationF64 smoothed =
              center + static_cast<double> (w.numerical_value_in (one)) *
                         sub_alpha.numerical_value_in (one) * laplacian;
            next[idx] = mp_units::value_cast<float> (smoothed);
          }
        heights.swap (next);
      }

      // 2e. Restore macro elevation continuously across coarse blocks without
      // introducing per-block step discontinuities during the settle loop,
      // then clamp interior cells to the local 3x3 coarse relief envelope.
      apply_bilinear_macro_restore (coarse_domain,
                                    coarse_heights,
                                    bounds,
                                    factor,
                                    parameters.pin_edges,
                                    heights);
      for (std::size_t fz = 0; fz < fine_h; ++fz) {
        const std::size_t bz = fz / factor;
        for (std::size_t fx = 0; fx < fine_w; ++fx) {
          if (parameters.pin_edges && is_edge_cell (fx, fz, fine_w, fine_h))
            continue;
          const std::size_t bx = fx / factor;
          const std::size_t bidx = bz * bounds.coarse_width + bx;
          const ElevationF64 cur (heights[fz * fine_w + fx]);
          const ElevationF64 clamped =
            std::clamp (cur, block_min[bidx], block_max[bidx]);
          heights[fz * fine_w + fx] = mp_units::value_cast<float> (clamped);
        }
      }
    }

    const meters_t max_honesty = project_honesty (coarse_domain,
                                                  coarse_heights,
                                                  bounds,
                                                  factor,
                                                  parameters.pin_edges,
                                                  heights);
    meters_t max_edge_pin = 0.0f * u::m;
    if (parameters.pin_edges) {
      for (std::size_t z = 0; z < fine_h; ++z)
        for (std::size_t x = 0; x < fine_w; ++x) {
          if (!is_edge_cell (x, z, fine_w, fine_h))
            continue;
          const std::size_t idx = z * fine_w + x;
          const meters_t diff = mp_units::abs (
            quantity_cast<isq::length> (heights[idx] - bicubic[idx]));
          max_edge_pin = std::max (max_edge_pin, diff);
        }
    }

    return { .domain = fine_domain,
             .heights = std::move (heights),
             .bicubic_baseline = std::move (bicubic),
             .max_honesty_error = max_honesty,
             .max_edge_pin_error = max_edge_pin };
  }
}
