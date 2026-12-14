#pragma once

#include <cstdint>

#include <chrono>
#include <iostream>

namespace moppe::profile {
  // Host-thread only, so a worker cannot attribute its work to an
  // unrelated frame. Disabled scopes never read the clock.
  inline thread_local int hitch_ms = 0;
  inline thread_local std::uint64_t turn = 0;
  class SlowZone {
    using Clock = std::chrono::steady_clock;
    const char* m_name;
    Clock::time_point m_start;

  public:
    explicit SlowZone (const char* name)
        : m_name (hitch_ms > 0 ? name : nullptr) {
      if (m_name)
        m_start = Clock::now ();
    }
    ~SlowZone () {
      if (!m_name)
        return;
      const auto elapsed = Clock::now () - m_start;
      if (elapsed >= std::chrono::milliseconds (hitch_ms))
        std::cerr
          << "moppe: slow " << turn << ' ' << m_name << ' '
          << std::chrono::duration<double, std::milli> (elapsed).count ()
          << " ms\n";
    }
  };
}

#if defined(TRACY_ENABLE)
#include <tracy/Tracy.hpp>

#include <chrono>
#include <thread>

namespace moppe::profile {
  inline void wait_for_profiler () {
    while (!TracyIsConnected)
      std::this_thread::sleep_for (std::chrono::milliseconds (1));
  }
}

#define MOPPE_PROFILE_FRAME() FrameMark
#define MOPPE_PROFILE_PLOT(name, value)                                        \
  TracyPlot (name, static_cast<int64_t> (value))
#define MOPPE_PROFILE_THREAD(name) tracy::SetThreadName (name)
#define MOPPE_PROFILE_ZONE(name) ZoneScopedN (name)
#define MOPPE_PROFILE_NAMED_ZONE(variable, name)                               \
  ZoneNamedN (variable, name, true)
#define MOPPE_PROFILE_WAIT() ::moppe::profile::wait_for_profiler ()
#else
#define MOPPE_PROFILE_FRAME() ((void)0)
#define MOPPE_PROFILE_PLOT(name, value) ((void)0)
#define MOPPE_PROFILE_THREAD(name) ((void)0)
#define MOPPE_PROFILE_ZONE(name) ::moppe::profile::SlowZone moppe_zone (name)
#define MOPPE_PROFILE_NAMED_ZONE(variable, name)                               \
  ::moppe::profile::SlowZone variable (name)
#define MOPPE_PROFILE_WAIT() ((void)0)
#endif
