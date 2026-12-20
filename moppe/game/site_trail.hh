#pragma once

#include <moppe/gfx/math.hh>

#include <cstddef>
#include <vector>

namespace moppe::terrain {
  class RoadSurface;
}

namespace moppe::game {
  struct PlaceGround;
  struct PlacesPlan;

  // A continuous, unwrapped walk from an existing way to a local site.
  struct SiteTrail {
    std::vector<plan_position_t> points;
    meters_t distance {};
    plan_position_t post {};

    // Where to wear in the new way without cutting across the
    // shoulder or approach slope of an existing road or path.
    std::vector<std::vector<plan_position_t>>
    treads (const terrain::RoadSurface&, std::size_t first = 0) const;
    void clear_way (PlacesPlan&,
                    const PlaceGround&,
                    meters_t radius,
                    std::size_t first = 0) const;
    void place_post (const PlaceGround& ground, plan_direction_t sight);
  };
}
