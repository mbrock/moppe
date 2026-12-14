// Core GPU resource construction (textures, baked meshes, Slug glyph sets,
// and placed world text) and mesh frustum bounds tests.

#include <moppe/render/texture_mips.hh>
#include <moppe/renderer/core/resources.hh>

#include <streamed_vertex.hh>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string_view>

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

  void upload_rgba (Device& device,
                    Texture texture,
                    const TextureDesc& desc,
                    std::span<const std::uint8_t> pixels,
                    std::span<const std::vector<std::uint8_t>> mips) {
    device.write_texture (texture, std::as_bytes (pixels));
    if (desc.mip_levels == 1)
      return;
    render::RgbaMipChain generated;
    if (mips.empty ()) {
      generated =
        render::build_rgba_mips (desc.width,
                                 desc.height,
                                 pixels,
                                 desc.format == Format::rgba8_unorm_srgb);
      mips = generated;
    }
    if (mips.size () < desc.mip_levels - 1)
      throw std::invalid_argument ("missing texture mip levels");
    for (unsigned level = 1; level < desc.mip_levels; ++level) {
      const auto width = std::max (1u, desc.width >> level);
      const auto height = std::max (1u, desc.height >> level);
      const std::span pixels_at_level (mips[level - 1]);
      if (pixels_at_level.size () != std::size_t (width) * height * 4)
        throw std::invalid_argument ("incorrect texture mip size");
      device.write_texture (texture, std::as_bytes (pixels_at_level), 0, level);
    }
  }

  render::TexturePtr create_texture (const std::shared_ptr<Device>& device,
                                     const render::TextureDesc& desc,
                                     const void* pixels) {
    if (desc.width <= 0 || desc.height <= 0)
      throw std::invalid_argument ("texture dimensions must be positive");
    auto texture = std::make_shared<NhalTexture> ();
    texture->device = device;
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
    texture->handle = device->create_texture (image);
    const std::size_t texels = std::size_t (desc.width) * desc.height;
    const auto* source = static_cast<const std::uint8_t*> (pixels);
    if (source && desc.format == render::TextureFormat::RGBA8) {
      upload_rgba (
        *device, texture->handle, image, { source, texels * 4 }, desc.mips);
      return texture;
    }
    std::vector<std::uint8_t> rgba (texels * 4, 255);
    if (source) {
      for (std::size_t i = 0; i < texels; ++i)
        std::memcpy (&rgba[i * 4], &source[i * 3], 3);
    }
    upload_rgba (*device, texture->handle, image, rgba, desc.mips);
    return texture;
  }

  render::MeshPtr create_mesh (const std::shared_ptr<Device>& device,
                               const render::DrawList& recorded) {
    const auto& vertices = recorded.vertices ();
    render::IndexedMesh indexed;
    indexed.runs = recorded.runs ();
    // Index the complete shader input, including split normals, paint,
    // UVs and wear. Store just indices into the packed result, avoiding a
    // hash node allocation for every new vertex in a streaming tile. Even
    // a mesh with no duplicates leaves at least a third of the slots free.
    const auto capacity = std::bit_ceil (vertices.size () * 3 / 2 + 1);
    std::vector<std::uint32_t> ids (capacity, UINT32_MAX);
    auto& unique = indexed.vertices;
    unique.reserve (vertices.size () / 2 + 1);
    auto& corners = indexed.indices;
    corners.reserve (vertices.size ());
    for (const auto& v : vertices) {
      const std::string_view bytes (reinterpret_cast<const char*> (&v),
                                    sizeof v);
      auto slot = std::hash<std::string_view> {}(bytes) & (capacity - 1);
      while (ids[slot] != UINT32_MAX &&
             std::memcmp (&unique[ids[slot]], &v, sizeof v) != 0)
        slot = (slot + 1) & (capacity - 1);
      if (ids[slot] == UINT32_MAX) {
        ids[slot] = static_cast<std::uint32_t> (unique.size ());
        unique.push_back (v);
      }
      corners.push_back (ids[slot]);
    }
    return create_mesh (device, indexed);
  }

  render::MeshPtr create_mesh (const std::shared_ptr<Device>& device,
                               const render::IndexedMesh& indexed) {
    auto mesh = std::make_shared<NhalMesh> ();
    mesh->device = device;
    const auto& unique = indexed.vertices;
    const auto& corners = indexed.indices;
    if (unique.empty () || corners.empty ())
      return mesh;
    Vec3 low (unique[0].px, unique[0].py, unique[0].pz);
    Vec3 high = low;
    for (const auto& v : unique) {
      const bool is_material = (v.surface.a & 128) != 0;
      mesh->wind |= !is_material && (v.wind != 0 || v.flutter != 0);
      const Vec3 p (v.px, v.py, v.pz);
      for (int i = 0; i < 3; ++i) {
        low[i] = std::min<float> (low[i], p[i]);
        high[i] = std::max<float> (high[i], p[i]);
      }
    }
    mesh->bounds.centre = position ((low + high) * 0.5f);
    mesh->bounds.half_extent = displacement ((high - low) * 0.5f);
    const auto upload = [&device] (const auto& data, const char* label) {
      const auto bytes = std::as_bytes (std::span (data));
      return device->create_buffer ({ .size = bytes.size (), .label = label },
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
    mesh->runs = indexed.runs;
    return mesh;
  }

  render::GlyphSetPtr create_glyph_set (const std::shared_ptr<Device>& device,
                                        const render::SlugGlyphData& data) {
    if (data.curves.empty () || data.bands.empty ())
      return nullptr;
    auto set = std::make_shared<NhalGlyphSet> ();
    set->device = device;
    set->curves = device->create_buffer (
      { .size = data.curves.size () * sizeof (render::SlugCurveTexel),
        .label = "slug curves" },
      std::as_bytes (std::span (data.curves)));
    set->bands = device->create_buffer (
      { .size = data.bands.size () * sizeof (std::uint32_t),
        .label = "slug bands" },
      std::as_bytes (std::span (data.bands)));
    return set;
  }

  render::WorldTextPtr create_world_text (const std::shared_ptr<Device>& device,
                                          const render::TextList& text) {
    auto placed = std::make_shared<NhalWorldText> ();
    placed->device = device;
    const auto& quads = text.quads ();
    for (const render::TextList::Run& run : text.runs ()) {
      if (!run.glyphs || !run.count || run.first > quads.size () ||
          run.count > quads.size () - run.first)
        continue;
      placed->runs.push_back (
        { run.glyphs,
          device->create_buffer (
            { .size = run.count * sizeof (render::GlyphQuad),
              .label = "world glyphs" },
            std::as_bytes (std::span (quads).subspan (run.first, run.count))),
          run.count });
    }
    return placed;
  }
}
