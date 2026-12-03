#ifndef MOPPE_GAME_VEHICLE_EQUIP_HH
#define MOPPE_GAME_VEHICLE_EQUIP_HH

// Renderer-free equipment state for specialized vehicles (fire truck roof
// monitor, forestry harvester crane & timber, rally car lights & turbo).
// Owned by GameLogicState so checkpoints and multiplayer share one source of
// truth.

#include <moppe/gfx/math.hh>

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
    proportion_t cut_progress = 0.0f * proportion[one];
    std::optional<std::uint32_t> target_tree;
    std::optional<CarriedTree> held_tree;
    std::vector<CarriedTree> bunk_logs;
    std::vector<CutStump> stumps;
    std::vector<GroundLog> ground_logs;
  };

  // Quad rally light-pod and turbo anti-lag state of the forest rally car.
  struct RallyCarEquip {
    bool lights_on = true;
    bool turbo = false;
  };

  // All mutable per-fleet equipment state carried alongside FleetPoses.
  struct FleetEquip {
    FireTruckEquip fire_truck {};
    HarvesterEquip harvester {};
    RallyCarEquip rally_car {};
  };
}

#endif
