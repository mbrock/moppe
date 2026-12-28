#ifndef MOPPE_RENDER_MESH_OCCLUSION_HH
#define MOPPE_RENDER_MESH_OCCLUSION_HH

#include <moppe/render/draw.hh>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <box3d/collision.h>

namespace moppe::render {
  // A bake borrows its original recording until apply(). Only the
  // opaque triangles and a range of unique probes travel to a worker.
  // Cache entries and vertex bytes change only on the owning thread.
  class DrawList::Occlusion {
  public:
    Occlusion (DrawList& source,
               meters_t reach,
               std::string slot,
               std::size_t pieces = 1);
    Occlusion (const Occlusion&) = delete;
    Occlusion& operator= (const Occlusion&) = delete;

    std::size_t pieces () const {
      return m_done.size ();
    }
    bool ready () const {
      return m_pending == 0;
    }
    void trace (bool parallel = true);
    void apply ();

    // For a bake kept elsewhere: a hash of everything it reads, and its
    // darkness, one byte for each vertex of the recording.
    static std::uint64_t digest (const DrawList& source, meters_t reach);
    std::vector<std::uint8_t> bytes () const;
    static void darken (DrawList& source, std::span<const std::uint8_t> bytes);

    std::vector<char> request (std::size_t piece) const;
    static std::vector<std::uint8_t> answer (std::span<const char> request);
    bool accept (std::size_t piece, std::span<const std::uint8_t> result);

  private:
    struct Probe {
      b3Vec3 point, normal;
    };
    static std::vector<std::uint8_t> cast (std::span<b3Vec3> points,
                                           std::span<const Probe> probes,
                                           meters_t reach,
                                           bool parallel);
    std::pair<std::size_t, std::size_t> range (std::size_t piece) const;

    DrawList& m_source;
    meters_t m_reach;
    std::string m_slot;
    std::uint64_t m_key = 0;
    std::vector<b3Vec3> m_points;
    std::vector<Probe> m_probes;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> m_receivers;
    std::vector<std::uint8_t> m_darkness;
    std::vector<bool> m_done;
    std::size_t m_pending = 0;
  };
}

#endif
