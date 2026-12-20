#pragma once

// The opt-in landing from tools/shore-centers. Version 1 leaves the bank
// alone. Version 2 adds up to two shallow, fill-only shelves in memory.
#include <moppe/game/places.hh>
#include <moppe/game/site_trail.hh>

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <span>

namespace moppe::terrain {
  struct RouteGraph;
}

namespace moppe::game {
  struct ConvivialPlacesPlan;

  // The seat belongs to the ordinary plan. Keep the pier provisional
  // until the local trees are known.
  struct ShoreVisit {
    SiteTrail trail;
    std::size_t seat {};
    std::optional<Jetty> jetty;
    std::optional<Glade> glade;
  };

  void join_shore_trail (SiteTrail& trail,
                         const terrain::RouteGraph& graph,
                         const PlaceGround& ground,
                         meters_t reach);

  // The other side of a rowboat pier, if deep enough to motor out.
  std::optional<position_t> shore_skiff_berth (const Jetty& pier,
                                               const PlaceGround& ground);

  std::optional<Jetty> fit_shore_trees (const Jetty& pier,
                                        const PlaceGround& ground,
                                        std::span<const mov::Trunk> trees,
                                        meters_t setback);

  ShoreVisit read_shore_plan (std::istream& in,
                              const PlaceGround& ground,
                              std::uint32_t seed,
                              int resolution,
                              ConvivialPlacesPlan& places,
                              const terrain::RouteGraph* routes = nullptr);
}
