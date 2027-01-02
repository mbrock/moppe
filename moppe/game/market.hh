#pragma once

#include <moppe/game/harbor.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/market_freight.hh>
#include <moppe/game/market_hall.hh>
#include <moppe/game/market_routes.hh>
#include <moppe/game/market_walk.hh>
#include <moppe/game/neighbours.hh>
#include <moppe/game/provisions.hh>

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace moppe::mov {
  class TrunkField;
}

namespace moppe::game {
  struct ConvivialPlacesPlan;
  struct WorldLayout;
  struct WorldGround;

  // A reading of one finished world, shared by its paths, signs,
  // market buildings and travellers. No part of it is baked into land.
  struct MarketDay {
    std::vector<Harbor> ports;
    std::vector<std::string> names;
    std::vector<std::optional<position_t>> doors;
    market::Day traffic;
    std::vector<market::Hall> halls;
    std::vector<market::Errand> errands;
    std::vector<market::Haul> hauls;
    std::vector<market::Provisions> suppers;
    std::vector<market::Neighbours> neighbours;
    bool fitted = false;

    // Actions worth making a journey for. Keep the names stable for
    // the atlas and point at the beginning of each small journey.
    struct Visit {
      position_t at;
      std::string label;
    };
    std::vector<Visit> visits;
    void index_visits (const PlacesPlan&);
    bool garden_seat (position_t, plan_extent_t) const;

    bool has_visitors () const {
      return !errands.empty () || !suppers.empty () || !neighbours.empty ();
    }

    void dispatch (const PlacesPlan&,
                   const ConvivialPlacesPlan&,
                   const terrain::RouteGraph&);
    void report () const;
    std::string_view name (std::size_t place) const;

    const Harbor* harbor (std::string_view name = {}) const;
  };

  namespace market {
    // One per settled world. Reset with the trunk field, not the clock:
    // waiting, rewinding and a new round all resample the same timetable.
    class Obstacles {
    public:
      void sync (mov::TrunkField&,
                 std::uint64_t key,
                 const MarketDay&,
                 const WorldGround&,
                 play_time_t);
      void sync (mov::TrunkField&,
                 std::uint64_t key,
                 const MarketDay&,
                 plan_extent_t,
                 const GroundLevel&,
                 play_time_t);

    private:
      bool m_settled = false;
      std::vector<std::optional<SiteFrame>> m_sources;
      std::vector<SiteFrame> m_published, m_cargo;
    };

    struct GuestBook;
    std::optional<Arcade> arcade_for (std::size_t hall,
                                      const MarketDay&,
                                      const ConvivialPlacesPlan&,
                                      const PlacesPlan&,
                                      const PlaceGround&,
                                      const Levels&);
  }

  // Once all pads are known but before signs and trees go in.
  void fit_markets (WorldLayout&,
                    const WorldGround&,
                    const market::GuestBook* = nullptr);

  void sound_harbors (PlacesPlan& places,
                      const terrain::RouteGraph& graph,
                      const PlaceGround& ground,
                      std::span<const std::string> names);
}
