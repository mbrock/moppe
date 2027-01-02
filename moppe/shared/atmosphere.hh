#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/platform/audio.hh>
#include <moppe/shared/physiology.hh>

#include <array>
#include <cstdint>
#include <mutex>

namespace moppe::game {
  namespace riga {
    inline constexpr seconds_t beat = .5f * u::s;
  }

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

  struct BootSound {
    proportion_t phase {}, strength {}, hardness {};
  };

  struct BikeSound {
    Sound pipe;
    proportion_t speed {}, throttle {}, scrub {};
  };

  struct YardSound {
    Sound source;
    proportion_t hinge {}, impact {}, gravel {}, slide {}, grains {};
  };

  // Only these controls cross from the world to the audio device.
  struct WateringSound {
    Sound nozzle, splash, tap;
    proportion_t basin {};
  };

  struct Soundscape {
    struct Bell {
      seconds_t age = 10.f * u::s;
      Sound source;
    };
    std::array<Bell, 5> bells {};
    bool arrival = false;
    bool cork = false;
    proportion_t carol {};
    proportion_t wind {}, canopy {}, wind_shadow {}, river_shadow {}, birds {};
    Sound river, horn, diesel, sizzle;
    Sound whistle, trumpet, wings;
    Sound wagtail;
    Sound pipe;
    seconds_t pipe_age {};
    bool pipe_answer = false;
    Sound twitter;
    bool vit = false;
    Sound quack, rasp, spray;
    frequency_t quack_pitch = 310.f * u::Hz;
    Sound tea, cher, scold;
    Sound sandpiper;
    proportion_t farewell {}, throttle {}, downshift {};
    SaunaSound sauna;
    Sound fire, stones;
    seconds_t steam_age = 10.f * u::s;
    Sound decks;
    YardSound yard;
    WateringSound watering;
    seconds_t set_age = -1.f * u::s;
    Sound wearer;
    BodyPose body;
    BootSound boots;
    BikeSound bike;
    bool underwater = false;
  };

  class Atmosphere final : public platform::Audio {
  public:
    void listen (const Soundscape& scene);
    void mix (std::span<Stereo> frames) override;

  private:
    std::mutex m_mutex;
    Soundscape m_target, m_now;
    std::array<int, 5> m_ring {};
    int m_chime = rate;
    int m_cork = rate;
    int m_carol = 0;
    int m_tsi_litt = rate;
    radians_t m_wagtail {};
    proportion_t m_duck {}, m_immersed {};
    std::uint32_t m_seed = 73491;
    radians_t m_reed {}, m_fifth {}, m_motor {}, m_gust {}, m_swell {};
    radians_t m_song {}, m_whistle {}, m_trumpet {};
    radians_t m_pipe {};
    radians_t m_twitter {};
    seconds_t m_chirp {};
    radians_t m_quack {}, m_rasp {};
    radians_t m_tea {}, m_cher {}, m_scold {}, m_rattle {};
    radians_t m_wee {};
    seconds_t m_piping {};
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
    // Sample-domain filter state. A separate noise source keeps changes
    // in the player's breathing from retiming every bird in the forest.
    using Sample = Stereo::value_type;
    // The sound system at the parked bus. Run the pattern on the audio
    // sample clock so block boundaries can't shift a drum hit.
    struct Decks {
      std::uint32_t seed = 0x98ef1a79;
      std::uint32_t clock = 0;
      Sample previous {}, muffled {};
      seconds_t seen = -1.f * u::s;
      void mix (std::span<Stereo>, Sound& now, const Soundscape& target);
      Sample sample ();
    } m_decks;
    struct Band {
      Sample mid {}, low {};
      Sample pass (Sample x, frequency_t centre, Sample damping);
    };
    struct Garden {
      std::uint32_t seed = 0xc13d62be;
      Band steel, board, shell, grit, rim;
      radians_t cycle {}, squeak {};
      Sample rumble {}, flutter {}, pitch {}, previous {};
      void mix (std::span<Stereo>, YardSound& now, const YardSound& target);
    } m_garden;
    struct Watering {
      std::uint32_t seed = 0x7143be8a;
      Band jet, bubble, spray, basin;
      Sample rush {}, droplet {}, wash {};
      void mix (std::span<Stereo>, WateringSound&, const WateringSound&);
    } m_watering;
    struct Soles {
      Band heel, grit;
      std::uint32_t seed = 0x3f219023;
      int support = -1, age = rate;
      Sample weight {}, hard {}, fall {}, roll {};
      void follow (BootSound);
      Sample sample ();
    } m_soles;
    struct SingleCylinder {
      Band chamber, pipe, tyre;
      std::uint32_t seed = 0x7f37a192;
      radians_t cycle {};
      Sample dc {}, fluctuation {};
      Sample sample (const BikeSound&);
    } m_single;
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
