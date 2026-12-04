// Core GPU resource construction (textures, baked meshes, Slug glyph sets,
// and placed world text) and mesh frustum bounds tests.

#include <moppe/renderer/core/resources.hh>

#include <streamed_vertex.hh>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string_view>
#include <unordered_map>

namespace moppe::nhal::core {
  // The shaders read streamed vertices by word (shaders/core/scene.lisp's
  // *streamed-vertex*); a field moved in render::Vertex or there stops the
  // build here.
  namespace streamed = streamed_vertex;
  constexpr std::size_t word = 4;
  using V = render::Vertex;
  static_assert (sizeof (V) == word * streamed::stride);
  static_assert (offsetof (V, px) == word * streamed::px);
  static_assert (offsetof (V, py) == word * streamed::py);
  static_assert (offsetof (V, pz) == word * streamed::pz);
  static_assert (offsetof (V, nx) == word * streamed::nx);
  static_assert (offsetof (V, ny) == word * streamed::ny);
  static_assert (offsetof (V, nz) == word * streamed::nz);
  static_assert (offsetof (V, u) == word * streamed::u);
  static_assert (offsetof (V, v) == word * streamed::v);
  static_assert (offsetof (V, color) == word * streamed::color);
  static_assert (offsetof (V, lit) == word * streamed::lit);
  static_assert (offsetof (V, surface) == word * streamed::surface);

  // Test the support point of the local box against each clip plane.
  // A one-percent guard band covers the scene's subpixel jitter.
  bool MeshBounds::visible (const Mat4& m) const {
    for (int axis = 0; axis < 3; ++axis) {
      for (float sign : { -1.0f, 1.0f }) {
        float reach = 1.01f * m.at (3, 3) + sign * m.at (3, axis);
        for (int i = 0; i < 3; ++i) {
          const float n = 1.01f * m.at (i, 3) + sign * m.at (i, axis);
          reach += n * position_value (centre)[i] +
                   std::abs (n) * displacement_value (half_extent)[i];
        }
        if (reach < 0)
          return false;
      }
    }
    return true;
  }

  // Box-filter in linear light. Fractional taps include both edges of
  // odd-sized images. Alpha weights keep transparent colours out of RGB.
  void upload_rgba (Device& device,
                    Texture texture,
                    const TextureDesc& desc,
                    std::span<const std::uint8_t> pixels) {
    const bool srgb = desc.format == Format::rgba8_unorm_srgb;
    static const auto linear_lut = [] {
      std::array<float, 256> values {};
      for (unsigned i = 0; i < values.size (); ++i) {
        const float v = float (i) / 255.0f;
        values[i] =
          v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f);
      }
      return values;
    }();
    auto w = desc.width, h = desc.height;
    std::vector<std::uint8_t> storage;
    for (unsigned level = 0; level < desc.mip_levels; ++level) {
      device.write_texture (texture, std::as_bytes (pixels), 0, level);
      if (level + 1 == desc.mip_levels)
        break;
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
      storage = std::move (next);
      pixels = storage;
    }
  }

  render::TexturePtr create_texture (Device& device,
                                     const render::TextureDesc& desc,
                                     const void* pixels) {
    auto texture = std::make_shared<NhalTexture> ();
    texture->device = &device;
    texture->width = desc.width;
    texture->height = desc.height;
    const auto width = std::uint32_t (desc.width);
    const auto height = std::uint32_t (desc.height);
    const unsigned levels = desc.filter == render::TextureFilter::Mipmap
                              ? std::bit_width (std::max (width, height))
                              : 1;
    const TextureDesc image { width,         height, Format::rgba8_unorm_srgb,
                              usage_sampled, 1,      "game texture",
                              levels };
    texture->handle = device.create_texture (image);
    const std::size_t texels = std::size_t (desc.width) * desc.height;
    std::vector<std::uint8_t> rgba (texels * 4, 255);
    const auto* source = static_cast<const std::uint8_t*> (pixels);
    if (source && desc.format == render::TextureFormat::RGB8) {
      for (std::size_t i = 0; i < texels; ++i)
        std::memcpy (&rgba[i * 4], &source[i * 3], 3);
    } else if (source) {
      std::memcpy (rgba.data (), source, rgba.size ());
    }
    upload_rgba (device, texture->handle, image, rgba);
    return texture;
  }

  render::MeshPtr create_mesh (Device& device,
                               const render::DrawList& recorded) {
    auto mesh = std::make_shared<NhalMesh> ();
    mesh->device = &device;
    const auto& vertices = recorded.vertices ();
    if (vertices.empty ())
      return mesh;

    // Index the complete shader input, including split normals, paint,
    // UVs and wear. Views point into the immutable recording during bake.
    std::unordered_map<std::string_view, std::uint32_t> ids;
    std::vector<render::Vertex> unique;
    std::vector<std::uint32_t> corners;
    corners.reserve (vertices.size ());
    Vec3 low (vertices[0].px, vertices[0].py, vertices[0].pz);
    Vec3 high = low;
    for (const auto& v : vertices) {
      const std::string_view bytes (reinterpret_cast<const char*> (&v),
                                    sizeof v);
      auto [it, fresh] = ids.try_emplace (bytes, unique.size ());
      corners.push_back (it->second);
      if (fresh) {
        unique.push_back (v);
        const bool is_material = (v.surface.a & 128) != 0;
        mesh->wind |= !is_material && (v.wind != 0 || v.flutter != 0);
        const Vec3 p (v.px, v.py, v.pz);
        for (int i = 0; i < 3; ++i) {
          low[i] = std::min<float> (low[i], p[i]);
          high[i] = std::max<float> (high[i], p[i]);
        }
      }
    }
    mesh->bounds.centre = position ((low + high) * 0.5f);
    mesh->bounds.half_extent = displacement ((high - low) * 0.5f);
    const auto upload = [&device] (const auto& data, const char* label) {
      const auto bytes = std::as_bytes (std::span (data));
      return device.create_buffer ({ .size = bytes.size (), .label = label },
                                   bytes);
    };
    mesh->vertices = upload (unique, "mesh");
    if (unique.size () <= 65535) {
      std::vector<std::uint16_t> narrow (corners.begin (), corners.end ());
      mesh->indices = upload (narrow, "mesh indices");
      mesh->index_type = IndexType::uint16;
    } else {
      mesh->indices = upload (corners, "mesh indices");
    }
    mesh->runs = recorded.runs ();
    return mesh;
  }

  render::GlyphSetPtr create_glyph_set (Device& device,
                                        const render::SlugGlyphData& data) {
    if (data.curves.empty () || data.bands.empty ())
      return nullptr;
    auto set = std::make_shared<NhalGlyphSet> ();
    set->device = &device;
    set->curves = device.create_buffer (
      { .size = data.curves.size () * sizeof (render::SlugCurveTexel),
        .label = "slug curves" },
      std::as_bytes (std::span (data.curves)));
    set->bands = device.create_buffer (
      { .size = data.bands.size () * sizeof (std::uint32_t),
        .label = "slug bands" },
      std::as_bytes (std::span (data.bands)));
    return set;
  }

  render::WorldTextPtr create_world_text (Device& device,
                                          const render::TextList& text) {
    auto placed = std::make_shared<NhalWorldText> ();
    placed->device = &device;
    const auto& quads = text.quads ();
    for (const render::TextList::Run& run : text.runs ()) {
      if (!run.glyphs || !run.count)
        continue;
      placed->runs.push_back (
        { run.glyphs,
          device.create_buffer (
            { .size = run.count * sizeof (render::GlyphQuad),
              .label = "world glyphs" },
            std::as_bytes (std::span (quads).subspan (run.first, run.count))),
          run.count });
    }
    return placed;
  }
}
