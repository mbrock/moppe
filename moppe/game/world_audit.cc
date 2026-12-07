#include <moppe/game/world_audit.hh>

#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    constexpr meters_t dedupe_radius = 45.0f * u::m;
    constexpr meters_t wet_depth_margin = 0.04f * u::m;
    constexpr meters_t road_submerge_margin = 0.05f * u::m;
    constexpr meters_t bridge_clearance_min = 0.25f * u::m;
    constexpr meters_t road_cliff_limit = 2.25f * u::m;
    constexpr meters_t perched_rim_margin = 0.20f * u::m;
    constexpr meters_t road_sample_step = 4.0f * u::m;
    constexpr speed_t still_flow_limit = 0.15f * (u::m / u::s);

    meters_t ground_at (const map::SurfaceGeometry& surface,
                        const plan_position_t& at) {
      return terrain::surface_elevation_value (
               spatial::sample<terrain::surface_elevation> (
                 surface, at_height (at, 0.0f * u::m))) *
             u::m;
    }

    meters_t water_at (terrain::WaterView water, const plan_position_t& at) {
      return terrain::surface_elevation_value (
               water.sample<terrain::surface_elevation> (
                 at_height (at, 0.0f * u::m))) *
             u::m;
    }

    speed_t flow_speed_at (terrain::WaterView water,
                           const plan_position_t& at) {
      const Vec3 v =
        water.sample<terrain::water_velocity> (at_height (at, 0.0f * u::m))
          .numerical_value_in (u::m / u::s);
      return std::hypot (v[0], v[2]) * (u::m / u::s);
    }

    bool within_dedupe (const plan_position_t& a,
                        const plan_position_t& b,
                        meters_t period_x,
                        meters_t period_z) {
      const meters_t dx =
        terrain::minimum_image_delta (x_of (a) - x_of (b), period_x);
      const meters_t dz =
        terrain::minimum_image_delta (z_of (a) - z_of (b), period_z);
      return dx * dx + dz * dz <= dedupe_radius * dedupe_radius;
    }

    void record_finding (AuditReport& report,
                         const AuditFinding& finding,
                         meters_t period_x,
                         meters_t period_z) {
      for (AuditFinding& existing : report.worst) {
        if (existing.kind == finding.kind &&
            within_dedupe (existing.at, finding.at, period_x, period_z)) {
          if (finding.severity > existing.severity)
            existing = finding;
          return;
        }
      }
      ++report.counts[static_cast<std::size_t> (finding.kind)];
      report.worst.push_back (finding);
    }
  }

  std::string_view audit_kind_name (AuditKind kind) noexcept {
    switch (kind) {
    case AuditKind::submerged_road:
      return "submerged_road";
    case AuditKind::wet_turning_loop:
      return "wet_turning_loop";
    case AuditKind::road_cliff_step:
      return "road_cliff_step";
    case AuditKind::bridge_low_clearance:
      return "bridge_low_clearance";
    case AuditKind::sloping_still_water:
      return "sloping_still_water";
    case AuditKind::perched_water_rim:
      return "perched_water_rim";
    }
    return "unknown";
  }

  std::optional<AuditKind> parse_audit_kind (std::string_view name) noexcept {
    for (std::size_t i = 0; i < audit_kind_count; ++i) {
      const auto kind = static_cast<AuditKind> (i);
      if (audit_kind_name (kind) == name)
        return kind;
    }
    return std::nullopt;
  }

  AuditReport audit_world (const map::SurfaceGeometry& surface,
                           terrain::WaterView water,
                           const terrain::RoadNetwork& roads,
                           std::size_t max_findings,
                           std::optional<AuditKind> filter) {
    AuditReport report;
    const terrain::TerrainDomain& domain = surface.domain ();
    const meters_t period_x = domain.period_x ();
    const meters_t period_z = domain.period_z ();
    const plan_extent_t period = plan_extent (period_x, period_z);
    const meters_t spacing =
      std::max (domain.spacing_x (), domain.spacing_z ());
    const auto& elevations = spatial::get<terrain::surface_elevation> (surface);

    // 1. Audit every built cart road segment (centerline + shoulders) and
    //    every bridge deck against water and terrain geometry.
    for (std::size_t r = 0; r < roads.roads.size (); ++r) {
      const terrain::Road& road = roads.roads[r];
      if (road.kind != terrain::Road::Kind::Road || road.points.size () < 2 ||
          road.heights.size () != road.points.size ())
        continue;
      std::vector<bool> bridged_seg (road.points.size (), false);
      for (const terrain::RoadBridge& b : road.bridges)
        for (std::size_t k = b.first + 1;
             k <= b.last && k < bridged_seg.size ();
             ++k)
          bridged_seg[k] = true;

      for (std::size_t i = 1; i < road.points.size (); ++i) {
        const plan_position_t p0 = road.points[i - 1];
        const plan_position_t p1 = road.points[i];
        const plan_displacement_t span_vec = p1 - p0;
        const meters_t seg_len = hypot (span_vec);
        const int steps =
          std::max (1,
                    static_cast<int> (std::ceil (
                      (seg_len / road_sample_step).numerical_value_in (one))));
        const meters_t h0 =
          terrain::surface_elevation_value (road.heights[i - 1]) * u::m;
        const meters_t h1 =
          terrain::surface_elevation_value (road.heights[i]) * u::m;
        const bool is_bridge = bridged_seg[i];

        for (int s = 0; s <= steps; ++s) {
          if (i > 1 && s == 0)
            continue;
          const proportion_t t =
            (static_cast<float> (s) / static_cast<float> (steps)) *
            proportion[one];
          const plan_position_t at = p0 + span_vec * t.numerical_value_in (one);
          const meters_t rh = h0 + (h1 - h0) * t.numerical_value_in (one);
          const meters_t gh = ground_at (surface, at);
          const meters_t wh = water ? water_at (water, at) : gh;
          const meters_t depth = wh - gh;
          ++report.road_samples_checked;

          if (is_bridge) {
            if (water && depth > wet_depth_margin) {
              const meters_t clearance = rh - wh;
              if (clearance < bridge_clearance_min) {
                record_finding (
                  report,
                  { .kind = AuditKind::bridge_low_clearance,
                    .at = at,
                    .severity = bridge_clearance_min - clearance,
                    .ground = gh,
                    .water = wh,
                    .road = rh,
                    .road_index = static_cast<std::uint32_t> (r) },
                  period_x,
                  period_z);
              }
            }
          } else {
            if (water && depth > wet_depth_margin &&
                wh - rh > -road_submerge_margin) {
              const meters_t excess = (wh + road_submerge_margin) - rh;
              record_finding (report,
                              { .kind = AuditKind::submerged_road,
                                .at = at,
                                .severity = excess,
                                .ground = gh,
                                .water = wh,
                                .road = rh,
                                .road_index = static_cast<std::uint32_t> (r) },
                              period_x,
                              period_z);
            }
            const meters_t step = abs (rh - gh);
            if (step > road_cliff_limit) {
              record_finding (report,
                              { .kind = AuditKind::road_cliff_step,
                                .at = at,
                                .severity = step - road_cliff_limit,
                                .ground = gh,
                                .water = wh,
                                .road = rh,
                                .road_index = static_cast<std::uint32_t> (r) },
                              period_x,
                              period_z);
            }
          }
        }
      }
    }

    // 2. Audit every dead-end turning loop against water so hamlets never
    //    dump a gravel loop into a lake or river outlet.
    if (water) {
      for (const terrain::RoadTurning& turning :
           terrain::road_turnings (roads, period)) {
        if (turning.heights.size () != turning.points.size ())
          continue;
        for (std::size_t i = 0; i < turning.points.size (); ++i) {
          const plan_position_t at = turning.points[i];
          const meters_t rh =
            terrain::surface_elevation_value (turning.heights[i]) * u::m;
          const meters_t gh = ground_at (surface, at);
          const meters_t wh = water_at (water, at);
          ++report.road_samples_checked;
          if (wh - gh > wet_depth_margin && wh - rh > -road_submerge_margin) {
            record_finding (
              report,
              { .kind = AuditKind::wet_turning_loop,
                .at = at,
                .severity = (wh + road_submerge_margin) - rh,
                .ground = gh,
                .water = wh,
                .road = rh,
                .road_index = static_cast<std::uint32_t> (turning.road) },
              period_x,
              period_z);
          }
        }
      }
    }

    // 3. Audit water-sheet gravity & shoreline consistency on a stride that
    //    finishes quickly even on 4096x4096 macro worlds.
    if (water) {
      const std::size_t w = domain.width ();
      const std::size_t h = domain.height ();
      const std::size_t stride =
        std::max<std::size_t> (1, std::min (w, h) / 512);
      const meters_t still_tilt_limit =
        std::max (0.20f * u::m, 0.06f * spacing);
      for (std::size_t z = 0; z < h; z += stride) {
        const meters_t wz = static_cast<float> (z) * domain.spacing_z ();
        for (std::size_t x = 0; x < w; x += stride) {
          const meters_t wx = static_cast<float> (x) * domain.spacing_x ();
          const plan_position_t at = plan_position (wx, wz);
          const meters_t gh =
            terrain::surface_elevation_value (elevations[z * w + x]) * u::m;
          const meters_t wh = water_at (water, at);
          ++report.water_cells_checked;
          if (wh - gh <= wet_depth_margin)
            continue;

          const speed_t speed = flow_speed_at (water, at);
          const bool still_here = speed < still_flow_limit;
          const std::array<std::pair<std::size_t, std::size_t>, 4> neighbors { {
            { (x + 1) % w, z },
            { (x + w - 1) % w, z },
            { x, (z + 1) % h },
            { x, (z + h - 1) % h },
          } };
          for (std::size_t ni = 0; ni < neighbors.size (); ++ni) {
            const auto& [nx, nz] = neighbors[ni];
            const meters_t ngh =
              terrain::surface_elevation_value (elevations[nz * w + nx]) * u::m;
            const plan_position_t nat =
              plan_position (static_cast<float> (nx) * domain.spacing_x (),
                             static_cast<float> (nz) * domain.spacing_z ());
            const meters_t nwh = water_at (water, nat);
            if (nwh - ngh > wet_depth_margin) {
              if ((ni == 0 || ni == 2) && still_here &&
                  flow_speed_at (water, nat) < still_flow_limit) {
                const meters_t delta = abs (wh - nwh);
                if (delta > still_tilt_limit) {
                  record_finding (report,
                                  { .kind = AuditKind::sloping_still_water,
                                    .at = at,
                                    .severity = delta,
                                    .ground = gh,
                                    .water = wh,
                                    .road = nwh },
                                  period_x,
                                  period_z);
                }
              }
            } else {
              // Unbanked overhang height: bounded by both the water depth on
              // the wet cell and the height above the lower dry neighbor, so
              // thin alpine brooks hugging steep cliffs are not confused with
              // hovering water walls.
              const meters_t perched = std::min (wh - gh, wh - ngh);
              if (perched > perched_rim_margin) {
                record_finding (report,
                                { .kind = AuditKind::perched_water_rim,
                                  .at = at,
                                  .severity = perched,
                                  .ground = ngh,
                                  .water = wh,
                                  .road = gh },
                                period_x,
                                period_z);
              }
            }
          }
        }
      }
    }

    if (filter) {
      std::erase_if (report.worst,
                     [&] (const AuditFinding& f) { return f.kind != *filter; });
    }
    std::ranges::sort (report.worst,
                       [] (const AuditFinding& a, const AuditFinding& b) {
                         return a.severity > b.severity;
                       });
    if (report.worst.size () > max_findings)
      report.worst.resize (max_findings);
    return report;
  }
}
