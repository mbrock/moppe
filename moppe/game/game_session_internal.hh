#ifndef MOPPE_GAME_GAME_SESSION_INTERNAL_HH
#define MOPPE_GAME_GAME_SESSION_INTERNAL_HH

#include <moppe/game/game_session.hh>
#include <moppe/mov/box3d_vec.hh>

#include <cstddef>
#include <optional>

namespace moppe::game::session_detail {
  // Sample motion after all contacts have resolved, once per tick.
  void advance_body (GameSession& session,
                     seconds_t dt,
                     const GroundCover& ground,
                     std::span<const MachineBody> traffic);

  inline Trouble& trouble_of (GameLogicState& logic, Machine machine) {
    return logic.m_trouble[static_cast<std::size_t> (machine)];
  }

  // The ground's height under `at`, as a height above the datum.
  inline meters_t ground_at (const map::SurfaceGeometry& surface,
                             const position_t& at) {
    const Vec3& v = position_value (at);
    return terrain::surface_elevation_value (
             spatial::sample<terrain::surface_elevation> (
               surface, moppe::position (Vec3 (v[0], 0.0f, v[2])))) *
           u::m;
  }

  // Rivers and lakes hold back what goes through them as the sea does,
  // except high alpine lakes locked under solid ice.
  inline meters_t water_at (const WorldParams& world,
                            const map::SurfaceGeometry& surface,
                            terrain::WaterView water,
                            const GameLogicState& logic,
                            const position_t& at) {
    if (mov::on_frozen_ice (surface, at))
      return world.water_level;
    return water_surface_at (world, surface, water, at, logic.m_total_time);
  }

  // What is on the rope rolls free after the walker, and what hangs on
  // the helicopter's line after it.
  inline bool is_hauled (const GameSession& session, Machine machine) {
    const GameLogicState& logic = session.logic ();
    return session.hauling () == machine ||
           (logic.m_sling.hooked && logic.m_sling.load == machine);
  }

  // Hands the controls to whatever the player is getting about on.
  void steer (GameSession& session, Controls k);

  // Parachute touchdown and active rope/sling forces (game_session_reach.cc).
  void finish_parachute (GameSession& session);
  void tend_haul (GameSession& session, seconds_t step);
  void tend_sling (GameSession& session, seconds_t dt);

  // Watercraft landing, fleet stepping, and machine interactions
  // (game_session_vehicles.cc).
  void update_boat_landing (const WorldParams& world,
                            const map::SurfaceGeometry& surface,
                            GameSession& session,
                            terrain::WaterView water);
  // Also used when the rescue cutscene choreographs its own drivers.
  void solve_fleet (const WorldParams& world,
                    const map::SurfaceGeometry& surface,
                    GameSession& session,
                    const mov::TrunkField* trunks,
                    seconds_t dt,
                    const GroundCover& ground,
                    terrain::WaterView water);
  void advance_fleet (const WorldParams& world,
                      const map::SurfaceGeometry& surface,
                      GameSession& session,
                      seconds_t dt,
                      const mov::TrunkField* trunks,
                      const GroundCover& ground,
                      terrain::WaterView water,
                      std::span<const MachineBody> strangers);

  struct TyrePatch {
    plan_position_t at {};
    TyreLoad load {};
  };

  std::optional<TyrePatch> rear_tyre (const WorldParams& world,
                                      const map::SurfaceGeometry& surface,
                                      const GameSession& session,
                                      const GroundCover& ground,
                                      terrain::WaterView water);

  // Ridden bike stunts, wheelies, spray/roost/jet FX, crash/respawn, and
  // star pickups (game_session_bike.cc).
  GameSessionAdvanceResult
  advance_ridden_bike (const WorldParams& world,
                       const map::SurfaceGeometry& surface,
                       GameSession& session,
                       seconds_t dt,
                       const GroundCover& ground,
                       terrain::WaterView water);

  // Look settling, camera following, and speed FOV widening
  // (game_session_camera.cc).
  void advance_session_camera (GameSession& session,
                               const map::SurfaceGeometry& surface,
                               seconds_t dt);
}

#endif
