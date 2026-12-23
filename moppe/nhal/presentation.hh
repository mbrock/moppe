// When frames reach the screen: each device records the moments its
// presentations actually appeared, as its platform reports them (Vulkan's
// present timing, Metal's presented handlers, DXGI's frame statistics), and
// this predicts when the next frame will appear, on the host's steady
// clock. A host that steps its simulation by the difference between
// consecutive predictions moves the world exactly as far as the display
// shows it moving, whatever the loop's own jitter.
#ifndef MOPPE_NHAL_PRESENTATION_HH
#define MOPPE_NHAL_PRESENTATION_HH

#include <moppe/nhal/nhal.hh>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>

namespace moppe::nhal {
  // Seconds on std::chrono::steady_clock, the host's clock.
  inline double steady_seconds () {
    return std::chrono::duration<double> (
             std::chrono::steady_clock::now ().time_since_epoch ())
      .count ();
  }

  class PresentationClock {
  public:
    // The frame numbered `serial` appeared at `seconds` (steady clock).
    // Thread-safe: presentation reports may arrive on any thread.
    void presented (std::uint64_t serial, double seconds) {
      if (!std::isfinite (seconds))
        return;
      const std::lock_guard lock (m_mutex);
      if (m_count && serial <= m_seen[(m_next + size - 1) % size].serial)
        return;
      m_seen[m_next] = { serial, seconds };
      m_next = (m_next + 1) % size;
      m_count = std::min (m_count + 1, size);
    }

    // A measurement, never a prediction. A skipped drawable, a late
    // notification or an expired sample leaves a hole in the trace.
    std::optional<double> observed (std::uint64_t serial) const {
      const std::lock_guard lock (m_mutex);
      for (std::size_t i = 0; i < m_count; ++i) {
        const auto& sample = m_seen[(m_next + size - 1 - i) % size];
        if (sample.serial == serial)
          return sample.seconds;
        if (sample.serial < serial)
          break;
      }
      return {};
    }

    // The display's refresh period, when the platform states it.
    void set_refresh (double seconds) {
      const std::lock_guard lock (m_mutex);
      m_refresh = std::isfinite (seconds) && seconds > 0.0 ? seconds : 0.0;
    }

    // When frame `serial`, about to be built at `now`, is expected on
    // screen: one frame period after another from the latest observed, and
    // no sooner than a period from now if the loop has fallen behind. The
    // period is the frames' own cadence (a 60 Hz game on a 120 Hz display
    // shows each frame for two refreshes), in whole refreshes when the
    // platform states the refresh.
    FrameTiming predict (std::uint64_t serial, double now) const {
      const std::lock_guard lock (m_mutex);
      if (!m_count || !std::isfinite (now))
        return { 0, m_refresh, false };
      const Seen& last = m_seen[(m_next + size - 1) % size];
      // Drawables can keep arriving while an obscured window never
      // presents. Extrapolating the last cadence then puts the host
      // seconds ahead of the display when feedback resumes.
      if (serial <= last.serial || expired (last, { serial, now }))
        return { 0, m_refresh, false };
      double period = observed_period ();
      // On an external display the compositor can present four frames
      // behind the last submission, even at a steady 60 Hz. The frame
      // we're about to simulate is then five ahead of the last report.
      // Only trust this extra interval with recent, measured feedback.
      if (serial - last.serial == 5 &&
          (!(period > 0) || now - last.seconds > 2 * period))
        return { 0, m_refresh, false };
      if (m_refresh > 0)
        period = period > 0
                   ? std::max (1.0, std::round (period / m_refresh)) * m_refresh
                   : m_refresh;
      if (!(period > 0))
        return { 0, m_refresh, false };
      double at = last.seconds + double (serial - last.serial) * period;
      const double soonest = now + period;
      if (at < soonest)
        at += std::ceil ((soonest - at) / period) * period;
      if (!std::isfinite (at) || at > now + horizon)
        return { 0, m_refresh, false };
      return { at, m_refresh, true };
    }

  private:
    static constexpr std::size_t size = 32;

    struct Seen {
      std::uint64_t serial = 0;
      double seconds = 0;
    };

    // Include the compositor and a late notification. Bound both
    // age and lead in seconds too, even at loading-screen cadences.
    static constexpr double horizon = 0.2;
    static bool expired (Seen before, Seen after) {
      return after.serial - before.serial > 5 ||
             after.seconds - before.seconds > horizon;
    }

    // The median interval between consecutive observed frames.
    double observed_period () const {
      std::array<double, size> intervals {};
      std::size_t n = 0;
      for (std::size_t i = 1; i < m_count; ++i) {
        const Seen& a = m_seen[(m_next + size - i - 1) % size];
        const Seen& b = m_seen[(m_next + size - i) % size];
        // Keep the measurements for observed(), but learn the cadence
        // afresh after a break in feedback.
        if (expired (a, b))
          break;
        if (b.serial == a.serial + 1 && b.seconds > a.seconds)
          intervals[n++] = b.seconds - a.seconds;
      }
      if (n < 4)
        return 0;
      std::nth_element (
        intervals.begin (), intervals.begin () + n / 2, intervals.begin () + n);
      return intervals[n / 2];
    }

    mutable std::mutex m_mutex;
    std::array<Seen, size> m_seen {};
    std::size_t m_next = 0, m_count = 0;
    double m_refresh = 0;
  };
}

#endif
