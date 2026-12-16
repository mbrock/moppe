#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/platform/audio.hh>

#include <array>
#include <cstdint>
#include <mutex>

namespace moppe::game {
  struct Sound {
    proportion_t gain {};
    control_signal_t pan {};
  };

  // Seconds since each last action. Negative means it hasn't happened.
  // The mixer takes steam and opening from the first update of an action.
  struct SaunaSound {
    Sound stove, door, block;
    proportion_t fire {}, embers {}, heat {}; // Flame, coals, warm air.
    proportion_t room {}, steam {}; // Interior shelter, last ladle hiss.
    seconds_t water_age = -1.f * u::s, door_age = -1.f * u::s;
    seconds_t split_age = -1.f * u::s, load_age = -1.f * u::s;
    seconds_t step_age = -1.f * u::s;
    proportion_t cloth {}, partition {};
    bool opening = false;
  };

  // Only these controls cross from the world to the audio device.
  struct Soundscape {
    proportion_t wind {}, canopy {}, wind_shadow {}, river_shadow {}, birds {};
    Sound river, horn, diesel, sizzle;
    proportion_t farewell {}, throttle {}, downshift {};
    SaunaSound sauna;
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

    // Device-owned state. A separate noise sequence keeps a visit from
    // changing the timing of the birds and other sounds outside.
    struct Bathhouse {
      using Sample = Stereo::value_type;
      struct Cue {
        seconds_t seen = -1.f * u::s;
        int tick = -1;
        bool start (seconds_t age, Sound source);
      };
      struct Timber : Cue {
        Sample body {}, speed {}, edge {}, ring {}, click {}, grain {};
      };
      struct Drop {
        radians_t phase {};
        frequency_t pitch {};
        Sample level {};
      };
      Cue water;
      Timber latch, axe, log, tread;
      frequency_t timber_pitch {};
      std::array<Drop, 5> drops {};
      unsigned next = 0;
      bool opening = false;
      Sample steam {}, flare {}, draft {}, box {}, flame {}, coal {}, snap {};
      Sample pour {}, foam {}, air {}, surge {}, dust {}, chip {};
      Sample baffle {};
      Stereo stove {}, door {}, block {}, outside {}, breath {}, hiss {};
      // Circular delay line for the walls, tapped at 4–17 ms at 48 kHz.
      std::array<Stereo, 1024> walls {};
      Stereo damp {};
      unsigned cursor = 0;
      std::uint32_t seed = 0x7d636c3d;
      std::size_t remaining = 0;

      struct Contacts {
        Sample tap, chop, fuel, boot;
      };
      struct Ladle {
        Sample stones, cloud;
      };
      Sample noise ();
      Contacts contacts ();
      Ladle ladle ();
      void mix (std::span<Stereo>, SaunaSound& now, const SaunaSound& goal);
    } m_sauna;
  };
}
