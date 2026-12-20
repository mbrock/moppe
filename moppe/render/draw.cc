#include <moppe/render/draw.hh>

#include <moppe/profile.hh>
#include <moppe/render/vertex_table.hh>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <stdexcept>

namespace moppe {
  namespace render {
    IndexedMesh index_mesh (const DrawList& recorded) {
      MOPPE_PROFILE_ZONE ("mesh.pack");
      const auto& vertices = recorded.vertices ();
      IndexedMesh indexed;
      indexed.runs = recorded.runs ();
      VertexTable ids (vertices.size ());
      auto& unique = indexed.vertices;
      unique.reserve (vertices.size () / 2 + 1);
      indexed.indices.reserve (vertices.size ());
      // Match the complete shader input, including split normals, paint,
      // UVs, wind and wear. Vertex has no padding.
      for (const auto& v : vertices) {
        const auto id = ids.intern (v, unique.size (), [&] (std::uint32_t i) {
          return std::memcmp (&unique[i], &v, sizeof v) == 0;
        });
        if (id == unique.size ())
          unique.push_back (v);
        indexed.indices.push_back (id);
      }
      return indexed;
    }

    DrawList::DrawList ()
        : m_top (0), m_normal_dirty (true), m_world_normal_dirty (true),
          m_prim (Prim::Triangles), m_in_begin (false) {}

    void DrawList::reset_object () {
      assert (!m_in_begin && m_top == 0);
      m_top = 0;
      m_in_begin = false;
      load_identity ();
      m_style = {};
    }

    void DrawList::clear (position_t origin) {
      // A cancelled sprite batch can leave an unfinished primitive.
      m_in_begin = false;
      m_origin = origin;
      reset_object ();
      m_prim_scratch.clear ();
      m_vertices.clear ();
      m_runs.clear ();
    }

    // -- drawing scopes ------------------------------------------------

    DrawList::Object::Object (DrawList& list)
        : m_list (list), m_depth (list.m_top) {
      assert (!list.m_in_begin);
      list.push ();
      list.m_style = {};
      list.m_world_normal_dirty = true;
    }

    DrawList::Object::~Object () {
      assert (!m_list.m_in_begin && m_list.m_top == m_depth + 1);
      m_list.m_top = m_depth + 1;
      m_list.pop ();
    }

    void DrawList::push () {
      if (m_top + 1 >= MAX_DEPTH)
        throw std::overflow_error ("DrawList stack overflow");
      m_saved[m_top] = m_style;
      m_stack[m_top + 1] = m_stack[m_top];
      ++m_top;
    }

    void DrawList::pop () {
      if (m_top <= 0)
        throw std::underflow_error ("DrawList stack underflow");
      // Transforms can change between vertices, run bindings cannot.
      assert (!m_in_begin || (m_style.pipeline == m_saved[m_top - 1].pipeline &&
                              m_style.texture == m_saved[m_top - 1].texture));
      m_style = m_saved[--m_top];
      m_normal_dirty = m_world_normal_dirty = true;
    }

    void DrawList::load_identity () {
      m_stack[m_top] = Mat4::translation (-position_value (m_origin));
      m_normal_dirty = m_world_normal_dirty = true;
    }

    void DrawList::translate (const Vec3& v) {
      m_stack[m_top] = m_stack[m_top] * Mat4::translation (v);
      m_normal_dirty = m_world_normal_dirty = true;
    }

    void DrawList::translate (float x, float y, float z) {
      translate (Vec3 (x, y, z));
    }

    void DrawList::translate (const displacement_t& offset) {
      translate (displacement_value (offset));
    }

    void DrawList::translate (const position_t& place) {
      translate (position_value (place));
    }

    void DrawList::rotate (radians_t angle, const direction_t& axis) {
      rotate (angle, direction_value (axis));
    }

    void DrawList::rotate (radians_t angle, const Vec3& axis) {
      m_stack[m_top] = m_stack[m_top] * Mat4::rotation (angle, axis);
      m_normal_dirty = m_world_normal_dirty = true;
    }

    void DrawList::rotate (radians_t angle, float ax, float ay, float az) {
      rotate (angle, Vec3 (ax, ay, az));
    }

    void DrawList::scale (const Vec3& v) {
      m_stack[m_top] = m_stack[m_top] * Mat4::scaling (v);
      m_normal_dirty = m_world_normal_dirty = true;
    }

    void DrawList::scale (float x, float y, float z) {
      scale (Vec3 (x, y, z));
    }

    void DrawList::scale (scale_factor_t factor) {
      const float f = factor.numerical_value_in (one);
      scale (Vec3 (f, f, f));
    }

    void DrawList::mult (const Mat4& m) {
      m_stack[m_top] = m_stack[m_top] * m;
      m_normal_dirty = m_world_normal_dirty = true;
    }

    const NormalMat& DrawList::normal_matrix () {
      if (m_normal_dirty) {
        m_normal_mat = NormalMat::from (m_stack[m_top]);
        m_normal_dirty = false;
      }
      return m_normal_mat;
    }

    const Vec3& DrawList::world_normal () {
      // Normals are transformed lazily: recording runs of vertices
      // under one normal and one matrix (the common case by far) pays
      // for the inverse-transpose multiply and normalize once.
      if (m_world_normal_dirty) {
        m_world_normal = normal_matrix ().apply (m_style.normal);
        m_world_normal_dirty = false;
      }
      return m_world_normal;
    }

    // -- attributes ----------------------------------------------------

    void DrawList::color (float r, float g, float b, float a) {
      m_style.color = PackedRgba8 (r, g, b, a);
    }

    void DrawList::color (DisplayColor c, float a) {
      m_style.color = PackedRgba8 (c.red, c.green, c.blue, a);
    }

    void DrawList::color (DisplayColor c, proportion_t opacity) {
      color (c, opacity.numerical_value_in (one));
    }

    void DrawList::lit (bool on) {
      m_style.lit = on;
    }
    void DrawList::worn (float wear) {
      if (!std::isfinite (wear) || wear < 0.0f) {
        m_style.worn = 0;
        return;
      }
      m_style.worn =
        static_cast<uint8_t> (2 + std::lround (std::min (wear, 1.0f) * 253));
    }
    void DrawList::worn (proportion_t wear) {
      worn (wear.numerical_value_in (one));
    }
    void DrawList::fogged (bool on) {
      m_style.fogged = on;
    }
    void DrawList::wind (proportion_t w) {
      m_style.wind = PackedRgba8::quantize (w.numerical_value_in (one));
    }
    void DrawList::flutter (proportion_t w) {
      m_style.flutter = PackedRgba8::quantize (w.numerical_value_in (one));
    }
    void DrawList::occlusion (proportion_t visibility) {
      m_style.occlusion = static_cast<uint8_t> (
        255 - PackedRgba8::quantize (visibility.numerical_value_in (one)));
    }
    void DrawList::material (float metallic,
                             float roughness,
                             float coat,
                             float sheen) {
      m_style.coat_roughness = PackedRgba8::quantize (0.03f) >> 1;
      m_style.surface = Surface::of (metallic, roughness, coat, sheen);
    }
    void DrawList::material (proportion_t metallic,
                             proportion_t roughness,
                             proportion_t coat,
                             proportion_t sheen,
                             proportion_t coat_roughness) {
      material (metallic.numerical_value_in (one),
                roughness.numerical_value_in (one),
                coat.numerical_value_in (one),
                sheen.numerical_value_in (one));
      m_style.coat_roughness =
        PackedRgba8::quantize (coat_roughness.numerical_value_in (one)) >> 1;
    }
    void DrawList::plain () {
      m_style.surface = Surface ();
      m_style.coat_roughness = 0;
      m_style.occlusion = 0;
    }
    void DrawList::set_texture (const Texture* t, bool relief) {
      assert (!m_in_begin || t == m_style.texture);
      m_style.texture = t;
      m_style.relief = t && relief;
      m_style.detail = SurfaceDetail::Plain;
    }

    void DrawList::surface_detail (SurfaceDetail id) {
      m_style.detail = id;
    }

    void DrawList::normal (const Vec3& n) {
      const auto& old = m_style.normal;
      if (n[0] == old[0] && n[1] == old[1] && n[2] == old[2])
        return;
      m_style.normal = n;
      m_world_normal_dirty = true;
    }

    void DrawList::normal (const direction_t& n) {
      normal (direction_value (n));
    }

    void DrawList::uv (float u, float v) {
      m_style.u = u;
      m_style.v = v;
    }

    void DrawList::state (const DrawState& s) {
      assert (!m_in_begin || s == m_style.pipeline);
      m_style.pipeline = s;
    }

    // -- geometry ------------------------------------------------------

    Vertex DrawList::make_vertex (float x, float y, float z) {
      return placed (attributes (),
                     matrix ().transform_point (Vec3 (x, y, z)),
                     world_normal ());
    }

    DrawList::VertexWriter DrawList::vertex_writer () {
      return { matrix (), normal_matrix (), attributes () };
    }

    Vertex DrawList::attributes () const {
      Vertex v {};
      const auto& s = m_style;
      v.u = s.u;
      v.v = s.v;
      v.color = s.color;
      v.lit = s.lit ? std::max<uint8_t> (s.worn, 1) : 0;
      v.fogged = (s.coat_roughness << 1) | unsigned (s.fogged);
      v.wind = (s.surface.a & 128) != 0 ? s.occlusion : s.wind;
      v.flutter = (s.surface.a & 128)
                    ? (s.relief ? 255 : static_cast<uint8_t> (s.detail))
                    : s.flutter;
      v.surface = s.surface;
      return v;
    }

    void DrawList::flush_run_state () {
      // Open a new run unless the current one matches state+texture.
      if (!m_runs.empty ()) {
        Run& r = m_runs.back ();
        if (r.state == m_style.pipeline && r.texture == m_style.texture)
          return;
        if (r.count == 0) {
          // Empty run: just retarget it.
          r.state = m_style.pipeline;
          r.texture = m_style.texture;
          return;
        }
      }
      Run r;
      r.state = m_style.pipeline;
      r.texture = m_style.texture;
      r.first = (uint32_t)m_vertices.size ();
      r.count = 0;
      m_runs.push_back (r);
    }

    void DrawList::append_triangles (std::span<const Vertex> vertices,
                                     std::span<const std::uint16_t> corners) {
      assert (!m_in_begin && corners.size () % 3 == 0);
      if (corners.empty ())
        return;
      flush_run_state ();
      for (const auto i : corners) {
        assert (i < vertices.size ());
        m_vertices.push_back (vertices[i]);
      }
      m_runs.back ().count += static_cast<std::uint32_t> (corners.size ());
    }

    void DrawList::append (const DrawList& baked) {
      assert (!m_in_begin);
      const uint32_t base = (uint32_t)m_vertices.size ();
      m_vertices.insert (
        m_vertices.end (), baked.m_vertices.begin (), baked.m_vertices.end ());
      const Vec3 delta = displacement_value (baked.m_origin - m_origin);
      if (length2 (delta) > 0) {
        for (auto& v : std::span (m_vertices).subspan (base)) {
          v.px += delta[0];
          v.py += delta[1];
          v.pz += delta[2];
        }
      }
      for (const Run& r : baked.m_runs) {
        if (r.count == 0)
          continue;
        if (!m_runs.empty ()) {
          Run& b = m_runs.back ();
          if (b.state == r.state && b.texture == r.texture &&
              b.first + b.count == base + r.first) {
            b.count += r.count;
            continue;
          }
        }
        Run nr = r;
        nr.first += base;
        m_runs.push_back (nr);
      }
    }

    void DrawList::batch_static_materials () {
      assert (!m_in_begin);
      if (m_runs.size () < 2)
        return;

      std::vector<std::vector<Run>> groups;
      std::vector<Run> glass;
      for (const Run& run : m_runs) {
        if (run.state.glass) {
          glass.push_back (run);
          continue;
        }
        if (run.state.blend || run.state.additive || !run.state.depth_test ||
            !run.state.depth_write)
          return;
        auto group =
          std::find_if (groups.begin (), groups.end (), [&] (const auto& g) {
            return run.state == g.front ().state &&
                   run.texture == g.front ().texture;
          });
        if (group == groups.end ())
          groups.push_back ({ run });
        else
          group->push_back (run);
      }
      groups.push_back (std::move (glass));
      std::vector<Vertex> source = std::move (m_vertices);
      m_vertices.clear ();
      m_vertices.reserve (source.size ());
      m_runs.clear ();
      for (const auto& group : groups)
        for (const Run& r : group) {
          if (m_runs.empty () || m_runs.back ().state != r.state ||
              m_runs.back ().texture != r.texture)
            m_runs.push_back ({ r.state,
                                r.texture,
                                static_cast<uint32_t> (m_vertices.size ()),
                                0 });
          const auto first = source.begin () + r.first;
          m_vertices.insert (m_vertices.end (), first, first + r.count);
          m_runs.back ().count += r.count;
        }
    }

    void DrawList::reserve_quads (std::size_t count) {
      m_prim_scratch.reserve (4 * count);
      m_vertices.reserve (6 * count);
      m_runs.reserve (1);
    }

    void DrawList::begin (Prim p) {
      assert (!m_in_begin);
      m_in_begin = true;
      m_prim = p;
      m_prim_scratch.clear ();
    }

    void DrawList::vertex (const Vec3& v) {
      vertex (v[0], v[1], v[2]);
    }

    void DrawList::vertex (float x, float y, float z) {
      assert (m_in_begin);
      m_prim_scratch.push_back (make_vertex (x, y, z));
    }

    Vertex DrawList::pack_vertex (const displacement_t& offset) {
      const auto& p = displacement_value (offset);
      return make_vertex (p[0], p[1], p[2]);
    }

    void DrawList::vertex (const displacement_t& offset) {
      vertex (displacement_value (offset));
    }

    void DrawList::vertex (const position_t& place) {
      vertex (position_value (place));
    }

    void DrawList::end () {
      assert (m_in_begin);
      m_in_begin = false;

      const std::vector<Vertex>& s = m_prim_scratch;
      const size_t n = s.size ();
      if (n == 0)
        return;

      flush_run_state ();

      // Triangulate in bulk, append with plain push_backs (or one range
      // copy), and account for the run at the end.  This path is
      // per-vertex-hot for the whole immediate-mode HUD, so no per-vertex
      // bookkeeping.
      std::vector<Vertex>& out = m_vertices;
      const size_t start = out.size ();

      // The first batch of an already triangulated mesh can own the
      // recording buffer. Keep any existing capacity for repeated draws.
      if (m_prim == Prim::Triangles && start == 0 && n > out.capacity ()) {
        out.swap (m_prim_scratch);
        out.resize (n - n % 3);
        m_runs.back ().count += std::uint32_t (out.size ());
        return;
      }

      size_t need = 0;
      switch (m_prim) {
      case Prim::Triangles:
        need = n - n % 3;
        break;
      case Prim::TriangleStrip:
      case Prim::TriangleFan:
      case Prim::Polygon:
        need = n >= 3 ? (n - 2) * 3 : 0;
        break;
      case Prim::Quads:
        need = (n / 4) * 6;
        break;
      case Prim::QuadStrip:
        need = n >= 4 ? ((n - 2) / 2) * 6 : 0;
        break;
      case Prim::Lines:
        need = (n / 2) * 6;
        break;
      case Prim::LineStrip:
        need = n >= 2 ? (n - 1) * 6 : 0;
        break;
      }
      const size_t required = start + need;
      if (required > out.capacity ()) {
        // Preserve amortized growth across begin/end batches.  Reserving the
        // exact batch size here made compound meshes copy every vertex built
        // so far for each new branch or leaf primitive.
        size_t capacity = required;
        if (out.capacity () <= out.max_size () / 2)
          capacity = std::max (required, out.capacity () * 2);
        out.reserve (capacity);
      }

      switch (m_prim) {
      case Prim::Triangles:
        out.insert (out.end (), s.begin (), s.begin () + (n - n % 3));
        break;

      case Prim::TriangleStrip:
        for (size_t i = 0; i + 2 < n; ++i) {
          // Flip odd triangles to keep winding consistent.
          if (i % 2 == 0) {
            out.push_back (s[i]);
            out.push_back (s[i + 1]);
          } else {
            out.push_back (s[i + 1]);
            out.push_back (s[i]);
          }
          out.push_back (s[i + 2]);
        }
        break;

      case Prim::TriangleFan:
      case Prim::Polygon:
        for (size_t i = 1; i + 1 < n; ++i) {
          out.push_back (s[0]);
          out.push_back (s[i]);
          out.push_back (s[i + 1]);
        }
        break;

      case Prim::Quads:
        for (size_t i = 0; i + 3 < n; i += 4) {
          out.push_back (s[i]);
          out.push_back (s[i + 1]);
          out.push_back (s[i + 2]);
          out.push_back (s[i]);
          out.push_back (s[i + 2]);
          out.push_back (s[i + 3]);
        }
        break;

      case Prim::QuadStrip:
        // Quad k is vertices (2k, 2k+1, 2k+3, 2k+2) in GL order.
        for (size_t i = 0; i + 3 < n; i += 2) {
          out.push_back (s[i]);
          out.push_back (s[i + 1]);
          out.push_back (s[i + 3]);
          out.push_back (s[i]);
          out.push_back (s[i + 3]);
          out.push_back (s[i + 2]);
        }
        break;

      case Prim::Lines:
        for (size_t i = 0; i + 1 < n; i += 2)
          emit_line (s[i], s[i + 1], 1.5f);
        break;

      case Prim::LineStrip:
        for (size_t i = 0; i + 1 < n; ++i)
          emit_line (s[i], s[i + 1], 1.5f);
        break;
      }

      m_runs.back ().count += (uint32_t)(out.size () - start);
      m_prim_scratch.clear ();
    }

    void DrawList::emit_line (const Vertex& p0, const Vertex& p1, float w) {
      float dx = p1.px - p0.px, dy = p1.py - p0.py;
      const float len = std::sqrt (dx * dx + dy * dy);
      if (len < 1e-6f)
        return;
      const float hw = w * 0.5f / len;
      const float ox = -dy * hw, oy = dx * hw;

      Vertex a = p0, b = p1, c = p1, d = p0;
      a.px += ox;
      a.py += oy;
      b.px += ox;
      b.py += oy;
      c.px -= ox;
      c.py -= oy;
      d.px -= ox;
      d.py -= oy;

      // Callers (end() and line()) account these into the current run.
      m_vertices.push_back (a);
      m_vertices.push_back (b);
      m_vertices.push_back (c);
      m_vertices.push_back (a);
      m_vertices.push_back (c);
      m_vertices.push_back (d);
    }

    void DrawList::line (float x0, float y0, float x1, float y1, float w) {
      // Transform the endpoints before expanding the line.  This keeps
      // its width in final HUD coordinates and, crucially, makes direct
      // lines obey the same safe-area/layout transforms as vertex-based
      // geometry.
      flush_run_state ();
      const size_t start = m_vertices.size ();
      emit_line (make_vertex (x0, y0, 0), make_vertex (x1, y1, 0), w);
      m_runs.back ().count += (uint32_t)(m_vertices.size () - start);
    }

    // -- solid primitives ----------------------------------------------
    //
    // Unit meshes are generated once per distinct parameter set and
    // cached as raw triangles (position + normal); recording an
    // instance transforms them by the current matrix.

    namespace {
      struct SolidVert {
        Vec3 p, n;
      };
      typedef std::vector<SolidVert> SolidMesh;

      void tri (SolidMesh& m,
                const SolidVert& a,
                const SolidVert& b,
                const SolidVert& c) {
        m.push_back (a);
        m.push_back (b);
        m.push_back (c);
      }

      SolidMesh make_cube () {
        SolidMesh m;
        static const float f[6][3] = {
          { 1, 0, 0 },  { -1, 0, 0 }, { 0, 1, 0 },
          { 0, -1, 0 }, { 0, 0, 1 },  { 0, 0, -1 }
        };
        for (int i = 0; i < 6; ++i) {
          const Vec3 n (f[i][0], f[i][1], f[i][2]);
          // Build a tangent frame per face.
          const Vec3 u =
            (std::fabs (n[1]) > 0.9f) ? Vec3 (1, 0, 0) : Vec3 (0, 1, 0);
          const Vec3 s = normalized (cross (n, u));
          const Vec3 t = cross (n, s);
          const Vec3 c = n * 0.5f;
          SolidVert v00 = { c - s * 0.5f - t * 0.5f, n };
          SolidVert v10 = { c + s * 0.5f - t * 0.5f, n };
          SolidVert v11 = { c + s * 0.5f + t * 0.5f, n };
          SolidVert v01 = { c - s * 0.5f + t * 0.5f, n };
          tri (m, v00, v10, v11);
          tri (m, v00, v11, v01);
        }
        return m;
      }

      SolidMesh make_sphere (int slices, int stacks) {
        SolidMesh m;
        for (int i = 0; i < stacks; ++i) {
          const radians_t a0 = (PI * (float)i / stacks - PI / 2) * u::rad;
          const radians_t a1 = (PI * (float)(i + 1) / stacks - PI / 2) * u::rad;
          for (int j = 0; j < slices; ++j) {
            const radians_t b0 = (PI2 * (float)j / slices) * u::rad;
            const radians_t b1 = (PI2 * (float)(j + 1) / slices) * u::rad;
            const Vec3 p00 (libm::cos (a0) * libm::cos (b0),
                            libm::sin (a0),
                            libm::cos (a0) * libm::sin (b0));
            const Vec3 p10 (libm::cos (a0) * libm::cos (b1),
                            libm::sin (a0),
                            libm::cos (a0) * libm::sin (b1));
            const Vec3 p01 (libm::cos (a1) * libm::cos (b0),
                            libm::sin (a1),
                            libm::cos (a1) * libm::sin (b0));
            const Vec3 p11 (libm::cos (a1) * libm::cos (b1),
                            libm::sin (a1),
                            libm::cos (a1) * libm::sin (b1));
            SolidVert v00 = { p00, p00 }, v10 = { p10, p10 };
            SolidVert v01 = { p01, p01 }, v11 = { p11, p11 };
            tri (m, v00, v11, v10);
            tri (m, v00, v01, v11);
          }
        }
        return m;
      }

      SolidMesh make_cone (int slices, int stacks) {
        // Unit cone: base radius 1 at z=0, apex at z=1, closed base.
        SolidMesh m;
        // Side normal: for a cone the slope normal is
        // normalize(cos(b), sin(b), r/h) with r/h = 1 here.
        const float nz = 1.0f / std::sqrt (2.0f);
        for (int i = 0; i < stacks; ++i) {
          const float z0 = (float)i / stacks;
          const float z1 = (float)(i + 1) / stacks;
          const float r0 = 1.0f - z0, r1 = 1.0f - z1;
          for (int j = 0; j < slices; ++j) {
            const radians_t b0 = (PI2 * (float)j / slices) * u::rad;
            const radians_t b1 = (PI2 * (float)(j + 1) / slices) * u::rad;
            const Vec3 n0 (libm::cos (b0) * nz, libm::sin (b0) * nz, nz);
            const Vec3 n1 (libm::cos (b1) * nz, libm::sin (b1) * nz, nz);
            SolidVert v00 = {
              Vec3 (r0 * libm::cos (b0), r0 * libm::sin (b0), z0), n0
            };
            SolidVert v10 = {
              Vec3 (r0 * libm::cos (b1), r0 * libm::sin (b1), z0), n1
            };
            SolidVert v01 = {
              Vec3 (r1 * libm::cos (b0), r1 * libm::sin (b0), z1), n0
            };
            SolidVert v11 = {
              Vec3 (r1 * libm::cos (b1), r1 * libm::sin (b1), z1), n1
            };
            tri (m, v00, v10, v11);
            tri (m, v00, v11, v01);
          }
        }
        // Base cap at z=0, normal -z.
        const Vec3 bn (0, 0, -1);
        for (int j = 0; j < slices; ++j) {
          const radians_t b0 = (PI2 * (float)j / slices) * u::rad;
          const radians_t b1 = (PI2 * (float)(j + 1) / slices) * u::rad;
          SolidVert c = { Vec3 (0, 0, 0), bn };
          SolidVert e0 = { Vec3 (libm::cos (b0), libm::sin (b0), 0), bn };
          SolidVert e1 = { Vec3 (libm::cos (b1), libm::sin (b1), 0), bn };
          tri (m, c, e0, e1);
        }
        return m;
      }

      SolidMesh make_torus (float inner, float outer, int sides, int rings) {
        // GLUT convention: `inner` is the tube radius, `outer` the
        // spine radius; the torus wraps the Z axis.  Not unit-cached:
        // the two radii shape the mesh, so bake them in.
        SolidMesh m;
        for (int i = 0; i < rings; ++i) {
          const radians_t a0 = (PI2 * (float)i / rings) * u::rad;
          const radians_t a1 = (PI2 * (float)(i + 1) / rings) * u::rad;
          for (int j = 0; j < sides; ++j) {
            const radians_t b0 = (PI2 * (float)j / sides) * u::rad;
            const radians_t b1 = (PI2 * (float)(j + 1) / sides) * u::rad;

            struct Gen {
              static SolidVert
              at (radians_t a, radians_t b, float inr, float outr) {
                const Vec3 spine (libm::cos (a), libm::sin (a), 0);
                const Vec3 n =
                  spine * libm::cos (b) + Vec3 (0, 0, 1) * libm::sin (b);
                SolidVert v = { spine * outr + n * inr, n };
                return v;
              }
            };

            SolidVert v00 = Gen::at (a0, b0, inner, outer);
            SolidVert v10 = Gen::at (a1, b0, inner, outer);
            SolidVert v01 = Gen::at (a0, b1, inner, outer);
            SolidVert v11 = Gen::at (a1, b1, inner, outer);
            tri (m, v00, v10, v11);
            tri (m, v00, v11, v01);
          }
        }
        return m;
      }
    }

    namespace {
      // Record a cached solid through the normal begin/end path; the
      // caller sets up any pre-scale on the matrix stack.
      void record_solid (DrawList& dl, const SolidMesh& mesh) {
        dl.begin (Prim::Triangles);
        for (size_t i = 0; i < mesh.size (); ++i) {
          dl.normal (mesh[i].n);
          dl.vertex (mesh[i].p);
        }
        dl.end ();
      }
    }

    void DrawList::cube (meters_t size) {
      cube (meters_value (size));
    }

    void DrawList::sphere (meters_t radius, int slices, int stacks) {
      sphere (meters_value (radius), slices, stacks);
    }

    void
    DrawList::cone (meters_t base, meters_t height, int slices, int stacks) {
      cone (meters_value (base), meters_value (height), slices, stacks);
    }

    void
    DrawList::torus (meters_t inner, meters_t outer, int sides, int rings) {
      torus (meters_value (inner), meters_value (outer), sides, rings);
    }

    void DrawList::cube (float size) {
      static SolidMesh mesh = make_cube ();
      push ();
      scale (Vec3 (size, size, size));
      record_solid (*this, mesh);
      pop ();
    }

    void DrawList::sphere (float radius, int slices, int stacks) {
      if (slices < 3 || stacks < 1)
        return;
      static std::mutex mutex;
      static std::map<std::pair<int, int>, SolidMesh> cache;
      const SolidMesh* mesh = nullptr;
      {
        const std::lock_guard lock (mutex);
        SolidMesh& entry = cache[std::make_pair (slices, stacks)];
        if (entry.empty ())
          entry = make_sphere (slices, stacks);
        mesh = &entry;
      }

      push ();
      scale (Vec3 (radius, radius, radius));
      record_solid (*this, *mesh);
      pop ();
    }

    void DrawList::cone (float base, float height, int slices, int stacks) {
      if (slices < 3 || stacks < 1)
        return;
      static std::mutex mutex;
      static std::map<std::pair<int, int>, SolidMesh> cache;
      const SolidMesh* mesh = nullptr;
      {
        const std::lock_guard lock (mutex);
        SolidMesh& entry = cache[std::make_pair (slices, stacks)];
        if (entry.empty ())
          entry = make_cone (slices, stacks);
        mesh = &entry;
      }

      push ();
      scale (Vec3 (base, base, height));
      record_solid (*this, *mesh);
      pop ();
    }

    void DrawList::torus (float inner, float outer, int sides, int rings) {
      if (sides < 3 || rings < 3)
        return;
      struct Key {
        float i, o;
        int s, r;
        bool operator< (const Key& k) const {
          if (i != k.i)
            return i < k.i;
          if (o != k.o)
            return o < k.o;
          if (s != k.s)
            return s < k.s;
          return r < k.r;
        }
      };
      static std::mutex mutex;
      static std::map<Key, SolidMesh> cache;
      const SolidMesh* mesh = nullptr;
      {
        const std::lock_guard lock (mutex);
        const Key key = { inner, outer, sides, rings };
        SolidMesh& entry = cache[key];
        if (entry.empty ())
          entry = make_torus (inner, outer, sides, rings);
        mesh = &entry;
      }

      record_solid (*this, *mesh);
    }
  }
}
