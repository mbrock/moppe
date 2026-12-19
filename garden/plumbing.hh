#pragma once

#include "plan.hh"

#include <moppe/shared/action_list.hh>

namespace moppe::garden {
  // One vocabulary for the map, the walking study, the hands and paper.
  enum class Station {
    gate,
    pin,
    street,
    store,
    nozzle,
    tap_a,
    tap_b,
    tap_c,
    tap_d
  };
  constexpr auto tap_station (unsigned tap) {
    return Station (unsigned (Station::tap_a) + tap);
  }
  constexpr auto tap_index (Station station) {
    return unsigned (station) - unsigned (Station::tap_a);
  }
  static_assert (tap_index (Station::tap_d) + 1 == game::Waterworks::max_taps);

  using Stations = game::ActionList<Station, game::Waterworks::max_taps + 3>;
  std::string_view name (Station, game::WaterService);
  Stations fixtures (const game::Waterworks&, bool loose);
  Stations departures (const game::Waterworks&);

  game::Waterworks installation (const Survey&, const Plan&);
  bool same_installation (const game::Waterworks&, const game::Waterworks&);
  std::optional<meters_t> nearest_tap (const game::Waterworks&,
                                       plan_position_t);
}
