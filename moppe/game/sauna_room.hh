#ifndef MOPPE_GAME_SAUNA_ROOM_HH
#define MOPPE_GAME_SAUNA_ROOM_HH

#include <moppe/game/sauna_pack.hh>
#include <moppe/game/sauna_stove.hh>
#include <moppe/game/sauna_visit.hh>

#include <array>
#include <optional>

namespace moppe::game {
  struct SaunaLens {
    displacement_t eye, focus;
    degrees_t lens;
  };

  struct SaunaShot {
    proportion_t inside {}, approach {}, push {}, rest {}, porch {}, foyer {},
      upstairs {};
    bool profile = false;
    aspect_ratio_t aspect = 16.f / 9 * aspect_ratio[one];
  };
  SaunaLens sauna_lens (SaunaShot shot);

  // The stove belongs to the shore. A visit belongs to the local player.
  // Action clocks live in the checkpoint so picture and sound agree.
  struct SaunaRoom {
    Sauna heat;
    StoveGesture stove {};
    SaunaPack pack {};
    std::array<bool, SaunaPack::count> occupied {};
    bool peg_taken (int index) const {
      return index >= 0 && index < SaunaPack::count &&
             (pack.peg == index || occupied[index]);
    }
    proportion_t door {}, entry {}, inside {}, view {};
    proportion_t foyer {}, upstairs {}, acclimate {};
    // The upper slab supports a real walker. Only the traversal takes
    // ownership away from the character controller for a few strides.
    enum class Traverse : std::uint8_t { off, up, down };
    Traverse ladder = Traverse::off;
    seconds_t travelled {};
    bool climbing () const {
      return ladder != Traverse::off;
    }
    proportion_t progress () const;
    bool climb (bool up);
    bool visit_loft = false, skip_bath = false;
    int bed = -1;
    std::array<proportion_t, 2> bedding {};
    bool outer_latch = false;
    SaunaArea area = SaunaArea::outside;
    seconds_t split = -1.f * u::s, load = -1.f * u::s;
    seconds_t latch = -1.f * u::s, splash = -1.f * u::s;
    seconds_t dip = -1.f * u::s;
    seconds_t visit = -1.f * u::s;
    SaunaIntent intent = SaunaIntent::none;
    seconds_t approach {};
    int waypoint = 0;
    // The leg currently being walked, relative to the cabin.
    std::optional<displacement_t> destination;
    struct Use {
      const char* label = nullptr;
      SaunaIntent intent = SaunaIntent::none;
      SaunaOffer::Fixture fixture = SaunaOffer::sill;
    };
    Use use (displacement_t p, meters_t landing, bool pad) const;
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
      changing,
      dressed,
      rising,
      goodnight,
      waking,
      returning,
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
      return climbing () || pouring () || stove.active () || pack.moving ();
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
