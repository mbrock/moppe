#ifndef MOPPE_RENDER_VERTEX_TABLE_HH
#define MOPPE_RENDER_VERTEX_TABLE_HH

#include <bit>
#include <cstdint>
#include <vector>

#include <third_party/box3d/src/rapidhash.h>

namespace moppe::render {
  // A transient table for densely numbering recorded corners. Keys already
  // live in the source or output buffer. Only store indices here and always
  // check equality on a hash hit, so packing order is independent of the hash.
  class VertexTable {
  public:
    explicit VertexTable (std::size_t corners)
        : m_ids (std::bit_ceil (corners * 3 / 2 + 1), UINT32_MAX) {}

    // Supply the next free id and append to the output if it is returned.
    // Key must be packed with a unique byte representation per equivalence
    // class, including the treatment of signed zero.
    template <class Key, class Equal>
    std::uint32_t
    intern (const Key& key, std::size_t next, const Equal& equal) {
      const auto mask = m_ids.size () - 1;
      std::size_t slot = rapidhashNano (&key, sizeof key) & mask;
      while (m_ids[slot] != UINT32_MAX) {
        if (equal (m_ids[slot]))
          return m_ids[slot];
        slot = (slot + 1) & mask;
      }
      return m_ids[slot] = static_cast<std::uint32_t> (next);
    }

  private:
    std::vector<std::uint32_t> m_ids;
  };
}

#endif
