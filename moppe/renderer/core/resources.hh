// Core renderer primitives shared by the engine core and any world layer:
// pipeline templates, GPU resource wrappers, math packing helpers, and the
// world-lighting descriptor supplied to FrameContext each frame.
#ifndef MOPPE_RENDERER_CORE_RESOURCES_HH
#define MOPPE_RENDERER_CORE_RESOURCES_HH

#include <moppe/render/draw.hh>
#include <moppe/render/slug.hh>
#include <moppe/render/text.hh>
#include <moppe/render/types.hh>
#include <moppe/renderer/core/ray_geometry.hh>
#include <moppe/renderer/core/shadow_inset.hh>
#include <moppe/renderer/nhal_renderer.hh>

#include <world_reflection.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace moppe::nhal::core {
  using FrameBlock = shaders::uber::Frame;
  static_assert (sizeof (FrameBlock) == sizeof (shaders::sky::Frame));
  static_assert (sizeof (FrameBlock) == sizeof (shaders::resolve::Frame));

  inline plan_extent_t world_period (const spatial_extent_t& extent) {
    return plan (extent_value (extent)) * spatial_extent[u::m];
  }

  // The scene pass's targets: RGBA16F colour, RG16F motion, and reversed-Z
  // depth, culling back faces; what every scene program starts from.
  inline RenderPipelineDesc scene_target () {
    RenderPipelineDesc scene;
    scene.color_formats[0] = Format::rgba16_float;
    scene.color_formats[1] = Format::rg16_float;
    scene.color_count = 2;
    scene.depth_format = Format::d32_float;
    scene.cull = Cull::back;
    return scene;
  }

  // The sun's shadow atlas: depth alone, biased against acne.
  inline RenderPipelineDesc shadow_caster () {
    RenderPipelineDesc caster;
    caster.color_count = 0;
    caster.depth_format = Format::d32_float;
    caster.depth_compare = CompareOp::less_equal;
    caster.depth_bias = 2.0f;
    caster.slope_scaled_depth_bias = 2.0f;
    return caster;
  }

  inline std::array<float, 16> matrix (const Mat4& m) {
    std::array<float, 16> out;
    for (int i = 0; i < 16; ++i)
      out[i] = m.element (i);
    return out;
  }

  inline std::array<float, 4> lanes (const Vec3& v, float w = 0) {
    return { v[0], v[1], v[2], w };
  }

  inline std::array<float, 4> linear (DisplayColor c, float w = 0) {
    auto lin = [] (float x) { return std::pow (std::max (x, 0.0f), 2.2f); };
    return { lin (c.red), lin (c.green), lin (c.blue), w };
  }

  // Length of row `r`'s XYZ part in a column-major 4x4 projection matrix.
  inline float row_length (const Mat4& m, int r) {
    return std::sqrt (m.element (r) * m.element (r) +
                      m.element (4 + r) * m.element (4 + r) +
                      m.element (8 + r) * m.element (8 + r));
  }

  // The part of a transient upload from `bytes` on.
  inline Transient advanced (Transient slice, std::uint64_t bytes) {
    slice.data = static_cast<std::byte*> (slice.data) + bytes;
    slice.gpu_address += bytes;
    slice.size -= bytes;
    return slice;
  }

  // Eight-position zero-mean stratified N-Rooks jitter in scene pixels
  // ({±1, ±3, ±5, ±7}/16 in both axes), ordered so consecutive frames
  // alternate vertical sign and every four frames cover all quadrants.
  // Halves the cycle relative to 16-phase Halton(2,3) to curb low-frequency
  // pulsing on subpixel grazing edges.
  inline constexpr std::array<std::array<float, 2>, 8> temporal_jitter { {
    { 0.0625f, -0.1875f },
    { -0.3125f, 0.3125f },
    { -0.1875f, -0.3125f },
    { 0.3125f, 0.0625f },
    { -0.4375f, -0.0625f },
    { 0.1875f, 0.4375f },
    { 0.4375f, -0.4375f },
    { -0.0625f, 0.1875f },
  } };

  // World-supplied global-illumination and elevation metadata bound by the
  // core frame/scene passes; an empty struct falls back to open sky.
  struct WorldLighting {
    terrain::SurfaceElevation sea_level {};
    terrain::ElevationChange land_relief {};
    std::array<float, 4> world_gi {};
    Texture sky_gi {};
    Texture horizon_a {};
    Texture horizon_b {};
    Texture canopy_closure {};
  };

  // -- resources the game holds -------------------------------------------

  struct NhalTexture final : render::Texture,
                             std::enable_shared_from_this<NhalTexture> {
    std::weak_ptr<Device> device;
    nhal::Texture handle;
    ~NhalTexture () override {
      if (const std::shared_ptr<Device> d = device.lock ())
        d->destroy (handle);
    }
  };

  struct MeshBounds {
    position_t centre {};
    displacement_t half_extent {};
    bool visible (const Mat4& clip_from_local) const;
  };

  struct NhalMesh final : render::Mesh, std::enable_shared_from_this<NhalMesh> {
    std::weak_ptr<Device> device;
    Buffer vertices, indices;
    IndexType index_type = IndexType::uint32;
    MeshBounds bounds;
    RayProxy rays;
    bool wind = false;
    std::vector<render::DrawList::Run> runs;
    ~NhalMesh () override {
      if (const std::shared_ptr<Device> d = device.lock ()) {
        if (indices)
          d->destroy (indices);
        if (vertices)
          d->destroy (vertices);
      }
    }
  };

  struct NhalGlyphSet final : render::GlyphSet {
    std::weak_ptr<Device> device;
    Buffer curves, bands;
    ~NhalGlyphSet () override {
      if (const std::shared_ptr<Device> d = device.lock ()) {
        d->destroy (curves);
        d->destroy (bands);
      }
    }
  };

  // Glyphs placed in the world, a buffer of quads for each glyph set:
  // Direct3D's instance index does not count from a draw's first
  // instance, so runs cannot share one.
  struct NhalWorldText final : render::WorldText {
    struct Run {
      render::GlyphSetPtr glyphs;
      Buffer quads;
      std::uint32_t count = 0;
    };
    std::weak_ptr<Device> device;
    std::vector<Run> runs;
    ~NhalWorldText () override {
      if (const std::shared_ptr<Device> d = device.lock ()) {
        for (const Run& run : runs)
          d->destroy (run.quads);
      }
    }
  };

  // Box-filter RGBA8 pixels in linear light across `desc.mip_levels`.
  void upload_rgba (Device& device,
                    Texture texture,
                    const TextureDesc& desc,
                    std::span<const std::uint8_t> pixels,
                    std::span<const std::vector<std::uint8_t>> mips = {});

  render::TexturePtr create_texture (const std::shared_ptr<Device>& device,
                                     const render::TextureDesc& desc,
                                     const void* pixels);

  render::MeshPtr create_mesh (const std::shared_ptr<Device>& device,
                               const render::DrawList& recorded,
                               bool collect_rays = false);
  render::MeshPtr create_mesh (const std::shared_ptr<Device>& device,
                               const render::IndexedMesh& indexed,
                               bool collect_rays = false);

  render::GlyphSetPtr create_glyph_set (const std::shared_ptr<Device>& device,
                                        const render::SlugGlyphData& data);

  render::WorldTextPtr create_world_text (const std::shared_ptr<Device>& device,
                                          const render::TextList& text);
}

#endif
