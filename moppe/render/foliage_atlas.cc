#include <moppe/render/foliage_atlas.hh>

#include <moppe/correct_math.hh>
#include <moppe/gfx/math.hh>
#include <moppe/parallel.hh>
#include <moppe/render/apple.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace moppe::render {
  namespace {
    inline constexpr auto atlas_grid = foliage_grid;
    inline constexpr auto tile_side = foliage_tile;
    inline constexpr proportion_t zero_p = 0.0f * proportion[one];
    inline constexpr proportion_t half_p = 0.5f * proportion[one];
    inline constexpr proportion_t one_p = 1.0f * proportion[one];
    inline constexpr scale_factor_t unit_s = 1.0f * scale_factor[one];
    inline constexpr radians_t half_turn = PI * u::rad;

    proportion_t clamp_p (float v) noexcept {
      return std::clamp (v, 0.0f, 1.0f) * proportion[one];
    }

    proportion_t as_p (float v) noexcept {
      return v * proportion[one];
    }

    scale_factor_t as_s (float v) noexcept {
      return v * scale_factor[one];
    }

    float pval (proportion_t p) noexcept {
      return p.numerical_value_in (one);
    }

    float sval (scale_factor_t s) noexcept {
      return s.numerical_value_in (one);
    }

    proportion_t
    mix_p (proportion_t a, proportion_t b, blend_weight_t w) noexcept {
      const float t = w.numerical_value_in (one);
      return (pval (a) + (pval (b) - pval (a)) * t) * proportion[one];
    }

    proportion_t
    smooth_p (proportion_t lo, proportion_t hi, proportion_t x) noexcept {
      const float span = std::max (pval (hi) - pval (lo), 1e-6f);
      const float t = std::clamp ((pval (x) - pval (lo)) / span, 0.0f, 1.0f);
      return (t * t * (3.0f - 2.0f * t)) * proportion[one];
    }

    std::uint8_t pack_u8 (proportion_t p) noexcept {
      return std::uint8_t (
        std::lround (255.0f * std::clamp (pval (p), 0.0f, 1.0f)));
    }

    struct AtlasPoint {
      proportion_t u;
      proportion_t v;
    };

    struct AtlasRng {
      std::uint32_t m_state;

      explicit AtlasRng (std::uint32_t seed)
          : m_state (seed ? seed : 0x9e3779b9u) {}

      std::uint32_t next_u32 () noexcept {
        std::uint32_t z = (m_state += 0x9e3779b9u);
        z = (z ^ (z >> 16)) * 0x85ebca6bu;
        z = (z ^ (z >> 13)) * 0xc2b2ae35u;
        return z ^ (z >> 16);
      }

      proportion_t next_share () noexcept {
        return (float (next_u32 () & 0x00ffffffu) / 16777216.0f) *
               proportion[one];
      }

      scale_factor_t range_s (scale_factor_t lo, scale_factor_t hi) noexcept {
        return lo + (hi - lo) * pval (next_share ());
      }

      proportion_t range_p (proportion_t lo, proportion_t hi) noexcept {
        return lo + (hi - lo) * pval (next_share ());
      }

      radians_t range_rad (radians_t lo, radians_t hi) noexcept {
        return lo + (hi - lo) * pval (next_share ());
      }
    };

    struct Texel {
      proportion_t shade = 0.80f * proportion[one];
      proportion_t hue = half_p;
      proportion_t twig = zero_p;
      proportion_t alpha = zero_p;
      proportion_t nx = half_p;
      proportion_t ny = half_p;
      proportion_t ao = 0.85f * proportion[one];
      proportion_t trans = 0.70f * proportion[one];
    };

    struct TileCanvas {
      std::vector<Texel> px;

      std::uint32_t side;

      explicit TileCanvas (std::uint32_t side)
          : px (std::size_t (side) * side), side (side) {}

      void blend_at (int x,
                     int y,
                     proportion_t cov,
                     proportion_t shade,
                     proportion_t hue,
                     proportion_t twig,
                     scale_factor_t tnx,
                     scale_factor_t tny,
                     proportion_t ao,
                     proportion_t trans) noexcept {
        if (x < 3 || x >= int (this->side) - 3 || y < 3 ||
            y >= int (this->side) - 3)
          return;
        if (cov <= 1e-4f * proportion[one])
          return;
        Texel& dst = px[std::size_t (y) * this->side + std::size_t (x)];
        const proportion_t old_a = dst.alpha;
        const proportion_t new_a =
          clamp_p (pval (cov) + pval (old_a) * (1.0f - pval (cov)));
        if (new_a <= 1e-5f * proportion[one])
          return;
        // Subtle contact darkening where a new leaf overlaps an older one.
        const scale_factor_t contact =
          as_s (1.0f - 0.14f * pval (cov) * pval (old_a));
        const blend_weight_t w_new =
          (pval (cov) / pval (new_a)) * blend_weight[one];
        const proportion_t old_sh = clamp_p (pval (dst.shade) * sval (contact));
        const proportion_t old_ao = clamp_p (pval (dst.ao) * sval (contact));
        dst.shade = mix_p (old_sh, shade, w_new);
        dst.hue = mix_p (dst.hue, hue, w_new);
        dst.twig = mix_p (dst.twig, twig, w_new);
        dst.nx = mix_p (dst.nx, clamp_p (0.5f + 0.5f * sval (tnx)), w_new);
        dst.ny = mix_p (dst.ny, clamp_p (0.5f + 0.5f * sval (tny)), w_new);
        dst.ao = mix_p (old_ao, ao, w_new);
        dst.trans = mix_p (dst.trans, trans, w_new);
        dst.alpha = new_a;
      }

      // Draw a tapered woody twig segment from a to b in normalized tile
      // coords.
      void draw_twig (AtlasPoint a,
                      AtlasPoint b,
                      proportion_t r0,
                      proportion_t r1,
                      proportion_t ao0,
                      proportion_t ao1) noexcept {
        const scale_factor_t dx = as_s (pval (b.u) - pval (a.u));
        const scale_factor_t dy = as_s (pval (b.v) - pval (a.v));
        const scale_factor_t len2 = as_s (
          std::max (sval (dx) * sval (dx) + sval (dy) * sval (dy), 1e-7f));
        const scale_factor_t inv_len = as_s (1.0f / std::sqrt (sval (len2)));
        const scale_factor_t perp_x = as_s (-sval (dy) * sval (inv_len));
        const scale_factor_t perp_y = as_s (sval (dx) * sval (inv_len));
        const proportion_t max_r = std::max (r0, r1) + 0.008f * proportion[one];
        const int min_x = std::max (
          3,
          int (std::floor ((pval (std::min (a.u, b.u)) - pval (max_r)) *
                           float (this->side))));
        const int max_x = std::min (
          int (this->side) - 4,
          int (std::ceil ((pval (std::max (a.u, b.u)) + pval (max_r)) *
                          float (this->side))));
        const int min_y = std::max (
          3,
          int (std::floor ((pval (std::min (a.v, b.v)) - pval (max_r)) *
                           float (this->side))));
        const int max_y = std::min (
          int (this->side) - 4,
          int (std::ceil ((pval (std::max (a.v, b.v)) + pval (max_r)) *
                          float (this->side))));
        const proportion_t aa = as_p (1.35f / float (this->side));
        for (int py = min_y; py <= max_y; ++py) {
          const proportion_t v =
            as_p ((float (py) + 0.5f) / float (this->side));
          for (int pxi = min_x; pxi <= max_x; ++pxi) {
            const proportion_t u =
              as_p ((float (pxi) + 0.5f) / float (this->side));
            const proportion_t t =
              clamp_p (((pval (u) - pval (a.u)) * sval (dx) +
                        (pval (v) - pval (a.v)) * sval (dy)) /
                       sval (len2));
            const proportion_t rx =
              as_p (pval (u) - (pval (a.u) + sval (dx) * pval (t)));
            const proportion_t ry =
              as_p (pval (v) - (pval (a.v) + sval (dy) * pval (t)));
            const proportion_t dist = as_p (std::hypot (pval (rx), pval (ry)));
            const blend_weight_t wt = pval (t) * blend_weight[one];
            const proportion_t rad = mix_p (r0, r1, wt);
            const proportion_t cov =
              one_p - smooth_p (rad - aa, rad + aa, dist);
            if (cov <= 1e-4f * proportion[one])
              continue;
            const scale_factor_t side = as_s (std::clamp (
              (pval (rx) * sval (perp_x) + pval (ry) * sval (perp_y)) /
                std::max (pval (rad), 1e-4f),
              -1.0f,
              1.0f));
            const proportion_t cyl = as_p (
              std::sqrt (std::max (0.0f, 1.0f - sval (side) * sval (side))));
            const proportion_t ao = mix_p (ao0, ao1, wt);
            blend_at (pxi,
                      py,
                      cov,
                      clamp_p (0.48f + 0.34f * pval (cyl)),
                      half_p,
                      one_p,
                      as_s (sval (perp_x) * sval (side) * 0.72f),
                      as_s (sval (perp_y) * sval (side) * 0.72f),
                      clamp_p (pval (ao) * (0.72f + 0.28f * pval (cyl))),
                      zero_p);
          }
        }
      }

      void draw_leaf (AtlasPoint origin,
                      radians_t angle,
                      proportion_t len,
                      proportion_t width,
                      proportion_t hue_shift,
                      proportion_t ao,
                      scale_factor_t tilt_x,
                      scale_factor_t tilt_y,
                      ForestSpecies species) noexcept {
        const bool rounded = species == ForestSpecies::FellBirch ||
                             species == ForestSpecies::Apple;
        const scale_factor_t ca = as_s (cos (angle));
        const scale_factor_t sa = as_s (sin (angle));
        const proportion_t pad = std::max (len, width) * 1.18f;
        const int min_x =
          std::max (3,
                    int (std::floor ((pval (origin.u) - pval (pad)) *
                                     float (this->side))));
        const int max_x =
          std::min (int (this->side) - 4,
                    int (std::ceil ((pval (origin.u) + pval (pad)) *
                                    float (this->side))));
        const int min_y =
          std::max (3,
                    int (std::floor ((pval (origin.v) - pval (pad)) *
                                     float (this->side))));
        const int max_y =
          std::min (int (this->side) - 4,
                    int (std::ceil ((pval (origin.v) + pval (pad)) *
                                    float (this->side))));
        const proportion_t aa = as_p (1.45f / float (this->side));
        for (int py = min_y; py <= max_y; ++py) {
          const proportion_t v =
            as_p ((float (py) + 0.5f) / float (this->side));
          for (int pxi = min_x; pxi <= max_x; ++pxi) {
            const proportion_t u =
              as_p ((float (pxi) + 0.5f) / float (this->side));
            const scale_factor_t du = as_s (pval (u) - pval (origin.u));
            const scale_factor_t dv = as_s (pval (v) - pval (origin.v));
            const proportion_t al =
              as_p (sval (du) * sval (ca) + sval (dv) * sval (sa));
            const proportion_t ac =
              as_p (-sval (du) * sval (sa) + sval (dv) * sval (ca));
            if (pval (al) < -pval (len) * 0.14f ||
                pval (al) > pval (len) * 1.05f ||
                std::abs (pval (ac)) > pval (width) * 0.72f)
              continue;
            const scale_factor_t t_raw =
              as_s (pval (al) / std::max (pval (len), 1e-4f));
            if (sval (t_raw) < -0.08f || sval (t_raw) > 1.02f)
              continue;
            const proportion_t tc = clamp_p (sval (t_raw));
            const scale_factor_t env = as_s (
              rounded
                ? cr::pow (std::max (0.0f, sin (pval (tc) * half_turn)),
                           0.68f) *
                    (1.06f - 0.24f * pval (tc))
                : cr::pow (std::max (0.0f, pval (tc)), 0.52f) *
                    cr::pow (std::max (0.0f, 1.0f - pval (tc)), 0.88f) * 2.52f);
            const scale_factor_t teeth = as_s (
              1.0f +
              0.075f * sin ((pval (tc) * 24.0f) * u::rad) *
                pval (smooth_p (as_p (0.14f), as_p (0.30f), tc)) *
                (1.0f - pval (smooth_p (as_p (0.78f), as_p (0.98f), tc))));
            proportion_t half_w =
              as_p (0.5f * pval (width) * sval (env) * sval (teeth));
            if (species == ForestSpecies::Oak) {
              // Broadest beyond the middle. Stagger the rounded lobes on
              // opposite sides of the midrib, leaving a blunt terminal lobe.
              const auto phase =
                (pval (tc) * 5.0f + (ac < zero_p ? 0.12f : -0.04f)) *
                (2.0f * half_turn);
              const auto blade = as_s (
                cr::pow (std::max (0.0f, sin (pval (tc) * half_turn)), 0.39f) *
                (0.70f + 0.58f * pval (tc)));
              half_w =
                width * (0.5f * sval (blade) * (0.81f - 0.19f * cos (phase)));
            }
            const proportion_t sdf =
              as_p (std::max (std::abs (pval (ac)) - pval (half_w),
                              std::max (-pval (al), pval (al) - pval (len))));
            const proportion_t cov =
              one_p - smooth_p (as_p (-pval (aa)), aa, sdf);
            if (cov <= 1e-4f * proportion[one])
              continue;

            const scale_factor_t cross_frac =
              as_s (pval (ac) / std::max (pval (half_w), 1e-4f));
            const proportion_t midrib =
              one_p - smooth_p (zero_p,
                                as_p (0.13f),
                                as_p (std::abs (sval (cross_frac))));
            const scale_factor_t vp =
              as_s (pval (tc) * 5.6f - std::abs (sval (cross_frac)) * 1.5f);
            const proportion_t vf = as_p (sval (vp) - std::floor (sval (vp)));
            const proportion_t vein_line = clamp_p (
              (1.0f - pval (smooth_p (zero_p,
                                      as_p (0.16f),
                                      as_p (std::abs (pval (vf) - 0.5f))))) *
              pval (smooth_p (as_p (0.10f), as_p (0.25f), tc)) *
              (1.0f - pval (smooth_p (as_p (0.80f), as_p (0.96f), tc))));
            const proportion_t blade_shade = clamp_p (
              (0.50f + 0.42f * pval (tc) +
               0.14f * (1.0f - std::abs (sval (cross_frac)))) *
              (1.0f - 0.22f * pval (midrib) - 0.11f * pval (vein_line)));
            const scale_factor_t fold =
              as_s (sval (cross_frac) >= 0.0f ? 0.47f : -0.47f);
            const scale_factor_t lnx = as_s (std::clamp (
              sval (tilt_x) + (-sval (sa) * sval (fold) +
                               sval (ca) * (pval (tc) - 0.45f) * 0.28f),
              -0.96f,
              0.96f));
            const scale_factor_t lny = as_s (std::clamp (
              sval (tilt_y) + (sval (ca) * sval (fold) +
                               sval (sa) * (pval (tc) - 0.45f) * 0.28f),
              -0.96f,
              0.96f));
            const proportion_t leaf_ao = clamp_p (std::clamp (
              pval (ao) * (0.80f + 0.20f * pval (tc)), 0.36f, 1.0f));
            const proportion_t trans = clamp_p (std::clamp (
              0.96f - 0.28f * pval (midrib) - 0.10f * pval (vein_line),
              0.45f,
              1.0f));
            blend_at (pxi,
                      py,
                      cov,
                      blade_shade,
                      hue_shift,
                      zero_p,
                      lnx,
                      lny,
                      leaf_ao,
                      trans);
          }
        }
      }

      // Draw a crisp slender conifer needle (spruce or pine).
      void draw_needle (AtlasPoint origin,
                        radians_t angle,
                        proportion_t len,
                        proportion_t half_w,
                        proportion_t shade_base,
                        proportion_t hue_shift,
                        proportion_t ao,
                        proportion_t trans) noexcept {
        const scale_factor_t ca = as_s (cos (angle));
        const scale_factor_t sa = as_s (sin (angle));
        const proportion_t x1 = as_p (pval (origin.u) + sval (ca) * pval (len));
        const proportion_t y1 = as_p (pval (origin.v) + sval (sa) * pval (len));
        const proportion_t pad = half_w + 0.008f * proportion[one];
        const int min_x = std::max (
          3,
          int (std::floor ((pval (std::min (origin.u, x1)) - pval (pad)) *
                           float (this->side))));
        const int max_x = std::min (
          int (this->side) - 4,
          int (std::ceil ((pval (std::max (origin.u, x1)) + pval (pad)) *
                          float (this->side))));
        const int min_y = std::max (
          3,
          int (std::floor ((pval (std::min (origin.v, y1)) - pval (pad)) *
                           float (this->side))));
        const int max_y = std::min (
          int (this->side) - 4,
          int (std::ceil ((pval (std::max (origin.v, y1)) + pval (pad)) *
                          float (this->side))));
        const proportion_t aa = as_p (1.25f / float (this->side));
        for (int py = min_y; py <= max_y; ++py) {
          const proportion_t v =
            as_p ((float (py) + 0.5f) / float (this->side));
          for (int pxi = min_x; pxi <= max_x; ++pxi) {
            const proportion_t u =
              as_p ((float (pxi) + 0.5f) / float (this->side));
            const scale_factor_t du = as_s (pval (u) - pval (origin.u));
            const scale_factor_t dv = as_s (pval (v) - pval (origin.v));
            const proportion_t al =
              as_p (sval (du) * sval (ca) + sval (dv) * sval (sa));
            if (pval (al) < -pval (aa) || pval (al) > pval (len) + pval (aa))
              continue;
            const proportion_t ac =
              as_p (-sval (du) * sval (sa) + sval (dv) * sval (ca));
            const proportion_t t =
              clamp_p (pval (al) / std::max (pval (len), 1e-4f));
            const proportion_t r =
              as_p (pval (half_w) * (1.0f - 0.72f * pval (t) * pval (t)));
            const proportion_t cov = clamp_p (
              (1.0f -
               pval (smooth_p (r - aa, r + aa, as_p (std::abs (pval (ac)))))) *
              (1.0f - pval (smooth_p (len - aa, len + aa, al))) *
              pval (smooth_p (as_p (-pval (aa)), aa, al)));
            if (cov <= 1e-4f * proportion[one])
              continue;
            const scale_factor_t side = as_s (
              std::clamp (pval (ac) / std::max (pval (r), 1e-4f), -1.0f, 1.0f));
            const scale_factor_t ridge =
              as_s (1.0f - 0.35f * std::abs (sval (side)));
            const scale_factor_t tip_lit = as_s (0.76f + 0.28f * pval (t));
            const scale_factor_t lnx = as_s (
              std::clamp (-sval (sa) * sval (side) * 0.55f + sval (ca) * 0.25f,
                          -0.9f,
                          0.9f));
            const scale_factor_t lny = as_s (
              std::clamp (sval (ca) * sval (side) * 0.55f + sval (sa) * 0.25f,
                          -0.9f,
                          0.9f));
            blend_at (
              pxi,
              py,
              cov,
              clamp_p (pval (shade_base) * sval (tip_lit) * sval (ridge)),
              clamp_p (pval (hue_shift) + 0.14f * pval (t)),
              zero_p,
              lnx,
              lny,
              clamp_p (pval (ao) * (0.78f + 0.22f * pval (t))),
              clamp_p (pval (trans) * (0.75f + 0.25f * pval (t))));
          }
        }
      }

      void dilate_transparent (int passes) {
        std::vector<Texel> next = px;
        for (int pass = 0; pass < passes; ++pass) {
          next = px;
          for (int y = 1; y < int (this->side) - 1; ++y) {
            for (int x = 1; x < int (this->side) - 1; ++x) {
              const std::size_t idx =
                std::size_t (y) * this->side + std::size_t (x);
              if (px[idx].alpha > 0.04f * proportion[one])
                continue;
              scale_factor_t w_sum = as_s (0.0f);
              scale_factor_t sh = as_s (0.0f), hu = as_s (0.0f),
                             tw = as_s (0.0f), nx = as_s (0.0f),
                             ny = as_s (0.0f), ao = as_s (0.0f),
                             tr = as_s (0.0f);
              for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                  if (dx == 0 && dy == 0)
                    continue;
                  const Texel& nb = px[std::size_t (y + dy) * this->side +
                                       std::size_t (x + dx)];
                  if (nb.alpha > 0.04f * proportion[one]) {
                    const float a = pval (nb.alpha);
                    w_sum = as_s (sval (w_sum) + a);
                    sh = as_s (sval (sh) + pval (nb.shade) * a);
                    hu = as_s (sval (hu) + pval (nb.hue) * a);
                    tw = as_s (sval (tw) + pval (nb.twig) * a);
                    nx = as_s (sval (nx) + pval (nb.nx) * a);
                    ny = as_s (sval (ny) + pval (nb.ny) * a);
                    ao = as_s (sval (ao) + pval (nb.ao) * a);
                    tr = as_s (sval (tr) + pval (nb.trans) * a);
                  }
                }
              }
              if (sval (w_sum) > 1e-4f) {
                const scale_factor_t inv = as_s (1.0f / sval (w_sum));
                Texel& dst = next[idx];
                dst.shade = clamp_p (sval (sh) * sval (inv));
                dst.hue = clamp_p (sval (hu) * sval (inv));
                dst.twig = clamp_p (sval (tw) * sval (inv));
                dst.nx = clamp_p (sval (nx) * sval (inv));
                dst.ny = clamp_p (sval (ny) * sval (inv));
                dst.ao = clamp_p (sval (ao) * sval (inv));
                dst.trans = clamp_p (sval (tr) * sval (inv));
                dst.alpha = 0.05f * proportion[one];
              }
            }
          }
          px.swap (next);
        }
        for (Texel& t : px)
          if (t.alpha <= 0.051f * proportion[one])
            t.alpha = zero_p;
      }
    };

    void paint_broadleaf_tile (TileCanvas& c,
                               std::uint32_t variant,
                               ForestSpecies species) {
      const bool fell = species == ForestSpecies::FellBirch;
      const bool oak = species == ForestSpecies::Oak;
      AtlasRng rng ((fell ? 0x7401u : 0x7101u) + variant * 6971u);
      const scale_factor_t bend =
        as_s ((pval (rng.next_share ()) - 0.5f) * 0.16f);
      const proportion_t base_x =
        as_p (0.50f + (pval (rng.next_share ()) - 0.5f) * 0.06f);
      auto main_pt = [&] (proportion_t t) -> AtlasPoint {
        const float tf = pval (t);
        return {
          as_p (pval (base_x) + sval (bend) * sin (tf * half_turn) +
                0.05f * sval (bend) * tf * tf),
          as_p (0.05f + (fell ? 0.80f : 0.85f) * tf),
        };
      };

      constexpr int segs = 6;
      for (int i = 0; i < segs; ++i) {
        const proportion_t t0 = as_p (float (i) / float (segs));
        const proportion_t t1 = as_p (float (i + 1) / float (segs));
        c.draw_twig (main_pt (t0),
                     main_pt (t1),
                     clamp_p (0.0085f * (1.0f - 0.62f * pval (t0))),
                     clamp_p (0.0085f * (1.0f - 0.62f * pval (t1))),
                     clamp_p (0.58f + 0.30f * pval (t0)),
                     clamp_p (0.58f + 0.30f * pval (t1)));
      }

      struct LeafSite {
        AtlasPoint pos;
        radians_t ang;
        proportion_t len;
        proportion_t wid;
        proportion_t ao;
      };
      std::vector<LeafSite> leaves;
      leaves.reserve (180);

      const int branches = fell ? 9 : 8;
      for (int b = 0; b < branches; ++b) {
        const proportion_t frac = as_p (
          0.08f + (oak ? 0.68f : 0.75f) * (float (b) / float (branches - 1)));
        const scale_factor_t side = as_s ((b & 1) == 0 ? 1.0f : -1.0f);
        const AtlasPoint root = main_pt (frac);
        const proportion_t reach =
          as_p ((fell ? 0.275f : 0.326f) *
                (0.68f + 0.44f * sin (pval (frac) * half_turn)) *
                sval (rng.range_s (as_s (0.85f), as_s (1.15f))));
        const radians_t b_ang =
          (0.5f * PI -
           sval (side) * (0.68f + 0.39f * pval (rng.next_share ()))) *
          u::rad;
        const AtlasPoint mid {
          as_p (pval (root.u) + cos (b_ang) * pval (reach) * 0.55f),
          as_p (pval (root.v) + sin (b_ang) * pval (reach) * 0.55f),
        };
        const radians_t tip_ang = b_ang - (sval (side) * 0.18f) * u::rad;
        const AtlasPoint tip {
          as_p (pval (mid.u) + cos (tip_ang) * pval (reach) * 0.50f),
          as_p (pval (mid.v) + sin (tip_ang) * pval (reach) * 0.50f),
        };
        c.draw_twig (root,
                     mid,
                     clamp_p (0.0052f * (1.0f - 0.35f * pval (frac))),
                     as_p (0.0034f),
                     clamp_p (0.62f + 0.22f * pval (frac)),
                     clamp_p (0.78f + 0.14f * pval (frac)));
        c.draw_twig (mid,
                     tip,
                     as_p (0.0034f),
                     as_p (0.0020f),
                     clamp_p (0.78f + 0.14f * pval (frac)),
                     as_p (0.90f));

        const int count = fell ? 7 : 6;
        for (int k = 0; k < count; ++k) {
          const proportion_t u =
            as_p (0.16f + 0.84f * (float (k) / float (count - 1)));
          const blend_weight_t seg_w =
            (pval (u) < 0.5f ? pval (u) * 2.0f : (pval (u) - 0.5f) * 2.0f) *
            blend_weight[one];
          const AtlasPoint lp = pval (u) < 0.5f
                                  ? AtlasPoint { mix_p (root.u, mid.u, seg_w),
                                                 mix_p (root.v, mid.v, seg_w) }
                                  : AtlasPoint { mix_p (mid.u, tip.u, seg_w),
                                                 mix_p (mid.v, tip.v, seg_w) };
          const scale_factor_t lside = as_s ((k & 1) == 0 ? 1.0f : -1.0f);
          const radians_t lang =
            (pval (u) < 0.5f ? b_ang : tip_ang) +
            (sval (lside) * (0.58f + 0.58f * pval (rng.next_share ())) +
             (pval (rng.next_share ()) - 0.5f) * 0.34f) *
              u::rad;
          // A short spur carries a fan of two or three leaves. The gaps
          // between spurs keep the branch legible after minification.
          const proportion_t spur =
            as_p (0.024f + (oak ? 0.028f : 0.055f) * pval (rng.next_share ()));
          const AtlasPoint bud { as_p (pval (lp.u) + cos (lang) * pval (spur)),
                                 as_p (pval (lp.v) +
                                       sin (lang) * pval (spur)) };
          const proportion_t dist_edge =
            as_p (std::hypot (pval (bud.u) - 0.50f, pval (bud.v) - 0.48f));
          const proportion_t ao = clamp_p (0.43f + 1.06f * pval (dist_edge));
          c.draw_twig (lp, bud, as_p (0.0025f), as_p (0.0014f), ao, ao);
          const bool pair = (k + b) % 4 == 1;
          for (int l = -1; l <= 1; ++l) {
            if (l == 0 && pair)
              continue;
            const radians_t leaf_ang =
              lang + (float (l) * (pair ? 0.61f : 1.05f) +
                      (pval (rng.next_share ()) - 0.5f) * 0.34f) *
                       u::rad;
            const proportion_t len =
              as_p ((oak    ? 0.093f
                     : fell ? 0.055f
                            : 0.064f) *
                    (0.76f + 0.50f * pval (rng.next_share ())) *
                    (l == 0 ? 1.08f : 0.94f));
            leaves.push_back ({ bud,
                                leaf_ang,
                                len,
                                len * (oak    ? 0.59f
                                       : fell ? 0.80f
                                              : 0.67f),
                                ao });
          }
        }
      }

      const int stem_leaves = fell ? 14 : 12;
      for (int k = 0; k < stem_leaves; ++k) {
        const proportion_t t =
          as_p (0.14f + 0.84f * (float (k) / float (stem_leaves - 1)));
        const AtlasPoint pt = main_pt (t);
        const scale_factor_t lside = as_s ((k & 1) == 0 ? 1.0f : -1.0f);
        const radians_t lang =
          (0.5f * PI +
           (k == stem_leaves - 1
              ? (pval (rng.next_share ()) - 0.5f) * 0.35f
              : sval (lside) * (0.46f + 0.58f * pval (rng.next_share ())))) *
          u::rad;
        const proportion_t llen =
          as_p ((oak    ? 0.091f
                 : fell ? 0.057f
                        : 0.066f) *
                (0.76f + 0.44f * pval (rng.next_share ())));
        const proportion_t lwid = llen * (oak ? 0.59f : fell ? 0.80f : 0.67f);
        leaves.push_back (
          { pt, lang, llen, lwid, clamp_p (0.46f + 0.46f * pval (t)) });
      }

      std::stable_sort (
        leaves.begin (),
        leaves.end (),
        [] (const LeafSite& a, const LeafSite& b) { return a.ao < b.ao; });
      for (const LeafSite& lf : leaves) {
        const proportion_t hue = clamp_p (
          0.50f + (pval (rng.next_share ()) - 0.5f) * (fell ? 0.92f : 0.84f));
        const scale_factor_t tx =
          as_s ((pval (rng.next_share ()) - 0.5f) * 0.78f);
        const scale_factor_t ty =
          as_s ((pval (rng.next_share ()) - 0.5f) * 0.78f);
        c.draw_leaf (
          lf.pos, lf.ang, lf.len, lf.wid, hue, lf.ao, tx, ty, species);
      }
    }

    // An apple shoot bears rosettes of oval leaves on short spurs. In
    // spring the high end of the hue channel carries pink buds, pale
    // petals and the yellow centres of the open flowers.
    void paint_apple_tile (TileCanvas& c, std::uint32_t variant) {
      AtlasRng rng (0xa991eu + variant * 8713u);
      const bool bloom = apple_season () == AppleSeason::Spring;
      const auto bend = rng.range_s (as_s (-0.09f), as_s (0.09f));
      auto point = [] (AtlasPoint p, radians_t angle, proportion_t reach) {
        return AtlasPoint { p.u + reach * cos (angle),
                            p.v + reach * sin (angle) };
      };
      auto flower = [&] (AtlasPoint p, radians_t phase, proportion_t r) {
        const int extent = int (pval (r) * tile_side) + 2;
        const int cx = int (pval (p.u) * tile_side);
        const int cy = int (pval (p.v) * tile_side);
        for (int y = -extent; y <= extent; ++y) {
          for (int x = -extent; x <= extent; ++x) {
            const auto a = cr::atan2 (float (y), float (x)) * u::rad;
            const auto d = as_p (cr::hypot (float (x), float (y)) / tile_side);
            const bool bud = r < as_p (0.023f);
            const auto edge =
              bud ? r * 0.79f : r * (0.84f + 0.16f * cos (5 * (a - phase)));
            const auto hue = bud             ? as_p (0.72f)
                             : d < r * 0.23f ? one_p
                                             : as_p (0.91f) - d * 3.6f;
            c.blend_at (cx + x,
                        cy + y,
                        clamp_p (0.5f + pval (edge - d) * tile_side),
                        as_p (0.89f),
                        hue,
                        zero_p,
                        as_s (0.04f * x),
                        as_s (0.04f * y),
                        one_p,
                        as_p (0.76f));
          }
        }
      };
      AtlasPoint prev { half_p, as_p (0.04f) };
      for (int i = 0; i < 10; ++i) {
        const auto v =
          as_p (0.12f + 0.076f * i) + rng.range_p (zero_p, as_p (0.037f));
        const AtlasPoint root {
          half_p + as_p (sval (bend) * sin (pval (v) * half_turn)), v
        };
        c.draw_twig (prev,
                     root,
                     as_p (0.011f) - v * 0.007f,
                     as_p (0.010f) - v * 0.007f,
                     half_p,
                     one_p);
        prev = root;
        const auto angle =
          half_turn * 0.5f +
          (i % 2 ? 1 : -1) * rng.range_rad (0.87f * u::rad, 1.42f * u::rad);
        const auto tip =
          point (root, angle, rng.range_p (as_p (0.19f), as_p (0.34f)));
        c.draw_twig (root, tip, as_p (0.006f), as_p (0.002f), half_p, one_p);
        for (int j = 0; j < 3; ++j) {
          const auto t =
            rng.range_p (as_p (0.21f), as_p (0.34f)) + as_p (0.33f * j);
          const AtlasPoint spur { root.u + (tip.u - root.u) * pval (t),
                                  root.v + (tip.v - root.v) * pval (t) };
          const auto phase = rng.range_rad (0.0f * u::rad, half_turn);
          for (int k = 0; k < 5; ++k) {
            const auto len = rng.range_p (as_p (0.066f), as_p (0.108f)) *
                             (bloom ? 0.74f : 1.0f);
            const auto spread = rng.range_rad (-0.42f * u::rad, 0.42f * u::rad);
            c.draw_leaf (spur,
                         phase + k * 0.4f * half_turn + spread,
                         len,
                         len * 0.64f,
                         rng.range_p (as_p (0.18f), as_p (0.48f)),
                         as_p (0.70f + 0.13f * j),
                         bend,
                         as_s (0.22f),
                         ForestSpecies::Apple);
          }
          if (bloom && j != 0)
            for (int k = 0; k < 3; ++k)
              flower (point (spur, phase + k * 2.1f * u::rad, as_p (0.031f)),
                      phase,
                      rng.range_p (as_p (0.021f), as_p (0.036f)));
        }
      }
    }

    // How a tile of spruce is drawn. A bough three metres long keeps only
    // the outline of its shoots. A side shoot of ninety centimetres shows
    // the needles, and an old hanging one is a narrower comb.
    enum class SpruceTile { bough, shoot, comb };

    struct SpruceSpray {
      proportion_t needle;
      proportion_t half_width;
      proportion_t spacing;
      proportion_t twig;
      int pairs;
      scale_factor_t reach;
      proportion_t finest;
      proportion_t step;
      radians_t splay;
    };

    void paint_spruce_tile (TileCanvas& c,
                            std::uint32_t variant,
                            SpruceTile form = SpruceTile::bough) {
      AtlasRng rng (0x7201u + variant * 5867u + std::uint32_t (form) * 977u);
      const SpruceSpray spray =
        form == SpruceTile::bough
          ? SpruceSpray { as_p (0.017f),
                          as_p (0.0036f),
                          as_p (0.0072f),
                          as_p (0.0042f),
                          13,
                          as_s (0.44f),
                          as_p (0.050f),
                          as_p (0.052f),
                          0.98f * u::rad }
          : (form == SpruceTile::shoot ? SpruceSpray { as_p (0.029f),
                                                       as_p (0.0019f),
                                                       as_p (0.0050f),
                                                       as_p (0.0032f),
                                                       8,
                                                       as_s (0.43f),
                                                       as_p (0.075f),
                                                       as_p (0.080f),
                                                       0.94f * u::rad }
                                       : SpruceSpray { as_p (0.030f),
                                                       as_p (0.0019f),
                                                       as_p (0.0050f),
                                                       as_p (0.0034f),
                                                       7,
                                                       as_s (0.47f),
                                                       as_p (0.090f),
                                                       as_p (0.110f),
                                                       0.62f * u::rad });
      const auto vary = [&] (auto lo, auto hi) {
        return lo + (hi - lo) * pval (rng.next_share ());
      };
      const auto at = [] (AtlasPoint p, radians_t angle, proportion_t reach) {
        return AtlasPoint { p.u + cos (angle) * reach,
                            p.v + sin (angle) * reach };
      };

      // Needles stand off the twig all round. Those behind it are drawn
      // first and darker, and this year's growth at the tip is paler.
      const auto shoot = [&] (AtlasPoint a,
                              radians_t angle,
                              proportion_t length,
                              proportion_t light,
                              proportion_t fresh) {
        c.draw_twig (a,
                     at (a, angle, length),
                     spray.twig,
                     spray.twig * 0.45f,
                     0.50f * light,
                     0.62f * light);
        const int count =
          std::max (3, int ((length / spray.spacing).numerical_value_in (one)));
        // Every twig has a tone of its own, so that they still part from
        // one another once the needles are finer than a pixel.
        const scale_factor_t own = as_s (vary (0.66f, 1.14f));
        for (int pass = 0; pass < 2; ++pass)
          for (int i = 0; i <= count; ++i) {
            const auto t = float (i) / float (count);
            const AtlasPoint root = at (a, angle, length * t);
            for (const auto hand : { -1.0f, 1.0f }) {
              const radians_t lean =
                (pass == 0 ? vary (0.72f, 1.10f) : vary (0.26f, 0.74f)) *
                (1.0f - 0.45f * t * t) * u::rad;
              const auto tone = vary (-0.09f, 0.09f);
              c.draw_needle (
                root,
                angle + hand * lean,
                spray.needle * (vary (0.76f, 1.12f) * (1.06f - 0.34f * t * t)),
                spray.half_width,
                clamp_p (sval (own) * ((pass == 0 ? 0.42f : 0.74f) +
                                       0.26f * t * pval (fresh) + tone)),
                clamp_p (0.24f + 0.62f * t * t * pval (fresh) + 1.4f * tone +
                         0.22f * (sval (own) - 0.9f)),
                clamp_p ((pass == 0 ? 0.62f : 0.80f) * pval (light) +
                         0.16f * t),
                as_p (0.54f));
            }
          }
      };

      // Each order of twigs repeats the shape of the one before.
      const auto grow = [&] (auto&& self,
                             AtlasPoint a,
                             radians_t angle,
                             proportion_t length,
                             int pairs,
                             proportion_t light) -> void {
        for (int i = 0; i < pairs; ++i)
          for (const auto hand : { -1.0f, 1.0f }) {
            const auto t = 0.07f + 0.86f *
                                     (float (i) + (hand > 0.0f ? 0.5f : 0.0f) +
                                      vary (-0.16f, 0.16f)) /
                                     float (pairs);
            const scale_factor_t env = as_s (std::min (1.0f, 0.52f + 2.3f * t) *
                                             cr::pow (1.06f - t, 0.72f));
            const proportion_t reach =
              length * sval (spray.reach) * sval (env) * vary (0.72f, 1.12f);
            if (reach < spray.finest)
              continue;
            const radians_t way =
              angle + hand * (spray.splay * (1.0f - 0.30f * t) +
                              vary (-0.10f, 0.10f) * u::rad);
            const AtlasPoint root = at (a, angle, length * t);
            self (
              self,
              root,
              way,
              reach,
              std::max (2, int ((reach / spray.step).numerical_value_in (one))),
              light * (0.86f + 0.14f * t));
          }
        shoot (
          a, angle, length, light, 0.55f * proportion[one] + 0.45f * light);
      };
      grow (grow,
            { as_p (0.50f), as_p (0.03f) },
            (0.5f * PI + vary (-0.05f, 0.05f)) * u::rad,
            as_p (0.91f),
            spray.pairs,
            as_p (0.96f));
    }

    void paint_pine_tile (TileCanvas& c, std::uint32_t variant) {
      AtlasRng rng (0x7301u + variant * 7541u);
      const AtlasPoint base {
        as_p (0.50f + (pval (rng.next_share ()) - 0.5f) * 0.08f),
        as_p (0.05f),
      };
      const AtlasPoint fork {
        as_p (pval (base.u) + (pval (rng.next_share ()) - 0.5f) * 0.10f),
        as_p (0.26f + pval (rng.next_share ()) * 0.08f),
      };
      c.draw_twig (
        base, fork, as_p (0.0135f), as_p (0.0095f), as_p (0.52f), as_p (0.62f));

      struct Rosette {
        AtlasPoint pos;
        radians_t dir;
        proportion_t radius;
        proportion_t ao;
      };
      std::vector<Rosette> rosettes;
      // Each shoot ends in an open fork. Offset the younger, lateral
      // tuft so that sky shows between sprays even in the middle mips.
      constexpr int forks = 7;
      rosettes.reserve (forks * 3);
      for (int i = 0; i < forks; ++i) {
        const scale_factor_t u =
          as_s ((float (i) + 0.5f) / float (forks) - 0.5f);
        const radians_t ang = (0.5f * PI + sval (u) * 2.15f +
                               (pval (rng.next_share ()) - 0.5f) * 0.24f) *
                              u::rad;
        const proportion_t reach =
          as_p ((0.24f + 0.28f * (1.0f - std::abs (sval (u)))) *
                (0.84f + 0.30f * pval (rng.next_share ())));
        const AtlasPoint mid {
          as_p (pval (fork.u) + cos (ang) * pval (reach) * 0.52f +
                (pval (rng.next_share ()) - 0.5f) * 0.05f),
          as_p (pval (fork.v) + sin (ang) * pval (reach) * 0.52f),
        };
        const AtlasPoint tip {
          as_p (std::clamp (
            pval (fork.u) + cos (ang) * pval (reach), 0.16f, 0.84f)),
          as_p (std::clamp (
            pval (fork.v) + sin (ang) * pval (reach), 0.22f, 0.84f)),
        };
        c.draw_twig (fork,
                     mid,
                     as_p (0.0085f),
                     as_p (0.0058f),
                     as_p (0.60f),
                     as_p (0.72f));
        c.draw_twig (
          mid, tip, as_p (0.0058f), as_p (0.0040f), as_p (0.72f), as_p (0.84f));
        rosettes.push_back (
          { tip,
            ang,
            as_p (0.095f + 0.048f * pval (rng.next_share ())),
            clamp_p (0.66f + 0.24f * (pval (tip.v) - 0.20f)) });
        const radians_t lateral = ang + ((i & 1) ? 0.76f : -0.76f) * u::rad;
        const proportion_t len =
          reach * (0.24f + 0.20f * pval (rng.next_share ()));
        const AtlasPoint bud {
          clamp_p (pval (mid.u) + cos (lateral) * pval (len)),
          clamp_p (pval (mid.v) + sin (lateral) * pval (len))
        };
        c.draw_twig (
          mid, bud, as_p (0.0040f), as_p (0.0026f), as_p (0.62f), as_p (0.82f));
        rosettes.push_back ({ bud,
                              lateral,
                              as_p (0.080f + 0.045f * pval (rng.next_share ())),
                              clamp_p (0.62f + 0.22f * pval (bud.v)) });
        if ((i & 1) == 0) {
          rosettes.push_back (
            { mid,
              ang + ((i == 2 ? 0.55f : -0.55f) * u::rad),
              as_p (0.077f + 0.04f * pval (rng.next_share ())),
              clamp_p (0.56f + 0.18f * (pval (mid.v) - 0.15f)) });
        }
      }

      std::stable_sort (
        rosettes.begin (),
        rosettes.end (),
        [] (const Rosette& a, const Rosette& b) { return a.ao < b.ao; });
      for (const Rosette& r : rosettes) {
        for (int layer = 0; layer < 2; ++layer) {
          const int needles = layer == 0 ? 19 : 16;
          for (int k = 0; k < needles; ++k) {
            const scale_factor_t f =
              as_s ((float (k) + 0.5f) / float (needles) - 0.5f);
            const radians_t nang =
              r.dir +
              (sval (f) * 3.45f + (pval (rng.next_share ()) - 0.5f) * 0.24f) *
                u::rad;
            const proportion_t nl =
              as_p (pval (r.radius) * (layer == 0 ? 0.88f : 1.04f) *
                    (0.61f + 0.58f * pval (rng.next_share ())));
            const proportion_t shade =
              clamp_p ((layer == 0 ? 0.52f : 0.88f) +
                       (pval (rng.next_share ()) - 0.5f) * 0.18f);
            const proportion_t hue =
              clamp_p ((layer == 0 ? 0.30f : 0.68f) +
                       (pval (rng.next_share ()) - 0.5f) * 0.28f);
            c.draw_needle (
              r.pos,
              nang,
              nl,
              as_p (layer == 0 ? 0.0080f : 0.0064f),
              shade,
              hue,
              clamp_p (pval (r.ao) + (layer == 0 ? -0.10f : 0.10f)),
              as_p (0.58f));
          }
        }
      }
    }

    proportion_t tile_coverage (const std::vector<std::uint8_t>& rgba,
                                std::uint32_t side,
                                std::uint32_t tx,
                                std::uint32_t ty,
                                std::uint32_t tside,
                                scale_factor_t scale,
                                proportion_t cutoff) noexcept {
      std::size_t passed = 0;
      const std::size_t total = std::size_t (tside) * tside;
      for (std::uint32_t y = 0; y < tside; ++y) {
        const std::size_t row = std::size_t (ty * tside + y) * side;
        for (std::uint32_t x = 0; x < tside; ++x) {
          const std::size_t idx = (row + tx * tside + x) * 4u;
          const proportion_t a =
            clamp_p (float (rgba[idx + 3]) / 255.0f * sval (scale));
          if (a >= cutoff)
            ++passed;
        }
      }
      return total > 0 ? as_p (float (passed) / float (total)) : zero_p;
    }
  }

  std::uint32_t foliage_atlas_row (ForestSpecies species) noexcept {
    switch (species) {
    case ForestSpecies::Broadleaf:
      return 0u;
    case ForestSpecies::Conifer:
      return 1u;
    case ForestSpecies::Pine:
      return 2u;
    case ForestSpecies::FellBirch:
      return 3u;
    case ForestSpecies::Oak:
      return 4u;
    case ForestSpecies::Apple:
      return 5u;
    case ForestSpecies::Snag:
      return 0u;
    }
    return 0u;
  }

  namespace {
    template <class Paint>
    FoliageAtlas bake_atlas (std::uint32_t atlas_grid,
                             std::uint32_t tile_side,
                             Paint paint) {
      const std::uint32_t atlas_side = atlas_grid * tile_side;
      FoliageAtlas atlas {};
      atlas.size = atlas_side;
      atlas.tile_grid = atlas_grid;

      std::uint32_t mips = 1u;
      for (std::uint32_t s = atlas_side; s > 1u; s >>= 1u)
        ++mips;
      atlas.albedo_mips.resize (mips);
      atlas.normal_mips.resize (mips);

      const std::size_t texels = std::size_t (atlas_side) * atlas_side;
      std::vector<std::uint8_t> alb0 (texels * 4u, 0u);
      std::vector<std::uint8_t> nrm0 (texels * 4u, 128u);

      const std::uint32_t tile_count = atlas_grid * atlas_grid;
      parallel_for (tile_count, 1u, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t tid = begin; tid < end; ++tid) {
          const std::uint32_t ty = std::uint32_t (tid / atlas_grid);
          const std::uint32_t tx = std::uint32_t (tid % atlas_grid);
          TileCanvas canvas (tile_side);
          paint (canvas, tx, ty);
          canvas.dilate_transparent (10);

          for (std::uint32_t y = 0; y < tile_side; ++y) {
            const std::size_t dst_row =
              std::size_t (ty * tile_side + y) * atlas_side;
            const std::size_t src_row = std::size_t (y) * tile_side;
            for (std::uint32_t x = 0; x < tile_side; ++x) {
              const Texel& t = canvas.px[src_row + x];
              const std::size_t dst = (dst_row + tx * tile_side + x) * 4u;
              alb0[dst + 0] = pack_u8 (t.shade);
              alb0[dst + 1] = pack_u8 (t.hue);
              alb0[dst + 2] = pack_u8 (t.twig);
              alb0[dst + 3] = pack_u8 (t.alpha);

              nrm0[dst + 0] = pack_u8 (t.nx);
              nrm0[dst + 1] = pack_u8 (t.ny);
              nrm0[dst + 2] = pack_u8 (t.ao);
              nrm0[dst + 3] = pack_u8 (t.trans);
            }
          }
        }
      });

      constexpr proportion_t alpha_cutoff = 0.42f * proportion[one];
      std::vector<proportion_t> base_cov (tile_count);
      for (std::uint32_t ty = 0; ty < atlas_grid; ++ty)
        for (std::uint32_t tx = 0; tx < atlas_grid; ++tx)
          base_cov[ty * atlas_grid + tx] = tile_coverage (
            alb0, atlas_side, tx, ty, tile_side, unit_s, alpha_cutoff);

      atlas.albedo_mips[0] = std::move (alb0);
      atlas.normal_mips[0] = std::move (nrm0);

      std::uint32_t cur_side = atlas_side;
      for (std::uint32_t lvl = 1u; lvl < mips; ++lvl) {
        const std::uint32_t next_side = std::max (1u, cur_side >> 1u);
        const auto& a_prev = atlas.albedo_mips[lvl - 1u];
        const auto& n_prev = atlas.normal_mips[lvl - 1u];
        std::vector<std::uint8_t> a_next (std::size_t (next_side) * next_side *
                                          4u);
        std::vector<std::uint8_t> n_next (std::size_t (next_side) * next_side *
                                          4u);

        for (std::uint32_t y = 0; y < next_side; ++y) {
          const std::uint32_t y0 = y * 2u;
          const std::uint32_t y1 = std::min (cur_side - 1u, y0 + 1u);
          for (std::uint32_t x = 0; x < next_side; ++x) {
            const std::uint32_t x0 = x * 2u;
            const std::uint32_t x1 = std::min (cur_side - 1u, x0 + 1u);
            const std::array<std::size_t, 4> k {
              (std::size_t (y0) * cur_side + x0) * 4u,
              (std::size_t (y0) * cur_side + x1) * 4u,
              (std::size_t (y1) * cur_side + x0) * 4u,
              (std::size_t (y1) * cur_side + x1) * 4u,
            };
            scale_factor_t a_sum = as_s (0.0f);
            scale_factor_t w_sum = as_s (0.0f);
            std::array<scale_factor_t, 3> a_acc { as_s (0.0f),
                                                  as_s (0.0f),
                                                  as_s (0.0f) };
            std::array<scale_factor_t, 4> n_acc {
              as_s (0.0f), as_s (0.0f), as_s (0.0f), as_s (0.0f)
            };
            for (const std::size_t idx : k) {
              const proportion_t a = as_p (float (a_prev[idx + 3]) / 255.0f);
              a_sum = as_s (sval (a_sum) + pval (a));
              const scale_factor_t w =
                as_s (pval (a) > 0.01f ? pval (a) : 0.0f);
              w_sum = as_s (sval (w_sum) + sval (w));
              for (std::size_t c = 0; c < 3u; ++c)
                a_acc[c] =
                  as_s (sval (a_acc[c]) + float (a_prev[idx + c]) * sval (w));
              for (std::size_t c = 0; c < 4u; ++c)
                n_acc[c] =
                  as_s (sval (n_acc[c]) + float (n_prev[idx + c]) * sval (w));
            }
            const std::size_t dst = (std::size_t (y) * next_side + x) * 4u;
            if (sval (w_sum) > 1e-4f) {
              const scale_factor_t inv = as_s (1.0f / sval (w_sum));
              for (std::size_t c = 0; c < 3u; ++c)
                a_next[dst + c] =
                  std::uint8_t (std::lround (sval (a_acc[c]) * sval (inv)));
              for (std::size_t c = 0; c < 4u; ++c)
                n_next[dst + c] =
                  std::uint8_t (std::lround (sval (n_acc[c]) * sval (inv)));
            } else {
              for (std::size_t c = 0; c < 3u; ++c)
                a_next[dst + c] = std::uint8_t (
                  (unsigned (a_prev[k[0] + c]) + unsigned (a_prev[k[1] + c]) +
                   unsigned (a_prev[k[2] + c]) + unsigned (a_prev[k[3] + c]) +
                   2u) >>
                  2u);
              for (std::size_t c = 0; c < 4u; ++c)
                n_next[dst + c] = std::uint8_t (
                  (unsigned (n_prev[k[0] + c]) + unsigned (n_prev[k[1] + c]) +
                   unsigned (n_prev[k[2] + c]) + unsigned (n_prev[k[3] + c]) +
                   2u) >>
                  2u);
            }
            a_next[dst + 3] = pack_u8 (clamp_p (sval (a_sum) * 0.25f));
          }
        }

        if (next_side >= atlas_grid * 4u) {
          const std::uint32_t tside = next_side / atlas_grid;
          for (std::uint32_t ty = 0; ty < atlas_grid; ++ty) {
            for (std::uint32_t tx = 0; tx < atlas_grid; ++tx) {
              const proportion_t target = base_cov[ty * atlas_grid + tx];
              scale_factor_t lo = as_s (0.75f), hi = as_s (2.60f);
              for (int it = 0; it < 9; ++it) {
                const scale_factor_t mid =
                  as_s (0.5f * (sval (lo) + sval (hi)));
                const proportion_t cov = tile_coverage (
                  a_next, next_side, tx, ty, tside, mid, alpha_cutoff);
                if (cov < target)
                  lo = mid;
                else
                  hi = mid;
              }
              const scale_factor_t scale =
                as_s (0.5f * (sval (lo) + sval (hi)));
              for (std::uint32_t y = 0; y < tside; ++y) {
                const std::size_t row =
                  std::size_t (ty * tside + y) * next_side;
                for (std::uint32_t x = 0; x < tside; ++x) {
                  const std::size_t idx = (row + tx * tside + x) * 4u + 3u;
                  a_next[idx] = std::uint8_t (std::lround (
                    std::min (255.0f, float (a_next[idx]) * sval (scale))));
                }
              }
            }
          }
        }

        atlas.albedo_mips[lvl] = std::move (a_next);
        atlas.normal_mips[lvl] = std::move (n_next);
        cur_side = next_side;
      }

      return atlas;
    }
  }

  FoliageAtlas build_foliage_atlas () {
    return bake_atlas (
      foliage_grid,
      foliage_tile,
      [] (TileCanvas& canvas, std::uint32_t tx, std::uint32_t ty) {
        if (ty == 0u)
          paint_broadleaf_tile (canvas, tx, ForestSpecies::Broadleaf);
        else if (ty == 1u)
          paint_spruce_tile (canvas, tx);
        else if (ty == 2u)
          paint_pine_tile (canvas, tx);
        else if (ty == 3u)
          paint_broadleaf_tile (canvas, tx, ForestSpecies::FellBirch);
        else if (ty == 5u)
          paint_apple_tile (canvas, tx);
        else
          paint_broadleaf_tile (canvas, tx, ForestSpecies::Oak);
      });
  }

  FoliageAtlas build_shoot_atlas () {
    return bake_atlas (
      shoot_grid,
      shoot_tile,
      [] (TileCanvas& canvas, std::uint32_t tx, std::uint32_t ty) {
        paint_spruce_tile (canvas,
                           tx + ty * shoot_grid,
                           ty == comb_row ? SpruceTile::comb
                                          : SpruceTile::shoot);
      });
  }
}
