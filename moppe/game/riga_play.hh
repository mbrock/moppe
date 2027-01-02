#pragma once

#include <moppe/game/camp_state.hh>
#include <moppe/game/sauna.hh>
#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/gardening.hh>
#include <moppe/shared/irrigation.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/shared/yard.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include <nxt/function-ref.hpp>

namespace moppe::game {
  struct Affordance;
  class Affordances;
  class GameSession;
  struct Surroundings;
  struct RigaSites;
  struct FukusimaSite;
  struct KalnaSite;

  // The slot in an offer distinguishes the two beds or the two hammocks.
  // A stale click to start a record must never stop it.
  enum class RigaAction : std::uint8_t {
    sleep,
    loft,
    sit,
    light,
    feed,
    split,
    bathe,
    pour,
    refill,
    start_record,
    stop_record,
    light_pit,
    douse_pit,
    tap,
    water,
    growing,
    harvest,
    slide,
    open,
    close,
    lift,
    park,
    sand,
    irrigate,
    // Hola Sauna's garden (hola_play.cc). The slot names the fixture.
    dip,
    cannonball,
    splash,
    warm_shower,
    cold_shower,
    shower_off,
    lounge,
    perch,
    spin,
    confetti,
    lantern,
    tea,
    lemonade,
    dice,
    stopwatch,
    reset_watch,
  };

  // What visitors have done to Hola's garden. Like the stoves, each
  // player keeps their own; companions see only the poses.
  struct HolaPlay {
    struct Shower {
      bool on = false, cold = false;
      play_time_t since = play_time (-100.);
    };
    std::array<Shower, 4> showers {};
    play_time_t splashed = play_time (-100.);
    play_time_t dipped = play_time (-100.);
    std::uint8_t pool = 0;
    bool cannonball = false;
    // The arrow on the stage stops at one of the circle's seats.
    play_time_t spun = play_time (-100.);
    std::uint8_t before = 5, chosen = 5;
    play_time_t confetti = play_time (-100.);
    bool lantern = false;
    play_time_t lit = play_time (-100.);
    play_time_t rolled = play_time (-100.);
    std::array<std::uint8_t, 2> dice { 3, 5 };
    std::uint8_t place = 0;
    play_time_t poured = play_time (-100.);
    bool iced = false;
    bool timing = false;
    play_time_t started = play_time (-100.);
    seconds_t kept {};
    std::uint32_t luck = 2463534242u;
    unsigned roll (unsigned faces);
  };

  // Session state only. The fixtures live with their individual models.
  struct RigaPlay {
    YardPlay yard;
    Irrigation water;
    irrigation::Input nozzle;
    bool trigger_ready = false;
    Sauna stove;
    // The ranch hosts keep both rooms hot. Slot zero in the pour and
    // refill offers is the wood-fired bathhouse, 1 and 2 are the yurts.
    struct HostedBath {
      Sauna heater;
      play_time_t poured = play_time (-100.);
    };
    std::array<HostedBath, 2> baths;
    HolaPlay hola;
    bool in_hot_room = false;
    bool pouring = false;
    play_time_t poured = play_time (-100.);
    play_time_t loaded = play_time (-100.);
    play_time_t split = play_time (-100.);
    Beacon pit;
    bool playing = false;
    play_time_t downbeat {};
    static constexpr std::array<garden::CropBed, 2> initial_beds { {
      { .crop = garden::Crop::tomatoes, .ripe = .32f * proportion[one] },
      { .crop = garden::Crop::tomatoes,
        .ripe = 1.f * proportion[one],
        .moisture = garden::CropBed::dose },
    } };
    std::array<garden::CropBed, 2> beds = initial_beds;
  };

  namespace riga {
    // Positions of working parts in their assembly frames. Also used for
    // lights, audio and the points the player can reach.
    inline const auto firebox = displacement (Vec3 (6.821f, .78f, -2.29f));
    // The accessible edge of the stones, clear of the vertical flue.
    inline const auto stones = displacement (Vec3 (7.10f, 1.55f, -3.59f));
    inline const auto bucket = displacement (Vec3 (8.41f, .41f, -4.24f));
    inline const auto seat = displacement (Vec3 (7.853f, .927f, -5.281f));
    // The bench pose is based on the footrest, the sleeping pose on top
    // of the mattress. Body axes are measured in the turned room frame.
    inline const auto footrest = displacement (Vec3 (7.853f, .483f, -5.281f));
    inline const auto mattress = displacement (Vec3 (-.792f, 2.712f, -2.237f));
    inline const auto mixer = displacement (Vec3 (-.811f, 1.146f, .006f));
    inline const auto counter = displacement (Vec3 (.385f, 1.264f, 2.144f));
    inline const auto hearth = displacement (Vec3 (0, .525f, 0));
    inline const auto cushion = displacement (Vec3 (0, .45f, 0));

    HammockSite hammock (const RigaFrame& posts, bool kalna);
    inline constexpr auto tomato_half_width = .585f * u::m;
    inline constexpr auto tomato_half_depth = .39f * u::m;
    RigaFrame tomato_bed (const KalnaSite& plot, std::size_t i);
    proportion_t pit_burn (const RigaPlay& play, play_time_t now);

    bool offer (Affordances&, const GameSession&, const Surroundings&);
    // A companion already sits or lies there.
    bool occupied (const Surroundings&, position_t seat);
    // Visible part, free standing spot, pick radius and the offer at that
    // spot. Walking there must still pass the live reach and state checks.
    using Pick = nxt::function_ref<void (
      position_t, position_t, meters_t, const Affordance&)>;
    void targets (const GameSession&,
                  const Surroundings&,
                  position_t eye,
                  meters_t range,
                  Pick);
    void perform (GameSession&, const Surroundings&, const Affordance&);
    void step (GameSession&, const Surroundings&, seconds_t);
    std::string label (const RigaPlay&, const Affordance&, play_time_t);
  }
}
