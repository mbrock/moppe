#pragma once

#include <moppe/game/physiology.hh>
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
    Sound fire, stones;
    seconds_t steam_age = 10.f * u::s;
    Sound wearer;
    BodyPose body;
    bool underwater = false;
  };

  class Atmosphere final : public platform::Audio {
  public:
    void listen (const Soundscape& scene);
    void mix (std::span<Stereo> frames) override;

  private:
    std::mutex m_mutex;
    Soundscape m_target, m_now;
    proportion_t m_duck {}, m_immersed {};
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
        behind {}, pop {}, submerged {};
    };
    Ear m_ear[2];

    // Sample-domain filter state. A separate noise source keeps changes
    // in the player's breathing from retiming every bird in the forest.
    using Sample = Stereo::value_type;
    struct Band {
      Sample mid {}, low {};
      Sample pass (Sample x, frequency_t centre, Sample damping);
    };
    struct Voice {
      Band throat, mouth, nose, chest, valve, tissue;
      std::uint32_t seed = 0x9d7643a1;
      std::uint32_t age = rate;
      proportion_t phase {}, breath_phase {};
      Sample intake {}, outflow {}, strain {}, open {}, tremor {}, drift {};
      Sample knock {}, snap {}, strength {}, rustle {}, air_column {};
      Sample colour {}, volume { 1.f }, fullness {};
      Sample glottis {}, vibration {}, voice {}, rough {}, friction {};
      Sample release { .5f }, pace {}, vibrato { 1.f };
      Sample noise ();
      void follow (const BodyPose& p);
      Sample sample (const BodyPose& p);
    };
    Voice m_voice;
    struct Fireside {
      std::uint32_t seed = 0xd78abe93;
      Sample drift {}, roar {}, fizz {}, crack {}, boiling {};
      Band log, bottle, bubble, water, vapour, spray;
      frequency_t pitch = 880.f * u::Hz;
      seconds_t previous = 10.f * u::s, since = previous;
      Sample noise ();
      Stereo fire ();
      Stereo steam (seconds_t age);
    };
    Fireside m_fireside;
  };
}
