#ifndef MOPPE_GAME_TRAIL_DRIVE_HH
#define MOPPE_GAME_TRAIL_DRIVE_HH

#include <moppe/game/input_frame.hh>
#include <moppe/terrain/roads.hh>

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace moppe::game {
  // A snapshot of the same steel and bridge walls as the moving
  // ground patch. Build once per plan, in the rider's unwrapped image.
  class RideBarriers {
  public:
    void gather (const terrain::RoadSurface& surface,
                 plan_extent_t period,
                 plan_position_t here);
    bool clear (plan_position_t a, plan_position_t b, meters_t radius) const;

  private:
    struct Span {
      plan_position_t a, b;
    };
    std::vector<Span> m_spans;
  };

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

  struct PostedRoute;

  struct RoadRide {
    std::size_t road = 0;
    std::size_t first = 0;
    meters_t offset {};
    bool forward = true;
    meters_t half_width {}, lane {};
    bool joined = false;
    bool beside = false;
    // A board gives a finite path across junctions. A bare road tap
    // stays on just the selected way, including around a closed loop.
    std::shared_ptr<const PostedRoute> route {};

    static std::optional<RoadRide>
    from_post (std::shared_ptr<const PostedRoute> route, plan_extent_t period);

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
    // A long rail may require several short approaches along the verge.
    plan_position_t approach (const terrain::RoadNetwork&,
                              plan_extent_t period,
                              plan_position_t here,
                              const RideBarriers& walls,
                              meters_t radius);
    // Keep an approach over grass separate until we have actually joined.
    std::optional<RoadLead> follow (const terrain::RoadNetwork&,
                                    plan_extent_t period,
                                    plan_position_t here,
                                    speed_t speed,
                                    bool fast,
                                    const RideBarriers& walls = {});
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
  struct MachineBody;
  enum class Machine : std::uint8_t;

  // Return a lower speed only if the rider's way is occupied. These
  // are the same nearby bodies the simulation is about to step.
  std::optional<speed_t> traffic_limit (std::span<const MachineBody> others,
                                        Machine machine,
                                        position_t here,
                                        plan_position_t aim,
                                        speed_t speed);

  // Track progress towards one waypoint. Turning back can initially
  // increase the remaining distance, especially while braking.
  struct RouteProgress {
    seconds_t idle {};
    meters_t nearest = 1000.f * u::m;
    radians_t aligned = PI * u::rad;
    speed_t slowest = 100.f * u::m / u::s;
    bool stalled (meters_t range,
                  seconds_t dt,
                  radians_t angle = {},
                  speed_t speed = {});
  };

  struct RideSteering {
    control_signal_t turn {};
    bool drive (InputFrame&,
                const RideAim&,
                speed_t speed,
                seconds_t dt,
                Machine machine);
  };
}

#endif
