#ifndef MOPPE_NHAL_BUFFER_PAGE_HH
#define MOPPE_NHAL_BUFFER_PAGE_HH

#include <algorithm>
#include <bit>
#include <cassert>
#include <cstdint>
#include <utility>
#include <vector>

namespace moppe::nhal {
  // Byte offsets in one allocation. Only the device thread grants and
  // returns ranges. The page stays put until all leases (including those
  // in the retirement queue) have come back.
  class BufferPage {
    struct Range {
      std::uint64_t begin = 0, end = 0;
    };

  public:
    class Lease {
    public:
      Lease () = default;
      Lease (Lease&& from) noexcept
          : m_page (std::exchange (from.m_page, nullptr)),
            m_range (from.m_range) {}
      Lease& operator= (Lease&& from) noexcept {
        if (this != &from) {
          if (m_page)
            m_page->give (m_range);
          m_page = std::exchange (from.m_page, nullptr);
          m_range = from.m_range;
        }
        return *this;
      }
      ~Lease () {
        if (m_page)
          m_page->give (m_range);
      }

      explicit operator bool () const {
        return m_page != nullptr;
      }
      std::uint64_t offset () const {
        return m_range.begin;
      }
      std::uint64_t size () const {
        return m_range.end - m_range.begin;
      }

    private:
      friend class BufferPage;
      Lease (BufferPage& page, Range range) : m_page (&page), m_range (range) {}
      BufferPage* m_page = nullptr;
      Range m_range;
    };

    explicit BufferPage (std::uint64_t bytes)
        : m_free { { 0, bytes } }, m_available (bytes) {}
    BufferPage (const BufferPage&) = delete;
    BufferPage& operator= (const BufferPage&) = delete;
    ~BufferPage () {
      assert (empty ());
    }

    bool empty () const {
      return !m_live;
    }
    std::uint64_t available () const {
      return m_available;
    }

    [[nodiscard]] Lease take (std::uint64_t size, std::uint64_t alignment) {
      if (!size || !std::has_single_bit (alignment) || size > m_available)
        return {};
      for (std::size_t i = 0; i < m_free.size (); ++i) {
        const auto [begin, end] = m_free[i];
        const auto padding = (-begin) & (alignment - 1);
        if (padding > end - begin || size > end - begin - padding)
          continue;
        // N live intervals leave at most N+1 holes. Reserve on grant
        // so returning a lease never allocates, even out of order.
        if (m_free.capacity () < m_live + 2)
          m_free.reserve (2 * (m_live + 2));
        const Range used { begin + padding, begin + padding + size };
        if (padding) {
          m_free[i].end = used.begin;
          if (used.end < end)
            m_free.insert (m_free.begin () + i + 1, { used.end, end });
        } else if (used.end < end) {
          m_free[i].begin = used.end;
        } else {
          m_free.erase (m_free.begin () + i);
        }
        ++m_live;
        m_available -= size;
        return { *this, used };
      }
      return {};
    }

  private:
    void give (Range r) noexcept {
      --m_live;
      m_available += r.end - r.begin;
      const auto next = std::lower_bound (
        m_free.begin (),
        m_free.end (),
        r.begin,
        [] (Range hole, std::uint64_t offset) { return hole.begin < offset; });
      const bool right = next != m_free.end () && r.end == next->begin;
      if (next != m_free.begin () && (next - 1)->end == r.begin) {
        (next - 1)->end = right ? next->end : r.end;
        if (right)
          m_free.erase (next);
      } else if (right) {
        next->begin = r.begin;
      } else {
        m_free.insert (next, r);
      }
    }

    std::vector<Range> m_free;
    std::uint64_t m_available;
    std::size_t m_live = 0;
  };
}

#endif
