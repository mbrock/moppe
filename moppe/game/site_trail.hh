#pragma once

#include <moppe/gfx/math.hh>

#include <vector>

namespace moppe::game {
  struct PlaceGround;

  // A continuous, unwrapped walk from an existing way to a local site.
  struct SiteTrail {
    std::vector<plan_position_t> points;
    meters_t distance {};
    plan_position_t post {};

    void place_post (const PlaceGround& ground, plan_direction_t sight);
  };
}
