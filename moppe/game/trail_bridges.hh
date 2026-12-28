#pragma once

#include <moppe/terrain/roads.hh>

#include <functional>
#include <optional>
#include <vector>

namespace moppe::game {
  // A board is .23 m deep with a .03 m gap to the next one.
  // Continuous support along the stringers spans those narrow gaps.
  struct TrailBridge {
    static constexpr meters_t half_width = .62f * u::m;
    static constexpr meters_t half_thickness = .032f * u::m;

    struct Bay {
      plan_position_t from, to;
      meters_t length, first, last;
    };
    std::vector<Bay> bays;
    meters_t length {}, crest {};
    std::optional<meters_t> support (plan_position_t p) const;
  };

  // Additional timber spans over wet patches on walking routes.
  // RoadSurface already owns the road network's surveyed crossings.
  class TrailBridges {
  public:
    using Water = std::function<std::optional<meters_t> (plan_position_t)>;
    using Ground = std::function<meters_t (plan_position_t)>;

    explicit TrailBridges (plan_extent_t period);

    // The spans a road needs. Roads can be surveyed side by side and
    // their spans added in order afterwards.
    std::vector<TrailBridge> survey (const terrain::Road&,
                                     const Ground& bank,
                                     const Water& stream) const;
    void add (TrailBridge span);
    std::optional<terrain::SurfaceElevation> floor (plan_position_t at) const;

  private:
    std::size_t row (meters_t z) const;
    plan_extent_t m_period;
    std::vector<TrailBridge> m_spans;
    std::vector<std::vector<std::size_t>> m_rows;
  };
}
