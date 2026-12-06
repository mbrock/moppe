#include <moppe/render/texture_mips.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace moppe::render {
  // Box-filter in linear light. Fractional taps include both edges of
  // odd-sized images. Alpha weights keep transparent colours out of RGB.
  RgbaMipChain build_rgba_mips (std::uint32_t w,
                                std::uint32_t h,
                                std::span<const std::uint8_t> pixels,
                                bool srgb) {
    if (!w || !h || pixels.size () % 4 ||
        pixels.size () / 4 != std::uint64_t (w) * h)
      throw std::invalid_argument ("incorrect RGBA source size");
    static const auto linear_lut = [] {
      std::array<float, 256> values {};
      for (unsigned i = 0; i < values.size (); ++i) {
        const float v = float (i) / 255.0f;
        values[i] =
          v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f);
      }
      return values;
    }();
    RgbaMipChain levels;
    while (w > 1 || h > 1) {
      const auto nw = std::max (1u, w / 2), nh = std::max (1u, h / 2);
      std::vector<std::uint8_t> next (std::size_t (nw) * nh * 4);
      for (unsigned y = 0; y < nh; ++y)
        for (unsigned x = 0; x < nw; ++x) {
          const double x0 = double (x) * w / nw, x1 = double (x + 1) * w / nw;
          const double y0 = double (y) * h / nh, y1 = double (y + 1) * h / nh;
          std::array<double, 4> sum {};
          double weight = 0;
          for (unsigned j = unsigned (y0); j < y1; ++j)
            for (unsigned i = unsigned (x0); i < x1; ++i) {
              const double area =
                (std::min (x1, i + 1.0) - std::max (x0, double (i))) *
                (std::min (y1, j + 1.0) - std::max (y0, double (j)));
              const auto* src = pixels.data () + (std::size_t (j) * w + i) * 4;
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
            double v = weight > 0 ? sum[c] / weight : 0;
            if (srgb)
              v = v <= 0.0031308 ? 12.92 * v
                                 : 1.055 * std::pow (v, 1 / 2.4) - 0.055;
            dst[c] = std::uint8_t (std::lround (255 * v));
          }
          dst[3] =
            std::uint8_t (std::lround (sum[3] / ((x1 - x0) * (y1 - y0))));
        }
      w = nw;
      h = nh;
      pixels = levels.emplace_back (std::move (next));
    }
    return levels;
  }
}
