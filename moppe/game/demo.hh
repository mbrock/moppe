#pragma once

#include <moppe/gfx/math.hh>

#include <optional>
#include <string>
#include <string_view>

namespace moppe::game {
  // Read once for each game. World staging and every subsequent input
  // step must agree on which script, road and controls were requested.
  struct DemoOptions {
    struct Start {
      plan_position_t at;
      degrees_t heading;
    };
    std::string name;
    std::optional<meters_t> road_mark;
    std::optional<Start> start;
    bool automatic_road = false;
    bool remote = false;

    std::size_t downhill = 0;

    bool pilot () const {
      return !name.empty () && name != "train" && name != "train_tunnel" &&
             name != "rail_tunnel_portal" && name != "rail_tunnel_inside" &&
             name != "farewell" && name != "ferry" && name != "rally-start" &&
             name != "crane-start" && name != "downhill-start" &&
             name != "downhill-approach";
    }

    static DemoOptions
    parse (std::string_view name, const char* road, bool remote);
    static DemoOptions requested ();
  };
}
