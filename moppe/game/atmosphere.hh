#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/platform/audio.hh>

#include <cstdint>
#include <mutex>

namespace moppe::game {
  struct Sound {
    proportion_t gain {};
    control_signal_t pan {};
  };

  // Only these controls cross from the world to the audio device.
  struct Soundscape {
    proportion_t wind {}, canopy {}, wind_shadow {}, river_shadow {}, birds {};
    Sound river, horn, diesel, sizzle;
    proportion_t farewell {}, throttle {}, downshift {};
  };

  class Atmosphere final : public platform::Audio {
  public:
    void listen (const Soundscape& scene);
    void mix (std::span<Stereo> frames) override;

  private:
    std::mutex m_mutex;
    Soundscape m_target, m_now;
    proportion_t m_duck {};
    std::uint32_t m_seed = 73491;
    radians_t m_reed {}, m_fifth {}, m_motor {}, m_gust {}, m_swell {};
    radians_t m_song {};
    seconds_t m_phrase = -1.6f * u::s;
    frequency_t m_pitch = 2650.f * u::Hz;
    std::array<Stereo::value_type, rate / 2> m_echo {};
    std::size_t m_cursor = 0;
    // Filter memory in the device's sample format.
    struct Ear {
      Stereo::value_type bass {}, air {}, needles {}, foam {}, water {}, lee {},
        behind {}, pop {};
    };
    Ear m_ear[2];
  };
}
