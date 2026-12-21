#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/flood.hh>

#include <optional>
#include <span>
#include <vector>

namespace moppe::game {
  struct Jetty;
  struct PlaceGround;

  // Outlets with a chain of reaches to the sea, possibly across other
  // lakes. This is drainage connectivity, not a promise of draft.
  std::vector<terrain::RiverReachId>
  river_lake_outlets (std::span<const terrain::WaterBody> bodies,
                      const terrain::RiverNetwork& rivers);

  // Station on an unwrapped upstream course where both banks fall away.
  std::optional<meters_t> lake_opening (std::span<const plan_position_t> line,
                                        plan_position_t outlet,
                                        const PlaceGround& ground);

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

  // A berth can fit in an isolated pocket behind a shoal. Look for
  // an open approach to the turn 18 m out from the berth.
  struct LakeApproach {
    plan_position_t entry, turn;
    meters_t clearance;
  };
  std::optional<LakeApproach> lake_approach (position_t berth,
                                             direction_t out,
                                             const PlaceGround& ground,
                                             meters_t run = 60.f * u::m,
                                             meters_t clearance = .30f * u::m);

  // Both jetties must admit the same skiff. The chart follows a single
  // sheet of still water. A shared elevation alone is not a connection.
  std::optional<LakeRoute> sound_crossing (const Jetty& from,
                                           const Jetty& to,
                                           const PlaceGround& ground);
}
