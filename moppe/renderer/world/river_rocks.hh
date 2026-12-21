#pragma once

#include <moppe/renderer/world/boulder_hull.hh>

#include <array>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  // A low frequency section of the same hull as the visible stone. The
  // water shader cuts this ellipsoid at the local, sloping water level.
  struct RiverRock {
    displacement_t centre {};
    meters_t height {}, major {}, minor {};
    plan_direction_t axis {};

    explicit RiverRock (const BoulderHull& hull);
  };

  // Flow extends several diameters beyond the centimetre-scale contact
  // field. Keep it independent of the optional reflection and GI budgets.
  class RiverRocks {
  public:
    using RockLanes = std::array<float, 4>;
    static constexpr int side = 36;
    static constexpr meters_t pitch = 3.f * u::m;
    static constexpr meters_t reach = .5f * side * pitch;
    static constexpr std::size_t capacity = 320;
    void begin ();
    void include (std::span<const BoulderSeed> records,
                  const position_t& eye,
                  const plan_extent_t& period);
    std::span<const RockLanes> finish ();

  private:
    struct Nearby {
      BoulderSeed seed;
      displacement_t offset;
      meters_t range;
    };
    struct Shape {
      BoulderSeed seed;
      RiverRock rock;
    };
    std::vector<Nearby> m_near;
    std::vector<Shape> m_shapes, m_next;
    std::vector<RockLanes> m_rows;
  };
}
