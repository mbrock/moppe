#pragma once

#include <moppe/gfx/math.hh>

#include <cstddef>
#include <span>
#include <vector>

#include <nxt/function-ref.hpp>

namespace moppe::game {
  struct PlaceGround;
  struct PlacesPlan;

  // Ease an unwrapped footpath before measuring it or laying its tread.
  // Endpoints stay fixed. Split walks at thresholds and shared junctions.
  // Only new chords need checking. An unsafe bend keeps its survey corner.
  std::vector<plan_position_t> round_site_walk (
    std::span<const plan_position_t> knots,
    nxt::function_ref<bool (plan_position_t, plan_position_t)> clear);

  // A continuous, unwrapped walk from an existing way to a local site.
  struct SiteTrail {
    std::vector<plan_position_t> points;
    meters_t distance {};
    plan_position_t post {};

    // Skip the shared approach but include the fork itself. RoadSurface
    // protects the older earthworks and lets the paint reach the verge.
    std::span<const plan_position_t> tread (std::size_t first = 0) const {
      if (first >= points.size () || points.size () - first < 2)
        return {};
      return std::span (points).subspan (first);
    }

    void clear_way (PlacesPlan&,
                    const PlaceGround&,
                    meters_t radius,
                    std::size_t first = 0) const;
    void place_post (const PlaceGround& ground, plan_direction_t sight);
  };
}
