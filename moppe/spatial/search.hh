#pragma once

#include <cassert>
#include <compare>
#include <cstddef>
#include <vector>

namespace moppe::spatial {
  // A small value for a search's open list. Break equal estimated costs
  // by the actual cost and finally by node identity, including on a torus
  // where several paths may tie exactly.
  template <class Cost, class Node>
  struct Estimate {
    Cost total;
    Cost reached;
    Node node;

    auto operator<=> (const Estimate&) const = default;
  };

  // Four children per node keeps the sift short on a large lattice.
  // Entries are small, copyable keys with a total order. A cheaper visit
  // to the same node is a new entry. The caller rejects stale ones.
  template <class Key>
  class MinHeap {
  public:
    void reserve (std::size_t n) {
      m_keys.reserve (n);
    }
    void clear () {
      m_keys.clear ();
    }
    bool empty () const {
      return m_keys.empty ();
    }

    void push (Key item) {
      m_keys.push_back (item);
      sift_up (m_keys.size () - 1, item);
    }

    Key pop () {
      assert (!empty ());
      const auto top = m_keys.front ();
      const auto last = m_keys.back ();
      m_keys.pop_back ();
      if (empty ())
        return top;
      std::size_t i = 0;
      const auto n = m_keys.size ();
      // Pull the smaller children up first. The last element usually
      // belongs near the bottom, so compare it only on the way back.
      while (i * 4 + 4 < n) {
        const auto first = i * 4 + 1;
        const auto a = first + (m_keys[first + 1] < m_keys[first]);
        const auto b = first + 2 + (m_keys[first + 3] < m_keys[first + 2]);
        const auto best = m_keys[b] < m_keys[a] ? b : a;
        m_keys[i] = m_keys[best];
        i = best;
      }
      const auto first = i * 4 + 1;
      if (first < n) {
        auto best = first;
        for (auto child = first + 1; child < n; ++child)
          if (m_keys[child] < m_keys[best])
            best = child;
        m_keys[i] = m_keys[best];
        i = best;
      }
      sift_up (i, last);
      return top;
    }

  private:
    void sift_up (std::size_t i, Key key) {
      while (i > 0) {
        const auto parent = (i - 1) / 4;
        if (!(key < m_keys[parent]))
          break;
        m_keys[i] = m_keys[parent];
        i = parent;
      }
      m_keys[i] = key;
    }

    std::vector<Key> m_keys;
  };
}
