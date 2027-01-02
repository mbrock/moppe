#ifndef MOPPE_GAME_GAME_STATE_HH
#define MOPPE_GAME_GAME_STATE_HH

#include <moppe/game/animals.hh>
#include <moppe/game/basket.hh>
#include <moppe/game/cable_car.hh>
#include <moppe/game/camp_state.hh>
#include <moppe/game/chase_camera.hh>
#include <moppe/game/city_style.hh>
#include <moppe/game/doing.hh>
#include <moppe/game/dust.hh>
#include <moppe/game/fire_hose.hh>
#include <moppe/game/fleet.hh>
#include <moppe/game/flocks.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/hens.hh>
#include <moppe/game/hiking.hh>
#include <moppe/game/hospitality.hh>
#include <moppe/game/ice_trail.hh>
#include <moppe/game/machine_controls.hh>
#include <moppe/game/rescue.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/sauna_room.hh>
#include <moppe/game/shore_repair.hh>
#include <moppe/game/sling.hh>
#include <moppe/game/snow.hh>
#include <moppe/game/stars.hh>
#include <moppe/game/tyre_trace.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/weather.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/boat.hh>
#include <moppe/mov/car.hh>
#include <moppe/mov/glider.hh>
#include <moppe/mov/helicopter.hh>
#include <moppe/mov/jet_ski.hh>
#include <moppe/mov/parachute.hh>
#include <moppe/mov/pogo.hh>
#include <moppe/mov/tractor.hh>
#include <moppe/mov/vehicle.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/fabric.hh>
#include <moppe/shared/fishing_state.hh>
#include <moppe/shared/physiology.hh>
#include <moppe/shared/sand_play.hh>
#include <moppe/shared/walker.hh>

#include <array>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace moppe::game {
  using cloud_cover_t = mp_units::quantity<cloud_cover[mp_units::one], float>;
  using health_t = mp_units::quantity<health[mp_units::one], float>;

  enum CamMode { CAM_CHASE, CAM_FRONT, CAM_HELMET };

  // The directly copyable logical state owned by GameSession. Generated world
  // data, renderer resources, platform state, and asynchronous loading state
  // deliberately live outside this value.
  struct GameLogicState {
    // Play's clock, and the day's: the hour counted on from the first
    // midnight, and how many times faster than usual it is passing
    // (game_clock.hh).
    play_time_t m_total_time = play_time (0.0);
    clock_time_t m_day_hours = clock_time (9.0);
    scale_factor_t m_day_haste = 1.0f * scale_factor[mp_units::one];
    // How long the last rendered frame took (the HUD's cadence).
    seconds_t m_frame_time = (1.0f / 60.0f) * u::s;
    cloud_cover_t m_cloudiness = 0.5f * cloud_cover[mp_units::one];
    // The weather this moment (game/weather.hh), passing from spell to
    // spell with the hours.
    Weather m_weather;
    // The traveller keeps breathing between modes and off camera.
    // The wet shirt that cools the body is the one the renderer draws.
    Physiology m_body;
    figure::Fabric m_fabric;
    proportion_t m_sun_above_horizon {};
    // How much of the sun the eye sees, for its flare.
    proportion_t m_flare = 0.0f * proportion[mp_units::one];
    DisplayColor m_fog;
    // A hard landing's shake of the riding camera: how far it rolls, and
    // how long it has been shaking.
    degrees_t m_shake = 0.0f * u::deg;
    seconds_t m_shake_time = 0.0f * u::s;
    health_t m_health = 100.0f * health[mp_units::one];
    seconds_t m_burning {};
    // How far speed has widened the chase camera's field of view.
    blend_weight_t m_fov_k = 0.0f * blend_weight[mp_units::one];
    int m_lives = 10;
    bool m_game_over = false;
    meters_f64_t m_odometer = 0.0 * u::m;
    // What the player's hands last asked (game/machine_controls.hh).
    Controls m_controls;
    RoadSignals m_signals;
    play_time_t m_signal_start = play_time (0.0);
    play_time_t m_signal_until = play_time (0.0);
    Machine m_signal_machine = Machine::bike;
    RoadSignals signals () const {
      if (m_doing != Doing::driving (m_signal_machine))
        return {};
      auto lit = m_signals;
      constexpr auto half_cycle = .34 * u::s;
      if (m_total_time >= m_signal_until ||
          int ((m_total_time - m_signal_start) / half_cycle) % 2)
        lit.left = lit.right = false;
      return lit;
    }
    SnowPack m_snow;
    TyreTrace m_tyre_trace;
    IceTrail m_ice_trail;
    SkiTrail m_ski_trail;
    std::optional<position_t> m_snow_last;
    direction_t m_snow_heading {};
    Doing m_snow_mode;
    meters_t m_snow_distance {};
    bool m_snow_left = false;
    Doing m_doing;
    // Start behind the hiker. Walking and riding each remember the
    // last view chosen with Tab.
    CamMode m_cam_mode = CAM_CHASE;
    CamMode m_foot_cam = CAM_CHASE;
    CamMode m_ride_cam = CAM_CHASE;
    // Gaze above (positive) or below the walker's horizon; from
    // outside, looking up lowers the camera and looking down lifts it.
    inclination_t m_look_pitch = 0.0f * inclination[u::rad];
    // Riding or gliding, the player's look away from straight ahead:
    // round to the right, and how long since they last moved it (the
    // view comes back round ahead once it has been let be; see
    // settle_look in game_session.cc).
    radians_t m_look_yaw = 0.0f * u::rad;
    seconds_t m_look_idle = 0.0f * u::s;
    // The helmet camera's eye.
    position_t m_fp_eye = position (Vec3 ());
    // Riding along: whose machine (player ID) this player sits in, the
    // seat in that machine or in the bus, how it faces, and how it moves.
    std::uint64_t m_ride_peer = 0;
    position_t m_seat_position = position (Vec3 ());
    direction_t m_seat_heading = unit_direction (Vec3 (0, 0, 1));
    direction_t m_seat_up = unit_direction (Vec3 (0, 1, 0));
    velocity_t m_seat_velocity = velocity (Vec3 ());
    // Derived with the seat pose. One where the express needs a low camera.
    blend_weight_t m_train_enclosure {};
    // On the bus: which of them (BusLine::where), which seat (0 the
    // front row's by the door, 1 beside it), and whether the rider has
    // asked to get off at the next stop.
    std::uint8_t m_bus = 0;
    std::uint8_t m_bus_seat = 0;
    bool m_bus_alight = false;
    // How far the buses' timetable runs ahead of play's clock: nothing
    // alone, and with the other player as much as keeps the two games'
    // buses together (bus_time, Companionship::keep_time).
    duration_t m_bus_lead = 0.0 * si::second;
    int m_score = 0;
    // A jump: how long the bike has been in the air, how far it has
    // turned about up and the most it has, and which way it faced last
    // step; and the last landing's airtime, spin, points, and age.
    seconds_t m_jump_airtime = 0.0f * u::s;
    radians_t m_jump_spin = 0.0f * u::rad;
    radians_t m_jump_peak_spin = 0.0f * u::rad;
    direction_t m_jump_last_heading = unit_direction (Vec3 (0, 0, 1));
    seconds_t m_landed_airtime = 0.0f * u::s;
    degrees_t m_landed_spin = 0.0f * u::deg;
    int m_landed_points = 0;
    bool m_landed_clean = false;
    seconds_t m_landed_age = 10.0f * u::s;
    // A wheelie: the ground covered on the back wheel so far (0 while both
    // are down), how long it has been off it, and the last one's length,
    // its points, and the longest; and seconds since the last one ended.
    meters_t m_wheelie_m = 0.0f * u::m;
    seconds_t m_wheelie_gap = 0.0f * u::s;
    meters_t m_last_wheelie_m = 0.0f * u::m;
    int m_last_wheelie_points = 0;
    meters_t m_best_wheelie_m = 0.0f * u::m;
    seconds_t m_wheelie_age = 10.0f * u::s;
    std::mt19937 m_fx_rng { 7 };
    Basket m_basket;
    int m_coins = 0;
    CityStyle m_city_style;
    Camp m_camp;
    SaunaRoom m_sauna;
    RigaPlay m_riga;
    SandPlay m_sand;
    ShoreRepair m_shore_repair;
    market::Hospitality m_hospitality;
    Canteen m_canteen;
    // The trees the walker stands between that would take the hammock,
    // and where the walker stood when that was worked out.
    std::optional<HammockSite> m_hammock_at_hand;
    std::optional<position_t> m_hammock_sought_from;
    // One for each of the world's sanctuaries; the other player's as last
    // heard; and how fiercely each burns this step.
    std::vector<Beacon> m_beacons;
    std::vector<Beacon> m_their_beacons;
    CableCar m_cable;
    std::vector<proportion_t> m_beacon_burn;
    // Where the subject stood a step ago, for how fast the animals find
    // it going.
    std::optional<position_t> m_last_subject;
    std::vector<sky::Flock> m_flocks;
    Fishing m_fishing;
    // The eggs in each barn's nest boxes, four boxes a barn in the order
    // of the places' farms.
    std::vector<NestState> m_nests;
    // How each machine is getting on (game/rescue.hh), indexed by
    // Machine, and the rope the walker hauls one by.
    std::array<Trouble, machine_count> m_trouble {};
    Haul m_haul;
    // The Caddy hung under the helicopter (game/sling.hh).
    Sling m_sling;
    // Handheld forestry fire hose unwound from the fire truck's rear reel
    // (carried on foot and while bouncing on the pogo stick).
    bool m_fire_hose = false;
    bool m_fire_hose_spraying = false;
    direction_t m_fire_hose_aim = unit_direction (Vec3 (0, 0, 1));
    // Helicopter firefighting water bucket ("Bambi Bucket") slung from the
    // belly hook: dips in water to fetch, carries weight, dumps on fires.
    bool m_heli_bucket = false;
    bool m_heli_bucket_dumping = false;
    bool m_heli_bucket_scooping = false;
    proportion_t m_heli_bucket_fill = 0.0f * proportion[one];
    position_t m_heli_bucket_pos = position (Vec3 ());
    force_t m_heli_bucket_pull = force (Vec3 ());
    meters_t m_heli_bucket_hang = 0.0f * u::m;
    // The jeep tucked cleanly into the open cargo bed of the pickup truck.
    bool m_jeep_in_pickup = false;
    // Specialized vehicle equipment (fire truck monitor, harvester crane and
    // timber, rally car lights and turbo), hose trigger latch, felled forest
    // trees, and the player's avatar/vehicle look.
    FleetEquip m_equip {};
    // Hanging from the helicopter's line or the crane's.
    bool slung (Machine machine) const {
      return (m_sling.hooked && m_sling.load == machine) ||
             m_equip.crane_truck.load == machine;
    }
    // The first trip may collect a craft from the depot. After use the
    // player must bring its trailer back within winching distance.
    bool m_boat_dispatched = false, m_ski_dispatched = false;
    std::string m_trailer_notice {};
    play_time_t m_trailer_until = play_time (0.);
    bool m_hose_spray_armed = true;
    std::vector<FelledTree> m_felled_trees;
    PlayerCustomization m_customization {};
    Hiking m_hiking {};
    AvatarCustomization worn_avatar () const {
      return m_hiking.worn (m_customization.avatar);
    }
    // Trailhead fire-station roll-up bay door opening (0 = closed, 1 = open).
    proportion_t m_garage_door_open = 1.0f * proportion[one];
    // Whether the player currently has their smartphone pulled out.
    bool m_holding_phone = false;
    bool m_flashlight = false;
    bool m_sitting = false;
    proportion_t m_sit {};
    // Right (0) and left (1) hand gestures on foot: smoothed blend
    // weight, brief tap-hold timer, last pressed state, and optional world
    // direction when pointing in cursor view.
    std::array<proportion_t, 2> m_point_hand {};
    std::array<seconds_t, 2> m_point_hold {};
    std::array<bool, 2> m_point_pressed {};
    std::array<bool, 2> m_waving {};
    std::array<std::optional<direction_t>, 2> m_point_dir {};
    // Lunar mission state: visiting Mare Tranquillitatis in the NASA Shuttle.
    bool m_on_moon = false;
    struct MoonPatrol {
      struct Scout {
        position_t at {};
        int armour = 2;
      };
      std::array<Scout, 5> scouts {};
      bool awake = false;
      int shields = 3, remaining = 5;
      seconds_t cooldown {}, retry {};
      position_t target {};
    } m_patrol {};
    seconds_t m_moon_transfer_age = 10.0f * u::s;
    bool m_moon_transfer_to_moon = true;
    position_t m_earth_return_pos = position (Vec3 ());
    direction_t m_earth_return_fwd = unit_direction (Vec3 (0, 0, 1));
  };

  // These systems own only values, including the water still in flight.
  struct Firefighting {
    WildfireSystem wildfire;
    WaterCannon water_cannon;
    FireHose fire_hose;
    HeliBucket heli_bucket;
  };

  // First replayable slice of a GameSession. Immutable world/resource
  // references remain attached to its live systems when this value is
  // restored.
  struct GameState {
    GameLogicState logic;
    FleetState fleet;
    mov::Glider::State glider;
    mov::Pogo::State pogo;
    mov::Parachute::State parachute;
    Walker::State walker;
    ChaseCamera::State camera;
    Stars::State stars;
    Dust::State dust;
    Animals::State animals;
    Hens::State hens;
    Firefighting firefighting;
  };
}

#endif
