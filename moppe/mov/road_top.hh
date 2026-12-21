#pragma once

#include <moppe/terrain/roads.hh>

#include <algorithm>
#include <optional>

namespace moppe::mov {
  // Resolve the walkable strip on a particular terrain triangle.
  // Pinned site surveys and live contact must use the same section.
  inline meters_t road_top (const terrain::RoadSurface* roads,
                            plan_position_t at,
                            meters_t bank,
                            std::optional<meters_t> subject = {}) {
    if (!roads)
      return bank;
    const auto road = roads->nearest (at);
    if (!road.found ||
        (road.kind != terrain::Road::Kind::Road && !road.benched))
      return bank;
    if (subject && road.tunnel) {
      if (const auto bore = roads->inside_tunnel (at_height (at, *subject)))
        return meters_t (bore->floor.delta_from_zero ());
      return bank;
    }
    const auto ribbon =
      roads->section (road, terrain::surface_elevation_point (bank));
    const meters_t top (ribbon.delta_from_zero ());
    if (subject && road.bridge && top > *subject)
      return bank;
    return std::max (bank, top);
  }
}
