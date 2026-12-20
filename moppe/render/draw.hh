#ifndef MOPPE_RENDER_DRAW_HH
#define MOPPE_RENDER_DRAW_HH

#include <moppe/color.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/render/types.hh>

#include <cassert>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace moppe {
  namespace render {
    // Immediate-mode recorder: the port of glBegin/glEnd, the matrix
    // stack, glColor, and the glutSolid* primitives.  Vertices are
    // transformed to world space on the CPU at record time (normals by
    // the inverse-transpose, then normalized, matching fixed-function
    // GL with GL_NORMALIZE).  Consecutive geometry with identical
    // state/texture coalesces into a single run; backends replay the
    // runs from one streamed vertex buffer.
    //
    // The same recorder bakes retained meshes: record once, hand to
    // Renderer::create_mesh.
    class DrawList {
    public:
      struct Run {
        DrawState state;
        const Texture* texture; // null = untextured (white)
        uint32_t first;         // vertex offset
        uint32_t count;
      };

      DrawList ();

      // Streamed scenes may anchor their vertices near the camera to
      // preserve millimetre details far from the world origin. Callers
      // still draw in world coordinates. HUD and baked meshes use zero.
      void clear (position_t origin = {});
      position_t origin () const {
        return m_origin;
      }

      // A child inherits the transform and all drawing attributes. Pop
      // restores both. An independent object inherits only placement.
      void push ();
      void pop ();
      class Object {
      public:
        explicit Object (DrawList& list);
        ~Object ();
        Object (const Object&) = delete;
        Object& operator= (const Object&) = delete;

      private:
        DrawList& m_list;
        int m_depth;
      };

      void load_identity ();
      void translate (const Vec3& v);
      void translate (float x, float y, float z);
      // Typed: move the origin by an offset in the current frame, or (on
      // an identity stack, as the world's draws start) to a place.
      void translate (const displacement_t& offset);
      void translate (const position_t& place);
      void rotate (radians_t angle, const Vec3& axis);
      void rotate (radians_t angle, float ax, float ay, float az);
      void rotate (radians_t angle, const direction_t& axis);
      void scale (const Vec3& v);
      void scale (float x, float y, float z);
      // The same factor on every axis.
      void scale (scale_factor_t factor);
      void mult (const Mat4& m);
      const Mat4& matrix () const {
        return m_stack[m_top];
      }

      // -- attribute / state -------------------------------------------
      void color (float r, float g, float b, float a = 1.0f);
      void color (DisplayColor c, float a = 1.0f);
      void color (DisplayColor c, proportion_t opacity);
      void lit (bool on);
      void fogged (bool on);
      bool fogged () const {
        return m_style.fogged;
      }
      // Subsequent lit vertices are a weathered film (the boat's
      // plywood) worn this much, 0..1, its coordinates in metres in the
      // uv; negative, the default, they are not.
      void worn (float wear);
      void worn (proportion_t wear);
      // How much of the gust's lean subsequent vertices take (0 = anchored,
      // 1 = full amplitude). Grows with height up a plant.
      void wind (proportion_t w);
      // How much of the bough-and-leaf shake they take. Grows with distance
      // out from the stem, so the two weights together say where on the
      // plant a vertex sits and the vertex shader needs no other clue.
      void flutter (proportion_t w);
      // Baked ambient visibility on material vertices: 1 fully open to
      // indirect sky light (the default), 0 deep in a crevice.
      void occlusion (proportion_t visibility);
      // Relief tiles store a grey albedo in R and two signed slopes in GB.
      void set_texture (const Texture* t, bool relief = false);
      // On material vertices only. Set after binding the atlas;
      // a texture change resets this, and relief tiles take priority.
      void surface_detail (SurfaceDetail id);
      // What subsequent lit vertices are made of; plain () goes back to
      // the draw list's own shading.
      void material (float metallic,
                     float roughness,
                     float coat,
                     float sheen = 0.0f);
      void material (proportion_t metallic,
                     proportion_t roughness,
                     proportion_t coat,
                     proportion_t sheen,
                     proportion_t coat_roughness = 0.03f * proportion[one]);
      void plain ();
      void normal (const Vec3& n);
      void normal (const direction_t& n);
      void uv (float u, float v);
      void state (const DrawState& s);
      DrawState& state () {
        assert (!m_in_begin);
        return m_style.pipeline;
      }

      // -- geometry ----------------------------------------------------
      // Space for a single run, before and after triangulation.
      void reserve_quads (std::size_t count);
      void begin (Prim p);
      void vertex (const Vec3& v);
      void vertex (float x, float y, float z = 0.0f);
      // Typed: a point of the model, as its offset from the frame's
      // origin, or a place in the world (with the frame at the world's).
      void vertex (const displacement_t& offset);
      void vertex (const position_t& place);
      // Pack one vertex with the current transform and attributes for
      // an indexed mesh. Does not append anything to the recorder.
      Vertex pack_vertex (const displacement_t& offset);

      // Capture a single indexed draw. Vary position, direction and
      // colour per vertex without mutating the recorder or recomputing
      // its inverse transpose. The snapshot survives a pop or clear.
      struct VertexWriter {
        Mat4 model;
        NormalMat normals;
        Vertex attributes;

        Vertex pack (const displacement_t& at,
                     const direction_t& normal,
                     PackedRgba8 colour) const {
          auto vertex = attributes;
          vertex.color = colour;
          return placed (vertex,
                         model.transform_point (displacement_value (at)),
                         normals.apply (direction_value (normal)));
        }
      };
      VertexWriter vertex_writer ();
      void end ();

      // Solid primitives, matching the glutSolid* conventions:
      // cube centered at origin; lat/long sphere; cone along +Z with
      // its base at z=0 (closed); torus around the Z axis where
      // `inner` is the tube radius and `outer` the spine radius.
      void cube (float size);
      void sphere (float radius, int slices, int stacks);
      void cone (float base, float height, int slices, int stacks);
      void torus (float inner, float outer, int sides, int rings);
      // The same in metres: a cube's edge, a sphere's radius, a cone's
      // base radius and height, a torus's tube and spine radii.
      void cube (meters_t size);
      void sphere (meters_t radius, int slices, int stacks);
      void cone (meters_t base, meters_t height, int slices, int stacks);
      void torus (meters_t inner, meters_t outer, int sides, int rings);

      // 2D convenience for the HUD (records in the z=0 plane): a thick
      // line segment as a quad.  Endpoints honor the matrix stack; width
      // is measured after transformation in final HUD coordinates.
      void line (float x0, float y0, float x1, float y1, float width);

      // Splice another recorded list into this one verbatim: a bulk
      // vertex copy plus run fixups, no re-transformation.  This is how
      // geometry baked once (e.g. the static parts of the HUD) replays
      // per frame without paying record cost again.  The other list's
      // vertices change origin if necessary. The matrix stack does
      // not apply. Adjacent compatible runs coalesce.
      void append (const DrawList& baked);

      // Append already packed, indexed triangles in the current state.
      // Shared vertices only need the matrix and material work once.
      void append_triangles (std::span<const Vertex> vertices,
                             std::span<const std::uint16_t> corners);

      // For retained solids whose surfaces own their depth. Group opaque
      // triangles by material, preserving the order of deferred glass.
      void batch_static_materials ();

      // Trace local ambient visibility once on an opaque static assembly.
      // The material's AO byte is interpolated by the ordinary scene pass.
      // Each optional disk slot holds one assembly. Geometry and reach
      // must match before we can reuse its darkness bytes.
      class Occlusion;
      void bake_ambient_occlusion (meters_t reach,
                                   const std::string& slot = {},
                                   bool parallel = true);

      // -- results -----------------------------------------------------
      const std::vector<Vertex>& vertices () const {
        return m_vertices;
      }
      const std::vector<Run>& runs () const {
        return m_runs;
      }
      bool empty () const {
        return m_vertices.empty ();
      }

    private:
      friend class DrawBatch;
      void reset_object ();
      void emit_line (const Vertex& a, const Vertex& b, float width);
      void flush_run_state ();
      static Vertex placed (Vertex v, const Vec3& p, const Vec3& n) {
        v.px = p[0];
        v.py = p[1];
        v.pz = p[2];
        v.nx = n[0];
        v.ny = n[1];
        v.nz = n[2];
        return v;
      }
      Vertex attributes () const;
      Vertex make_vertex (float x, float y, float z);
      const NormalMat& normal_matrix ();
      const Vec3& world_normal ();

      static const int MAX_DEPTH = 32;
      Mat4 m_stack[MAX_DEPTH];
      position_t m_origin {};
      int m_top;
      NormalMat m_normal_mat;
      bool m_normal_dirty;

      Vec3 m_world_normal; // current normal through the normal matrix
      bool m_world_normal_dirty;
      struct Style {
        PackedRgba8 color;
        Vec3 normal { 0, 0, 1 };
        float u = 0, v = 0;
        bool lit = true, fogged = true;
        uint8_t worn = 0, coat_roughness = 0;
        uint8_t wind = 0, flutter = 0, occlusion = 0;
        Surface surface;
        const Texture* texture = nullptr;
        bool relief = false;
        SurfaceDetail detail = SurfaceDetail::Plain;
        DrawState pipeline;
      };
      Style m_style;
      Style m_saved[MAX_DEPTH - 1];

      Prim m_prim;
      bool m_in_begin;
      std::vector<Vertex> m_prim_scratch;

      std::vector<Vertex> m_vertices;
      std::vector<Run> m_runs;
    };

    // Independent producers share storage and run coalescing, never a
    // mutable recorder state. Only next() gives out a writable list.
    class DrawBatch {
    public:
      void clear (position_t origin = {}) {
        m_list.clear (origin);
      }
      DrawList& next () {
        m_list.reset_object ();
        return m_list;
      }
      const DrawList& list () const {
        assert (!m_list.m_in_begin && m_list.m_top == 0);
        return m_list;
      }

    private:
      DrawList m_list;
    };

    // Retained triangles whose source already supplies the indices.
    // Run offsets and counts address corners, just as on a DrawList.
    struct IndexedMesh {
      std::vector<Vertex> vertices;
      std::vector<std::uint32_t> indices;
      std::vector<DrawList::Run> runs;
    };

    // Streamed vertices in a fixed order (e.g. a skinned character).
    // Only the indices persist, at a stable address for the renderer's
    // lifetime. Runs can omit hidden parts. A change of variant indicates
    // that previously hidden vertices may now be visible.
    struct DeformedMesh {
      std::span<const Vertex> vertices;
      std::span<const std::uint16_t> indices;
      std::span<const DrawList::Run> runs;
      position_t origin;
      std::uint32_t variant;
    };

    // A skinned mesh can stream into a renderer that knows only about
    // characters. The spans last for the duration of draw_deformed.
    class DeformedRenderer {
    public:
      virtual ~DeformedRenderer () = default;

      // Return false for the ordinary expanded draw-list path.
      virtual bool draw_deformed (const DeformedMesh&, std::uint64_t) {
        return false;
      }

      // A conservative world-space box test for skipping whole actors
      // before building their poses and immediate geometry.
      virtual bool in_scene (position_t, meters_t) const {
        return true;
      }
    };

    // CPU only. Can run on workers before a render-thread upload.
    IndexedMesh index_mesh (const DrawList& recorded);
  }
}

#endif
