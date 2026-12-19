#include "print_site.hh"
#include "structures.hh"
#include "yard.hh"

#include <algorithm>
#include <cmath>

namespace moppe::garden::sheets {
  Plot::Plot (const Survey& s) {
    if (s.parcel.corners ().size () < 3)
      throw std::runtime_error ("Missing parcel outline");
    const auto outline = s.parcel.bounds ();
    const auto span = outline.width (), rise = outline.depth ();
    // Keep familiar architectural scales and the exact 2:3 A4 reduction.
    for (int ratio : { 200, 250, 300, 400, 500, 750, 1000, 1250 }) {
      denominator = ratio;
      scale = 1000.f / ratio;
      if (meters_value (span) * scale <= width - 2 &&
          meters_value (rise) * scale <= height - 2)
        break;
    }
    if (meters_value (span) * scale > width - 2 ||
        meters_value (rise) * scale > height - 2)
      throw std::runtime_error ("This parcel is larger than the print frame.");
    centre = outline.centre ();
  }

  pdf::Point Plot::at (plan_position_t p) const {
    auto offset = plan_value (p - centre);
    return { left + width * .5f + offset.x () * scale,
             top + height * .5f + offset.z () * scale };
  }

  namespace {
    // A small depth buffer keeps the buildings legible at print scale.
    // Paper, neighbouring roof, outline, metal, timber, fabric and canopy.
    constexpr pdf::Ink palette[] { 0xffffff, 0xe7ebe6, 0x526561, 0xc3cbc7,
                                   0xdee2dc, 0xe6d6bc, 0xc9a681, 0xf2c66a,
                                   0xb9cdb6, 0xa2bdc7, 0x829c99, 0xb8a693 };

    std::uint8_t swatch (render::PackedRgba8 c) {
      auto [r, g, b] = std::array<int, 3> { c.r, c.g, c.b };
      if (r > 182 && g > 126 && b < 90)
        return 7;
      if (g > r + 10 && g > b + 10)
        return 8;
      if (b > r + 14)
        return 9;
      if (r > b + 18)
        return r > 165 ? 5 : r > 90 ? 6 : 11;
      return g > 164 ? 4 : g > 78 ? 3 : 10;
    }

    struct Projection {
      static constexpr int pixels = 14; // 356 dpi at A3, 533 dpi at A4
      static constexpr int nx = int (Plot::width * pixels);
      static constexpr int ny = int (Plot::height * pixels);
      std::vector<std::uint8_t> image;
      std::vector<std::int16_t> depth;
      const Plot& plot;

      explicit Projection (const Plot& frame)
          : image (nx * ny), depth (nx * ny, -32768), plot (frame) {}

      Vec3 pixel (Vec3 v) const {
        auto q = plot.at (plan_position (v[0], v[2]));
        return Vec3 ((q.x - plot.left) * pixels - .5f,
                     v[1] * 100,
                     (q.y - plot.top) * pixels - .5f);
      }
      void triangle (Vec3 a, Vec3 b, Vec3 c, std::uint8_t ink) {
        const int x0 =
          std::max (0, int (std::ceil (std::min ({ a[0], b[0], c[0] }))));
        const int x1 =
          std::min (nx - 1, int (std::floor (std::max ({ a[0], b[0], c[0] }))));
        const int z0 =
          std::max (0, int (std::ceil (std::min ({ a[2], b[2], c[2] }))));
        const int z1 =
          std::min (ny - 1, int (std::floor (std::max ({ a[2], b[2], c[2] }))));
        if (x1 < x0 || z1 < z0)
          return;
        auto v = b - a, w = c - a;
        auto det = v[0] * w[2] - w[0] * v[2];
        if (std::abs (det) < .001f)
          return;
        for (int z = z0; z <= z1; ++z) {
          float dz = z - a[2];
          for (int x = x0; x <= x1; ++x) {
            float dx = x - a[0];
            float u = (dx * w[2] - dz * w[0]) / det;
            float t = (dz * v[0] - dx * v[2]) / det;
            if (u < -.0001f || t < -.0001f || u + t > 1.0001f)
              continue;
            const auto h = a[1] + v[1] * u + w[1] * t;
            auto i = z * nx + x;
            if (h >= depth[i]) {
              depth[i] = std::int16_t (std::clamp (h, -32000.f, 32000.f));
              image[i] = ink;
            }
          }
        }
      }

      void mesh (const render::IndexedMesh& mesh) {
        for (std::size_t i = 0; i + 2 < mesh.indices.size (); i += 3) {
          auto vertex = [&] (int j) {
            const auto& v = mesh.vertices[mesh.indices[i + j]];
            return pixel (Vec3 (v.px, v.py, v.pz));
          };
          const auto c = mesh.vertices[mesh.indices[i]].color;
          triangle (vertex (0), vertex (1), vertex (2), swatch (c));
        }
      }

      void edges () {
        for (int z = 2; z < ny - 2; ++z)
          for (int x = 2; x < nx - 2; ++x) {
            auto i = z * nx + x;
            if (image[i] <= 1)
              continue;
            for (auto off : { 2, -2, 2 * nx, -2 * nx })
              if (depth[i] - depth[i + off] > 18) {
                image[i] = 2;
                break;
              }
          }
      }
    };
  }

  void Plot::project (pdf::Book& pdf, const Survey& s) const {
    Projection mask (*this);
    if (s.local_plot ()) {
      if (s.has_structures ()) {
        mask.mesh (fixed_structures (s));
        mask.edges ();
        pdf.mask (mask.nx, mask.ny, palette, mask.image);
      }
      return;
    }
    if (!s.directory.empty () && fs::exists (s.directory / "roofs.bin"))
      for (const auto& t : s.fixed_surfaces ())
        mask.triangle (
          mask.pixel (t[0]), mask.pixel (t[1]), mask.pixel (t[2]), 1);
    // Rebuild the static parts, including the hand-built fittings. The
    // display buffers have already gone to the GPU. Use a private copy
    // because yard() also adds collision segments and shade triangles.
    Survey copy;
    copy.ground = s.ground;
    copy.directory = s.directory;
    copy.places = s.places;
    Shade scratch;
    for (const auto& part : yard (copy, scratch, nullptr))
      if (part.leaf < 0)
        mask.mesh (part.mesh);
    mask.edges ();
    pdf.mask (mask.nx, mask.ny, palette, mask.image);
  }
}
