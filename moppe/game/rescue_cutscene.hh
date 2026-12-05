#ifndef MOPPE_GAME_RESCUE_CUTSCENE_HH
#define MOPPE_GAME_RESCUE_CUTSCENE_HH

// Five-act real-time in-world Fire Rescue cutscene:
//   1. Fire breaks out and spreads across the dry woods ahead of the garage.
//   2. The garage alarm flashes, the sectional roll-up door opens, and the fire
//      truck rolls out onto the driveway.
//   3. Driving toward the blaze (from behind the truck), a tall forest tree
//      cracks and crashes down across the path, forcing an emergency stop.
//   4. The forest machine (harvester) rumbles in, reaches out with its crane,
//      grabs the fallen tree onto its bunk, and clears the lane.
//   5. The fire truck advances to the fire and blasts its roof water cannon
//      until the flames die out in billowing white steam.

#include <moppe/game/equipment_step.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>

#include <cstdint>
#include <optional>
#include <string>

namespace moppe::game {
  class RescueCutscene {
  public:
    enum class Act : std::uint8_t {
      Idle,
      FireSpreads,
      GarageRollout,
      DriveAndTreeFall,
      HarvesterClears,
      ExtinguishFire,
    };

    // Stages the garage, fire truck, forest machine, and initial outbreak and
    // begins the cutscene.
    void start (GameSession& session,
                const TrailheadBasePlan& base,
                const WorldGround& ground,
                mov::TrunkField& trunks,
                WildfireSystem& wildfire,
                WaterCannon& water_cannon);

    // Ends the cutscene cleanly (whether finished naturally or skipped) and
    // leaves the player ready to play in the fire truck.
    void finish (GameSession& session,
                 const WorldGround& ground,
                 mov::TrunkField& trunks,
                 WildfireSystem& wildfire);

    void stop () noexcept {
      m_active = false;
      m_act = Act::Idle;
    }

    bool active () const noexcept {
      return m_active;
    }

    Act act () const noexcept {
      return m_act;
    }

    seconds_t elapsed () const noexcept {
      return m_elapsed;
    }

    // Current animated garage door opening (0 = closed, 1 = fully open).
    proportion_t door_open () const noexcept {
      return m_door_open;
    }

    // True when a camera cut occurred since the last rendered frame (so TAA
    // resets its temporal history cleanly).
    bool take_cut () noexcept {
      const bool cut = m_cut;
      m_cut = false;
      return cut;
    }

    // Advances the cutscene choreography, vehicles, falling tree, wildfire, and
    // water cannon by `dt`. Returns true on the step the cutscene finishes.
    bool step (seconds_t dt,
               GameSession& session,
               const WorldGround& ground,
               mov::TrunkField& trunks,
               EquipmentSystems& systems);

    // Current cinematic camera reading while active.
    std::optional<FrameCameraReading> camera (const GameSession& session,
                                              const WorldGround& ground) const;

    // Subtle letterbox bars, story caption, and skip hint drawn over the frame.
    void draw_overlay (const Hud& hud,
                       render::DrawList& dl,
                       render::TextList& text,
                       points_t width,
                       points_t height) const;

  private:
    void advance_act (Act next);
    void drive_car_toward (mov::Car& car,
                           const position_t& target,
                           speed_t max_speed,
                           bool reverse = false) const;

    bool m_active = false;
    bool m_cut = false;
    Act m_act = Act::Idle;
    seconds_t m_elapsed = 0.0f * u::s;
    proportion_t m_door_open = 0.0f * proportion[one];

    // Key corridor landmarks anchored to the TrailheadBase garage.
    position_t m_garage_at {};
    direction_t m_dir = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    direction_t m_left = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    position_t m_fire_origin {};
    position_t m_fall_root {};
    position_t m_fall_center {};
    position_t m_truck_stop {};
    position_t m_truck_fight {};
    position_t m_harvester_start {};
    position_t m_harvester_work {};
    position_t m_harvester_aside {};

    int m_spread_stage = 0;
    bool m_tree_spawned = false;
    bool m_tree_grabbed = false;
    bool m_tree_loaded = false;
    bool m_fire_out = false;
    std::string m_caption;
  };
}

#endif
