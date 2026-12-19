#pragma once

#include <algorithm>
#include <utility>
#include <vector>

namespace moppe::garden {
  // One snapshot per committed gesture, never one per motion event.
  template <class T>
  class UndoStack {
  public:
    void remember (const T& before) {
      if (m_back.size () == 100)
        m_back.erase (m_back.begin ());
      m_back.push_back (before);
      m_forward.clear ();
    }
    void discard_if (const auto& invalid) {
      std::erase_if (m_back, invalid);
      std::erase_if (m_forward, invalid);
    }
    bool can_undo () const {
      return !m_back.empty ();
    }
    bool can_redo () const {
      return !m_forward.empty ();
    }
    bool undo (T& current) {
      return transfer (m_back, m_forward, current);
    }
    bool redo (T& current) {
      return transfer (m_forward, m_back, current);
    }

  private:
    std::vector<T> m_back, m_forward;
    static bool
    transfer (std::vector<T>& from, std::vector<T>& to, T& current) {
      if (from.empty ())
        return false;
      to.push_back (std::move (current));
      current = std::move (from.back ());
      from.pop_back ();
      return true;
    }
  };
}
