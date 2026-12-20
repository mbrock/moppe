#pragma once

#include <moppe/gfx/math.hh>

#include <optional>
#include <vector>

namespace moppe::game {
  struct Jetty;
  struct PlaceGround;

  // In sailing order, alongside to alongside. Keep the line continuous
  // even where the boat goes through the seam of the periodic world.
  struct LakeRoute {
    std::vector<plan_position_t> points;
    meters_t level {};
    meters_t distance {};
    meters_t least_depth {};
  };

  // Alongside with the cargo rail facing the working edge. Depart
  // bow out, arrive bow in. Sound the submerged end at each berth.
  enum class Mooring { departure, arrival };
  std::optional<position_t>
  freight_berth (const Jetty&, const PlaceGround&, Mooring);

  // Both jetties must admit the same skiff. The chart follows a single
  // sheet of still water. A shared elevation alone is not a connection.
  std::optional<LakeRoute> sound_crossing (const Jetty& from,
                                           const Jetty& to,
                                           const PlaceGround& ground);
}
