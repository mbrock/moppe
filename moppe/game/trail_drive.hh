#ifndef MOPPE_GAME_TRAIL_DRIVE_HH
#define MOPPE_GAME_TRAIL_DRIVE_HH

#include <moppe/game/input_frame.hh>
#include <moppe/terrain/roads.hh>

#include <optional>

namespace moppe::game {
  // A small local window on the particular road we clicked. The selected
  // polyline stays put even at a junction or where another road retraces
  // it. At a loop seam every returned point is in the rider's image.
  struct RoadLead {
    plan_position_t centre, aim;
    plan_direction_t way;
    meters_t across {};
    meters_t end {};
    speed_t cruise {};
  };

  struct RoadRide {
    std::size_t road = 0;
    std::size_t first = 0;
    meters_t offset {};
    bool forward = true;
    meters_t half_width {}, lane {};
    bool joined = false;

    static bool selectable (const terrain::RoadSample& sample);
    static std::optional<RoadRide> choose (const terrain::RoadNetwork&,
                                           const terrain::RoadSurface&,
                                           plan_extent_t period,
                                           plan_position_t here,
                                           direction_t heading,
                                           plan_position_t click);
    plan_position_t entry (const terrain::RoadNetwork&,
                           plan_extent_t period,
                           plan_position_t here) const;
    // Keep an approach over grass separate until we have actually joined.
    std::optional<RoadLead> follow (const terrain::RoadNetwork&,
                                    plan_extent_t period,
                                    plan_position_t here,
                                    speed_t speed,
                                    bool fast);
  };

  // One gesture begins as a tap. Moving a few points or staying down on
  // the ground pulls the target along under the mouse. A road tap can be
  // held without leaving the lane until the player actually drags.
  struct RidePull {
    bool held = false, dragging = false;
    points_t x {}, y {};
    seconds_t age {}, until_plan {};
    void press (points_t px, points_t py);
    void release ();
    void update (points_t px, points_t py, bool road, seconds_t dt);
  };

  // Translate a moving or fixed target into the same inputs as the rider.
  // Never teleport the machine or let a second road assist fight the line.
  struct RideAim {
    radians_t angle {};
    meters_t range {};
    speed_t cruise {};
    bool stopping = false;
    bool road = false;
  };
  struct RideSteering {
    control_signal_t turn {};
    bool drive (InputFrame&, const RideAim&, speed_t speed, seconds_t dt);
  };
}

#endif
