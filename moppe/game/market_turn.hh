#pragma once

#include <moppe/game/market_motor.hh>

namespace moppe::game::market {
  // A three-point turn from a shoulder, or into one. The rear
  // axle follows two equal forward arcs and a short arc in reverse.
  // The cab must end facing the other way without changing roads.
  struct Turn {
    spatial::PlanFrame from, to;
    meters_t radius {};
    int side {};
    radians_t first {};
    static constexpr meters_t axle = 1.48f * u::m;
    static constexpr meters_t wheelbase = 2 * axle;

    static std::optional<Turn> between (spatial::PlanFrame parking,
                                        bool leaving,
                                        meters_t across,
                                        meters_t radius);
    seconds_t duration () const;
    MotorWay::Motion drive (seconds_t elapsed) const;
  };

  struct Homeward {
    Turn leaving, parking;
    MotorWay road;
    seconds_t depart {}, arrive {};
    MotorWay::Motion drive (seconds_t now) const;
  };
}
