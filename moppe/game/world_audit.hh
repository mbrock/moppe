// Automated geometric and hydrological integrity audit over a finished world:
// flags submerged non-bridge roads, wet dead-end turning loops, knife-edge
// road embankments, low-clearance bridges, sloping still water, and perched
// water rims with exact world coordinates for automated testing and live
// moppe-studio inspection.
#ifndef MOPPE_GAME_WORLD_AUDIT_HH
#define MOPPE_GAME_WORLD_AUDIT_HH

#include <moppe/map/surface.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/water_view.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace moppe::game {
  enum class AuditKind : std::uint8_t {
    submerged_road = 0,
    wet_turning_loop = 1,
    road_cliff_step = 2,
    bridge_low_clearance = 3,
    sloping_still_water = 4,
    perched_water_rim = 5,
  };

  constexpr std::size_t audit_kind_count = 6;

  std::string_view audit_kind_name (AuditKind kind) noexcept;
  std::optional<AuditKind> parse_audit_kind (std::string_view name) noexcept;

  struct AuditFinding {
    AuditKind kind = AuditKind::submerged_road;
    plan_position_t at {};
    meters_t severity = 0.0f * u::m;
    meters_t ground = 0.0f * u::m;
    meters_t water = 0.0f * u::m;
    meters_t road = 0.0f * u::m;
    std::uint32_t road_index = 0;
  };

  struct AuditReport {
    std::array<std::size_t, audit_kind_count> counts {};
    std::vector<AuditFinding> worst;
    std::size_t road_samples_checked = 0;
    std::size_t water_cells_checked = 0;

    std::size_t total_defects () const noexcept {
      std::size_t sum = 0;
      for (std::size_t n : counts)
        sum += n;
      return sum;
    }
  };

  AuditReport audit_world (const map::SurfaceGeometry& surface,
                           terrain::WaterView water,
                           const terrain::RoadNetwork& roads,
                           std::size_t max_findings = 25,
                           std::optional<AuditKind> filter = std::nullopt);
}

#endif
