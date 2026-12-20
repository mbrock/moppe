#pragma once

#include <moppe/carpentry/brygga.hh>
#include <moppe/game/places.hh>
#include <moppe/game/site_trail.hh>
#include <moppe/terrain/route_graph.hh>

#include <optional>
#include <string>

namespace moppe::game {
  // A road can stop well inland of its nominal harbour. The fish
  // have to get all the way from a floating boat to the road.
  struct Harbor {
    std::size_t place {};
    std::string name;
    SiteTrail walk;
    // The part before this point belongs to an existing public path.
    std::size_t fork {};
    Jetty jetty;
    meters_t depth {};
    seconds_t carry {};

    // Segments to add to the road surface, excluding the existing
    // trail and its sloping shoulders. Directions use the full walk.
    std::vector<std::vector<plan_position_t>>
    treads (const terrain::RoadSurface&) const;
  };

  std::optional<Harbor> survey_harbor (const terrain::RoutePlace& hub,
                                       const PlaceGround&,
                                       const PlacesPlan&);

  void follow_existing_path (Harbor&,
                             const terrain::RouteGraph&,
                             const PlaceGround&,
                             const PlacesPlan&);

  // Fit the last step on site. Keep the end of the pier fixed and
  // adjust the length of the walk by the same amount as the deck.
  std::optional<carpentry::Brygga>
  fit_wharf (Harbor&, const carpentry::Soundings&, plan_extent_t period);
}
