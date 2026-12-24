#include <moppe/game/machine_controls.hh>

namespace moppe::game {
  void drive (mov::Tractor& tractor, const Controls& k) {
    tractor.set_turn (k.turn);
    tractor.set_drive (k.go);
    tractor.set_brake (k.boost > .1f * proportion[one]);
  }

  void drive (mov::Helicopter& heli, const Controls& k) {
    heli.set_turn (k.turn);
    heli.set_drive (k.go);
    heli.set_lift (k.lift);
  }

  // The thumb opens the boat's tied-back governor.
  void drive (mov::Boat& boat, const Controls& k) {
    boat.set_turn (k.turn);
    boat.set_drive (k.go);
    boat.set_boost (k.boost);
  }

  void drive (mov::JetSki& ski, const Controls& k) {
    ski.set_turn (k.turn);
    ski.set_drive (k.go);
  }

  void drive (Fleet& fleet, Machine machine, const Controls& k, bool pressed) {
    visit (fleet, machine, [&] (Machine m, auto& body) {
      if constexpr (std::is_same_v<decltype (body), mov::Vehicle&>)
        drive (body, m, k, pressed);
      else
        drive (body, k);
    });
  }
}
