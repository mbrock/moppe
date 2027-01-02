#include <moppe/render/surface_detail.hh>

#include <moppe/environment.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/weave.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <span>
#include <string_view>
#include <vector>

namespace moppe::render {
  meters_t surface_period (SurfaceDetail kind) {
    switch (kind) {
    case SurfaceDetail::Skin:
      return .216f * u::m;
    case SurfaceDetail::Hair:
      return .078f * u::m;
    case SurfaceDetail::Linen:
      return .114f * u::m;
    case SurfaceDetail::Twill:
      return .145f * u::m;
    case SurfaceDetail::Leather:
      return .126f * u::m;
    case SurfaceDetail::Canvas:
      return .180f * u::m;
    case SurfaceDetail::Metal:
      return .220f * u::m;
    case SurfaceDetail::Wood:
      return .600f * u::m;
    case SurfaceDetail::Concrete:
      return 2.4f * u::m;
    case SurfaceDetail::Zinc:
      return .56f * u::m;
    default:
      return 1.f * u::m;
    }
  }

  namespace {
    namespace swatches {
      // The top eight squares carry RGB multipliers (0..1.5) and
      // roughness offsets (-.4..+.4). The bottom eight store signed
      // slopes and height, and the light reaching the recesses. Padding
      // wraps each swatch within its own tile through the last mip the
      // fragment shader uses. All channels are linear.
      constexpr int side = 2048;
      constexpr int square = side / 4;
      constexpr int border = 16;
      constexpr int size = square - 2 * border;
      constexpr auto relief = (1.f / 1200.f) * u::m;

      // Lattice noise in texture space. The torus repeats both the
      // fine detail and the low-frequency variations underneath it.
      float dice (unsigned x, unsigned y, unsigned lane) {
        auto z = 0xa53a9b13u * x + 0x9e3779b9u * y + 0x85ebca6bu * lane;
        z = (z ^ (z >> 16)) * 0x7feb352du;
        z = (z ^ (z >> 15)) * 0x846ca68bu;
        return float ((z ^ (z >> 16)) & 65535) / 65535.f;
      }

      magnitude_t noise (magnitude_t u_coord,
                         magnitude_t v_coord,
                         int columns,
                         int rows,
                         int lane) {
        const auto x = scalar_value (u_coord);
        const auto y = scalar_value (v_coord);
        const auto smooth = [] (auto a) { return a * a * (3.f - 2.f * a); };
        const auto x0 = std::floor (x * columns);
        const auto y0 = std::floor (y * rows);
        const auto u = smooth (x * columns - x0);
        const auto v = smooth (y * rows - y0);
        const int i = (int (x0) + columns) % columns;
        const int j = (int (y0) + rows) % rows;
        const auto row = [&] (int k) {
          const auto a = dice (i, k, lane);
          return a + (dice ((i + 1) % columns, k, lane) - a) * u;
        };
        return (row (j) * (1.f - v) + row ((j + 1) % rows) * v - .5f) * one;
      }

      void complexion (std::span<SurfaceTexel> tile) {
        for (int j = 0; j < size; ++j) {
          const magnitude_t y = (j + .5f) / size * one;
          for (int i = 0; i < size; ++i) {
            const magnitude_t x = (i + .5f) / size * one;
            auto& dst = tile[j * size + i];
            const magnitude_t blood =
              noise (x, y, 11, 12, 1) + .62f * noise (x, y, 51, 59, 2);
            const auto grain = dice (i, j, 3) - .5f;
            const auto cell = scalar_value (noise (x, y, 164, 161, 4));
            const auto pore = std::max (0.f, 3.2f * (grain - .31f));
            const auto melanin = scalar_value (noise (x, y, 37, 39, 5));
            // Pigment and the surface relief vary independently. A
            // freckle darkens diffuse light, not the top reflection.
            const auto base = 1.f + .055f * melanin + .031f * grain -
                              .042f * pore + .038f * cell;
            dst.tint = { base + .033f * scalar_value (blood),
                         base - .071f * scalar_value (blood),
                         base - .102f * scalar_value (blood) };
            dst.height =
              (.000017f * cell - .000038f * pore + .000010f * grain) * u::m;
            dst.roughness =
              (.06f * scalar_value (blood) + .043f * cell + .066f * grain) *
              one;
            dst.cavity = (1.f - .094f * pore) * proportion[one];
          }
        }
        // A scatter of warm lentigines, denser over the cheeks and
        // bridge of the nose. Keep fractional centres and feather the
        // edge rather than drawing a dark dot when a spot is subpixel.
        const meters_t period = surface_period (SurfaceDetail::Skin);
        const meters_t pitch = period / size;
        for (int k = 0; k < 510; ++k) {
          const meters_t x = dice (k, 0, 7) * period;
          const meters_t y = dice (k, 0, 8) * period;
          const magnitude_t band = (y - .51f * period) / (.016f * u::m);
          const magnitude_t cheeks =
            (abs (x - .5f * period) - .037f * u::m) / (.0415f * u::m);
          if (dice (k, 0, 9) >
              .073f + std::exp (-scalar_value (band * band + cheeks * cheeks)))
            continue;
          const auto r = dice (k, 0, 10);
          const meters_t radius = (.000324f + .000891f * r * r) * u::m;
          const blend_weight_t pigment =
            (.10f + .38f * dice (k, 0, 11)) * blend_weight[one];
          const scale_factor_t skew =
            (.7f + .6f * dice (k, 0, 12)) * scale_factor[one];
          const int cx = int (scalar_value (x / pitch));
          const int cy = int (scalar_value (y / pitch));
          for (int j = cy - 5; j <= cy + 5; ++j)
            for (int i = cx - 5; i <= cx + 5; ++i) {
              const auto dx = ((i + .5f) * pitch - x) / radius;
              const auto dy = ((j + .5f) * pitch - y) / radius *
                              skew.numerical_value_in (one);
              const auto w =
                std::max (0.f, 1.f - .68f * scalar_value (dx * dx + dy * dy));
              auto& c =
                tile[((j + size) % size) * size + (i + size) % size].tint;
              const auto stain =
                pigment.numerical_value_in (one) * w * (1.45f - .45f * w);
              c.red *= 1.f - .67f * stain;
              c.green *= 1.f - stain;
              c.blue *= 1.f - .93f * stain;
            }
        }
      }

      void locks (std::span<SurfaceTexel> tile) {
        for (int j = 0; j < size; ++j)
          for (int i = 0; i < size; ++i) {
            auto& dst = tile[j * size + i];
            const magnitude_t x = (i + .5f) / size * one;
            const magnitude_t y = (j + .5f) / size * one;
            // Locks drift together, individual fibres wander in and
            // out. Longitudinal V is also the specular tangent.
            const auto s = x + .054f * noise (x, y, 9, 3, 21) +
                           .009f * noise (x, y, 28, 8, 22);
            const auto lock = scalar_value (noise (s, y, 34, 3, 23));
            const auto shaft = scalar_value (noise (s, y, 221, 12, 24));
            const auto strand = scalar_value (noise (s, y, 398, 9, 25));
            const auto grain = dice (i, j, 26) - .5f;
            const auto colour =
              .31f * lock + .61f * shaft + .40f * strand + .033f * grain;
            dst.tint = { 1.f + colour * .84f,
                         1.f + colour,
                         1.f + 1.19f * colour };
            dst.roughness = (-.11f * colour + .055f * grain) * one;
            dst.cavity =
              (1.f - .39f * std::max (0.f, -colour)) * proportion[one];
            dst.height =
              (.00031f * lock + .00014f * shaft + .000053f * strand) * u::m;
          }
      }

      void pack (std::span<std::uint8_t> pixels,
                 SurfaceDetail kind,
                 int index,
                 std::span<SurfaceTexel> tile) {
        if (kind == SurfaceDetail::Skin)
          complexion (tile);
        else if (kind == SurfaceDetail::Hair)
          locks (tile);
        else
          weave_tile (kind, tile, size);
        const bool structure = kind >= SurfaceDetail::Concrete;
        const int columns = structure ? 2 : 4;
        const int width = columns * square;
        const int x0 = index % columns * square;
        const int y0 = index / columns * square;
        const auto depth =
          kind == SurfaceDetail::Concrete ? .006f * u::m : relief;
        const auto step = surface_period (kind) / size;
        const auto at = [&] (int x, int y) -> const SurfaceTexel& {
          return tile[((y + size - border) % size) * size +
                      (x + size - border) % size];
        };
        const auto slope = [step] (meters_t jump) {
          return PackedRgba8::quantize (128.f / 255.f +
                                        .25f * scalar_value (jump / step));
        };
        for (int j = 0; j < square; ++j)
          for (int i = 0; i < square; ++i) {
            auto* p = &pixels[((y0 + j) * width + x0 + i) * 4];
            const auto& t = at (i, j);
            p[0] = PackedRgba8::quantize (t.tint.red / 1.5f);
            p[1] = PackedRgba8::quantize (t.tint.green / 1.5f);
            p[2] = PackedRgba8::quantize (t.tint.blue / 1.5f);
            p[3] = PackedRgba8::quantize (
              .5f + 1.25f * t.roughness.numerical_value_in (one));
            p += pixels.size () / 2;
            p[0] = slope (at (i + 1, j).height - at (i - 1, j).height);
            p[1] = slope (at (i, j + 1).height - at (i, j - 1).height);
            p[2] =
              PackedRgba8::quantize (.5f + scalar_value (t.height / depth));
            p[3] = PackedRgba8::quantize (t.cavity.numerical_value_in (one));
          }
      }

      std::vector<std::uint8_t> bake () {
        std::vector<std::uint8_t> pixels (4 * side * side);
        std::vector<SurfaceTexel> tile (size * size);
        for (int i = 0; i < 8; ++i) {
          const auto kind =
            static_cast<SurfaceDetail> (int (SurfaceDetail::Skin) + i);
          pack (pixels, kind, i, tile);
        }
        return pixels;
      }

      struct Preparation {
        std::mutex guard;
        std::vector<std::uint8_t> bytes;
        bool started = false;
      };

      Preparation& prepared () {
        static Preparation data;
        return data;
      }
    }
  }

  bool surface_detail_enabled () {
    const auto* enabled = environment ("MOPPE_SURFACE_DETAIL");
    return !enabled || std::string_view (enabled) != "0";
  }

  void preload_surface_detail () {
    if (!surface_detail_enabled ())
      return;
    auto& p = swatches::prepared ();
    std::lock_guard lock (p.guard);
    if (!p.started) {
      p.bytes = swatches::bake ();
      p.started = true;
    }
  }

  const Texture* surface_detail (Renderer& renderer) {
    static constexpr int key = 0;
    if (!surface_detail_enabled ())
      return nullptr;
    return renderer.cached_texture (&key, [] (Renderer& r) {
      auto& p = swatches::prepared ();
      std::vector<std::uint8_t> pixels;
      {
        std::lock_guard lock (p.guard);
        p.started = true;
        pixels.swap (p.bytes);
      }
      if (pixels.empty ())
        pixels = swatches::bake ();
      TextureDesc desc;
      desc.width = desc.height = swatches::side;
      desc.encoding = TextureEncoding::Linear;
      desc.filter = TextureFilter::Mipmap;
      return r.create_texture (desc, pixels.data ());
    });
  }

  const Texture* structural_detail (Renderer& renderer) {
    static constexpr int key = 0;
    if (!surface_detail_enabled ())
      return nullptr;
    return renderer.cached_texture (&key, [] (Renderer& r) {
      constexpr int side = 2 * swatches::square;
      std::vector<std::uint8_t> pixels (4 * side * side);
      std::vector<SurfaceTexel> tile (swatches::size * swatches::size);
      swatches::pack (pixels, SurfaceDetail::Concrete, 0, tile);
      swatches::pack (pixels, SurfaceDetail::Zinc, 1, tile);
      TextureDesc desc;
      desc.width = desc.height = side;
      desc.encoding = TextureEncoding::Linear;
      desc.filter = TextureFilter::Mipmap;
      return r.create_texture (desc, pixels.data ());
    });
  }
}
