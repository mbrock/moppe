#pragma once

#include <moppe/carpentry/work_bay.hh>
#include <moppe/game/lake_route.hh>
#include <moppe/game/places.hh>
#include <moppe/game/site_trail.hh>
#include <moppe/shared/site_frame.hh>

#include <optional>
#include <string>

namespace moppe::game {
  // A workshop at a change of transport. The path starts at the door
  // of an occupied farm. Its last metres fix the working axis of the
  // shore end of the pier. The skiff can come back by the same water.
  struct Boatyard {
    std::size_t farm {};
    std::string name;
    bool mill = false;
    // A mill can supply its own stock. Otherwise the woodlot path
    // leads from the same door into a reachable patch of forest.
    SiteTrail woodlot;
    SiteTrail path;
    Jetty jetty;
    LakeRoute crossing;
    seconds_t carry {};
    std::optional<carpentry::WorkBay> workshop;
    seconds_t travel_time () const;
    SiteFrame waterline () const;
    bool covered (position_t at, plan_extent_t period) const;
  };

  // Compare door-to-pier trips from actual households. A farm unable
  // to reach a suitable ledge on foot cannot supply a nearby mooring.
  std::optional<Boatyard> plan_boatyard (const PlacesPlan& places,
                                         const PlaceGround& ground,
                                         const Jetty& client);
}
