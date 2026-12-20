#pragma once

#include <moppe/game/market_hall.hh>
#include <moppe/game/market_turn.hh>
#include <moppe/game/market_walk.hh>

#include <functional>
#include <string>
#include <vector>

namespace moppe::game::market {
  struct Handling {
    std::size_t hall {};
    Kerb parking;
    SiteTrail passenger;
    std::string ticket;
    // From the cab, then alternating empty and carrying until back
    // at the cab. The odd legs correspond to the boxes, in order.
    struct Carry {
      SiteTrail walk;
      std::vector<meters_t> stations;
      direction_t from {}, to {};
      seconds_t start {}, finish {};
    };
    std::vector<Carry> legs;
    seconds_t out {}, back {};
    seconds_t release (std::size_t box) const {
      return legs[2 * box + 1].finish + 2.67f * u::s;
    }
  };

  struct Haul {
    std::size_t run {};
    std::vector<std::size_t> errands;
    Handling load, unload;
    MotorWay road;
    std::optional<Homeward> homeward;
    std::vector<plan_position_t> itinerary;

    // The same stop, door, movement and timetable for a spectator,
    // a passenger and the driver. Alight before the next boarding.
    struct Leg {
      const Handling& from;
      const Handling& to;
      seconds_t depart, arrive, alight;
      seconds_t turning_out {}, turning_in {};
    };
    Leg leg (const Run&, seconds_t now) const;
    MotorWay::Motion at (const Run&, seconds_t now) const;
  };

  // A loading place must have room for a parked pickup, for the
  // driver to get out and for a loaded walk around it in both directions.
  using Survey = std::function<Levels (plan_position_t)>;
  std::vector<Haul> freight (const MarketDay& day,
                             const terrain::RouteGraph& graph,
                             const ConvivialPlacesPlan& built,
                             const PlacesPlan& places,
                             const PlaceGround& land,
                             const Survey& survey);

  std::optional<Homeward> plan_return (const Haul&,
                                       const MarketDay&,
                                       const terrain::RouteGraph&,
                                       const ConvivialPlacesPlan&,
                                       const PlacesPlan&,
                                       const PlaceGround&,
                                       const Survey&);

  // False if a box for this place has a journey of its own.
  bool stock_shelf (const MarketDay&, const Hall&, std::size_t slot);

  // A returnable box. The origin is at the centre of its bottom,
  // the long axis across the carrier's body.
  inline constexpr meters_t crate_width = .57f * u::m;
  inline constexpr meters_t crate_height = .243f * u::m;
  inline constexpr meters_t crate_depth = .37f * u::m;

  // Above the axle. Stack the two empties to bring the loading
  // surface up to the lip of the tailgate.
  inline constexpr meters_t bed_bottom = .364f * u::m;
  inline constexpr meters_t load_height = bed_bottom + 2 * crate_height;
  inline constexpr meters_t load_station = -2.164f * u::m;

  // Stand behind the tailgate with the box on its long side.
  inline meters_t bay_offset (std::size_t slot) {
    return (slot ? -.294f : .294f) * u::m;
  }
}
