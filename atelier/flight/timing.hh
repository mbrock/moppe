#ifndef MOPPE_FLIGHT_TIMING_HH
#define MOPPE_FLIGHT_TIMING_HH

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

namespace moppe::flight {
  // Host time between successful submissions, including stalls. These
  // are neither display timestamps nor sums of the GPU pass counters.
  class Cadence {
  public:
    void submit () {
      const auto now = Clock::now ();
      if (m_last) {
        const auto dt = now - *m_last;
        if (m_recent.size () < limit)
          m_recent.push_back (dt);
        else
          m_recent[m_count % limit] = dt;
        ++m_count;
      }
      m_last = now;
    }

    void reset () {
      m_last.reset ();
      m_recent.clear ();
      m_count = 0;
    }

    void report (std::string_view stage) {
      if (m_recent.empty ())
        return;
      std::ranges::sort (m_recent);
      const auto n = m_recent.size ();
      const auto ms = [&] (std::size_t rank) {
        return std::chrono::duration<double, std::milli> (m_recent[rank])
          .count ();
      };
      std::cerr << stage << " intervals=" << n << " p50_ms=" << ms (n / 2)
                << " p95_ms=" << ms ((n * 95 - 1) / 100)
                << " max_ms=" << ms (n - 1) << '\n';
    }

  private:
    using Clock = std::chrono::steady_clock;
    static constexpr std::size_t limit = 4096;
    std::optional<Clock::time_point> m_last;
    std::vector<Clock::duration> m_recent;
    std::size_t m_count = 0;
  };
}

#endif
