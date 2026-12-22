#include <moppe/render/weave.hh>
#include <tests/test.hh>

#include <algorithm>
#include <vector>

namespace moppe::test {
  MOPPE_TEST (the_weave_tiles_fit_the_relief_atlas_and_repeat_without_a_lip) {
    using Kind = render::SurfaceDetail;
    constexpr int n = 371; // Not a divisor of a thread or cell count.
    std::vector<render::SurfaceTexel> tile (n * n);
    for (auto k : { Kind::Linen,
                    Kind::Twill,
                    Kind::Canvas,
                    Kind::Leather,
                    Kind::Metal,
                    Kind::Wood,
                    Kind::Concrete,
                    Kind::Zinc }) {
      render::weave_tile (k, tile, n);
      auto sum = 0. * u::m;
      auto tint = 0. * one;
      meters_t across {}, along {}, seam_x {}, seam_y {};
      bool valid = true;
      for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
          const auto& p = tile[j * n + i];
          for (int c = 0; c < 3; ++c)
            valid &= p.tint[c] > 0.f && p.tint[c] <= 1.42f;
          const auto relief = k == Kind::Concrete ? .003f : 1.f / 2400.f;
          valid &=
            abs (p.height) < relief * u::m && abs (p.roughness) <= .4f * one &&
            p.cavity > proportion_t {} && p.cavity <= 1.f * proportion[one];
          sum += p.height;
          tint += p.tint.green * one;
          const auto dx = abs (p.height - tile[j * n + (i + 1) % n].height);
          const auto dy = abs (p.height - tile[((j + 1) % n) * n + i].height);
          across += dx;
          along += dy;
          if (i == n - 1)
            seam_x += dx;
          if (j == n - 1)
            seam_y += dy;
        }
      MOPPE_CHECK (valid);
      MOPPE_CHECK (abs (sum / (n * n)) < 1.e-8 * u::m);
      MOPPE_CHECK (abs (tint / (n * n) - 1. * one) < .04 * one);
      MOPPE_CHECK (seam_x * n < 3.f * across);
      MOPPE_CHECK (seam_y * n < 3.f * along);
      if (k == Kind::Wood || k == Kind::Metal)
        MOPPE_CHECK (across > 1.6f * along);
    }
  }

  MOPPE_TEST (a_small_swatch_integrates_the_same_material) {
    // At 96 across each sample covers a five by five block of the
    // full atlas. Neither the thread pitch nor the dye should change.
    constexpr int n = 96, factor = 5, full = n * factor;
    std::vector<render::SurfaceTexel> small (n * n), large (full * full);
    for (auto k : { render::SurfaceDetail::Twill,
                    render::SurfaceDetail::Metal,
                    render::SurfaceDetail::Concrete,
                    render::SurfaceDetail::Zinc }) {
      render::weave_tile (k, small, n);
      render::weave_tile (k, large, full);
      bool valid = true;
      for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
          meters_t height {};
          magnitude_t tint {};
          for (int v = 0; v < factor; ++v)
            for (int u = 0; u < factor; ++u) {
              const auto& p = large[(j * factor + v) * full + i * factor + u];
              height += p.height;
              tint += p.tint.green * one;
            }
          const auto& p = small[j * n + i];
          valid &=
            p.cavity <= 1.f * proportion[one] &&
            abs (p.height - height / (factor * factor)) < 1.e-8f * u::m &&
            abs (p.tint.green * one - tint / (factor * factor)) < 1.e-6f * one;
        }
      MOPPE_CHECK (valid);
    }
  }
}
