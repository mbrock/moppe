#pragma once

#include <moppe/game/input_frame.hh>
#include <moppe/shared/game_clock.hh>

#include <optional>
#include <string_view>

namespace moppe::game {
  struct MarketDay;
  struct SiteTrail;
  struct ScriptStage;
}

namespace moppe::game::market {
  struct Errand;
  struct Haul;
  struct Provisions;

  // A walk script for a visit on which a single box can be followed
  // all the way from a gate or pier to a fireplace and the guest can go home.
  struct Outing {
    const Haul& job;
    const Errand& carrier;
    const Provisions& meal;
    control_signal_t pace;
    static std::optional<Outing> find (const MarketDay&, std::string_view town);

    struct State {
      enum class Part {
        origin,
        seat,
        watching,
        aisle,
        door,
        riding,
        counter,
        at_table,
        supper,
        path,
        returning,
        approach,
        home
      };
      Part part = Part::origin;
      seconds_t since {};
    };
    struct Intent {
      std::optional<plan_position_t> face;
      const SiteTrail* walk = nullptr;
      bool reverse = false;
      control_signal_t pace {};
      bool supper = false;
    };

    Intent
    guide (const ScriptStage&, State&, seconds_t time, InputFrame&) const;
  };
}
