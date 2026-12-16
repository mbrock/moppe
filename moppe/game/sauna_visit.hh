#ifndef MOPPE_GAME_SAUNA_VISIT_HH
#define MOPPE_GAME_SAUNA_VISIT_HH

#include <moppe/game/sauna.hh>

#include <array>
#include <optional>

namespace moppe::game {
  enum class SaunaArea : std::uint8_t { outside, lobby, hot, loft };
  // A choice is a promise to reach a particular object. Keep Open and
  // Close distinct if someone else touches the door along the way.
  enum class SaunaIntent : std::uint8_t {
    enter,
    leave,
    open,
    close,
    split,
    light,
    feed,
    draw,
    bank,
    pour,
    refill,
    sit,
    rise,
    climb_up,
    climb_down,
    sleep_left,
    sleep_right,
    hang_pack,
    fetch_pack,
    bathe,
    cool,
    open_inner,
    close_inner,
    left_seat,
    right_seat,
    none
  };

  struct SaunaOffer {
    enum Fixture : std::uint8_t {
      sill,
      partition,
      stairs,
      futon_left,
      futon_right,
      rack,
      bag,
      lobby,
      landing,
      hot_room,
      block,
      stove,
      pail,
      bench,
      left,
      right
    };
    Fixture fixture;
    sauna_temperature_t temperature;
    std::array<SaunaIntent, 6> options {};
    unsigned count = 0;
    bool offers (SaunaIntent choice) const;
  };

  SaunaOffer sauna_offer (SaunaOffer::Fixture,
                          const Sauna& heat,
                          SaunaArea area,
                          bool seated);
  std::optional<SaunaAction> sauna_action (SaunaIntent intent,
                                           const Sauna& heat);
}
#endif
