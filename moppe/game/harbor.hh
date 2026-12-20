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
    Jetty jetty;
    meters_t depth {};
    seconds_t carry {};
  };

  std::optional<Harbor> survey_harbor (const terrain::RoutePlace& hub,
                                       const PlaceGround&,
                                       const PlacesPlan&);

  // Fit the last step on site. Keep the end of the pier fixed and
  // adjust the length of the walk by the same amount as the deck.
  std::optional<carpentry::Brygga>
  fit_wharf (Harbor&, const carpentry::Soundings&, plan_extent_t period);
}
