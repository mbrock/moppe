#ifndef MOPPE_RENDER_TYPES_HH
#define MOPPE_RENDER_TYPES_HH

#include <moppe/gfx/math.hh>

#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

namespace moppe {
  namespace render {
    // Primitive topologies accepted by the recording API.  Everything
    // is triangulated (or line-expanded) at record time; backends only
    // ever see triangles.
    enum class Prim {
      Triangles,
      TriangleStrip,
      TriangleFan,
      Quads,
      QuadStrip,
      Polygon, // convex, fan-triangulated
      Lines,
      LineStrip
    };

    struct PackedRgba8 {
      uint8_t r, g, b, a;

      PackedRgba8 () : r (255), g (255), b (255), a (255) {}
      PackedRgba8 (float rf, float gf, float bf, float af = 1.0f)
          : r (quantize (rf)), g (quantize (gf)), b (quantize (bf)),
            a (quantize (af)) {}

      static uint8_t quantize (float x) {
        if (x <= 0)
          return 0;
        if (x >= 1)
          return 255;
        return (uint8_t)(x * 255.0f + 0.5f);
      }
    };

    // What a lit surface is made of beyond its colour, as a Principled
    // BSDF has it: how metallic and how rough, how much clear coat lies
    // over it, and the sheen of cloth. All zero, as a draw list has it
    // until told otherwise, is the plain shading draw lists always had;
    // a material sets the top bit of `a` to say it is one.
    struct Surface {
      // Mapped skin is always dielectric. Its metallic byte carries
      // the fraction of light passing through thin tissue instead.
      uint8_t metallic = 0, roughness = 0, coat = 0, a = 0;

      static Surface
      of (float metallic, float roughness, float coat, float sheen) {
        Surface s;
        s.metallic = PackedRgba8::quantize (metallic);
        s.roughness = PackedRgba8::quantize (roughness);
        s.coat = PackedRgba8::quantize (coat);
        s.a = static_cast<uint8_t> (128 +
                                    PackedRgba8::quantize (sheen) * 127 / 255);
        return s;
      }
    };

    // One streamed vertex; layout is mirrored by the shaders.
    struct Vertex {
      float px, py, pz;
      float nx, ny, nz;
      float u, v;
      PackedRgba8 color;
      // 1 = lit, 0 = emissive. 2..255 is lit and (lit - 2) / 253
      // surface water on mapped swatches, wear on a weathered film.
      uint8_t lit;
      uint8_t fogged; // haze in bit 0, coat roughness in bits 1..7
      // 0..255 lean with the gust on plain vertices; on material vertices
      // (surface.a & 128), baked ambient occlusion darkness (0 = open).
      uint8_t wind;
      // Foliage shake on plain vertices. On material vertices this is
      // the SurfaceDetail selector, or 255 for a dedicated relief tile.
      uint8_t flutter;
      Surface surface;
    };
    static_assert (sizeof (Vertex) == 44, "streamed vertex is 44 bytes");

    // Per-run fixed-function-ish state.  Kept tiny on purpose: it maps
    // to a handful of precompiled pipeline/depth-stencil objects.
    struct DrawState {
      bool blend;         // src-alpha / one-minus-src-alpha
      bool glass = false; // composite this model finish after opaque geometry
      // Exact cell values on a map or ground surface. Nearest sampling,
      // no lighting or haze, alpha below one half leaves a hole in depth.
      bool raster = false;
      // Unlit, blended picture and vertex tint with optional haze.
      // SpriteBatch supplies no material, cutout or depth writes.
      bool sprite = false;
      // Opaque lining under a roof. Ambient visibility measures how much
      // of the open sky the portals admit at each vertex.
      bool enclosed = false;
      bool additive; // src-alpha / one: glow that sums to white
      bool depth_test;
      bool depth_write;
      bool cull; // back faces, CCW front

      DrawState ()
          : blend (false), additive (false), depth_test (true),
            depth_write (true), cull (true) {}

      bool operator== (const DrawState&) const = default;
      // Triangle-only consumers cannot see a texture's cutouts.
      bool opaque () const {
        return depth_write && !glass && !blend && !additive && !raster;
      }
    };

    enum class TextureFormat { RGBA8, RGB8 /* expanded on upload */ };
    enum class TextureEncoding { SRGB, Linear };
    enum class TextureFilter { Nearest, Linear, Mipmap };
    enum class TextureWrap { Repeat, Clamp };

    struct TextureDesc {
      int width = 0;
      int height = 0;
      TextureFormat format = TextureFormat::RGBA8;
      TextureFilter filter = TextureFilter::Linear;
      TextureWrap wrap = TextureWrap::Repeat;
      float max_anisotropy = 1.0f;
      // Optional prefiltered RGBA levels, borrowed during create_texture.
      std::span<const std::vector<std::uint8_t>> mips {};
      TextureEncoding encoding = TextureEncoding::SRGB;
    };

    // Opaque backend resources.
    class Texture {
    public:
      virtual ~Texture () {}
      int width = 0;
      int height = 0;
    };

    class Mesh {
    public:
      virtual ~Mesh () {}
    };

    // Slug outline data uploaded once by Renderer::create_glyph_set: the
    // curve and band buffers of render/slug.hh.
    class GlyphSet {
    public:
      virtual ~GlyphSet () {}
    };

    // Slug glyphs placed in the world and uploaded once by
    // Renderer::create_world_text.
    class WorldText {
    public:
      virtual ~WorldText () {}
    };

    typedef std::shared_ptr<Texture> TexturePtr;
    typedef std::shared_ptr<Mesh> MeshPtr;
    typedef std::shared_ptr<GlyphSet> GlyphSetPtr;
    typedef std::shared_ptr<WorldText> WorldTextPtr;

    // One placed Slug glyph, the instance a backend expands into a quad;
    // mirrored by MoppeGlyphQuad in the Metal shader types.  The glyph's
    // em-space point (u, v) lands at origin + u * axis_x + v * axis_y in the
    // draw's target space, so a quad may be scaled, rotated, or sheared.
    // The HUD reads only x and y; text in the world places all three, in
    // metres (TextList::place).
    struct alignas (16) GlyphQuad {
      float origin[4]; // w: coverage filter width in pixels (1 is crisp)
      float axis_x[4];
      float axis_y[4];
      float
        bounds[4];    // the glyph's exact em bounds: min x, min y, max x, max y
      float color[4]; // straight-alpha display RGBA
      // Band offset, horizontal bands, vertical bands, and placement:
      // 0 paint, 1 standing label, 2 emissive surface.
      uint32_t glyph[4];
    };
    static_assert (sizeof (GlyphQuad) == 96, "glyph quad is 96 bytes");
  }
}

#endif
