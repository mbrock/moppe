#include <moppe/game/field_guide.hh>

#include <moppe/game/mushrooms.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/fishing.hh>

#include <algorithm>
#include <cmath>
#include <vector>

namespace moppe::game {
  namespace field_guide_parts {
    // Orthographic, with a warm key and a cool rim. Bake depth here
    // because the flat HUD has no depth buffer. The drawing then costs
    // one quad even when the catch has thousands of triangles.
    void expose (std::span<const render::Vertex> mesh,
                 render::PackedRgba8* sheet,
                 int stride) {
      constexpr int w = FieldGuide::width, h = FieldGuide::height;
      std::vector<meters_t> depth (w * h, -1.e6f * u::m);
      const auto [left, right] =
        std::ranges::minmax_element (mesh, {}, &render::Vertex::px);
      const auto [low, high] =
        std::ranges::minmax_element (mesh, {}, &render::Vertex::py);
      const auto zoom = std::min ((w - 12) / (right->px - left->px),
                                  (h - 12) / (high->py - low->py));
      const auto project = [&] (const render::Vertex& v) {
        return Vec3 (.5f * w + (v.px - .5f * (left->px + right->px)) * zoom,
                     .5f * h - (v.py - .5f * (high->py + low->py)) * zoom,
                     v.pz);
      };
      const auto light = [] (const render::Vertex& v) {
        const auto key =
          std::max (0.f, -.43f * v.nx + .73f * v.ny + .53f * v.nz);
        const auto rim =
          std::max (0.f, .84f * v.nx + .45f * v.ny - .29f * v.nz);
        const auto pearl = std::pow (
          std::max (0.f, -.29f * v.nx + .4f * v.ny + .87f * v.nz), 24.f);
        return Vec3 (v.color.r * (.79f + .51f * key) + 32 * rim + 31 * pearl,
                     v.color.g * (.82f + .47f * key) + 41 * rim + 32 * pearl,
                     v.color.b * (.9f + .31f * key) + 53 * rim + 32 * pearl) /
               255.f;
      };
      const auto area = [] (const auto& a, const auto& b) {
        return a[0] * b[1] - a[1] * b[0];
      };
      for (std::size_t i = 0; i + 2 < mesh.size (); i += 3) {
        const auto a = project (mesh[i]), b = project (mesh[i + 1]),
                   c = project (mesh[i + 2]);
        const auto ab = b - a, ac = c - a;
        const auto det = area (ab, ac);
        if (std::abs (det) < 1.e-5f)
          continue;
        const auto ca = light (mesh[i]), cb = light (mesh[i + 1]),
                   cc = light (mesh[i + 2]);
        const int x0 = std::max (0, int (std::min ({ a[0], b[0], c[0] })));
        const int y0 = std::max (0, int (std::min ({ a[1], b[1], c[1] })));
        const int x1 = std::min (w - 1, int (std::max ({ a[0], b[0], c[0] })));
        const int y1 = std::min (h - 1, int (std::max ({ a[1], b[1], c[1] })));
        for (int y = y0; y <= y1; ++y)
          for (int x = x0; x <= x1; ++x) {
            const auto v = Vec3 (x + .5f, y + .5f, 0) - a;
            const auto s = area (v, ac) / det, t = area (ab, v) / det;
            if (s < 0 || t < 0 || s + t > 1)
              continue;
            const meters_t z = (a[2] + s * ab[2] + t * ac[2]) * u::m;
            if (z < depth[y * w + x])
              continue;
            depth[y * w + x] = z;
            const auto rgb = ca + (cb - ca) * s + (cc - ca) * t;
            // The HUD samples colour textures in linear light.
            const auto ink = [] (auto x) {
              return x + .42f * x * (1.f - std::min (x, 1.f));
            };
            sheet[y * stride + x] = { ink (rgb[0]),
                                      ink (rgb[1]),
                                      ink (rgb[2]) };
          }
      }
    }
  }

  render::TexturePtr FieldGuide::print (render::Renderer& renderer) {
    constexpr int stride = width * cols;
    std::vector<render::PackedRgba8> pixels (stride * height * rows,
                                             { 0, 0, 0, 0 });
    render::DrawList model;
    for (int i = 0; i < fish_kind_count + mushroom_kind_count; ++i) {
      model.clear ();
      model.begin (render::Prim::Triangles);
      if (i < fish_kind_count) {
        const Fish fish { .kind = static_cast<FishKind> (i),
                          .length = .3f * u::m,
                          .seed = 73 };
        draw_fish (model,
                   fish,
                   {},
                   unit_direction (Vec3 (1, .045f, -.08f)),
                   unit_direction (Vec3 (0, 1, .04f)),
                   1.f * scale_factor[one],
                   .2f * wriggle[one]);
      } else {
        const auto kind = static_cast<MushroomKind> (i - fish_kind_count);
        model.rotate (.24f * u::rad, 1, 0, 0);
        draw_mushroom (model,
                       MushroomSite { .lean = .19f * inclination[u::rad],
                                      .seed = 337,
                                      .kind = kind },
                       {},
                       true);
      }
      model.end ();
      field_guide_parts::expose (model.vertices (),
                                 pixels.data () + (i / cols) * height * stride +
                                   (i % cols) * width,
                                 stride);
    }
    return renderer.create_texture ({ .width = stride,
                                      .height = height * rows,
                                      .filter = render::TextureFilter::Mipmap,
                                      .wrap = render::TextureWrap::Clamp },
                                    pixels.data ());
  }

  void FieldGuide::draw (render::DrawList& dl,
                         const render::Texture& sheet,
                         int index,
                         points_t cx,
                         points_t cy,
                         points_t span,
                         opacity_t alpha) {
    if (index < 0 || index >= fish_kind_count + mushroom_kind_count)
      return;
    const auto vertex = [&] (int x, int y) {
      dl.uv ((index % cols + x) * 1.f / cols, (index / cols + y) * 1.f / rows);
      dl.vertex (points_value (cx + (x - .5f) * span),
                 points_value (cy + (y - .5f) * span * height / width));
    };
    dl.set_texture (&sheet);
    dl.color (1, 1, 1, opacity_value (alpha));
    dl.begin (render::Prim::Quads);
    vertex (0, 0);
    vertex (0, 1);
    vertex (1, 1);
    vertex (1, 0);
    dl.end ();
    dl.set_texture (nullptr);
  }
}
