#include <moppe/render/draw.hh>

#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/render/vertex_table.hh>

#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <memory>
#include <span>

#include <box3d/collision.h>

namespace moppe::render {
  void DrawList::bake_ambient_occlusion (meters_t reach,
                                         const std::string& slot,
                                         bool parallel) {
    MOPPE_PROFILE_ZONE ("startup.bake_structure_occlusion");
    if (!std::isfinite (meters_value (reach)) || reach <= 0.0f * u::m)
      return;
    const auto opaque = [] (const DrawState& state) {
      return state.depth_write && !state.glass && !state.blend &&
             !state.additive;
    };
    // A fixed slot per structure bounds disk use across seeds. Hash only
    // inputs to this bake, never pointers or padding. Version the seed
    // whenever the sampling scheme changes. A partial write is a miss.
    std::uint64_t key = 0xcbf29ce484222325ULL ^ 1;
    const auto mix = [&] (std::uint32_t lane) {
      key = (key ^ lane) * 0x100000001b3ULL;
    };
    if (!slot.empty ()) {
      mix (std::bit_cast<std::uint32_t> (meters_value (reach)));
      mix (static_cast<std::uint32_t> (m_vertices.size ()));
      for (const auto& run : m_runs) {
        if (!opaque (run.state))
          continue;
        mix (run.first);
        mix (run.count);
        for (const Vertex& v :
             std::span (m_vertices).subspan (run.first, run.count)) {
          for (const auto lane : { v.px, v.py, v.pz, v.nx, v.ny, v.nz })
            mix (std::bit_cast<std::uint32_t> (lane));
          mix (v.lit && (v.surface.a & 128));
        }
      }
      std::ifstream in (slot, std::ios::binary);
      std::uint64_t stored {};
      if (in.read (reinterpret_cast<char*> (&stored), sizeof stored) &&
          stored == key) {
        std::vector<std::uint8_t> bytes (m_vertices.size ());
        if (in.read (reinterpret_cast<char*> (bytes.data ()), bytes.size ())) {
          for (std::size_t i = 0; i < bytes.size (); ++i)
            m_vertices[i].wind = std::max (m_vertices[i].wind, bytes[i]);
          return;
        }
      }
    }
    // Use the same triangle acceleration structure as the physics engine.
    // Coordinates here are at the Box3D and packed GPU vertex boundary.
    std::vector<b3Vec3> points;
    std::vector<int32_t> indices;
    // Each face corner may appear in several recorded triangles. Cast once
    // per position and shading normal, then scatter the result to all copies.
    VertexTable ids (m_vertices.size ());
    points.reserve (m_vertices.size ());
    indices.reserve (m_vertices.size () * 2);
    const auto key_for = [] (const Vertex& v) {
      std::array lanes { v.px, v.py, v.pz, v.nx, v.ny, v.nz };
      for (auto& f : lanes)
        if (f == 0.0f)
          f = 0.0f; // Signed zeros compare equal and must hash alike.
      return lanes;
    };
    std::vector<uint32_t> samples;
    std::vector<std::pair<uint32_t, uint32_t>> receivers;
    samples.reserve (m_vertices.size () / 2);
    receivers.reserve (m_vertices.size ());
    for (const auto& run : m_runs) {
      if (!opaque (run.state))
        continue;
      const std::size_t end = std::min (
        m_vertices.size (), std::size_t (run.first) + std::size_t (run.count));
      for (std::size_t i = run.first; i + 2 < end; i += 3) {
        const auto start = static_cast<int32_t> (points.size ());
        for (int j = 0; j < 3; ++j) {
          const Vertex& v = m_vertices[i + j];
          points.push_back ({ v.px, v.py, v.pz });
          if (v.lit && (v.surface.a & 128)) {
            const auto lanes = key_for (v);
            const auto id =
              ids.intern (lanes, samples.size (), [&] (std::uint32_t sample) {
                return key_for (m_vertices[samples[sample]]) == lanes;
              });
            if (id == samples.size ())
              samples.push_back (i + j);
            receivers.emplace_back (i + j, id);
          }
        }
        // Rendered sheets can be seen from both sides. A one-sided cast
        // through a roof would otherwise light up the floor below it.
        indices.insert (
          indices.end (),
          { start, start + 1, start + 2, start + 2, start + 1, start });
      }
    }
    if (samples.empty ())
      return;
    b3MeshDef def {};
    def.vertices = points.data ();
    def.vertexCount = static_cast<int> (points.size ());
    def.indices = indices.data ();
    def.triangleCount = static_cast<int> (indices.size () / 3);
    std::unique_ptr<b3MeshData, decltype (&b3DestroyMesh)> tree (
      b3CreateMesh (&def, nullptr, 0), b3DestroyMesh);
    if (!tree)
      return;
    const b3Mesh mesh { tree.get (), { 1, 1, 1 } };
    // A fixed equal-area sphere, cosine weighted for each surface normal.
    // A missed ray contributes open sky; a hit fades out at the reach.
    std::array<b3Vec3, 64> directions;
    for (int i = 0; i < static_cast<int> (directions.size ()); ++i) {
      const magnitude_t y = (1 - 2 * (i + 0.5f) / directions.size ()) * one;
      const magnitude_t r = sqrt (1.0f * one - y * y);
      const radians_t phi = i * 2.39996323f * u::rad;
      directions[i] = { (r * libm::cos (phi)).numerical_value_in (one),
                        y.numerical_value_in (one),
                        (r * libm::sin (phi)).numerical_value_in (one) };
    }
    // Keep the origin inside millimetre-scale gaps on small props.
    const meters_t bias = std::min (0.008f * u::m, reach * .01f);
    std::vector<uint8_t> darkness (samples.size ());
    parallel_chunks (
      samples.size (),
      parallel ? 256 : samples.size (),
      [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          const Vertex& v = m_vertices[samples[i]];
          const b3Vec3 n { v.nx, v.ny, v.nz };
          const auto origin =
            b3MulAdd ({ v.px, v.py, v.pz }, meters_value (bias), n);
          magnitude_t weight = 0.0f * one, blocked = 0.0f * one;
          for (const auto& d : directions) {
            const magnitude_t cosine = b3Dot (d, n) * one;
            if (cosine <= 0.0f * one)
              continue;
            weight += cosine;
            const b3RayCastInput ray { origin,
                                       b3MulSV (meters_value (reach), d),
                                       1.0f };
            const auto hit = b3RayCastMesh (&mesh, &ray);
            if (hit.hit)
              blocked += cosine * (1 - hit.fraction * hit.fraction);
          }
          if (weight > 0.0f * one)
            darkness[i] = PackedRgba8::quantize (
              (blocked / weight).numerical_value_in (one));
        }
      });
    if (!slot.empty ()) {
      std::vector<std::uint8_t> bytes (m_vertices.size ());
      for (const auto& [vertex, sample] : receivers)
        bytes[vertex] = darkness[sample];
      std::ofstream out (slot, std::ios::binary);
      out.write (reinterpret_cast<const char*> (&key), sizeof key);
      out.write (reinterpret_cast<const char*> (bytes.data ()), bytes.size ());
    }
    for (const auto& [vertex, sample] : receivers)
      m_vertices[vertex].wind =
        std::max (m_vertices[vertex].wind, darkness[sample]);
  }
}
