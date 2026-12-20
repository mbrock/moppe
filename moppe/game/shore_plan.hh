#pragma once

// The opt-in landing from tools/shore-centers. Version 1 leaves the bank
// alone. Version 2 adds up to two shallow, fill-only shelves in memory.
#include <moppe/game/site_trail.hh>

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>

namespace moppe::terrain {
  struct RouteGraph;
}

namespace moppe::game {
  struct ConvivialPlacesPlan;

  // Indices into the ordinary plan, so earlier places keep their identity.
  struct ShoreVisit {
    SiteTrail trail;
    std::size_t seat {};
    std::optional<std::size_t> jetty;
  };

  void join_shore_trail (SiteTrail& trail,
                         const terrain::RouteGraph& graph,
                         const PlaceGround& ground,
                         meters_t reach);

  ShoreVisit read_shore_plan (std::istream& in,
                              const PlaceGround& ground,
                              std::uint32_t seed,
                              int resolution,
                              ConvivialPlacesPlan& places,
                              const terrain::RouteGraph* routes = nullptr);
}
