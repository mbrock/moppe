#pragma once

#include <moppe/gfx/math.hh>

#include <optional>

namespace moppe::terrain {
  struct RoadNetwork;
  class RoadSurface;
}

namespace moppe::game {
  // A camera and its subject need a straight stretch of continuous
  // tread with a little room to run in and out at either end.
  struct StagingLane {
    plan_position_t start;
    plan_position_t end;
    plan_direction_t heading;
  };

  struct LaneRequest {
    meters_t length = 30.f * u::m;
    meters_t half_width = .84f * u::m;
  };

  std::optional<StagingLane> staging_lane (const terrain::RoadNetwork&,
                                           const terrain::RoadSurface&,
                                           plan_extent_t period,
                                           plan_position_t spawn,
                                           LaneRequest request = {});
}
