#ifndef MOPPE_GAME_DEMO_STAGING_HH
#define MOPPE_GAME_DEMO_STAGING_HH

// Stages the initial vehicle, equipment, wildfire, and camera state for
// MOPPE_DEMO=<name> (and boat-fish walks) right after world activation.

#include <moppe/game/game_session.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/trunk_field.hh>

#include <optional>
#include <string_view>

namespace moppe::game {
  class BusLine;

  struct DemoStage {
    GameSession& session;
    WorldGround ground;
    const mov::TrunkField& trunks;
    WildfireSystem& wildfire;
    HeliBucket& heli_bucket;
    position_t spawn_position;
    bool boat_demo = false;
    bool jet_ski_demo = false;
    const BusLine* road = nullptr;
    std::optional<meters_t> road_mark;
  };

  void stage_demo (const DemoStage& stage, std::string_view demo);
}

#endif
