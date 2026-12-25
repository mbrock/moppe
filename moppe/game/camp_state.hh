#ifndef MOPPE_GAME_CAMP_STATE_HH
#define MOPPE_GAME_CAMP_STATE_HH

// The camp as it stands (game/camp.hh): plain values, part of the
// session's copyable state.

#include <moppe/gfx/math.hh>
#include <moppe/shared/fishing_state.hh>
#include <moppe/shared/game_clock.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace moppe::game {
  // Where a hammock's straps go round two trunks, each on its trunk's
  // axis, and the trunks' radii there. The sleeper's head lies toward the
  // second.
  struct HammockSite {
    position_t strap[2] { position (Vec3 ()), position (Vec3 ()) };
    meters_t girth[2] { 0.0f * u::m, 0.0f * u::m };
    enum class Weave : std::uint8_t { striped, merlot, marigold };
    Weave weave = Weave::striped;
  };

  // A frying pan set on a hearth's stones with a few mushrooms in it.
  // It is its cook's, on whichever fire they set it.
  struct Pan {
    static constexpr int room = 4;
    bool on = false;
    // Where it sits and which way its handle points about up.
    position_t place = position (Vec3 ());
    heading_t yaw = 0.0f * heading[u::rad];
    // When it went on, and the mushrooms in it: the plan's indices.
    play_time_t since = play_time (-100.0);
    int count = 0;
    std::uint32_t mushrooms[room] {};
    // A fish from the creel takes the room of two of them.
    bool has_fish = false;
    Fish fish {};
    // Eggs from the basket, each taking a mushroom's room.
    int eggs = 0;
    play_time_t next_steam = play_time (0.0);
    // A turn is optional. The cook handles it if the player just watches.
    static constexpr seconds_t frying = 9.f * u::s;
    static constexpr seconds_t auto_turn = 5.35f * u::s;
    seconds_t turn_at = auto_turn;
    play_time_t watch_until = play_time (-100.0);
    // Keep the entire shot on the same side of the cook, even if the
    // orbit behind it turns while the pan fills the screen.
    bool watch_from_right = false;
  };

  // A sanctuary's beacon (game/places.hh): when it was last lit, and
  // when last put out.
  struct Beacon {
    play_time_t lit = play_time (-100.0);
    play_time_t out = play_time (-100.0);
    bool burning () const {
      return lit > out;
    }
  };

  // Resting at a convivial place: sitting on a ViewBench (or campsite
  // fireside bench) facing the vista, or lying down on a sheltered
  // vindskydd sleeping deck looking out over the hearth fire.
  struct PlaceRest {
    enum class Kind : std::uint8_t { none, bench, shelter };
    Kind kind = Kind::none;
    position_t seat = position (Vec3 ());
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    position_t return_spot = position (Vec3 ());
    // Peers infer the way into the seat from the same world geometry.
    enum class Transfer : std::uint8_t {
      ordinary,
      ledge,
      left_chair,
      right_chair,
      futon
    };
    Transfer transfer = Transfer::ordinary;
    bool animated () const {
      return kind != Kind::none && transfer != Transfer::ordinary;
    }
    // Local offer only. A bus stop or overlook never has sauna stones.
    bool fireside = false;
    bool cottage = false;
  };

  // The camp as it stands; part of the session's copyable state.
  struct Camp {
    bool hung = false;
    HammockSite hammock;
    // An already strung bed is borrowed until the rise finishes. Leave
    // the walker's own hammock where it was, even across a nap.
    std::optional<HammockSite> guest_bed;
    bool has_bed () const {
      return guest_bed.has_value () || hung;
    }
    const HammockSite& active_bed () const {
      return guest_bed ? *guest_bed : hammock;
    }
    bool resting = false;
    bool asleep (play_time_t now) const {
      return resting && place_rest.kind != PlaceRest::Kind::bench &&
             seconds_between (now, rest_time) > 2.9f * u::s;
    }
    // When the hiker last lay down or got up.
    play_time_t rest_time = play_time (-100.0);
    // Fraction of the transition already complete if it was reversed.
    proportion_t rest_progress {};
    // Walking away can finish a rise early. Keep the actual time of
    // release intact for interrupted actions, especially pouring.
    seconds_t rising_hurry {};
    bool view_from_other_side = false;
    // Active convivial bench or vindskydd shelter rest (when not in hammock).
    PlaceRest place_rest;
    // Set when inspecting a Trailhead kiosk; consumed by MoppeGame to unfold
    // the near survey map centered on the trailhead.
    bool kiosk_map_requested = false;
    // Set when operating a Programming House computer or radar console
    // (0 = none, 1 = coding computer, 2 = radar console); consumed by
    // MoppeGame.
    std::uint8_t computer_requested = 0;
    // The hammock's swing about the line between its straps, and how
    // fast it swings.
    radians_t swing = 0.0f * u::rad;
    radians_per_second_t swing_rate = 0.0f * u::rad / u::s;
    // The sleeper's gaze: round from the foot of the hammock, and above
    // the horizon.
    radians_t gaze_yaw = 0.0f * u::rad;
    inclination_t gaze_pitch = 1.1f * inclination[u::rad];

    bool fire = false;
    // The hearth on the ground, and when the fire was last lit or put out.
    position_t hearth = position (Vec3 ());
    play_time_t fire_time = play_time (-100.0);
    // Warm ground retained at the last change of the fire.
    meters_t thaw_at_change {};
    play_time_t next_spark = play_time (0.0);
    play_time_t next_smoke = play_time (0.0);
    // At a fireside bench, a deliberate pour onto the near stones.
    play_time_t steam_time = play_time (-100.0);
    // Cleared if the hiker stands before the first drop leaves the
    // canteen. Keep steam_time for the interrupted arm motion.
    std::optional<play_time_t> steam_contact;
    position_t hot_stones = position (Vec3 ());

    Pan pan;
    // The last meal: when it was eaten, how done it was (see
    // pan_cooked), and how many mushrooms it was.
    play_time_t ate_time = play_time (-100.0);
    proportion_t ate_cooked = 0.0f * proportion[mp_units::one];
    int ate_count = 0;
    int ate_eggs = 0;
    bool ate_fish = false;
    Fish ate {};
  };

  // Backcountry water canteen: scoop raw water from any lake, river, or shore,
  // pump it through the pocket filter, then drink clean filtered water.
  struct Canteen {
    enum class State : std::uint8_t {
      empty,
      raw,
      filtering,
      filtered,
    };
    enum class Note : std::uint8_t {
      none,
      took_water,
      filtering_started,
      filtered_ready,
      drank_water,
    };
    static constexpr seconds_t filter_duration = 2.8f * u::s;
    static constexpr seconds_t drink_duration = 1.6f * u::s;

    State state = State::empty;
    Waters source = Waters::still;
    play_time_t filter_started = play_time (-100.0);
    proportion_t filter_progress = 0.0f * proportion[mp_units::one];
    play_time_t drank_time = play_time (-100.0);
    play_time_t note_time = play_time (-100.0);
    Note note = Note::none;
    int drinks_taken = 0;
  };

  // Whether a fire was ever laid here, lit or long out.
  inline bool hearth_laid (const Camp& camp) {
    return camp.fire_time > play_time (-50.0);
  }

  // The arm swings first. These times also drive the drawn stream.
  inline constexpr seconds_t pour_release = .76f * u::s;
  inline constexpr seconds_t pour_flight = .24f * u::s;

  inline seconds_t steam_age (const Camp& camp, play_time_t now) {
    return camp.steam_contact ? seconds_between (now, *camp.steam_contact)
                              : 100.f * u::s;
  }

  inline bool in_steam (const Camp& camp, play_time_t now) {
    const auto age = steam_age (camp, now);
    return camp.resting && camp.place_rest.fireside &&
           camp.place_rest.kind == PlaceRest::Kind::bench && camp.fire &&
           camp.fire_time <= camp.steam_time &&
           camp.rest_time <= camp.steam_time && age >= seconds_t {} &&
           age < 9.f * u::s;
  }

  // Sitting, taking off a pack, and swinging the feet up each have
  // their own ease. Accelerate only at the two ends of the sequence.
  // Reversing starts from the actual load, even halfway through a turn.
  inline proportion_t
  rest_transfer (const Camp& camp, seconds_t elapsed, seconds_t duration) {
    constexpr auto full = 1.f * proportion[one];
    if (!std::isfinite (seconds_value (elapsed)))
      return camp.resting ? full : proportion_t {};
    const auto start = camp.rest_progress.numerical_value_in (one);
    const auto period = duration * (1.f - .77f * start);
    const auto t =
      std::clamp ((elapsed / period).numerical_value_in (one), 0.f, 1.f);
    const auto end = std::min (t, 1.f - t);
    const auto ramp = end < .14f ? end * end / .28f : end - .07f;
    const auto progress = t < .5f ? ramp / .86f : 1.f - ramp / .86f;
    const auto load =
      camp.rest_progress + (full - camp.rest_progress) * progress;
    return camp.resting ? load : full - load;
  }

  inline proportion_t place_rest_load (const Camp& camp, play_time_t now) {
    if (camp.place_rest.kind == PlaceRest::Kind::none)
      return 0.0f * proportion[mp_units::one];
    const seconds_t elapsed = seconds_between (now, camp.rest_time);
    if (camp.place_rest.animated ()) {
      using enum PlaceRest::Transfer;
      const auto how = camp.place_rest.transfer;
      // Reverse from the current pose, even halfway through settling.
      const auto down = how == futon ? 3.45f : how == ledge ? 1.70f : 1.92f;
      const auto up = how == futon ? 2.71f : how == ledge ? 1.30f : 1.45f;
      const auto phase = camp.resting
                           ? scalar_value (elapsed / (down * u::s))
                           : 1.f - camp.rest_progress.numerical_value_in (one) -
                               scalar_value (elapsed / (up * u::s));
      return std::clamp (phase, 0.f, 1.f) * proportion[one];
    }
    const bool deck = camp.place_rest.kind == PlaceRest::Kind::shelter;
    const auto duration =
      (camp.resting ? (deck ? 2.75f : 2.10f) : (deck ? 2.40f : 1.85f)) * u::s;
    return rest_transfer (camp,
                          seconds_between (now, camp.rest_time) +
                            (camp.resting ? seconds_t {} : camp.rising_hurry),
                          duration);
  }
}

#endif
