#ifndef MOPPE_GAME_TRAIL_DRIVE_HH
#define MOPPE_GAME_TRAIL_DRIVE_HH

#include <moppe/game/directions.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/shared/point_tap.hh>

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace moppe::game {
  enum class RidePace { amble, cruise, brisk };
  struct RideStyle {
    const char* name;
    speed_t road, cross_country, drag;
    metres_per_second_squared_t lateral, braking, recovery;
  };
  const RideStyle& ride_style (RidePace pace);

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

  // The same samples the rider reads to brake before a bend. Positions are
  // in travel order on the selected lane, even across a map seam. Only
  // the last interval may be shorter than the regular station spacing.
  struct RoadGuide {
    static constexpr auto stride = 4.f * u::m;
    static constexpr std::size_t capacity = 19;
    std::array<plan_position_t, capacity> at {};
    std::size_t count = 0;
  };

  // A small local window on the particular road we clicked. The selected
  // polyline stays put even at a junction or where another road retraces
  // it. At a loop seam every returned point is in the rider's image.
  struct RoadLead {
    plan_position_t centre, aim;
    plan_direction_t way;
    meters_t across {};
    meters_t lateral {}; // positive right in the requested direction
    meters_t end {};
    speed_t cruise {};
    RoadGuide guide;
    bool following = false;

    // At a distance along this lane, clamped to the preview's limits.
    plan_position_t ahead (meters_t distance) const;
    bool helm (InputFrame& input, radians_t angle, speed_t speed) const;
  };

  enum class Machine : std::uint8_t;

  // Off-road plans must allow a restart halfway up a slope without jets.
  grade_t riding_grade (Machine machine);

  // A low-speed movement can face away from the destination. Check
  // traffic and obstructions in the direction the car actually travels.
  struct ParkingMove {
    control_signal_t turn {};
    speed_t pace {};
    bool reverse = false;

    plan_position_t
    sweep (position_t here, direction_t heading, speed_t speed) const;
    void drive (InputFrame&, speed_t speed) const;
  };

  class ThreePointTurn {
  public:
    bool manoeuvring () const {
      return m_phase != Phase::enter && m_phase != Phase::done;
    }

    std::optional<ParkingMove> advance (Machine machine,
                                        const RoadLead& lane,
                                        direction_t heading,
                                        speed_t speed);

  private:
    enum class Phase { enter, across, brake, reverse, stop, done };
    Phase m_phase = Phase::enter;
    control_signal_t m_lock {};
  };

  // A frame-local offer. Its caller owns the content, never a timer or
  // a second cursor. Recompute from the current rider's readout each tick.
  struct RoutePrompt {
    plan_position_t at;
    meters_t ahead;
  };

  struct RideReadout {
    using Turn = PostedRoute::Turn;
    meters_t remaining {};
    meters_t station {};
    bool forward = true;
    // Window in route metres, open at the trailing end. A positive
    // tail keeps an offer visible for a short distance past its anchor.
    std::optional<RoutePrompt> offer (plan_position_t at,
                                      meters_t along,
                                      meters_t reach,
                                      meters_t tail = {}) const {
      const auto ahead = forward ? along - station : station - along;
      if (ahead <= -tail || ahead > reach)
        return {};
      return RoutePrompt { at, ahead };
    }
    // Next decision (including straight through), in route coordinates.
    std::optional<PostedRoute::Junction> fork {};
    // Distance from the rider. The point is on the unwrapped route.
    std::optional<PostedRoute::Junction> next {};
  };

  struct MachineBody;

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
    ThreePointTurn turn {};
    enum class Pass { home, out, returning } pass = Pass::home;

    // Adjust the steering target and guide. The route and its right
    // lane remain the reference for measuring progress and clearance.
    void overtake (RoadLead& lead,
                   const terrain::RoadNetwork& roads,
                   plan_extent_t period,
                   const MachineBody& self,
                   speed_t speed,
                   std::span<const MachineBody> traffic,
                   const RideBarriers& walls = {});

    static std::optional<RoadRide>
    from_post (std::shared_ptr<const PostedRoute> route, plan_extent_t period);

    // A finite itinerary excludes the approach and final walk. Before
    // joining, the steering cursor's look-ahead is not distance covered.
    [[nodiscard]] std::optional<RideReadout> readout () const;
    [[nodiscard]] bool off_course (const RoadLead& lead) const;

    static bool selectable (const terrain::RoadSample& sample);
    // A held control can take the lane under the wheels, never a U-turn
    // or a different road under the pointer at a junction.
    static std::optional<RoadRide> along_road (const terrain::RoadNetwork&,
                                               const terrain::RoadSurface&,
                                               plan_extent_t period,
                                               plan_position_t here,
                                               direction_t heading,
                                               plan_position_t target);
    static std::optional<RoadRide> choose (const terrain::RoadNetwork&,
                                           const terrain::RoadSurface&,
                                           plan_extent_t period,
                                           plan_position_t here,
                                           direction_t heading,
                                           plan_position_t click);
    plan_position_t entry (const terrain::RoadNetwork&,
                           plan_extent_t period,
                           plan_position_t here) const;
    // Hover begins on the selected stretch, without first joining it.
    RoadGuide preview_lane (const terrain::RoadNetwork&,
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
                                    RidePace pace = RidePace::cruise,
                                    const RideBarriers& walls = {});
  };

  // A tap on the machine has a different meaning once it has stopped.
  // Hover and click make the same decision, in metres at every zoom.
  enum class RideTap { go, stop, get_off };
  RideTap
  ride_tap (bool on_vehicle, bool navigating, meters_t distance, speed_t speed);

  // A stop borrows the current road only to steer. No target behind
  // the bike, no U-turn, no throttle to reach an exact parking place.
  struct RideStop {
    speed_t initial {};
    seconds_t elapsed {};
    bool can_shift = true;
    static meters_t clearance (Machine machine);
    plan_position_t aim (const RoadRide& ride,
                         const RoadLead& lead,
                         meters_t margin,
                         bool deck) const;
    bool
    slow (InputFrame& input, speed_t forward, seconds_t dt, bool obstructed);
  };

  // One gesture begins as a tap. Moving a few points or staying down on
  // the ground pulls the target along under the mouse. A road tap can be
  // held without leaving the lane until the player actually drags.
  struct RidePull {
    bool held = false, dragging = false;
    PointTap lifted, first;
    bool locked = false;
    std::optional<plan_displacement_t> course;
    points_t x {}, y {};
    points_t aim_x {}, aim_y {};
    seconds_t age {}, until_plan {};
    std::optional<speed_t> pace;
    bool running = false;
    radians_t last_turn {};
    void press (points_t px, points_t py);
    void lift (PointTap tap);
    bool resume (PointTap tap, bool touch);
    bool continuing (PointTap tap, bool touch) const {
      return dragging || lifted.repeated (tap, touch);
    }
    speed_t
    speed_for (RidePace style, meters_t reach, scale_factor_t size) const;
    void release ();
    void update (points_t px, points_t py, bool road, seconds_t dt);
    bool plan_due (bool searching);
    radians_t face (radians_t angle, seconds_t dt);
    void walk (InputFrame& input, meters_t range, radians_t angle, bool fast);
  };

  // Translate a moving or fixed target into the same inputs as the rider.
  // Never teleport the machine or let a second road assist fight the line.
  struct RideAim {
    radians_t angle {};
    meters_t range {};
    speed_t cruise {};
    RidePace pace = RidePace::cruise;
    bool stopping = false;
    bool road = false;
    bool guided = false;
    bool rolling_back = false;
    scale_factor_t size = 1.f * scale_factor[one];
    bool arrived (speed_t speed) const;
    speed_t stopping_speed () const;
  };
  struct TrafficLane {
    const RoadRide& ride;
    const terrain::RoadNetwork& roads;
    plan_extent_t period;
  };

  struct Animal;
  struct AnimalCrossings {
    std::span<const Animal> animals;
    plan_extent_t period;
  };

  // Return a lower speed only if the rider's way is occupied. These
  // are the same nearby bodies the simulation is about to step.
  std::optional<speed_t> traffic_limit (std::span<const MachineBody> others,
                                        Machine machine,
                                        position_t here,
                                        plan_position_t aim,
                                        speed_t speed,
                                        std::optional<TrafficLane> lane = {},
                                        AnimalCrossings crossings = {});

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
    bool road_stalled (seconds_t dt, radians_t angle, speed_t speed);
  };

  // Back straight to a close pin if possible. For a pin inside
  // the turning circle, first make room to come in nose first.
  class ParkAtPin {
  public:
    std::optional<ParkingMove> advance (Machine machine,
                                        const RideAim& aim,
                                        speed_t speed,
                                        bool joining = false);

    bool manoeuvring () const {
      return m_phase != Phase::enter && m_phase != Phase::done;
    }

  private:
    enum class Phase { enter, brake, reverse, line_up, stop, done };
    Phase m_phase = Phase::enter;
    control_signal_t m_lock {};
  };

  struct RideSteering {
    control_signal_t turn {};
    ParkAtPin parking {};
    std::optional<speed_t> road_pace;
    bool paddling = false;
    bool drive (InputFrame&,
                const RideAim&,
                speed_t speed,
                seconds_t dt,
                Machine machine);
  };
}

#endif
