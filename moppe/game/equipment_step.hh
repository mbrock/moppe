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
  };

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
