#include <moppe/render/mesh_occlusion.hh>

#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/render/vertex_table.hh>

#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>

#if defined(MOPPE_REFINE_WORKER)
#include <emscripten.h>
#endif

namespace moppe::render {
  void DrawList::bake_ambient_occlusion (meters_t reach,
                                         const std::string& slot,
                                         bool parallel) {
    MOPPE_PROFILE_ZONE ("startup.bake_structure_occlusion");
    Occlusion bake (*this, reach, slot);
    bake.trace (parallel);
    bake.apply ();
  }

  DrawList::Occlusion::Occlusion (DrawList& source,
                                  meters_t reach,
                                  std::string slot,
                                  std::size_t pieces)
      : m_source (source), m_reach (reach), m_slot (std::move (slot)) {
    auto& vertices = source.m_vertices;
    auto& runs = source.m_runs;
    if (!std::isfinite (meters_value (reach)) || reach <= 0.0f * u::m)
      return;
    // A fixed slot per structure bounds disk use across seeds. A partial
    // write is a miss.
    if (!m_slot.empty ()) {
      m_key = digest (source, reach);
      std::ifstream in (m_slot, std::ios::binary);
      std::uint64_t stored {};
      if (in.read (reinterpret_cast<char*> (&stored), sizeof stored) &&
          stored == m_key) {
        std::vector<std::uint8_t> bytes (vertices.size ());
        if (in.read (reinterpret_cast<char*> (bytes.data ()), bytes.size ())) {
          darken (source, bytes);
          return;
        }
      }
    }
    // Each face corner may appear in several recorded triangles. Cast once
    // per position and shading normal, then scatter the result to all copies.
    VertexTable ids (vertices.size ());
    m_points.reserve (vertices.size ());
    const auto key_for = [] (const Vertex& v) {
      std::array lanes { v.px, v.py, v.pz, v.nx, v.ny, v.nz };
      for (auto& f : lanes)
        if (f == 0.0f)
          f = 0.0f; // Signed zeros compare equal and must hash alike.
      return lanes;
    };
    std::vector<uint32_t> samples;
    samples.reserve (vertices.size () / 2);
    m_receivers.reserve (vertices.size ());
    for (const auto& run : runs) {
      if (!run.state.opaque ())
        continue;
      const std::size_t end = std::min (
        vertices.size (), std::size_t (run.first) + std::size_t (run.count));
      for (std::size_t i = run.first; i + 2 < end; i += 3) {
        for (int j = 0; j < 3; ++j) {
          const Vertex& v = vertices[i + j];
          m_points.push_back ({ v.px, v.py, v.pz });
          if (v.lit && (v.surface.a & 128)) {
            const auto lanes = key_for (v);
            const auto id =
              ids.intern (lanes, samples.size (), [&] (std::uint32_t sample) {
                return key_for (vertices[samples[sample]]) == lanes;
              });
            if (id == samples.size ())
              samples.push_back (i + j);
            m_receivers.emplace_back (i + j, id);
          }
        }
      }
    }
    if (samples.empty ())
      return;
    m_probes.reserve (samples.size ());
    for (auto sample : samples) {
      const auto& v = vertices[sample];
      m_probes.push_back ({ { v.px, v.py, v.pz }, { v.nx, v.ny, v.nz } });
    }
    m_darkness.resize (samples.size ());
    m_pending = std::clamp (pieces, std::size_t { 1 }, samples.size ());
    m_done.resize (m_pending);
  }

  std::vector<std::uint8_t>
  DrawList::Occlusion::cast (std::span<b3Vec3> points,
                             std::span<const Probe> samples,
                             meters_t reach,
                             bool parallel) {
    std::vector<int32_t> indices;
    indices.reserve (points.size () * 2);
    for (int32_t start = 0; start < static_cast<int32_t> (points.size ());
         start += 3) {
      // Rendered sheets can be seen from both sides. A one-sided cast
      // through a roof would otherwise light up the floor below it.
      indices.insert (
        indices.end (),
        { start, start + 1, start + 2, start + 2, start + 1, start });
    }
    b3MeshDef def {};
    def.vertices = points.data ();
    def.vertexCount = static_cast<int> (points.size ());
    def.indices = indices.data ();
    def.triangleCount = static_cast<int> (indices.size () / 3);
    std::unique_ptr<b3MeshData, decltype (&b3DestroyMesh)> tree (
      b3CreateMesh (&def, nullptr, 0), b3DestroyMesh);
    if (!tree)
      return {};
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
          const auto& [point, n] = samples[i];
          const auto origin = b3MulAdd (point, meters_value (bias), n);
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
    return darkness;
  }

  void DrawList::Occlusion::trace (bool parallel) {
    if (ready ())
      return;
    m_darkness = cast (m_points, m_probes, m_reach, parallel);
    std::fill (m_done.begin (), m_done.end (), true);
    m_pending = 0;
  }

  void DrawList::Occlusion::apply () {
    if (!ready ())
      throw std::logic_error ("unanswered occlusion probes");
    if (m_darkness.empty ())
      return;
    const auto darkness = bytes ();
    if (!m_slot.empty ()) {
      std::ofstream out (m_slot, std::ios::binary);
      out.write (reinterpret_cast<const char*> (&m_key), sizeof m_key);
      out.write (reinterpret_cast<const char*> (darkness.data ()),
                 darkness.size ());
    }
    darken (m_source, darkness);
  }

  // Hash only inputs to the bake, never pointers or padding. Version the
  // seed whenever the sampling scheme changes.
  std::uint64_t DrawList::Occlusion::digest (const DrawList& source,
                                             meters_t reach) {
    std::uint64_t key = 0xcbf29ce484222325ULL ^ 1;
    const auto mix = [&] (std::uint32_t lane) {
      key = (key ^ lane) * 0x100000001b3ULL;
    };
    const auto& vertices = source.m_vertices;
    mix (std::bit_cast<std::uint32_t> (meters_value (reach)));
    mix (static_cast<std::uint32_t> (vertices.size ()));
    for (const auto& run : source.m_runs) {
      if (!run.state.opaque ())
        continue;
      mix (run.first);
      mix (run.count);
      for (const Vertex& v :
           std::span (vertices).subspan (run.first, run.count)) {
        for (const auto lane : { v.px, v.py, v.pz, v.nx, v.ny, v.nz })
          mix (std::bit_cast<std::uint32_t> (lane));
        mix (v.lit && (v.surface.a & 128));
      }
    }
    return key;
  }

  std::vector<std::uint8_t> DrawList::Occlusion::bytes () const {
    std::vector<std::uint8_t> bytes (m_source.m_vertices.size ());
    for (const auto& [vertex, sample] : m_receivers)
      bytes[vertex] = m_darkness[sample];
    return bytes;
  }

  void DrawList::Occlusion::darken (DrawList& source,
                                    std::span<const std::uint8_t> bytes) {
    auto& vertices = source.m_vertices;
    for (std::size_t i = 0; i < std::min (bytes.size (), vertices.size ()); ++i)
      vertices[i].wind = std::max (vertices[i].wind, bytes[i]);
  }

  // Both ends are the same build. The message contains no texture ids,
  // host pointers or cache names. All rays see the complete assembly,
  // even when a large job is divided between several workers.
  namespace {
    struct OcclusionMessage {
      meters_t reach;
      std::uint32_t corners, probes;
    };
    static_assert (std::is_trivially_copyable_v<OcclusionMessage>);
  }

  std::pair<std::size_t, std::size_t>
  DrawList::Occlusion::range (std::size_t piece) const {
    const auto offset = [&] (std::size_t i) {
      return (std::uint64_t (i) * m_probes.size ()) / pieces ();
    };
    return { offset (piece), offset (piece + 1) - offset (piece) };
  }

  std::vector<char> DrawList::Occlusion::request (std::size_t piece) const {
    if (piece >= pieces () || m_done[piece])
      return {};
    static_assert (std::is_trivially_copyable_v<Probe>);
    const auto [first, count] = range (piece);
    OcclusionMessage header { m_reach,
                              static_cast<std::uint32_t> (m_points.size ()),
                              static_cast<std::uint32_t> (count) };
    const auto corners = std::span (m_points);
    const auto probes = std::span (m_probes).subspan (first, count);
    std::vector<char> message (sizeof header + corners.size_bytes () +
                               probes.size_bytes ());
    std::memcpy (message.data (), &header, sizeof header);
    auto* out = message.data () + sizeof header;
    std::memcpy (out, corners.data (), corners.size_bytes ());
    std::memcpy (
      out + corners.size_bytes (), probes.data (), probes.size_bytes ());
    return message;
  }

  std::vector<std::uint8_t>
  DrawList::Occlusion::answer (std::span<const char> request) {
    OcclusionMessage header;
    if (request.size () < sizeof header)
      return {};
    std::memcpy (&header, request.data (), sizeof header);
    const auto corners = std::uint64_t (header.corners) * sizeof (b3Vec3);
    const auto bytes = std::uint64_t (header.probes) * sizeof (Probe);
    if (!header.corners || header.corners % 3 || !header.probes ||
        header.probes > header.corners ||
        request.size () != sizeof header + corners + bytes ||
        !std::isfinite (meters_value (header.reach)) ||
        header.reach <= 0.f * u::m)
      return {};
    std::vector<b3Vec3> points (header.corners);
    std::vector<Probe> probes (header.probes);
    const auto* in = request.data () + sizeof header;
    std::memcpy (points.data (), in, corners);
    std::memcpy (probes.data (), in + corners, bytes);
    return cast (points, probes, header.reach, false);
  }

  bool DrawList::Occlusion::accept (std::size_t piece,
                                    std::span<const std::uint8_t> result) {
    if (piece >= pieces () || m_done[piece])
      return false;
    const auto [first, count] = range (piece);
    if (count != result.size ())
      return false;
    std::copy (result.begin (), result.end (), m_darkness.begin () + first);
    m_done[piece] = true;
    --m_pending;
    return true;
  }
}

#if defined(MOPPE_REFINE_WORKER)
extern "C" void moppe_bake_occlusion (char* data, int size) {
  auto result = moppe::render::DrawList::Occlusion::answer (
    { data, static_cast<std::size_t> (size) });
  emscripten_worker_respond (reinterpret_cast<char*> (result.data ()),
                             static_cast<int> (result.size ()));
}
#endif
