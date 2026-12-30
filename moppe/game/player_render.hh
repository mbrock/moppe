#ifndef MOPPE_GAME_PLAYER_RENDER_HH
#define MOPPE_GAME_PLAYER_RENDER_HH

// Shared solid and glow rendering for any player -- local (`owner_slot == 0`)
// or remote peer (`owner_slot >= 1`): fleet, specialized vehicle equipment,
// beacons/lights, helicopter sling and water bucket, handheld fire hose,
// camp (hammock, hearth, frying pan, resting sleeper), and active on-foot or
// airborne body (walker, glider, pogo stick, parachute).

#include <moppe/game/blob_shadow.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/fire_hose.hh>
#include <moppe/game/fleet_render.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/outfit.hh>
#include <moppe/shared/supper.hh>

#include <cstdint>
#include <optional>
#include <span>

namespace moppe::game {
  std::optional<position_t> pick_origin (const MushroomPatch& mushrooms,
                                         const WalkerPose& walker,
                                         std::span<const std::uint32_t> picked);

  struct SaunaPerformance;
  // Shared between the visible player and the shadow caster. Each
  // transition keeps its own local frame until projection.
  struct PlayerRest {
    bool hung = false;
    HammockSite hammock {};
    proportion_t hammock_load = 0.0f * proportion[one];
    radians_t swing = 0.0f * u::rad;
    radians_t gaze_yaw = 0.0f * u::rad;
    inclination_t gaze_pitch = 1.1f * inclination[u::rad];
    PlaceRest place_rest {};
    proportion_t place_rest_load = 0.0f * proportion[one];
    seconds_t pour_age = 100.f * u::s;
    Spoonful meal;

    bool on_seat () const {
      return place_rest.kind != PlaceRest::Kind::none &&
             place_rest_load > .001f * proportion[one];
    }
    bool on_hammock () const {
      return hung && hammock_load > .001f * proportion[one];
    }
  };

  struct PlayerRenderState {
    std::uint32_t owner_slot = 0;
    Outfit outfit = Outfit::blue_jacket;
    const AvatarCustomization* avatar_style = nullptr;
    const VehicleCustomization* vehicle_style = nullptr;
    bool headless = false;
    bool hide_walker = false;
    bool indoors = false;

    const FleetPoses* fleet = nullptr;
    FleetRiders riders {};
    const FleetEquip* equip = nullptr;
    // Cut stumps and ground logs to render alongside the fleet (null if none).
    const HarvesterEquip* timber = nullptr;
    std::optional<RodPose> helm_rod;
    std::optional<SlingPose> sling;
    const HeliBucket* heli_bucket = nullptr;
    const FireHose* fire_hose = nullptr;
    bool fire_hose_spraying = false;

    // Camp: hammock, hearth, frying pan, and whether the player is resting in
    // the hammock.
    PlayerRest rest {};
    position_t hot_stones {};
    bool hearth_laid = false;
    position_t hearth {};
    proportion_t fire_burn = 0.0f * proportion[one];
    bool pan_on = false;
    position_t pan_place {};
    heading_t pan_yaw = 0.0f * heading[u::rad];
    doneness_t pan_cooked = 0.0f * doneness[one];
    std::span<const MushroomSite> pan_mushrooms;
    const Fish* pan_fish = nullptr;
    int pan_eggs = 0;
    PanMotion pan_motion {};

    // Active on-foot / airborne / carried-equipment body.
    const WalkerPose* walker = nullptr;
    const SaunaPerformance* performance = nullptr;
    std::span<const MushroomSite> basket;
    std::optional<position_t> pick_base;
    const GliderPose* glider = nullptr;
    const PogoPose* pogo = nullptr;
    const ParachutePose* parachute = nullptr;
    const AvatarSkeleton* posed = nullptr;
  };

  struct PlayerGlowState {
    std::uint32_t owner_slot = 0;
    std::optional<Machine> driven;
    bool show_bike_flames = false;
    const FleetPoses* fleet = nullptr;
    const FleetEquip* equip = nullptr;
    const WaterCannon* water_cannon = nullptr;
    const HeliBucket* heli_bucket = nullptr;
    bool hearth_laid = false;
    position_t hearth {};
    proportion_t fire_burn = 0.0f * proportion[one];
  };

  // Share the walker's actual support between the figure and its caster.
  Footing walker_footing (const WorldGround& ground, const WalkerPose& pose);

  void cast_player_shadow (render::Renderer& r,
                           seconds_t time,
                           const WorldGround& ground,
                           const WalkerPose& walker,
                           bool basket,
                           const PlayerRest& rest,
                           const SaunaPerformance* performance = nullptr,
                           const AvatarSkeleton* posed = nullptr);

  // Draws one player's solid world geometry (fleet, equipment, camp, tools,
  // and active avatar) into `dl` and `r`.
  void draw_player (render::Renderer& r,
                    render::DrawList& dl,
                    seconds_t time,
                    BlobShadow& blob,
                    const map::SurfaceGeometry& surface,
                    const WorldGround& ground,
                    const PlayerRenderState& player);

  // Draws one player's additive glows, emergency lights, fire, water cannon
  // stream, and helicopter bucket water.
  void draw_player_glows (render::Renderer& r,
                          const FrameView& frame,
                          const PlayerGlowState& player);
}

#endif
