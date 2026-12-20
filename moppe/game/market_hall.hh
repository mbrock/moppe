#pragma once

#include <moppe/carpentry/work_bay.hh>
#include <moppe/game/market_arcade.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/terrain/route_graph.hh>

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  struct MarketDay;
  struct PlaceGround;
  struct PlacesPlan;
}

namespace moppe::game::market {
  // A demand for space, before we know if there is anywhere to build.
  // Run and transfer indices refer to the timetable for this world.
  struct Stop {
    std::uint32_t node {};
    std::vector<std::size_t> transfers;
    std::size_t run {};
    int fish = 0, greens = 0;
    bool mixed () const {
      return fish > 0 && greens > 0;
    }
  };

  struct Hall {
    Stop stop;
    std::string name;
    std::string other_end;
    std::string label;
    meters_t by_road {};
    SiteFrame frame;
    carpentry::WorkBay bay;
    std::optional<Arcade> arcade;
    bool covered (position_t p, plan_extent_t period) const;
    position_t table () const;
  };

  std::vector<Stop> stops (const MarketDay& day);

  // The cut of the grade can matter a metre away from a trail.
  // The survey returns both visible and walkable heights, in the
  // same absolute elevation frame as the roads.
  using Levels = std::function<carpentry::Sounding (plan_position_t)>;
  std::optional<Hall> raise_hall (const Stop& stop,
                                  const MarketDay& day,
                                  const terrain::RouteGraph& graph,
                                  const PlacesPlan& places,
                                  const PlaceGround& land,
                                  const Levels& level);
}
