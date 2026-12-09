#include <moppe/render/tree_voxels.hh>

#include <moppe/correct_math.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace moppe::render {
  namespace {
    inline constexpr proportion_t zero_prop = 0.0f * proportion[one];
    inline constexpr proportion_t whole_prop = 1.0f * proportion[one];
    inline constexpr scale_factor_t zero_sf = 0.0f * scale_factor[one];
    inline constexpr scale_factor_t unit_sf = 1.0f * scale_factor[one];

    inline constexpr std::array<ForestSpecies, forest_species_count>
      voxel_species { ForestSpecies::Broadleaf,
                      ForestSpecies::Conifer,
                      ForestSpecies::Pine,
                      ForestSpecies::FellBirch,
                      ForestSpecies::Snag };

    // Fine grid dimensions: 2x4x2 bricks of 4x4x4 = 8x16x8 voxels.
    inline constexpr std::uint32_t fine_nx = 8;
    inline constexpr std::uint32_t fine_ny = 16;
    inline constexpr std::uint32_t fine_nz = 8;

    // Coarse grid dimensions: 1x2x1 bricks of 4x4x4 = 4x8x4 voxels.
    inline constexpr std::uint32_t coarse_nx = 4;
    inline constexpr std::uint32_t coarse_ny = 8;
    inline constexpr std::uint32_t coarse_nz = 4;

    proportion_t clamp_prop (proportion_t v,
                             proportion_t lo = zero_prop,
                             proportion_t hi = whole_prop) noexcept {
      return std::clamp (v, lo, hi);
    }

    direction_t normalize_dir (const Vec3& v) noexcept {
      const magnitude_t len = length (v) * one;
      return unit_direction (scalar_value (len) > 1e-6f
                               ? v * (1.0f / scalar_value (len))
                               : Vec3 (0.0f, 1.0f, 0.0f));
    }

    std::uint8_t pack_unorm8 (proportion_t v) noexcept {
      const proportion_t c = clamp_prop (v);
      return static_cast<std::uint8_t> (
        std::lround (c.numerical_value_in (one) * 255.0f));
    }

    std::uint8_t pack_snorm_u8 (scale_factor_t v) noexcept {
      const proportion_t u =
        (0.5f * std::clamp (v.numerical_value_in (one), -1.0f, 1.0f) + 0.5f) *
        proportion[one];
      return pack_unorm8 (u);
    }

    proportion_t unpack_unorm8 (std::uint32_t byte) noexcept {
      return (static_cast<float> (byte & 0xffu) * (1.0f / 255.0f)) *
             proportion[one];
    }

    // Accumulated moments for one voxel before SGGX eigendecomposition.
    struct VoxelAccum {
      square_meters_t area_sum = 0.0f * u::m * u::m;
      // Symmetric 3x3 SGGX second-moment normal covariance matrix (m^2):
      // (xx, xy, xz, yy, yz, zz).
      std::array<square_meters_t, 6> s_mat {
        0.0f * u::m * u::m, 0.0f * u::m* u::m, 0.0f * u::m* u::m,
        0.0f * u::m* u::m,  0.0f * u::m* u::m, 0.0f * u::m* u::m,
      };
      displacement_t mean_normal = displacement (Vec3 (0.0f, 0.0f, 0.0f));
      square_meters_t ao_sum = 0.0f * u::m * u::m;
      square_meters_t seed_sum = 0.0f * u::m * u::m;
      square_meters_t crown_h_sum = 0.0f * u::m * u::m;
      square_meters_t wood_area = 0.0f * u::m * u::m;
      square_meters_t foliage_area = 0.0f * u::m * u::m;

      void add_sample (square_meters_t area,
                       const direction_t& n,
                       proportion_t leaf_alpha,
                       proportion_t ao,
                       proportion_t seed,
                       proportion_t crown_h,
                       bool is_wood) noexcept {
        if (area <= 1e-8f * u::m * u::m)
          return;
        area_sum += area;
        const scale_factor_t a_val =
          leaf_alpha.numerical_value_in (one) * scale_factor[one];
        const scale_factor_t a2 =
          (a_val.numerical_value_in (one) * a_val.numerical_value_in (one)) *
          scale_factor[one];
        const square_meters_t w_n = area * (1.0f - a2.numerical_value_in (one));
        const square_meters_t w_i = area * a2.numerical_value_in (one);
        const Vec3 nv = direction_value (n);
        s_mat[0] += w_n * (nv[0] * nv[0]) + w_i;
        s_mat[1] += w_n * (nv[0] * nv[1]);
        s_mat[2] += w_n * (nv[0] * nv[2]);
        s_mat[3] += w_n * (nv[1] * nv[1]) + w_i;
        s_mat[4] += w_n * (nv[1] * nv[2]);
        s_mat[5] += w_n * (nv[2] * nv[2]) + w_i;
        mean_normal = displacement (displacement_value (mean_normal) +
                                    nv * area.numerical_value_in (u::m * u::m));
        ao_sum += area * ao.numerical_value_in (one);
        seed_sum += area * seed.numerical_value_in (one);
        crown_h_sum += area * crown_h.numerical_value_in (one);
        if (is_wood)
          wood_area += area;
        else
          foliage_area += area;
      }

      void merge_from (const VoxelAccum& child) noexcept {
        area_sum += child.area_sum;
        for (std::size_t i = 0; i < 6; ++i)
          s_mat[i] += child.s_mat[i];
        mean_normal = displacement (displacement_value (mean_normal) +
                                    displacement_value (child.mean_normal));
        ao_sum += child.ao_sum;
        seed_sum += child.seed_sum;
        crown_h_sum += child.crown_h_sum;
        wood_area += child.wood_area;
        foliage_area += child.foliage_area;
      }
    };

    // Deterministic 3x3 symmetric Jacobi eigensolver returning the dominant
    // principal axis (aligned with `preferred_dir`) and the transverse aspect
    // ratio alpha = sqrt(mean(lambda_perp) / lambda_max) in [0.10, 1.0].
    void solve_sggx_ellipsoid (const std::array<square_meters_t, 6>& sym,
                               const direction_t& preferred_dir,
                               direction_t& out_axis,
                               proportion_t& out_alpha) noexcept {
      auto m2 = [] (square_meters_t q) {
        return q.numerical_value_in (u::m * u::m);
      };
      std::array<std::array<scale_factor_t, 3>, 3> a { {
        { m2 (sym[0]) * scale_factor[one],
          m2 (sym[1]) * scale_factor[one],
          m2 (sym[2]) * scale_factor[one] },
        { m2 (sym[1]) * scale_factor[one],
          m2 (sym[3]) * scale_factor[one],
          m2 (sym[4]) * scale_factor[one] },
        { m2 (sym[2]) * scale_factor[one],
          m2 (sym[4]) * scale_factor[one],
          m2 (sym[5]) * scale_factor[one] },
      } };
      std::array<std::array<scale_factor_t, 3>, 3> v { {
        { unit_sf, zero_sf, zero_sf },
        { zero_sf, unit_sf, zero_sf },
        { zero_sf, zero_sf, unit_sf },
      } };
      constexpr std::array<std::pair<int, int>, 3> pairs { {
        { 0, 1 },
        { 0, 2 },
        { 1, 2 },
      } };
      for (int sweep = 0; sweep < 6; ++sweep) {
        for (const auto& [p, q] : pairs) {
          const scale_factor_t apq = a[p][q];
          const magnitude_t apq_abs =
            std::abs (apq.numerical_value_in (one)) * one;
          if (scalar_value (apq_abs) <= 1e-10f)
            continue;
          const scale_factor_t tau = ((a[q][q].numerical_value_in (one) -
                                       a[p][p].numerical_value_in (one)) /
                                      (2.0f * apq.numerical_value_in (one))) *
                                     scale_factor[one];
          const scale_factor_t tau_abs =
            std::abs (tau.numerical_value_in (one)) * scale_factor[one];
          const scale_factor_t root =
            std::sqrt (1.0f + tau_abs.numerical_value_in (one) *
                                tau_abs.numerical_value_in (one)) *
            scale_factor[one];
          const scale_factor_t t =
            (tau >= zero_sf ? 1.0f / (tau_abs.numerical_value_in (one) +
                                      root.numerical_value_in (one))
                            : -1.0f / (tau_abs.numerical_value_in (one) +
                                       root.numerical_value_in (one))) *
            scale_factor[one];
          const scale_factor_t c =
            (1.0f / std::sqrt (1.0f + t.numerical_value_in (one) *
                                        t.numerical_value_in (one))) *
            scale_factor[one];
          const scale_factor_t s =
            (t.numerical_value_in (one) * c.numerical_value_in (one)) *
            scale_factor[one];
          const scale_factor_t app = a[p][p];
          const scale_factor_t aqq = a[q][q];
          const scale_factor_t cc =
            (c.numerical_value_in (one) * c.numerical_value_in (one)) *
            scale_factor[one];
          const scale_factor_t ss =
            (s.numerical_value_in (one) * s.numerical_value_in (one)) *
            scale_factor[one];
          const scale_factor_t sc2 =
            (2.0f * s.numerical_value_in (one) * c.numerical_value_in (one)) *
            scale_factor[one];
          a[p][p] =
            (cc.numerical_value_in (one) * app.numerical_value_in (one) -
             sc2.numerical_value_in (one) * apq.numerical_value_in (one) +
             ss.numerical_value_in (one) * aqq.numerical_value_in (one)) *
            scale_factor[one];
          a[q][q] =
            (ss.numerical_value_in (one) * app.numerical_value_in (one) +
             sc2.numerical_value_in (one) * apq.numerical_value_in (one) +
             cc.numerical_value_in (one) * aqq.numerical_value_in (one)) *
            scale_factor[one];
          a[p][q] = a[q][p] = zero_sf;
          const int r = 3 - p - q;
          const scale_factor_t arp = a[r][p];
          const scale_factor_t arq = a[r][q];
          a[r][p] = a[p][r] =
            (c.numerical_value_in (one) * arp.numerical_value_in (one) -
             s.numerical_value_in (one) * arq.numerical_value_in (one)) *
            scale_factor[one];
          a[r][q] = a[q][r] =
            (s.numerical_value_in (one) * arp.numerical_value_in (one) +
             c.numerical_value_in (one) * arq.numerical_value_in (one)) *
            scale_factor[one];
          for (int i = 0; i < 3; ++i) {
            const scale_factor_t vip = v[i][p];
            const scale_factor_t viq = v[i][q];
            v[i][p] =
              (c.numerical_value_in (one) * vip.numerical_value_in (one) -
               s.numerical_value_in (one) * viq.numerical_value_in (one)) *
              scale_factor[one];
            v[i][q] =
              (s.numerical_value_in (one) * vip.numerical_value_in (one) +
               c.numerical_value_in (one) * viq.numerical_value_in (one)) *
              scale_factor[one];
          }
        }
      }
      int best = 0;
      if (a[1][1] > a[best][best])
        best = 1;
      if (a[2][2] > a[best][best])
        best = 2;
      const scale_factor_t l_max =
        std::max (a[best][best], 1e-8f * scale_factor[one]);
      scale_factor_t l_perp_sum = zero_sf;
      for (int i = 0; i < 3; ++i)
        if (i != best)
          l_perp_sum += std::max (a[i][i], zero_sf);
      const proportion_t ratio =
        clamp_prop (((0.5f * l_perp_sum.numerical_value_in (one)) /
                     l_max.numerical_value_in (one)) *
                    proportion[one]);
      out_alpha = clamp_prop (std::sqrt (ratio.numerical_value_in (one)) *
                                proportion[one],
                              0.10f * proportion[one],
                              whole_prop);

      direction_t axis =
        normalize_dir (Vec3 (v[0][best].numerical_value_in (one),
                             v[1][best].numerical_value_in (one),
                             v[2][best].numerical_value_in (one)));
      if (dot (direction_value (axis), direction_value (preferred_dir)) < 0.0f)
        axis = unit_direction (direction_value (axis) * -1.0f);
      out_axis = axis;
    }

    struct AtlasSample {
      proportion_t alpha = whole_prop;
      proportion_t twig = zero_prop;
      proportion_t ao = whole_prop;
    };

    AtlasSample sample_foliage_atlas (const FoliageAtlas& atlas,
                                      proportion_t u,
                                      proportion_t v) noexcept {
      if (atlas.size == 0 || atlas.albedo_mips.empty () ||
          atlas.albedo_mips[0].empty ())
        return {};
      const std::uint32_t side = atlas.size;
      const scale_factor_t span = float (side - 1u) * scale_factor[one];
      const auto px =
        std::uint32_t (std::lround (clamp_prop (u).numerical_value_in (one) *
                                    span.numerical_value_in (one)));
      const auto py =
        std::uint32_t (std::lround (clamp_prop (v).numerical_value_in (one) *
                                    span.numerical_value_in (one)));
      const std::size_t idx = (std::size_t (py) * side + px) * 4u;
      const auto& alb = atlas.albedo_mips[0];
      AtlasSample out {};
      out.twig = unpack_unorm8 (alb[idx + 2]);
      out.alpha = unpack_unorm8 (alb[idx + 3]);
      if (!atlas.normal_mips.empty () &&
          atlas.normal_mips[0].size () == alb.size ())
        out.ao = unpack_unorm8 (atlas.normal_mips[0][idx + 2]);
      return out;
    }

    TreeVoxelCell pack_voxel (const VoxelAccum& acc,
                              scale_factor_t voxel_vol_m3,
                              meters_t voxel_chord,
                              scale_factor_t density_gain) noexcept {
      if (acc.area_sum <= 1e-6f * u::m * u::m)
        return {};
      const scale_factor_t area_val =
        acc.area_sum.numerical_value_in (u::m * u::m) * scale_factor[one];
      const direction_t pref =
        normalize_dir (displacement_value (acc.mean_normal));

      direction_t axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      proportion_t alpha = whole_prop;
      solve_sggx_ellipsoid (acc.s_mat, pref, axis, alpha);

      const scale_factor_t inv_vol =
        (1.0f / std::max (voxel_vol_m3.numerical_value_in (one), 1e-5f)) *
        scale_factor[one];
      const scale_factor_t tau =
        (area_val.numerical_value_in (one) * inv_vol.numerical_value_in (one) *
         meters_value (voxel_chord) * density_gain.numerical_value_in (one)) *
        scale_factor[one];
      const proportion_t dens_norm =
        clamp_prop ((tau.numerical_value_in (one) /
                     tree_voxel_max_tau.numerical_value_in (one)) *
                    proportion[one]);

      const proportion_t ao =
        clamp_prop ((acc.ao_sum.numerical_value_in (u::m * u::m) /
                     area_val.numerical_value_in (one)) *
                      proportion[one],
                    0.20f * proportion[one],
                    whole_prop);
      const proportion_t seed =
        clamp_prop ((acc.seed_sum.numerical_value_in (u::m * u::m) /
                     area_val.numerical_value_in (one)) *
                    proportion[one]);
      const proportion_t crown_h =
        clamp_prop ((acc.crown_h_sum.numerical_value_in (u::m * u::m) /
                     area_val.numerical_value_in (one)) *
                    proportion[one]);
      const bool is_wood = acc.wood_area > acc.foliage_area * 1.15f;

      const Vec3 av = direction_value (axis);
      const std::uint32_t w0 =
        std::uint32_t (pack_snorm_u8 (av[0] * scale_factor[one])) |
        (std::uint32_t (pack_snorm_u8 (av[1] * scale_factor[one])) << 8u) |
        (std::uint32_t (pack_snorm_u8 (av[2] * scale_factor[one])) << 16u) |
        (std::uint32_t (pack_unorm8 (alpha)) << 24u);

      const std::uint32_t crown7 =
        static_cast<std::uint32_t> (
          std::lround (crown_h.numerical_value_in (one) * 127.0f)) &
        0x7fu;
      const std::uint32_t part_byte = crown7 | (is_wood ? 0x80u : 0x00u);
      const std::uint32_t w1 = std::uint32_t (pack_unorm8 (dens_norm)) |
                               (std::uint32_t (pack_unorm8 (ao)) << 8u) |
                               (std::uint32_t (pack_unorm8 (seed)) << 16u) |
                               (part_byte << 24u);
      return { w0, w1 };
    }

    // Emits non-empty 4x4x4 bricks from an (nx, ny, nz) accumulator grid
    // (where nx, ny, nz are multiples of 4) into `out_lib`.
    void emit_bricks_from_grid (const std::vector<VoxelAccum>& grid,
                                std::uint32_t nx,
                                std::uint32_t ny,
                                std::uint32_t nz,
                                const position_t& bmin,
                                const displacement_t& bsize,
                                meters_t ref_crown_r,
                                meters_t ref_height,
                                scale_factor_t density_gain,
                                TreeVoxelLibrary& out_lib,
                                std::uint32_t& out_first,
                                std::uint32_t& out_count,
                                std::uint32_t& out_tree_index) {
      out_first = static_cast<std::uint32_t> (out_lib.headers.size ());
      out_count = 0;

      const std::uint32_t bx_count = nx / 4u;
      const std::uint32_t by_count = ny / 4u;
      const std::uint32_t bz_count = nz / 4u;
      const std::uint32_t map_first =
        static_cast<std::uint32_t> (out_lib.brick_map.size ());
      const std::uint32_t macro_total = bx_count * by_count * bz_count;
      out_lib.brick_map.resize (out_lib.brick_map.size () + macro_total,
                                0xffffffffu);
      std::uint32_t macro_mask = 0u;

      const Vec3 bmin_v = position_value (bmin);
      const Vec3 bsize_v = displacement_value (bsize);
      const scale_factor_t cell_nx =
        (bsize_v[0] / float (nx)) * scale_factor[one];
      const scale_factor_t cell_ny =
        (bsize_v[1] / float (ny)) * scale_factor[one];
      const scale_factor_t cell_nz =
        (bsize_v[2] / float (nz)) * scale_factor[one];
      const meters_t vox_mx = ref_crown_r * cell_nx.numerical_value_in (one);
      const meters_t vox_my = ref_height * cell_ny.numerical_value_in (one);
      const meters_t vox_mz = ref_crown_r * cell_nz.numerical_value_in (one);
      const scale_factor_t vox_vol =
        (meters_value (vox_mx) * meters_value (vox_my) *
         meters_value (vox_mz)) *
        scale_factor[one];
      const meters_t vox_chord =
        cr::pow (std::max (vox_vol.numerical_value_in (one), 1e-6f),
                 1.0f / 3.0f) *
        u::m;

      const scale_factor_t brick_sx = cell_nx * 4.0f;
      const scale_factor_t brick_sy = cell_ny * 4.0f;
      const scale_factor_t brick_sz = cell_nz * 4.0f;

      auto cell_at = [&] (std::uint32_t x,
                          std::uint32_t y,
                          std::uint32_t z) -> const VoxelAccum& {
        return grid[(std::size_t (y) * nz + z) * nx + x];
      };

      for (std::uint32_t by = 0; by < by_count; ++by) {
        for (std::uint32_t bz = 0; bz < bz_count; ++bz) {
          for (std::uint32_t bx = 0; bx < bx_count; ++bx) {
            std::uint32_t occ_lo = 0;
            std::uint32_t occ_hi = 0;
            std::array<TreeVoxelCell, 64> packed {};
            for (std::uint32_t ly = 0; ly < 4u; ++ly) {
              for (std::uint32_t lz = 0; lz < 4u; ++lz) {
                for (std::uint32_t lx = 0; lx < 4u; ++lx) {
                  const VoxelAccum& acc =
                    cell_at (bx * 4u + lx, by * 4u + ly, bz * 4u + lz);
                  const TreeVoxelCell cell =
                    pack_voxel (acc, vox_vol, vox_chord, density_gain);
                  if ((cell.word1 & 0xffu) == 0u)
                    continue;
                  const std::uint32_t bit = lx + 4u * lz + 16u * ly;
                  if (bit < 32u)
                    occ_lo |= (1u << bit);
                  else
                    occ_hi |= (1u << (bit - 32u));
                  packed[bit] = cell;
                }
              }
            }
            if (occ_lo == 0u && occ_hi == 0u)
              continue;

            const std::uint32_t brick_idx =
              static_cast<std::uint32_t> (out_lib.headers.size ());
            const std::uint32_t mb =
              bx + bz * bx_count + by * (bx_count * bz_count);
            out_lib.brick_map[map_first + mb] = brick_idx;
            if (mb < 16u)
              macro_mask |= (1u << mb);

            const scale_factor_t ox =
              (bmin_v[0] + float (bx) * brick_sx.numerical_value_in (one)) *
              scale_factor[one];
            const scale_factor_t oy =
              (bmin_v[1] + float (by) * brick_sy.numerical_value_in (one)) *
              scale_factor[one];
            const scale_factor_t oz =
              (bmin_v[2] + float (bz) * brick_sz.numerical_value_in (one)) *
              scale_factor[one];
            TreeVoxelBrickHeader hdr {};
            hdr.origin_sx = { ox.numerical_value_in (one),
                              oy.numerical_value_in (one),
                              oz.numerical_value_in (one),
                              brick_sx.numerical_value_in (one) };
            hdr.size_occ = {
              brick_sy.numerical_value_in (one),
              brick_sz.numerical_value_in (one),
              std::bit_cast<float> (occ_lo),
              std::bit_cast<float> (occ_hi),
            };
            out_lib.headers.push_back (hdr);
            out_lib.cells.insert (
              out_lib.cells.end (), packed.begin (), packed.end ());
            ++out_count;
          }
        }
      }

      out_tree_index =
        static_cast<std::uint32_t> (out_lib.tree_headers.size ());
      const std::uint32_t grid_mask =
        (bx_count & 0xfu) | ((by_count & 0xfu) << 4u) |
        ((bz_count & 0xfu) << 8u) | (macro_mask << 16u);
      TreeVoxelTreeHeader thdr {};
      thdr.origin_sx = { bmin_v[0], bmin_v[1], bmin_v[2], bsize_v[0] };
      thdr.size_meta = { bsize_v[1],
                         bsize_v[2],
                         std::bit_cast<float> (grid_mask),
                         std::bit_cast<float> (map_first) };
      out_lib.tree_headers.push_back (thdr);
    }
  }

  UnpackedTreeVoxel unpack_tree_voxel (const TreeVoxelCell& cell) noexcept {
    UnpackedTreeVoxel out {};
    const Vec3 raw (
      unpack_unorm8 (cell.word0).numerical_value_in (one) * 2.0f - 1.0f,
      unpack_unorm8 (cell.word0 >> 8u).numerical_value_in (one) * 2.0f - 1.0f,
      unpack_unorm8 (cell.word0 >> 16u).numerical_value_in (one) * 2.0f - 1.0f);
    out.sggx_axis = normalize_dir (raw);
    out.sggx_alpha =
      std::max (unpack_unorm8 (cell.word0 >> 24u), 0.08f * proportion[one]);
    out.density = unpack_unorm8 (cell.word1);
    out.ao = unpack_unorm8 (cell.word1 >> 8u);
    out.clump_seed = unpack_unorm8 (cell.word1 >> 16u);
    const std::uint32_t part_byte = (cell.word1 >> 24u) & 0xffu;
    out.crown_h =
      (float (part_byte & 0x7fu) * (1.0f / 127.0f)) * proportion[one];
    out.is_wood = (part_byte & 0x80u) != 0u;
    return out;
  }

  proportion_t sggx_projected_area (const direction_t& dir,
                                    const direction_t& axis,
                                    proportion_t alpha) noexcept {
    const scale_factor_t c =
      std::clamp (
        dot (direction_value (dir), direction_value (axis)), -1.0f, 1.0f) *
      scale_factor[one];
    const scale_factor_t c2 =
      (c.numerical_value_in (one) * c.numerical_value_in (one)) *
      scale_factor[one];
    const scale_factor_t a2 =
      (alpha.numerical_value_in (one) * alpha.numerical_value_in (one)) *
      scale_factor[one];
    return std::sqrt (std::max (c2.numerical_value_in (one) +
                                  a2.numerical_value_in (one) *
                                    (1.0f - c2.numerical_value_in (one)),
                                1e-6f)) *
           proportion[one];
  }

  TreeVoxelRayHit trace_tree_voxel_brick (const TreeVoxelLibrary& lib,
                                          std::uint32_t brick_index,
                                          const position_t& origin,
                                          const direction_t& dir,
                                          proportion_t threshold) noexcept {
    TreeVoxelRayHit result {};
    if (brick_index >= lib.headers.size ())
      return result;
    const TreeVoxelBrickHeader& hdr = lib.headers[brick_index];
    const std::uint32_t occ_lo = std::bit_cast<std::uint32_t> (hdr.size_occ[2]);
    const std::uint32_t occ_hi = std::bit_cast<std::uint32_t> (hdr.size_occ[3]);

    const Vec3 o = position_value (origin);
    const Vec3 d = direction_value (dir);
    auto safe_comp = [] (scale_factor_t v) {
      const scale_factor_t eps = 1e-6f * scale_factor[one];
      return std::abs (v.numerical_value_in (one)) >
                 eps.numerical_value_in (one)
               ? v
               : (v >= zero_sf ? eps : -eps);
    };
    const scale_factor_t rdx = safe_comp (d[0] * scale_factor[one]);
    const scale_factor_t rdy = safe_comp (d[1] * scale_factor[one]);
    const scale_factor_t rdz = safe_comp (d[2] * scale_factor[one]);
    const scale_factor_t inv_x =
      (1.0f / rdx.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t inv_y =
      (1.0f / rdy.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t inv_z =
      (1.0f / rdz.numerical_value_in (one)) * scale_factor[one];

    const scale_factor_t tx0 =
      ((0.0f - o[0]) * inv_x.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t ty0 =
      ((0.0f - o[1]) * inv_y.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t tz0 =
      ((0.0f - o[2]) * inv_z.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t tx1 =
      ((4.0f - o[0]) * inv_x.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t ty1 =
      ((4.0f - o[1]) * inv_y.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t tz1 =
      ((4.0f - o[2]) * inv_z.numerical_value_in (one)) * scale_factor[one];

    const scale_factor_t t_enter = std::max ({ zero_sf,
                                               std::min (tx0, tx1),
                                               std::min (ty0, ty1),
                                               std::min (tz0, tz1) });
    const scale_factor_t t_exit = std::min (
      { std::max (tx0, tx1), std::max (ty0, ty1), std::max (tz0, tz1) });
    if (t_exit <= t_enter)
      return result;

    const scale_factor_t step_in = t_enter + 1e-4f * scale_factor[one];
    const position_t p0 =
      position (Vec3 (std::clamp (o[0] + rdx.numerical_value_in (one) *
                                           step_in.numerical_value_in (one),
                                  1e-4f,
                                  3.9999f),
                      std::clamp (o[1] + rdy.numerical_value_in (one) *
                                           step_in.numerical_value_in (one),
                                  1e-4f,
                                  3.9999f),
                      std::clamp (o[2] + rdz.numerical_value_in (one) *
                                           step_in.numerical_value_in (one),
                                  1e-4f,
                                  3.9999f)));
    const Vec3 p0v = position_value (p0);

    int ix = int (std::floor (p0v[0]));
    int iy = int (std::floor (p0v[1]));
    int iz = int (std::floor (p0v[2]));
    const int sx = rdx >= zero_sf ? 1 : -1;
    const int sy = rdy >= zero_sf ? 1 : -1;
    const int sz = rdz >= zero_sf ? 1 : -1;
    scale_factor_t t_max_x =
      (((rdx >= zero_sf ? float (ix + 1) : float (ix)) - p0v[0]) *
       inv_x.numerical_value_in (one)) *
      scale_factor[one];
    scale_factor_t t_max_y =
      (((rdy >= zero_sf ? float (iy + 1) : float (iy)) - p0v[1]) *
       inv_y.numerical_value_in (one)) *
      scale_factor[one];
    scale_factor_t t_max_z =
      (((rdz >= zero_sf ? float (iz + 1) : float (iz)) - p0v[2]) *
       inv_z.numerical_value_in (one)) *
      scale_factor[one];
    const scale_factor_t t_dx =
      std::abs (inv_x.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t t_dy =
      std::abs (inv_y.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t t_dz =
      std::abs (inv_z.numerical_value_in (one)) * scale_factor[one];

    scale_factor_t t_cur = zero_sf;
    proportion_t trans = whole_prop;
    const proportion_t clamped_thresh = clamp_prop (
      threshold, 1e-4f * proportion[one], 0.9999f * proportion[one]);
    const std::size_t cell_base = std::size_t (brick_index) * 64u;

    for (int iter = 0; iter < 12; ++iter) {
      if (ix < 0 || ix > 3 || iy < 0 || iy > 3 || iz < 0 || iz > 3)
        break;
      const scale_factor_t t_next = std::min ({ t_max_x, t_max_y, t_max_z });
      const scale_factor_t dt = std::max (t_next - t_cur, zero_sf);
      const std::uint32_t bit =
        std::uint32_t (ix) + 4u * std::uint32_t (iz) + 16u * std::uint32_t (iy);
      const bool occupied = bit < 32u ? (((occ_lo >> bit) & 1u) != 0u)
                                      : (((occ_hi >> (bit - 32u)) & 1u) != 0u);
      if (occupied) {
        const UnpackedTreeVoxel vox =
          unpack_tree_voxel (lib.cells[cell_base + bit]);
        const proportion_t sigma =
          sggx_projected_area (dir, vox.sggx_axis, vox.sggx_alpha);
        const scale_factor_t tau =
          (vox.density.numerical_value_in (one) *
           tree_voxel_max_tau.numerical_value_in (one) *
           sigma.numerical_value_in (one) * dt.numerical_value_in (one)) *
          scale_factor[one];
        const proportion_t trans_next =
          (trans.numerical_value_in (one) *
           cr::exp (-tau.numerical_value_in (one))) *
          proportion[one];
        if (trans_next <= clamped_thresh) {
          result.hit = true;
          result.bit = bit;
          result.t_hit = t_enter + t_cur + dt * 0.5f;
          result.transmittance = trans_next;
          result.voxel = vox;
          return result;
        }
        trans = trans_next;
      }
      if (t_max_x <= t_max_y && t_max_x <= t_max_z) {
        ix += sx;
        t_max_x += t_dx;
      } else if (t_max_y <= t_max_z) {
        iy += sy;
        t_max_y += t_dy;
      } else {
        iz += sz;
        t_max_z += t_dz;
      }
      t_cur = t_next;
    }
    result.transmittance = trans;
    return result;
  }

  TreeVoxelRayHit trace_tree_voxel_tree (const TreeVoxelLibrary& lib,
                                         std::uint32_t tree_index,
                                         const position_t& origin,
                                         const direction_t& dir,
                                         proportion_t threshold) noexcept {
    TreeVoxelRayHit result {};
    if (tree_index >= lib.tree_headers.size ())
      return result;
    const TreeVoxelTreeHeader& th = lib.tree_headers[tree_index];
    const std::uint32_t grid_mask =
      std::bit_cast<std::uint32_t> (th.size_meta[2]);
    const std::uint32_t map_first =
      std::bit_cast<std::uint32_t> (th.size_meta[3]);
    const std::uint32_t bx_n = grid_mask & 0xfu;
    const std::uint32_t by_n = (grid_mask >> 4u) & 0xfu;
    const std::uint32_t bz_n = (grid_mask >> 8u) & 0xfu;
    const std::uint32_t macro_mask = grid_mask >> 16u;
    const int nx = int (bx_n * 4u);
    const int ny = int (by_n * 4u);
    const int nz = int (bz_n * 4u);
    if (nx <= 0 || ny <= 0 || nz <= 0)
      return result;

    const Vec3 o = position_value (origin);
    const Vec3 d = direction_value (dir);
    auto safe_comp = [] (scale_factor_t v) {
      const scale_factor_t eps = 1e-6f * scale_factor[one];
      return std::abs (v.numerical_value_in (one)) >
                 eps.numerical_value_in (one)
               ? v
               : (v >= zero_sf ? eps : -eps);
    };
    const scale_factor_t rdx = safe_comp (d[0] * scale_factor[one]);
    const scale_factor_t rdy = safe_comp (d[1] * scale_factor[one]);
    const scale_factor_t rdz = safe_comp (d[2] * scale_factor[one]);
    const scale_factor_t inv_x =
      (1.0f / rdx.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t inv_y =
      (1.0f / rdy.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t inv_z =
      (1.0f / rdz.numerical_value_in (one)) * scale_factor[one];

    const scale_factor_t tx0 =
      ((0.0f - o[0]) * inv_x.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t ty0 =
      ((0.0f - o[1]) * inv_y.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t tz0 =
      ((0.0f - o[2]) * inv_z.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t tx1 =
      ((float (nx) - o[0]) * inv_x.numerical_value_in (one)) *
      scale_factor[one];
    const scale_factor_t ty1 =
      ((float (ny) - o[1]) * inv_y.numerical_value_in (one)) *
      scale_factor[one];
    const scale_factor_t tz1 =
      ((float (nz) - o[2]) * inv_z.numerical_value_in (one)) *
      scale_factor[one];

    const scale_factor_t t_enter = std::max ({ zero_sf,
                                               std::min (tx0, tx1),
                                               std::min (ty0, ty1),
                                               std::min (tz0, tz1) });
    const scale_factor_t t_exit = std::min (
      { std::max (tx0, tx1), std::max (ty0, ty1), std::max (tz0, tz1) });
    if (t_exit <= t_enter)
      return result;

    const scale_factor_t step_in = t_enter + 1e-4f * scale_factor[one];
    const position_t p0 =
      position (Vec3 (std::clamp (o[0] + rdx.numerical_value_in (one) *
                                           step_in.numerical_value_in (one),
                                  1e-4f,
                                  float (nx) - 1e-4f),
                      std::clamp (o[1] + rdy.numerical_value_in (one) *
                                           step_in.numerical_value_in (one),
                                  1e-4f,
                                  float (ny) - 1e-4f),
                      std::clamp (o[2] + rdz.numerical_value_in (one) *
                                           step_in.numerical_value_in (one),
                                  1e-4f,
                                  float (nz) - 1e-4f)));
    const Vec3 p0v = position_value (p0);

    int ix = int (std::floor (p0v[0]));
    int iy = int (std::floor (p0v[1]));
    int iz = int (std::floor (p0v[2]));
    const int sx = rdx >= zero_sf ? 1 : -1;
    const int sy = rdy >= zero_sf ? 1 : -1;
    const int sz = rdz >= zero_sf ? 1 : -1;
    scale_factor_t t_max_x =
      (((rdx >= zero_sf ? float (ix + 1) : float (ix)) - p0v[0]) *
       inv_x.numerical_value_in (one)) *
      scale_factor[one];
    scale_factor_t t_max_y =
      (((rdy >= zero_sf ? float (iy + 1) : float (iy)) - p0v[1]) *
       inv_y.numerical_value_in (one)) *
      scale_factor[one];
    scale_factor_t t_max_z =
      (((rdz >= zero_sf ? float (iz + 1) : float (iz)) - p0v[2]) *
       inv_z.numerical_value_in (one)) *
      scale_factor[one];
    const scale_factor_t t_dx =
      std::abs (inv_x.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t t_dy =
      std::abs (inv_y.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t t_dz =
      std::abs (inv_z.numerical_value_in (one)) * scale_factor[one];

    scale_factor_t t_cur = zero_sf;
    proportion_t trans = whole_prop;
    const proportion_t clamped_thresh = clamp_prop (
      threshold, 1e-4f * proportion[one], 0.9999f * proportion[one]);
    const int max_steps = nx + ny + nz;

    for (int iter = 0; iter < max_steps; ++iter) {
      if (ix < 0 || ix >= nx || iy < 0 || iy >= ny || iz < 0 || iz >= nz)
        break;
      const scale_factor_t t_next = std::min ({ t_max_x, t_max_y, t_max_z });
      const scale_factor_t dt = std::max (t_next - t_cur, zero_sf);
      const std::uint32_t mb = (std::uint32_t (ix) >> 2u) +
                               (std::uint32_t (iz) >> 2u) * bx_n +
                               (std::uint32_t (iy) >> 2u) * (bx_n * bz_n);
      if (((macro_mask >> mb) & 1u) != 0u) {
        const std::uint32_t bi = lib.brick_map[map_first + mb];
        const TreeVoxelBrickHeader& bh = lib.headers[bi];
        const std::uint32_t occ_lo =
          std::bit_cast<std::uint32_t> (bh.size_occ[2]);
        const std::uint32_t occ_hi =
          std::bit_cast<std::uint32_t> (bh.size_occ[3]);
        const std::uint32_t bit = (std::uint32_t (ix) & 3u) +
                                  4u * (std::uint32_t (iz) & 3u) +
                                  16u * (std::uint32_t (iy) & 3u);
        const bool occupied = bit < 32u
                                ? (((occ_lo >> bit) & 1u) != 0u)
                                : (((occ_hi >> (bit - 32u)) & 1u) != 0u);
        if (occupied) {
          const UnpackedTreeVoxel vox =
            unpack_tree_voxel (lib.cells[std::size_t (bi) * 64u + bit]);
          const proportion_t sigma =
            sggx_projected_area (dir, vox.sggx_axis, vox.sggx_alpha);
          const scale_factor_t tau =
            (vox.density.numerical_value_in (one) *
             tree_voxel_max_tau.numerical_value_in (one) *
             sigma.numerical_value_in (one) * dt.numerical_value_in (one)) *
            scale_factor[one];
          const proportion_t trans_next =
            (trans.numerical_value_in (one) *
             cr::exp (-tau.numerical_value_in (one))) *
            proportion[one];
          if (trans_next <= clamped_thresh) {
            result.hit = true;
            result.bit = bit;
            result.t_hit = t_enter + t_cur + dt * 0.5f;
            result.transmittance = trans_next;
            result.voxel = vox;
            return result;
          }
          trans = trans_next;
        }
      }
      if (t_max_x <= t_max_y && t_max_x <= t_max_z) {
        ix += sx;
        t_max_x += t_dx;
      } else if (t_max_y <= t_max_z) {
        iy += sy;
        t_max_y += t_dy;
      } else {
        iz += sz;
        t_max_z += t_dz;
      }
      t_cur = t_next;
    }
    result.transmittance = trans;
    return result;
  }

  TreeVoxelLibrary build_tree_voxel_bricks (const TreeArchetypeLibrary& lib,
                                            const FoliageAtlas& atlas) {
    TreeVoxelLibrary out {};
    out.variants = lib.variants;
    const std::size_t arch_count =
      std::size_t (forest_species_count) * lib.variants;
    out.slices.resize (arch_count);
    if (lib.variants == 0 || lib.tiers == 0 || lib.vertices.empty () ||
        lib.indices.empty ())
      return out;

    const std::uint32_t hero_tier = lib.tiers - 1u;
    std::vector<VoxelAccum> fine_grid (std::size_t (fine_nx) * fine_ny *
                                       fine_nz);
    std::vector<VoxelAccum> coarse_grid (std::size_t (coarse_nx) * coarse_ny *
                                         coarse_nz);

    for (const ForestSpecies species : voxel_species) {
      const TreeSpeciesProfile profile = tree_species_profile (species);
      const meters_t ref_h = profile.reference_height;
      const meters_t ref_r = profile.reference_crown_radius;
      const meters_t ref_trunk_r =
        ref_h * profile.trunk_radius_ratio.numerical_value_in (one);
      const scale_factor_t trunk_to_crown =
        (meters_value (ref_trunk_r) / std::max (meters_value (ref_r), 0.01f)) *
        scale_factor[one];
      const bool is_conifer =
        species == ForestSpecies::Conifer || species == ForestSpecies::Pine;
      const proportion_t foliage_flake_alpha =
        (is_conifer ? 0.56f : 0.34f) * proportion[one];
      const proportion_t wood_flake_alpha = 0.20f * proportion[one];
      const scale_factor_t fine_gain =
        (species == ForestSpecies::Snag ? 2.6f : (is_conifer ? 1.55f : 1.35f)) *
        scale_factor[one];
      const scale_factor_t coarse_gain =
        (species == ForestSpecies::Snag ? 2.8f : (is_conifer ? 1.45f : 1.28f)) *
        scale_factor[one];

      for (std::uint32_t variant = 0; variant < lib.variants; ++variant) {
        const TreeArchetypeSlice sl =
          lib.slice_for (species, variant, hero_tier);
        const std::size_t arch_idx =
          std::size_t (species) * lib.variants + variant;
        if (sl.index_count < 3u)
          continue;

        auto norm_pos = [&] (const TreeArchetypeVertex& v) -> position_t {
          const bool is_trunk = v.pos_scale[3] < 0.5f;
          const scale_factor_t sx = is_trunk ? trunk_to_crown : unit_sf;
          return position (Vec3 (v.pos_scale[0] * sx.numerical_value_in (one),
                                 v.pos_scale[1],
                                 v.pos_scale[2] * sx.numerical_value_in (one)));
        };

        scale_factor_t min_x =
          std::numeric_limits<float>::max () * scale_factor[one];
        scale_factor_t min_y = min_x;
        scale_factor_t min_z = min_x;
        scale_factor_t max_x = -min_x;
        scale_factor_t max_y = -min_x;
        scale_factor_t max_z = -min_x;

        const std::uint32_t end = sl.first_index + sl.index_count;
        for (std::uint32_t ii = sl.first_index; ii < end; ++ii) {
          const Vec3 p =
            position_value (norm_pos (lib.vertices[lib.indices[ii]]));
          min_x = std::min (min_x, p[0] * scale_factor[one]);
          min_y = std::min (min_y, p[1] * scale_factor[one]);
          min_z = std::min (min_z, p[2] * scale_factor[one]);
          max_x = std::max (max_x, p[0] * scale_factor[one]);
          max_y = std::max (max_y, p[1] * scale_factor[one]);
          max_z = std::max (max_z, p[2] * scale_factor[one]);
        }
        min_y = std::max (min_y, zero_sf);
        constexpr scale_factor_t pad = 0.015f * scale_factor[one];
        const position_t bmin =
          position (Vec3 ((min_x - pad).numerical_value_in (one),
                          min_y.numerical_value_in (one),
                          (min_z - pad).numerical_value_in (one)));
        const position_t bmax =
          position (Vec3 ((max_x + pad).numerical_value_in (one),
                          (max_y + pad).numerical_value_in (one),
                          (max_z + pad).numerical_value_in (one)));
        const Vec3 bmin_v = position_value (bmin);
        const Vec3 bmax_v = position_value (bmax);
        const displacement_t bsize =
          displacement (Vec3 (std::max (bmax_v[0] - bmin_v[0], 0.05f),
                              std::max (bmax_v[1] - bmin_v[1], 0.05f),
                              std::max (bmax_v[2] - bmin_v[2], 0.05f)));
        const Vec3 bsize_v = displacement_value (bsize);

        std::fill (fine_grid.begin (), fine_grid.end (), VoxelAccum {});
        std::fill (coarse_grid.begin (), coarse_grid.end (), VoxelAccum {});

        auto deposit = [&] (const position_t& p_norm,
                            square_meters_t area,
                            const direction_t& n,
                            proportion_t flake_alpha,
                            proportion_t ao,
                            proportion_t seed,
                            proportion_t crown_h,
                            bool is_wood) {
          const Vec3 pv = position_value (p_norm);
          const scale_factor_t fx =
            ((pv[0] - bmin_v[0]) / bsize_v[0] * float (fine_nx)) *
            scale_factor[one];
          const scale_factor_t fy =
            ((pv[1] - bmin_v[1]) / bsize_v[1] * float (fine_ny)) *
            scale_factor[one];
          const scale_factor_t fz =
            ((pv[2] - bmin_v[2]) / bsize_v[2] * float (fine_nz)) *
            scale_factor[one];
          if (fx < zero_sf || fy < zero_sf || fz < zero_sf ||
              fx >= float (fine_nx) * scale_factor[one] ||
              fy >= float (fine_ny) * scale_factor[one] ||
              fz >= float (fine_nz) * scale_factor[one])
            return;
          const auto gx = std::min (
            fine_nx - 1u, std::uint32_t (fx.numerical_value_in (one)));
          const auto gy = std::min (
            fine_ny - 1u, std::uint32_t (fy.numerical_value_in (one)));
          const auto gz = std::min (
            fine_nz - 1u, std::uint32_t (fz.numerical_value_in (one)));
          const std::size_t idx =
            (std::size_t (gy) * fine_nz + gz) * fine_nx + gx;
          fine_grid[idx].add_sample (
            area, n, flake_alpha, ao, seed, crown_h, is_wood);
        };

        for (std::uint32_t ii = sl.first_index; ii + 2u < end; ii += 3u) {
          const TreeArchetypeVertex& v0 = lib.vertices[lib.indices[ii]];
          const TreeArchetypeVertex& v1 = lib.vertices[lib.indices[ii + 1u]];
          const TreeArchetypeVertex& v2 = lib.vertices[lib.indices[ii + 2u]];
          const Vec3 p0 = position_value (norm_pos (v0));
          const Vec3 p1 = position_value (norm_pos (v1));
          const Vec3 p2 = position_value (norm_pos (v2));
          const position_t m0 = position (Vec3 (p0[0] * meters_value (ref_r),
                                                p0[1] * meters_value (ref_h),
                                                p0[2] * meters_value (ref_r)));
          const position_t m1 = position (Vec3 (p1[0] * meters_value (ref_r),
                                                p1[1] * meters_value (ref_h),
                                                p1[2] * meters_value (ref_r)));
          const position_t m2 = position (Vec3 (p2[0] * meters_value (ref_r),
                                                p2[1] * meters_value (ref_h),
                                                p2[2] * meters_value (ref_r)));
          const displacement_t e1 = quantity_cast<isq::displacement> (m1 - m0);
          const displacement_t e2 = quantity_cast<isq::displacement> (m2 - m0);
          const square_meters_t tri_area =
            (0.5f * length (cross (displacement_value (e1),
                                   displacement_value (e2)))) *
            u::m * u::m;
          if (tri_area <= 1e-6f * u::m * u::m)
            continue;

          const bool is_card = v0.uv_meta[3] >= 2.5f;
          const bool is_foliage = v0.uv_meta[3] >= 1.5f;

          const int subdiv =
            std::clamp (int (std::ceil (std::sqrt (
                          tri_area.numerical_value_in (u::m * u::m) / 0.08f))),
                        2,
                        7);
          const square_meters_t sample_area =
            tri_area / float (subdiv * subdiv);

          for (int row = 0; row < subdiv; ++row) {
            for (int col = 0; col < subdiv - row; ++col) {
              const auto eval_bary = [&] (blend_weight_t bw1,
                                          blend_weight_t bw2) {
                const scale_factor_t b1 =
                  bw1.numerical_value_in (one) * scale_factor[one];
                const scale_factor_t b2 =
                  bw2.numerical_value_in (one) * scale_factor[one];
                const scale_factor_t b0 = unit_sf - b1 - b2;
                const position_t p =
                  position (p0 * b0.numerical_value_in (one) +
                            p1 * b1.numerical_value_in (one) +
                            p2 * b2.numerical_value_in (one));
                const direction_t n = normalize_dir (
                  Vec3 (v0.norm_ao[0] * b0.numerical_value_in (one) +
                          v1.norm_ao[0] * b1.numerical_value_in (one) +
                          v2.norm_ao[0] * b2.numerical_value_in (one),
                        v0.norm_ao[1] * b0.numerical_value_in (one) +
                          v1.norm_ao[1] * b1.numerical_value_in (one) +
                          v2.norm_ao[1] * b2.numerical_value_in (one),
                        v0.norm_ao[2] * b0.numerical_value_in (one) +
                          v1.norm_ao[2] * b1.numerical_value_in (one) +
                          v2.norm_ao[2] * b2.numerical_value_in (one)));
                const proportion_t ao =
                  (v0.norm_ao[3] * b0.numerical_value_in (one) +
                   v1.norm_ao[3] * b1.numerical_value_in (one) +
                   v2.norm_ao[3] * b2.numerical_value_in (one)) *
                  proportion[one];
                const proportion_t y_clamped =
                  clamp_prop (position_value (p)[1] * proportion[one]);

                if (is_card) {
                  const proportion_t u =
                    (v0.uv_meta[0] * b0.numerical_value_in (one) +
                     v1.uv_meta[0] * b1.numerical_value_in (one) +
                     v2.uv_meta[0] * b2.numerical_value_in (one)) *
                    proportion[one];
                  const proportion_t v =
                    (v0.uv_meta[1] * b0.numerical_value_in (one) +
                     v1.uv_meta[1] * b1.numerical_value_in (one) +
                     v2.uv_meta[1] * b2.numerical_value_in (one)) *
                    proportion[one];
                  const AtlasSample as = sample_foliage_atlas (atlas, u, v);
                  if (as.alpha < 0.28f * proportion[one])
                    return;
                  const proportion_t seed_v = clamp_prop (
                    ((v0.pos_scale[3] * b0.numerical_value_in (one) +
                      v1.pos_scale[3] * b1.numerical_value_in (one) +
                      v2.pos_scale[3] * b2.numerical_value_in (one)) -
                     1.0f) *
                    proportion[one]);
                  const proportion_t crown_h = clamp_prop (
                    ((y_clamped.numerical_value_in (one) - 0.25f) / 0.71f) *
                    proportion[one]);
                  const bool twig = as.twig > 0.55f * proportion[one];
                  deposit (
                    p,
                    sample_area * (as.alpha.numerical_value_in (one) * 1.45f),
                    n,
                    twig ? wood_flake_alpha : foliage_flake_alpha,
                    ao * (0.38f + 0.62f * as.ao.numerical_value_in (one)),
                    seed_v,
                    crown_h,
                    twig);
                } else {
                  const proportion_t seed_v =
                    is_foliage
                      ? clamp_prop (
                          (v0.uv_meta[0] * b0.numerical_value_in (one) +
                           v1.uv_meta[0] * b1.numerical_value_in (one) +
                           v2.uv_meta[0] * b2.numerical_value_in (one)) *
                          proportion[one])
                      : 0.5f * proportion[one];
                  const proportion_t crown_h =
                    is_foliage
                      ? clamp_prop (
                          (v0.uv_meta[1] * b0.numerical_value_in (one) +
                           v1.uv_meta[1] * b1.numerical_value_in (one) +
                           v2.uv_meta[1] * b2.numerical_value_in (one)) *
                          proportion[one])
                      : y_clamped;
                  const scale_factor_t wood_boost =
                    (is_foliage ? 1.0f : 2.2f) * scale_factor[one];
                  deposit (p,
                           sample_area * wood_boost.numerical_value_in (one),
                           n,
                           is_foliage ? foliage_flake_alpha : wood_flake_alpha,
                           ao,
                           seed_v,
                           crown_h,
                           !is_foliage);
                }
              };

              const scale_factor_t inv_s =
                (1.0f / float (subdiv)) * scale_factor[one];
              eval_bary (
                ((float (col) + 1.0f / 3.0f) * inv_s.numerical_value_in (one)) *
                  blend_weight[one],
                ((float (row) + 1.0f / 3.0f) * inv_s.numerical_value_in (one)) *
                  blend_weight[one]);
              if (col + row + 1 < subdiv)
                eval_bary (((float (col) + 2.0f / 3.0f) *
                            inv_s.numerical_value_in (one)) *
                             blend_weight[one],
                           ((float (row) + 2.0f / 3.0f) *
                            inv_s.numerical_value_in (one)) *
                             blend_weight[one]);
            }
          }
        }

        // Exact 2x2x2 renormalization from 8x16x8 fine grid to 4x8x4 coarse.
        for (std::uint32_t cy = 0; cy < coarse_ny; ++cy) {
          for (std::uint32_t cz = 0; cz < coarse_nz; ++cz) {
            for (std::uint32_t cx = 0; cx < coarse_nx; ++cx) {
              VoxelAccum& dst =
                coarse_grid[(std::size_t (cy) * coarse_nz + cz) * coarse_nx +
                            cx];
              for (std::uint32_t dy = 0; dy < 2u; ++dy) {
                for (std::uint32_t dz = 0; dz < 2u; ++dz) {
                  for (std::uint32_t dx = 0; dx < 2u; ++dx) {
                    const std::size_t src =
                      (std::size_t (cy * 2u + dy) * fine_nz + (cz * 2u + dz)) *
                        fine_nx +
                      (cx * 2u + dx);
                    dst.merge_from (fine_grid[src]);
                  }
                }
              }
            }
          }
        }

        TreeVoxelArchetypeSlice slice {};
        emit_bricks_from_grid (coarse_grid,
                               coarse_nx,
                               coarse_ny,
                               coarse_nz,
                               bmin,
                               bsize,
                               ref_r,
                               ref_h,
                               coarse_gain,
                               out,
                               slice.coarse_first,
                               slice.coarse_count,
                               slice.coarse_tree_index);
        emit_bricks_from_grid (fine_grid,
                               fine_nx,
                               fine_ny,
                               fine_nz,
                               bmin,
                               bsize,
                               ref_r,
                               ref_h,
                               fine_gain,
                               out,
                               slice.fine_first,
                               slice.fine_count,
                               slice.fine_tree_index);
        out.slices[arch_idx] = slice;
      }
    }
    return out;
  }
}
