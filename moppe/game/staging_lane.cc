#include <moppe/game/staging_lane.hh>

#include <moppe/terrain/roads.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  std::optional<StagingLane> staging_lane (const terrain::RoadNetwork& network,
                                           const terrain::RoadSurface& roads,
                                           plan_extent_t period,
                                           plan_position_t spawn,
                                           LaneRequest request) {
    if (roads.empty () || !(request.length > meters_t {}) ||
        !std::isfinite (meters_value (request.length)) ||
        request.length > std::max (x_of (period), z_of (period)) ||
        !(request.half_width > meters_t {}))
      return {};

    const auto half = request.length / 2;
    const auto margin = 3.f * u::m;
    const auto buffer = std::max (55.f * u::m, half + 40.f * u::m);
    const auto fits = [&] (plan_position_t p, plan_direction_t heading) {
      const auto part = roads.nearest (p);
      return part.found && !part.bridge &&
             part.kind == terrain::Road::Kind::Road &&
             abs (part.across) + request.half_width < part.half_width &&
             abs (part.grade) <= .075f * grade[one] &&
             std::abs (
               dot (plan_value (part.direction), plan_value (heading))) > .94f;
    };

    // Prefer a paved strip close to the spawn, clear of the trailhead.
    // Test the whole line on the formed surface. A chord between two
    // good points could cut a corner or cross a bridge or a junction.
    std::optional<StagingLane> lane;
    meters_t best {};
    for (const auto& line : network.roads) {
      if (line.kind != terrain::Road::Kind::Road)
        continue;
      for (const auto& point : line.points) {
        const auto mid = terrain::nearest_image (point, spawn, period);
        const auto distance = length (mid - spawn);
        if (distance < buffer || (lane && distance >= best))
          continue;
        const auto road = roads.nearest (mid);
        if (!road.found || road.bridge || abs (road.across) > .84f * u::m ||
            road.kind != terrain::Road::Kind::Road)
          continue;
        const auto score = distance + (road.paved ? 0.f : 240.f) * u::m;
        if (lane && score >= best)
          continue;

        const auto at = [&] (meters_t along_road) {
          return mid + along (road.direction, along_road);
        };
        bool clear = true;
        for (auto offset = half + margin; offset > meters_t {};
             offset -= margin)
          if (!fits (at (-offset), road.direction) ||
              !fits (at (offset), road.direction)) {
            clear = false;
            break;
          }
        if (clear && fits (mid, road.direction)) {
          best = score;
          lane = StagingLane { at (-half), at (half), road.direction };
        }
      }
    }
    return lane;
  }
}
