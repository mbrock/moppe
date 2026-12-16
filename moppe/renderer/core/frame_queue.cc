#include <moppe/environment.hh>
#include <moppe/profile.hh>
#include <moppe/renderer/core/frame_queue.hh>

#include <algorithm>
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace moppe::nhal::core {
  namespace {
    using Clock = std::chrono::steady_clock;

    // Count the rules separately from the native calls they make.
    class Timer {
    public:
      Timer (Clock::duration& total, bool enabled)
          : m_total (total),
            m_start (enabled ? Clock::now () : Clock::time_point {}) {}
      ~Timer () {
        if (m_start != Clock::time_point {})
          m_total += Clock::now () - m_start;
      }

    private:
      Clock::duration& m_total;
      Clock::time_point m_start;
    };
  }

  FrameQueue::FrameQueue (Device& device,
                          Retire retired,
                          timeline::Observer observer)
      : m_device (device), m_retired (std::move (retired)) {
    if (!device.frame_progress ())
      return;
    const auto slots = device.info ().frames_in_flight;
    m_limit = slots;
    if (const char* value = environment ("MOPPE_FRAME_LIMIT")) {
      std::uint32_t n = 0;
      const auto end = value + std::string_view (value).size ();
      const auto result = std::from_chars (value, end, n);
      if (result.ec == std::errc {} && result.ptr == end && n && n <= slots)
        m_limit = n;
      else
        std::cerr << "moppe: ignoring MOPPE_FRAME_LIMIT outside 1.." << slots
                  << '\n';
    }
    const auto* report = environment ("MOPPE_FRAME_REPORT");
    m_report = report && *report && *report != '0';
    m_frames.emplace (
      static_cast<timeline::Target&> (*this), slots, std::move (observer));
  }

  void FrameQueue::resize_surface (std::uint32_t w, std::uint32_t h) {
    if (m_frames)
      m_frames->resize (w, h);
    else
      m_device.resize_surface (w, h);
  }

  std::optional<timeline::Frame>
  FrameQueue::try_begin (timeline::Window window) {
    if (!m_frames || m_finished)
      throw std::logic_error ("Frame offer requires a live timeline");
    const Timer round (m_time, m_report);
    m_recording = m_frames->acquire (window);
    return m_recording;
  }

  std::optional<timeline::Frame> FrameQueue::waiting_for () const {
    return m_frames ? m_frames->waiting_for () : std::nullopt;
  }

  bool FrameQueue::begin () {
    if (m_finished)
      throw std::logic_error ("Frame requested after shutdown");
    if (!m_frames)
      return m_device.begin_frame ();
    const timeline::Window view { m_device.surface_width (),
                                  m_device.surface_height (),
                                  m_limit };
    for (;;) {
      if (try_begin (view))
        return true;
      // The game has already advanced. A full ring must wait for a
      // reusable slot, but a missed drawable must return to the host.
      const auto watch = waiting_for ();
      if (!watch)
        return false;
      MOPPE_PROFILE_ZONE ("frame.wait");
      const Timer wait (m_wait, m_report);
      if (!m_device.wait_for_frame (watch->serial, std::chrono::seconds (5)))
        throw std::runtime_error ("Timed out waiting for a GPU frame");
    }
  }

  void FrameQueue::end () {
    if (!m_frames)
      return m_device.end_frame ();
    if (!m_recording)
      throw std::logic_error ("Frame ended without an image");
    const Timer round (m_time, m_report);
    m_frames->present (*m_recording);
    m_recording.reset ();
  }

  timeline::Counts FrameQueue::finish () {
    if (m_finished)
      return {};
    m_finished = true;
    if (!m_frames || m_recording) {
      // A render exception can leave an unsubmitted command stream.
      // Only a successful physical submission can have a completion.
      m_device.wait_idle ();
      m_frames.reset ();
      return {};
    }
    m_frames->finish ();
    const auto c = m_frames->counts ();
    if (m_report) {
      using us = std::chrono::duration<double, std::micro>;
      std::cerr << "moppe: frame queue limit=" << m_limit
                << " submitted=" << c.submitted << " retired=" << c.retired
                << " peak=" << c.peak << " waits=" << c.deferred
                << " misses=" << c.misses
                << " wait_ms=" << us (m_wait).count () / 1000.
                << " rules_us/frame="
                << us (m_time - m_native).count () /
                     std::max<std::uint64_t> (1, c.submitted)
                << '\n';
    }
    m_frames.reset ();
    return c;
  }

  void FrameQueue::retire (timeline::Frame frame) {
    if (m_retired)
      m_retired (frame);
  }

  FrameProgress FrameQueue::progress () const {
    return m_device.frame_progress ().value ();
  }

  void FrameQueue::resize (std::uint32_t w, std::uint32_t h) {
    if (w != m_device.surface_width () || h != m_device.surface_height ())
      m_device.resize_surface (w, h);
  }

  bool FrameQueue::acquire () {
    const Timer native (m_native, m_report);
    return m_device.begin_frame ();
  }

  void FrameQueue::present () {
    const Timer native (m_native, m_report);
    m_device.end_frame ();
  }

  void FrameQueue::wait_idle () {
    m_device.wait_idle ();
  }
}
