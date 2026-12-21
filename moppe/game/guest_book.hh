#pragma once

#include <moppe/game/footfall.hh>
#include <moppe/game/market_hall.hh>
#include <moppe/game/provisions.hh>
#include <moppe/terrain/world_recipe.hh>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace moppe::game::market {
  struct Welcome;

  struct Recollection {
    std::optional<plan_position_t> bend;
  };

  // A record belongs to a world, a table and a hearth. Neither the
  // current order of deliveries nor the current hour is part of it.
  struct GuestBook {
    std::uint32_t seed;
    int resolution;
    plan_extent_t period;
    std::string profile;
    std::filesystem::path directory;

    static GuestBook open (const terrain::WorldRecipe&, int, plan_extent_t);
    std::optional<Recollection> recall (const Provisions&) const;
    bool record (const Provisions&, const Welcome&) const;
    bool record_rain (const Neighbours&) const;
    bool wet_seat (const Neighbours&) const;
    Traces traces (const Neighbours&) const;
    Traces::Change pass (const Neighbours&, Crossing) const;
  };

  std::optional<Cupboard> fit_cupboard (const Provisions&,
                                        plan_position_t bend,
                                        const PlacesPlan&,
                                        const PlaceGround&,
                                        const Levels&);
}
