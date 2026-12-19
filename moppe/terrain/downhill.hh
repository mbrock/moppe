#ifndef MOPPE_TERRAIN_DOWNHILL_HH
#define MOPPE_TERRAIN_DOWNHILL_HH

#include <moppe/terrain/roads.hh>
#include <moppe/terrain/trail.hh>

namespace moppe::terrain {
  inline constexpr auto downhill_start_gate = DownhillRun::start + 5;
  inline std::size_t downhill_finish_gate (const DownhillRun& run) {
    return run.points.size () - 18;
  }

  // A club run leaves a maintained way and returns to it downhill.
  // Compute it from the finished survey on cache hits and fresh builds.
  struct RidingGround {
    SurfaceElevation ground;
    SurfaceElevation water;
  };

  struct ClubWorks {
    std::vector<DownhillRun> runs;
    cubic_meters_t budget {};
    cubic_meters_t spent {};
  };

  // Already at camp or on the circuit? Take the shorter arc to the fork.
  std::vector<plan_position_t> circuit_to_start (const TrailNetwork&,
                                                 plan_position_t here,
                                                 plan_position_t start,
                                                 plan_extent_t period);

  ClubWorks
  plan_downhills (std::span<const plan_position_t> circuit,
                  const RoadNetwork& access,
                  const RoadSurface& roads,
                  plan_extent_t period,
                  const std::function<RidingGround (plan_position_t)>& survey);
}

#endif
