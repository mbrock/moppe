#ifndef MOPPE_GAME_EQUIPMENT_STEP_HH
#define MOPPE_GAME_EQUIPMENT_STEP_HH

// Steps vehicle-mounted and carried firefighting, forestry, and rally
// equipment (fire hose, fire truck water cannon, wildfire, harvester crane and
// tree felling, rally car turbo, and helicopter water bucket) against a
// GameSession without touching the GPU renderer.

#include <moppe/game/fire_hose.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/trunk_field.hh>

#include <cstdint>
#include <string_view>
#include <vector>

namespace moppe::game {
  struct EquipmentSystems {
    WildfireSystem& wildfire;
    WaterCannon& water_cannon;
    FireHose& fire_hose;
    HeliBucket& heli_bucket;
  };

  struct EquipmentStepResult {
    // Forest tree indices felled this step (for renderer removal).
    std::vector<std::uint32_t> felled_trees;
    bool wildfire_extinguished = false;
    std::size_t new_wildfires = 0;
  };

  // Spawns a tipping forest tree at `root` falling toward `fall_dir` (and
  // leaves a fresh stump at `root`).
  void spawn_falling_tree (HarvesterEquip& equip,
                           const WorldGround& ground,
                           const position_t& root,
                           const direction_t& fall_dir,
                           meters_t length = 11.5f * u::m,
                           meters_t radius = 0.24f * u::m,
                           std::uint8_t species = 0);

  // Advances falling-tree tipping physics and emits impact dust/foliage bursts.
  void step_fallen_trees (GameSession& session,
                          seconds_t dt,
                          const WorldGround& ground);

  EquipmentStepResult step_vehicle_equipment (GameSession& session,
                                              const InputFrame& input,
                                              bool was_holding_hose,
                                              seconds_t dt,
                                              const WorldGround& ground,
                                              mov::TrunkField& trunk_field,
                                              EquipmentSystems& systems,
                                              std::string_view demo_mode = {});
}

#endif
