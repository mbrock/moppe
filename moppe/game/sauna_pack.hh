#ifndef MOPPE_GAME_SAUNA_PACK_HH
#define MOPPE_GAME_SAUNA_PACK_HH

#include <moppe/gfx/math.hh>

namespace moppe::game {
  // Load the same straps on the way out. A peg is a presentation choice,
  // never an inventory transfer. Walking away cannot leave items behind.
  struct SaunaPack {
    static constexpr int count = 4;
    static constexpr auto duration = 1.65f * u::s;
    int peg = -1;
    seconds_t age {};
    bool returning = false;

    bool assigned () const {
      return peg >= 0 && peg < count;
    }
    bool hanging () const {
      return assigned () && age >= duration && !returning;
    }
    bool moving () const {
      return assigned () && !hanging ();
    }

    bool hang (int index);
    bool take ();
    void advance (seconds_t dt);

    static displacement_t hook (int index);
    static displacement_t stance (int index);
  };
}

#endif
