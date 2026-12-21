#ifndef MOPPE_GAME_PLACE_NAMES_HH
#define MOPPE_GAME_PLACE_NAMES_HH

#include <moppe/terrain/roads.hh>
#include <moppe/terrain/route_graph.hh>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  // A Swedish name for each of the road network's places (roads.hh), in
  // the order of network.places: a compound of a stem from the country
  // round it -- birch, stone, bog, bear -- and an ending that says what
  // the place is: the trailhead a -säter or -bodarna, the sea landing a
  // -vik or -hamn, a lake's outlet a -kvarn or -fors, and a sanctuary a
  // -berget or -varden with an older, holier stem (Tors-, Helga-, Vi-).
  // Each is rolled from the world's seed and the place's kind and its
  // index among places of that kind, so a world keeps its names whatever
  // else changes, and no two places share one.
  [[nodiscard]] std::vector<std::string>
  name_places (const terrain::RoadNetwork& network, std::uint32_t seed);

  std::string lake_name (std::uint32_t seed, std::size_t body);

  void name_downhills (std::span<terrain::DownhillRun> runs,
                       std::uint32_t seed);

  // A Swedish name for each place in `graph` (route_graph.hh), in the order
  // of graph.places. Places coinciding with a named RoadPlace inherit its
  // name so fingerposts, kiosks, and the survey map agree; every other
  // village, crossroads, harbor, beach, waterfall, pass, summit, campsite,
  // meadow, garden, fountain, overlook, and trailhead receives a unique
  // compound name suited to its kind.
  [[nodiscard]] std::vector<std::string>
  name_route_places (const terrain::RouteGraph& graph,
                     const terrain::RoadNetwork& network,
                     std::span<const std::string> road_names,
                     std::uint32_t seed);

  // A name for a bus stop of its own (game/bus.hh), the `index`th rolled
  // for the world: a stem of the country round it and a hamlet's, a
  // hill's, or a bend's ending, or a farm's (-gården) for one by a
  // farmstead; none of `taken`.
  [[nodiscard]] std::string name_bus_stop (std::uint32_t seed,
                                           std::size_t index,
                                           bool farm,
                                           std::span<const std::string> taken);
}

#endif
