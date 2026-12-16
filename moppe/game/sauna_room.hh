#ifndef MOPPE_GAME_SAUNA_ROOM_HH
#define MOPPE_GAME_SAUNA_ROOM_HH

#include <moppe/game/sauna_stove.hh>
#include <moppe/game/sauna_visit.hh>

namespace moppe::game {
  struct SaunaLens {
    displacement_t eye, focus;
    degrees_t lens;
  };

  struct SaunaShot {
    proportion_t inside {}, approach {}, push {}, rest {}, porch {};
    bool profile = false;
    aspect_ratio_t aspect = 16.f / 9 * aspect_ratio[one];
  };
  SaunaLens sauna_lens (SaunaShot shot);

  // The stove belongs to the shore. A visit belongs to the local player.
  // Action clocks live in the checkpoint so picture and sound agree.
  struct SaunaRoom {
    Sauna heat;
    StoveGesture stove {};
    proportion_t door {}, inside {}, view {};
    seconds_t split = -1.f * u::s, load = -1.f * u::s;
    seconds_t latch = -1.f * u::s, splash = -1.f * u::s;
    seconds_t dip = -1.f * u::s;
    seconds_t visit = -1.f * u::s;
    SaunaIntent intent = SaunaIntent::none;
    seconds_t approach {};
    int waypoint = 0;
    bool seated = false;
    bool cold = false;
    bool visit_porch = false;
    bool on_porch = false;
    bool profile = false;
    bool under_roof = false;
    bool film = false;
    enum class Beat : std::uint8_t {
      jetty,
      chopping,
      crossing,
      laying,
      match,
      cold_splash,
      sit,
      warm,
      rise,
      hot_splash,
      again,
      rest,
      leaving,
      outside,
      cooling
    } beat = Beat::jetty;
    seconds_t mark {};
    proportion_t closer {}, linger {}, veranda {};
    bool quicken = false;

    // The camera follows the work, including in an ordinary visit.
    SaunaIntent direct ();
    void frame (seconds_t dt);

    static constexpr seconds_t contact = 1.31f * u::s;
    static constexpr seconds_t stroke = 2.76f * u::s;
    bool pouring () const {
      return dip >= seconds_t {} && dip < stroke;
    }
    bool busy () const {
      return pouring () || stove.active ();
    }
    bool revealed () const {
      return inside > proportion_t {};
    }
    void cue (SaunaAction a);
    bool lift ();
    // True exactly once at impact. The game commits the pour through
    // the same authority as a door, vent or fuel action.
    bool advance (seconds_t dt,
                  seconds_t stove_time,
                  sauna_temperature_t outside,
                  bool interior,
                  bool observing);
  };
}
#endif
