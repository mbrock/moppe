#pragma once

#include <array>
#include <cstddef>
#include <stdexcept>

namespace moppe::game {
  // A single input reading. The upper bound follows from the controls
  // on one object, even when every action is available at once.
  template <typename T, std::size_t N>
  class ActionList {
  public:
    static constexpr auto capacity = N;

    void push_back (const T& action) {
      if (m_count == N)
        throw std::length_error ("Too many simultaneous actions");
      m_items[m_count++] = action;
    }
    T& operator[] (std::size_t i) {
      return m_items[i];
    }
    const T& operator[] (std::size_t i) const {
      return m_items[i];
    }
    const T& front () const {
      return m_items.front ();
    }
    bool empty () const {
      return !m_count;
    }
    auto size () const {
      return m_count;
    }
    const T* begin () const {
      return m_items.data ();
    }
    const T* end () const {
      return begin () + m_count;
    }
    T* begin () {
      return m_items.data ();
    }
    T* end () {
      return begin () + m_count;
    }

  private:
    std::array<T, N> m_items {};
    std::size_t m_count = 0;
  };
}
