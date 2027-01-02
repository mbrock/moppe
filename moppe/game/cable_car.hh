#pragma once

#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <cstdint>

namespace moppe::game {
  // The three stations have ratchets, not momentary switches. Every
  // snapshot repeats the teeth already caught, even after a handover.
  struct CableSignal {
    enum : std::uint8_t { met = 1, drive = 2, power = 4, tension = 8 };
    std::uint32_t outing = 0;
    std::uint8_t latched = 0;
    std::uint8_t catches = 0;
    std::uint8_t pulls = 0;
    std::uint8_t trims = 0;
    bool cradle = false;
    bool boarded = false;
    seconds_t travel {};
    seconds_t crossing {};
    position_t start {}, generator {}, bottom {};
    meters_t rise {}, hut {};
    static constexpr auto duration = 180.f * u::s;
    static constexpr auto pull = 10.f * u::s;
    static constexpr auto approach = 3 * pull;

    seconds_t haul () const;
    bool running () const {
      return latched == 15;
    }
    bool repaired () const {
      return catches == 3;
    }
    bool arrived () const {
      return crossing >= duration;
    }
    void hear (const CableSignal& other) {
      if (!outing || other.outing != outing)
        return;
      latched |= other.latched;
      catches = std::max (catches, other.catches);
      pulls = std::max (pulls, other.pulls);
      trims = std::max (trims, other.trims);
      travel = std::max (travel, other.travel);
      if (boarded)
        crossing = std::max (crossing, other.crossing);
    }
  };

  struct CableCar {
    CableSignal line;
    position_t start {}, top {}, tower {}, bottom {}, generator {}, path {};
    direction_t forward {}, right {};
    meters_t span {}, rise {};
    seconds_t waiting {}, swing {}, supper {}, idle {}, meeting {};
    static constexpr auto free_swing = .44f * u::rad;
    radians_t amplitude = free_swing;
    proportion_t loose = 1.f * proportion[one];
    int seat = 0;
    bool pressed = false;
    // Local guidance only. The stations remain open to any player.
    bool team = false, wound = false, rider = false;
    char countdown[56] {};
    enum Action {
      none,
      meet,
      wind,
      prime,
      tighten,
      climb,
      clip,
      steady,
      board,
      step_out,
      serve,
      leave
    };
    Action action = none;
    const char* label () const;
    const char* cue () const;
    proportion_t carriage (bool service) const;
    position_t cable (proportion_t along_line, bool service = false) const;
    position_t trolley () const;
    position_t cabin () const;
    radians_t roll () const;
    Mat4 cabin_axes () const;
    void advance_swing (seconds_t dt);
    radians_t cradle_tilt () const;
    radians_t tilt () const;
    static constexpr auto centre = .18f * u::rad;
    bool in_green () const {
      return abs (tilt ()) < centre;
    }
    void compose (struct FrameViewInput&) const;
    bool mounted () const {
      return line.cradle || line.boarded;
    }
  };
}
