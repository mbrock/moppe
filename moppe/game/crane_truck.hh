#ifndef MOPPE_GAME_CRANE_TRUCK_HH
#define MOPPE_GAME_CRANE_TRUCK_HH

// The crane truck's crane. Standing still, the driver sets it up: the
// outriggers go out and down and the boom rises off the cab. From then
// on the driving controls work the crane until it is packed up again:
// steering slews it, the throttle moves the hook out and in (the boom
// lowers as it telescopes), and climbing and descending hoist the rope.
// The hook takes hold of a machine as the helicopter's does
// (game/sling.hh), and holds it only while someone is at the levers.

#include <moppe/game/vehicle_equip.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/map/surface.hh>

#include <optional>

namespace moppe::game {
  class GameSession;

  // The heaviest it lifts: the tractor and the cars, not the big trucks.
  inline constexpr kilograms_t crane_capacity = 4000.0f * u::kg;

  // How far back the chase camera stands to take in the crane at work.
  inline constexpr meters_t crane_view = 17.0f * u::m;

  // The crane's moving parts in the truck's frame.
  struct CranePose {
    Mat4 turntable;
    // About the boom's hinge, +z out along the boom.
    Mat4 boom;
    radians_t luff {};
    // How far the innermost section has slid out.
    meters_t extension {};
    // Where the rope leaves the boom's head.
    displacement_t tip;
  };
  CranePose crane_pose (const CraneTruckEquip& crane);

  // The throat of the empty hook, hanging plumb.
  position_t crane_hook (const GameSession& session);

  // Driving it, all but standing, upright on its wheels.
  bool can_set_up_crane (const GameSession& session);
  // At the levers with the crane set up.
  bool operating_crane (const GameSession& session);

  // The machine beside the empty hook, whether or not the crane can lift
  // it, and whether it can.
  std::optional<Machine> crane_load_within_reach (const GameSession& session);
  bool crane_can_lift (const GameSession& session, Machine machine);
  void hook_crane_load (GameSession& session, Machine machine);

  // The crane folded away at once, its load let go.
  void fold_crane (GameSession& session);

  namespace session_detail {
    // Moves the crane by the controls and pulls on its load.
    void tend_crane (GameSession& session,
                     const map::SurfaceGeometry& surface,
                     seconds_t dt);
  }
}

#endif
