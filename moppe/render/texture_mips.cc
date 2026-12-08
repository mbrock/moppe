#include <moppe/render/texture_mips.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace moppe::render {
  namespace {
    const std::array<float, 256>& srgb_to_linear_lut () {
      static const auto values = [] {
        std::array<float, 256> lut {};
        for (unsigned i = 0; i < lut.size (); ++i) {
          const float v = float (i) / 255.0f;
          lut[i] =
            v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f);
        }
        return lut;
      }();
      return values;
    }

    std::uint8_t linear_to_srgb_byte (float v) {
      constexpr unsigned lut_size = 4096;
      static const auto lut = [] {
        std::array<std::uint8_t, lut_size + 1> table {};
        for (unsigned i = 0; i <= lut_size; ++i) {
          const double x = double (i) / double (lut_size);
          const double s = x <= 0.0031308
                             ? 12.92 * x
                             : 1.055 * std::pow (x, 1.0 / 2.4) - 0.055;
          table[i] = std::uint8_t (std::lround (255.0 * s));
        }
        return table;
      }();
      if (!std::isfinite (v))
        return 0;
      const float clamped = std::clamp (v, 0.0f, 1.0f);
      return lut[static_cast<unsigned> (clamped * float (lut_size) + 0.5f)];
    }
  }

  // Box-filter in linear light. Fractional taps include both edges of
  // odd-sized images. Alpha weights keep transparent colours out of RGB.
  RgbaMipChain build_rgba_mips (std::uint32_t w,
                                std::uint32_t h,
                                std::span<const std::uint8_t> pixels,
                                bool srgb) {
    if (!w || !h || pixels.size () % 4 ||
        pixels.size () / 4 != std::uint64_t (w) * h)
      throw std::invalid_argument ("incorrect RGBA source size");
    const auto& linear_lut = srgb_to_linear_lut ();
    RgbaMipChain levels;
    while (w > 1 || h > 1) {
      const auto nw = std::max (1u, w / 2), nh = std::max (1u, h / 2);
      std::vector<std::uint8_t> next (std::size_t (nw) * nh * 4);
      if (w == nw * 2 && h == nh * 2) {
        // Fast exact 2x2 box path for even dimensions (every PoT level).
        const std::size_t row_stride = std::size_t (w) * 4;
        for (unsigned y = 0; y < nh; ++y) {
          const auto* r0 = pixels.data () + std::size_t (2 * y) * row_stride;
          const auto* r1 = r0 + row_stride;
          auto* dst = next.data () + std::size_t (y) * nw * 4;
          for (unsigned x = 0; x < nw; ++x, dst += 4) {
            const auto* s00 = r0 + std::size_t (2 * x) * 4;
            const auto* s10 = s00 + 4;
            const auto* s01 = r1 + std::size_t (2 * x) * 4;
            const auto* s11 = s01 + 4;
            if (srgb) {
              const float a00 = float (s00[3]);
              const float a10 = float (s10[3]);
              const float a01 = float (s01[3]);
              const float a11 = float (s11[3]);
              const float wsum = a00 + a10 + a01 + a11;
              if (wsum > 0.0f) {
                const float inv = 1.0f / wsum;
                for (unsigned c = 0; c < 3; ++c) {
                  const float lin =
                    (a00 * linear_lut[s00[c]] + a10 * linear_lut[s10[c]] +
                     a01 * linear_lut[s01[c]] + a11 * linear_lut[s11[c]]) *
                    inv;
                  dst[c] = linear_to_srgb_byte (lin);
                }
              } else {
                dst[0] = dst[1] = dst[2] = 0;
              }
              dst[3] = std::uint8_t (
                (unsigned (s00[3]) + s10[3] + s01[3] + s11[3] + 2u) >> 2);
            } else {
              for (unsigned c = 0; c < 4; ++c)
                dst[c] = std::uint8_t (
                  (unsigned (s00[c]) + s10[c] + s01[c] + s11[c] + 2u) >> 2);
            }
          }
        }
      } else {
        for (unsigned y = 0; y < nh; ++y)
          for (unsigned x = 0; x < nw; ++x) {
            const double x0 = double (x) * w / nw, x1 = double (x + 1) * w / nw;
            const double y0 = double (y) * h / nh, y1 = double (y + 1) * h / nh;
            std::array<double, 4> sum {};
            double weight = 0;
            for (unsigned j = unsigned (y0); j < y1 && j < h; ++j)
              for (unsigned i = unsigned (x0); i < x1 && i < w; ++i) {
                const double area =
                  (std::min (x1, i + 1.0) - std::max (x0, double (i))) *
                  (std::min (y1, j + 1.0) - std::max (y0, double (j)));
                const auto* src =
                  pixels.data () + (std::size_t (j) * w + i) * 4;
                // Linear data textures have four independent channels.
                const double rgb_weight = srgb ? area * src[3] : area;
                weight += rgb_weight;
                for (unsigned c = 0; c < 3; ++c)
                  sum[c] +=
                    rgb_weight * (srgb ? linear_lut[src[c]] : src[c] / 255.0);
                sum[3] += area * src[3];
              }
            auto* dst = next.data () + (std::size_t (y) * nw + x) * 4;
            for (unsigned c = 0; c < 3; ++c) {
              const float v = weight > 0 ? float (sum[c] / weight) : 0.0f;
              dst[c] = srgb ? linear_to_srgb_byte (v)
                            : std::uint8_t (std::lround (255.0f * v));
            }
            dst[3] =
              std::uint8_t (std::lround (sum[3] / ((x1 - x0) * (y1 - y0))));
          }
      }
      w = nw;
      h = nh;
      pixels = levels.emplace_back (std::move (next));
    }
    return levels;
  }
}
