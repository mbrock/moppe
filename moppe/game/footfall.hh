#pragma once

#include <moppe/gfx/math.hh>

#include <cstddef>
#include <optional>
#include <vector>

namespace moppe::game {
  struct MarketDay;
}

namespace moppe::game::market {
  struct Neighbours;

  // What remains of an entire walk. Keep the shape sampled at equal
  // distances from the gate, including for a walk *towards* the gate.
  // Never save a position outside this completed door-to-door journey.
  struct Crossing {
    static constexpr int intervals = 32;
    std::vector<plan_position_t> line;
    std::optional<plan_position_t> pause;

    bool follows (const Crossing&) const;
  };

  struct Traces {
    Crossing once, worn;
    enum class Change { none, first, confirmed };
    Change add (Crossing);
  };

  // A live wager on whether these are actually two ends of a walk.
  // Driving away, swimming, a long detour or turning back erases it.
  struct Footfall {
    std::optional<std::size_t> pair;
    bool reverse = false;
    std::vector<plan_position_t> points;
    meters_t distance {};
    seconds_t resting {}, longest {}, airborne {};
    std::optional<plan_position_t> pause;
    Traces::Change notice {};
    seconds_t remaining {};

    // A guest has to be present in the rain for the exchange. A wait
    // that advances the timetable contributes only its actual duration.
    std::optional<std::size_t> watching;
    seconds_t exposed {};
    bool wet_notice = false;
    std::optional<std::size_t> witness (const MarketDay&,
                                        plan_extent_t period,
                                        std::optional<position_t> seat,
                                        seconds_t now,
                                        scale_factor_t rain,
                                        seconds_t dt);

    std::optional<Crossing> step (const MarketDay& day,
                                  plan_extent_t period,
                                  std::optional<plan_position_t> foot,
                                  bool planted,
                                  seconds_t dt);
  };

  Crossing course (const std::vector<plan_position_t>& path,
                   std::optional<plan_position_t> pause = {});
}
