#ifndef MOPPE_TERRAIN_ROAD_ALIGNMENT_HH
#define MOPPE_TERRAIN_ROAD_ALIGNMENT_HH

#include <moppe/terrain/roads.hh>

#include <cstddef>
#include <span>
#include <vector>

namespace moppe::terrain {
  struct RouteGraph;

  // Fit the through road, then anchor and open the remaining approaches
  // in survey order. Call before measuring lengths and elevations.
  void align_roads (RouteGraph& graph);

  struct RoadAlignment {
    std::vector<plan_position_t> points;
    // Index of the new centre of each bend, including the two ends. A
    // branch can attach here even if rounding moved the junction.
    std::vector<std::size_t> knots;
  };

  // Fit tangent arcs to a surveyed line. A circuit is unwrapped, ending
  // one whole winding from its first point.
  [[nodiscard]] RoadAlignment align_road (std::span<const plan_position_t> line,
                                          WayTier tier,
                                          bool circuit);
}

#endif
