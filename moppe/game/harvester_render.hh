#ifndef MOPPE_GAME_HARVESTER_RENDER_HH
#define MOPPE_GAME_HARVESTER_RENDER_HH

#include <moppe/game/fleet_render.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace moppe::game {
  // Freshly cut stump left in the forest where the harvester felled a tree.
  struct CutStump {
    position_t root {};
    meters_t radius = 0.22f * u::m;
    std::uint8_t species = 0;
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

  // World-space position of the harvester head's chainsaw bar / grapple throat,
  // for tree targeting and sawdust emission.
  position_t harvester_head_position (const CarPose& pose,
                                      const HarvesterEquip& equip);

  void render_harvester (const FleetScene& scene,
                         const CarPose& pose,
                         const Riders& who,
                         const HarvesterEquip& equip,
                         std::uint64_t base);

  // Draws persistent cut wood stumps and dropped timber logs in the world.
  void render_harvester_timber (render::DrawList& dl,
                                const HarvesterEquip& equip);

  // Additive twin amber rotating roof beacons and LED work-light halos.
  void render_harvester_beacons (render::Renderer& renderer,
                                 const CarPose& pose,
                                 const HarvesterEquip& equip,
                                 const position_t& camera,
                                 seconds_t time);
}

#endif
