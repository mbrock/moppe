#pragma once

#include <moppe/shared/game_clock.hh>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace moppe::game {
  struct MarketDay;
}

namespace moppe::game::market {
  // What can be seen from a particular bench. Only people whose
  // journeys actually play out here are on this little timetable.
  struct Call {
    static constexpr seconds_t boarding = 35.f * u::s;
    enum class Kind {
      garden,
      quay,
      loading,
      departure,
      van,
      homeward,
      supper,
      both,
      neighbours
    };
    Kind kind;
    std::optional<std::size_t> hall;
    std::uint32_t slot;
    seconds_t wait;
    bool next_round;
  };

  std::optional<Call> next_call (const MarketDay&,
                                 position_t seat,
                                 plan_extent_t period,
                                 play_time_t clock);
}
