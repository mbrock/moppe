#ifndef MOPPE_GAME_SAUNA_STOVE_HH
#define MOPPE_GAME_SAUNA_STOVE_HH

#include <moppe/game/sauna.hh>

#include <optional>

namespace moppe::game {
  // A local gesture is a promise of contact. The authority still makes
  // the change and can reject it if another visitor got there first.
  struct StoveGesture {
    SaunaAction action = SaunaAction::light;
    seconds_t age = -1.f * u::s;
    int splits = 0, logs = 0;
    bool draft_open = false;

    bool start (const Sauna& heat, SaunaAction choice);
    std::optional<SaunaAction> step (seconds_t dt);
    seconds_t contact () const;
    seconds_t duration () const;
    bool active () const {
      return age >= seconds_t {} && age < duration ();
    }
  };

  struct StoveMotion {
    displacement_t grip {};
    radians_t hatch {};
    std::optional<displacement_t> split;
    std::optional<meters_t> vent;
    bool tinder = false;
  };

  StoveMotion stove_motion (const StoveGesture& gesture);
}

#endif
