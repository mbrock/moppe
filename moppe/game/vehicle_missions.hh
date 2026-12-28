#pragma once

#include <moppe/shared/machine_id.hh>

namespace moppe::game {
  // Retain the old wire IDs so saved fleets and other players keep
  // their ordinal numbering.
  constexpr bool retired_vehicle (Machine m) {
    return m == Machine::garbage_truck || m == Machine::harvester ||
           m == Machine::timber_truck || m == Machine::monster_truck;
  }

  constexpr int unlock_badges (Machine m) {
    using enum Machine;
    switch (m) {
    case bike:
      return 0;
    case mountain_bike:
    case long_john:
    case jeep:
    case caddy:
    case tractor:
      return 1;
    case pickup:
    case boat:
    case snowmobile:
    case jet_ski:
    case ice_cream_truck:
      return 2;
    case fire_truck:
    case police_car:
    case school_bus:
    case rally_car:
    case crane_truck:
      return 3;
    case helicopter:
    case plane:
    case spaceship:
    case nasa_shuttle:
      return 4;
    case monster_truck:
    case garbage_truck:
    case timber_truck:
    case harvester:
      return 99;
    }
    return 99;
  }
}
