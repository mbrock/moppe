#pragma once

#include <moppe/game/market_routes.hh>
#include <moppe/spatial/footprint.hh>

#include <functional>
#include <optional>
#include <vector>

namespace moppe::game {
  struct CarPose;
}

namespace moppe::game::market {
  // Stations are continuous through the map seam. The time at each
  // tyre track is relative to departure, including starting and stopping.
  struct MotorWay {
    struct Station {
      plan_position_t at {};
      meters_t along {};
      speed_t speed {};
      seconds_t time {};
    };
    std::vector<Station> track;
    struct Motion {
      spatial::PlanFrame frame;
      meters_t along {};
      speed_t speed {};
      radians_t steer {};
      speed_t lateral {}; // cab travel across the rear axle at lock
      CarPose
      pose (const std::function<meters_t (plan_position_t)>& floor) const;
    };
    Motion drive (seconds_t elapsed) const;
  };

  struct Kerb {
    spatial::PlanFrame frame;
    meters_t inset {}; // measured from this end of the road
  };

  // Read only the consecutive motor legs booked on this run. Try the
  // near shoulder at each end before committing to the freight line.
  struct Alignment {
    struct Sample {
      plan_position_t at {};
      meters_t along {};
      speed_t pace {};
    };
    std::vector<Sample> route;
    plan_position_t point (meters_t along) const;
    spatial::PlanFrame bearing (meters_t along) const;
    Kerb lay_by (bool arrival, meters_t inset, meters_t side) const;
    std::optional<MotorWay>
    join (Kerb start, Kerb end, seconds_t duration) const;
  };

  std::optional<Alignment>
  trace_run (const Run& run, const Day& day, const terrain::RouteGraph& graph);
}
