#pragma once

#include <moppe/gfx/signal.hh>
#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/yard.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::yard {
  // The host places the hinge in stereo. Drive the latch, squeak and
  // stop from the same angular travel as the visible and solid leaf.
  inline void listen (YardSound& cue,
                      const YardDoor& door,
                      Sound source,
                      bool heavy = false) {
    constexpr auto full = 1.f * proportion[one];
    if (door.travel <= proportion_t {} || door.travel >= full)
      return;
    cue.source = source;
    const auto t = door.travel.numerical_value_in (one);
    const auto age = door.open ? t : 1.f - t;
    const auto strike = std::exp (-37.f * age);
    const auto stop = std::exp (-34.f * (1.f - age));
    cue.hinge = (heavy ? .94f : .45f) * full * smoothstep (.06f, .29f, t) *
                (1.f - smoothstep (.76f, .99f, t));
    cue.impact = (heavy ? .98f : .49f) * full * std::max (.84f * strike, stop);
  }
}
