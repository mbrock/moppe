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

  // Reference level before fitting the bearings to the local triangles.
  inline constexpr meters_t shore_freeboard = .32f * u::m;

  // A board can come from an inhabited village or harbour along the
  // existing ways. From the fork to the landing someone carries it.
  struct ShoreDelivery {
    plan_position_t from {};
    meters_t distance {};
    seconds_t time {};
  };

  proportion_t shore_care (const std::optional<ShoreDelivery>& delivery);

  // A water approach has no footpath to fix the root. Bracket it
  // between a dry point on the bank and a sounding on this lake.
  std::optional<Jetty> shore_pier_between (plan_position_t dry,
                                           plan_position_t wet,
                                           terrain::SurfaceElevation lake,
                                           const PlaceGround& ground,
                                           meters_t clearance = .30f * u::m);

  // The seat belongs to the ordinary plan. Keep the pier provisional
  // until the local trees are known.
  struct ShoreVisit {
    SiteTrail trail;
    std::size_t seat {};
    std::optional<Jetty> jetty;
    std::optional<Glade> glade;
    std::optional<ShoreDelivery> delivery;
  };

  std::optional<ShoreDelivery>
  join_shore_trail (SiteTrail& trail,
                    const terrain::RouteGraph& graph,
                    const PlaceGround& ground,
                    meters_t reach);

  // The other side of a rowboat pier, if deep enough to motor out.
  std::optional<position_t> shore_skiff_berth (const Jetty& pier,
                                               const PlaceGround& ground,
                                               meters_t clearance = .30f *
                                                                    u::m);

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
