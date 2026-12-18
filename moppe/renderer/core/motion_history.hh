#ifndef MOPPE_RENDERER_CORE_MOTION_HISTORY_HH
#define MOPPE_RENDERER_CORE_MOTION_HISTORY_HH

#include <moppe/render/draw.hh>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace moppe::nhal::core {
  // Many draws can share a motion ID. They all read the same previous
  // sample, and the last write wins for next frame. Advance once after
  // presentation, including frames on which nothing was drawn.
  template <class Sample>
  class MotionHistory {
  public:
    struct Pair {
      const Sample* previous;
      Sample& current;
    };

    // Both samples belong to the history until advance or clear.
    // Always replace the whole current sample, which reuses storage
    // from two frames ago.
    Pair record (std::uint64_t id) {
      auto& entry = m_entries[id];
      entry.seen = true;
      return { entry.known ? &entry.frames[1 - m_current] : nullptr,
               entry.frames[m_current] };
    }

    void advance () {
      // Only IDs seen in this frame can make a motion vector in the
      // next one. Release both vertex buffers on a missed frame.
      for (auto i = m_entries.begin (); i != m_entries.end ();) {
        auto& entry = i->second;
        if (entry.seen) {
          entry.known = true;
          entry.seen = false;
          ++i;
        } else
          i = m_entries.erase (i);
      }
      m_current = 1 - m_current;
    }

    void clear () {
      m_entries.clear ();
    }

  private:
    struct Entry {
      std::array<Sample, 2> frames {};
      bool known = false;
      bool seen = false;
    };
    std::unordered_map<std::uint64_t, Entry> m_entries;
    unsigned m_current = 0;
  };

  struct MotionStream {
    // GPU storage, in metres relative to this draw's own origin. All
    // normals, colours, wind and material data come from today's vertex.
    using Offset = std::array<float, 3>;
    position_t origin {};
    std::uint32_t variant = 0;
    std::vector<Offset> positions;

    bool matches (const render::DeformedMesh& mesh) const {
      return variant == mesh.variant &&
             positions.size () == mesh.vertices.size ();
    }

    void capture (const render::DeformedMesh& mesh) {
      origin = mesh.origin;
      variant = mesh.variant;
      positions.resize (mesh.vertices.size ());
      for (std::size_t i = 0; i < positions.size (); ++i) {
        const auto& v = mesh.vertices[i];
        positions[i] = { v.px, v.py, v.pz };
      }
    }
  };
}

#endif
