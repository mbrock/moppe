#ifndef MOPPE_GAME_VEHICLE_EQUIP_HH
#define MOPPE_GAME_VEHICLE_EQUIP_HH

// Renderer-free equipment state for specialized vehicles (fire truck roof
// monitor, forestry harvester crane & timber, rally car lights & turbo).
// Owned by GameLogicState so checkpoints and multiplayer share one source of
// truth.

#include <moppe/gfx/math.hh>
#include <moppe/shared/machine_id.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace moppe::game {
  // Aim and emergency-light state of the fire truck's roof water cannon.
  struct FireTruckEquip {
    radians_t cannon_yaw = 0.0f * u::rad;
    inclination_t cannon_pitch = 0.14f * inclination[u::rad];
    bool spraying = false;
    bool lights_on = true;
  };

  // Freshly cut stump left in the forest where the harvester felled a tree.
  struct CutStump {
    position_t root {};
    meters_t radius = 0.22f * u::m;
    std::uint8_t species = 0;
  };

  // One felled tree recorded in the session so checkpoints and multiplayer
  // peers can remove the same tree and show its stump.
  struct FelledTree {
    std::uint32_t tree_index = 0;
    CutStump stump {};
  };

  // A felled timber log dropped onto the forest floor by the harvester.
  struct GroundLog {
    position_t centre {};
    direction_t axis = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    meters_t length = 4.4f * u::m;
    meters_t radius = 0.20f * u::m;
    std::uint8_t species = 0;
  };

  // A harvested tree stem held in the grapple claws or stacked on the rear
  // timber bunk.
  struct CarriedTree {
    meters_t length = 5.0f * u::m;
    meters_t radius = 0.20f * u::m;
    std::uint8_t species = 0;
  };

  // A whole forest tree tipping over and lying across the ground (with bark
  // trunk and layered foliage boughs) until the forest machine clears it.
  struct FallenTree {
    position_t root {};
    direction_t fall_dir = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    meters_t length = 11.0f * u::m;
    meters_t radius = 0.24f * u::m;
    radians_t tilt = 0.0f * u::rad;
    radians_t rest_tilt = 1.54f * u::rad;
    radians_per_second_t tilt_rate = 0.0f * u::rad / u::s;
    std::uint8_t species = 0;
    bool landed = false;
    bool picked_up = false;
  };

  // Crane articulation, saw cutting, grappled tree, stacked timber bunk, and
  // work-light state of the forest machine (skogsmaskin).
  struct HarvesterEquip {
    static constexpr std::size_t max_bunk_logs = 6;
    radians_t crane_yaw = 0.0f * u::rad;
    radians_t boom_pitch = 0.0f * u::rad;
    radians_t stick_pitch = 0.0f * u::rad;
    radians_t head_spin = 0.0f * u::rad;
    bool cutting = false;
    bool lights_on = true;
    bool tree_in_reach = false;
    bool fallen_in_reach = false;
    proportion_t cut_progress = 0.0f * proportion[one];
    std::optional<std::uint32_t> target_tree;
    std::optional<CarriedTree> held_tree;
    std::vector<CarriedTree> bunk_logs;
    std::vector<CutStump> stumps;
    std::vector<GroundLog> ground_logs;
    std::vector<FallenTree> fallen_trees;
  };

  // Quad rally light-pod and turbo anti-lag state of the forest rally car.
  struct RallyCarEquip {
    bool lights_on = true;
    bool turbo = false;
  };

  // Rear hydraulic compactor and amber warning beacons of the garbage truck.
  struct GarbageTruckEquip {
    bool lights_on = true;
    bool compacting = false;
    proportion_t compactor_phase = 0.0f * proportion[one];
  };

  // Rear hydraulic timber crane and log load of the Swedish timber truck
  // (timmerbil).
  struct TimberTruckEquip {
    static constexpr std::size_t max_logs = 10;
    bool lights_on = true;
    bool crane_active = false;
    radians_t crane_yaw = 0.0f * u::rad;
    radians_t boom_pitch = 0.0f * u::rad;
    std::size_t log_count = 0;
    seconds_t crane_recovery {};
  };

  // The crane truck's outriggers, slewing telescopic boom, rope and load
  // (game/crane_truck.hh).
  struct CraneTruckEquip {
    // The boom's head to the hook's throat with the hook hoisted home.
    static constexpr meters_t stowed_line = 1.0f * u::m;
    static constexpr meters_t rope = 14.0f * u::m;
    bool lights_on = true;
    // Wanted set up, and how far along it is: 0 packed on the deck, 1
    // standing on its outriggers with the boom up.
    bool rigged = false;
    proportion_t raised = 0.0f * proportion[one];
    // About the turntable, positive to the left of straight ahead.
    radians_t slew = 0.0f * u::rad;
    radians_per_second_t slew_rate = 0.0f * u::rad / u::s;
    // How far out the hook is, of all the boom allows.
    proportion_t reach = 0.0f * proportion[one];
    meters_t line = stowed_line;
    // How far the rope was stretched beyond its length last step.
    meters_t stretch {};
    std::optional<Machine> load;

    // Not free to drive off.
    bool working () const {
      return rigged || raised > 0.0f * proportion[one];
    }
  };

  // One billowing skywriting smoke puff trailing behind the bush plane.
  struct PlaneSmokePuff {
    position_t position {};
    velocity_t velocity {};
    seconds_t age = 0.0f * u::s;
    seconds_t lifetime = 3.2f * u::s;
  };

  // Propeller spin, landing/nav lights, and skywriting smoke trail state of
  // the bush propeller plane parked by the garage runway.
  struct PlaneEquip {
    radians_t prop_angle = 0.0f * u::rad;
    proportion_t prop_blur = 0.0f * proportion[one];
    bool lights_on = true;
    bool smoke_on = false;
    seconds_t smoke_timer = 0.0f * u::s;
    std::vector<PlaneSmokePuff> smoke;
  };

  // Nitro flame exhaust boost and neon roll-bar lights of the Monster Truck.
  struct MonsterTruckEquip {
    bool lights_on = true;
    bool nitro = false;
  };

  // One colorful sparkle puff popped from the Ice Cream Truck's roof cone.
  struct ConfettiSpark {
    position_t position {};
    velocity_t velocity {};
    seconds_t age = 0.0f * u::s;
    seconds_t lifetime = 1.6f * u::s;
    std::uint8_t color_index = 0;
  };

  // Roof cone party sparkles and fairy lights of the Ice Cream Truck.
  struct IceCreamTruckEquip {
    bool lights_on = true;
    bool party_on = false;
    radians_t cone_spin = 0.0f * u::rad;
    seconds_t spark_timer = 0.0f * u::s;
    std::vector<ConfettiSpark> sparks;
  };

  // One billowing launchpad steam-suppression or high-altitude exhaust puff
  // trailing behind the NASA Space Shuttle Orbiter.
  struct ShuttlePlumePuff {
    position_t position {};
    velocity_t velocity {};
    seconds_t age = 0.0f * u::s;
    seconds_t lifetime = 2.8f * u::s;
    meters_t start_radius = 0.9f * u::m;
    meters_t end_radius = 4.6f * u::m;
    bool steam = false;
  };

  // Articulated orbiter systems, main-engine throttle, RCS verniers, and plume
  // particles of the realistic NASA Space Shuttle Orbiter.
  struct NasaShuttleEquip {
    bool bay_doors_open = false;
    bool main_burn = false;
    bool lights_on = true;
    bool chute_deployed = false;
    proportion_t bay_doors = 0.0f * proportion[one];
    proportion_t gear_down = 1.0f * proportion[one];
    proportion_t throttle = 0.0f * proportion[one];
    proportion_t speedbrake = 0.0f * proportion[one];
    proportion_t chute_open = 0.0f * proportion[one];
    // 0 = airborne triple recovery canopies overhead, 1 = tail-cone runway
    // drag parachute streaming aft behind the vertical stabilizer.
    proportion_t chute_trail = 0.0f * proportion[one];
    seconds_t chute_stopped_time = 0.0f * u::s;
    radians_t elevon_pitch = 0.0f * u::rad;
    radians_t elevon_roll = 0.0f * u::rad;
    control_signal_t rcs_pitch = 0.0f * control_signal[one];
    control_signal_t rcs_yaw = 0.0f * control_signal[one];
    control_signal_t rcs_roll = 0.0f * control_signal[one];
    seconds_t plume_timer = 0.0f * u::s;
    std::vector<ShuttlePlumePuff> plume;
  };

  // The police car's blue lights (blåljus: the roof bar and the grille
  // strobes) and its headlights.
  struct PoliceCarEquip {
    bool lights_on = true;
    bool beacons = false;
  };

  // All mutable per-fleet equipment state carried alongside FleetPoses.
  struct WaterCargo {
    bool boat = false, ski = false, bike = false;
    bool carries (Machine m) const {
      return (m == Machine::boat && boat) || (m == Machine::jet_ski && ski);
    }
    bool operator== (const WaterCargo&) const = default;
  };

  struct FleetEquip {
    FireTruckEquip fire_truck {};
    HarvesterEquip harvester {};
    RallyCarEquip rally_car {};
    GarbageTruckEquip garbage_truck {};
    TimberTruckEquip timber_truck {};
    PlaneEquip plane {};
    MonsterTruckEquip monster_truck {};
    IceCreamTruckEquip ice_cream_truck {};
    NasaShuttleEquip nasa_shuttle {};
    PoliceCarEquip police_car {};
    bool school_bus_lights = true;
    CraneTruckEquip crane_truck {};
    WaterCargo water_cargo {};
  };
}

#endif
