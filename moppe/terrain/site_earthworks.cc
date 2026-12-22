#include <moppe/terrain/site_earthworks.hh>

#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace moppe::terrain {
  namespace {
    namespace earthworks_parts {
      constexpr proportion_t p0 = 0.0f * proportion[one];
      constexpr proportion_t p1 = 1.0f * proportion[one];
      constexpr meters_t m0 = 0.0f * u::m;
      constexpr radians_t tau = 6.2831853f * u::rad;

      proportion_t smoothstep01 (proportion_t t) {
        const proportion_t x = std::clamp (t, p0, p1);
        const scale_factor_t xf =
          x.numerical_value_in (one) * scale_factor[one];
        return (xf * xf * (3.0f * scale_factor[one] - 2.0f * xf))
                 .numerical_value_in (one) *
               proportion[one];
      }

      plan_direction_t level_dir (const plan_direction_t& d) {
        const auto v = plan_value (d);
        const auto l2 = (v.x () * v.x () + v.z () * v.z ()) * scale_factor[one];
        return l2 > 1e-8f * scale_factor[one]
                 ? plan_unit_direction (v /
                                        std::sqrt (l2.numerical_value_in (one)))
                 : plan_unit_direction (Vec2 (0.0f, 1.0f));
      }

      meters_t rounded_box_outside (
        meters_t lx, meters_t lz, meters_t hx, meters_t hz, meters_t r) {
        const meters_t cr = std::clamp (r, m0, std::min (hx, hz));
        const meters_t rx = std::max (m0, abs (lx) - (hx - cr));
        const meters_t rz = std::max (m0, abs (lz) - (hz - cr));
        return std::max (m0, hypot (rx, rz) - cr);
      }

      meters_t pad_outer_radius (const GradingPad& pad) {
        const meters_t hz = pad.half_z > m0
                              ? pad.half_z + std::max (m0, pad.apron_forward)
                              : pad.half_x;
        const meters_t hx = std::max (pad.half_x, pad.apron_half_x);
        return hypot (hx, hz) + pad.max_batter + 1.0f * u::m;
      }

      EarthworkSample eval_pad (const GradingPad& pad,
                                const plan_extent_t& period,
                                plan_position_t at,
                                SurfaceElevation field) {
        const plan_displacement_t d = torus_offset (pad.center, at, period);
        const meters_t bound = pad_outer_radius (pad);
        if (abs (x_of (d)) > bound || abs (z_of (d)) > bound)
          return { field, p0, ElevationChange {} };

        const plan_direction_t fwd = level_dir (pad.forward);
        const plan_direction_t left = spatial::left_of (fwd);
        const meters_t lx =
          x_of (d) * plan_value (left).x () + z_of (d) * plan_value (left).z ();
        const meters_t lz =
          x_of (d) * plan_value (fwd).x () + z_of (d) * plan_value (fwd).z ();

        meters_t dist = m0;
        if (pad.half_z <= m0) {
          dist = std::max (m0, hypot (lx, lz) - pad.half_x);
        } else {
          dist = rounded_box_outside (
            lx, lz, pad.half_x, pad.half_z, pad.corner_radius);
          if (pad.apron_forward > m0 && pad.apron_half_x > m0) {
            const meters_t apron_cz = pad.half_z + 0.5f * pad.apron_forward;
            const meters_t apron_hz = 0.5f * pad.apron_forward;
            const meters_t ad =
              rounded_box_outside (lx,
                                   lz - apron_cz,
                                   pad.apron_half_x,
                                   apron_hz,
                                   std::min (pad.corner_radius, apron_hz));
            dist = std::min (dist, ad);
          }
        }
        if (dist >= pad.max_batter)
          return { field, p0, ElevationChange {} };

        const meters_t clamped_z =
          pad.half_z > m0 ? std::clamp (lz, -pad.half_z, pad.half_z) : m0;
        const ElevationChange grade_shift = quantity_cast<surface_elevation> (
          clamped_z * pad.along_grade.numerical_value_in (one));
        const SurfaceElevation target = pad.elevation + grade_shift;
        const ElevationChange dh = target - field;
        if (pad.raise_bank && dh <= ElevationChange {})
          return { field, p0, ElevationChange {} };
        const slope_t slope =
          std::max (0.1f * terrain_slope[one],
                    dh >= ElevationChange {} ? pad.fill_slope : pad.cut_slope);
        const meters_t run =
          std::clamp<meters_t> (abs (quantity_cast<isq::length> (dh)) /
                                  slope.numerical_value_in (one),
                                std::max (0.5f * u::m, pad.min_batter),
                                std::max (pad.min_batter, pad.max_batter));
        if (dist >= run)
          return { field, p0, ElevationChange {} };

        const proportion_t t =
          (dist / run).numerical_value_in (one) * proportion[one];
        const proportion_t w = p1 - smoothstep01 (t);
        const ElevationChange delta = dh * w.numerical_value_in (one);
        return { field + delta, w, delta };
      }

      std::size_t wrap_cell (int index, std::size_t count) {
        const int n = static_cast<int> (count);
        const int r = index % n;
        return static_cast<std::size_t> (r < 0 ? r + n : r);
      }
    }
  }

  SiteEarthworks SiteEarthworks::overlapping (plan_position_t center,
                                              meters_t half_x,
                                              meters_t half_z) const {
    SiteEarthworks result (m_period);
    for (const auto& pad : m_pads) {
      const auto d = torus_offset (pad.center, center, m_period);
      const auto reach = earthworks_parts::pad_outer_radius (pad);
      if (abs (x_of (d)) <= half_x + reach && abs (z_of (d)) <= half_z + reach)
        result.add (pad);
    }
    return result;
  }

  EarthworkSample SiteEarthworks::sample (plan_position_t at,
                                          SurfaceElevation field) const {
    using namespace earthworks_parts;
    if (m_pads.empty ())
      return { field, p0, ElevationChange {} };
    SurfaceElevation h = field;
    proportion_t max_w = p0;
    for (const GradingPad& pad : m_pads) {
      const EarthworkSample s = eval_pad (pad, m_period, at, h);
      if (s.weight > p0) {
        h = s.height;
        max_w = std::max (max_w, s.weight);
      }
    }
    return { h, max_w, h - field };
  }

  void
  SiteEarthworks::apply_to_surface (map::SurfaceGeometry& surface,
                                    map::SurfaceReadings* readings,
                                    std::span<SurfaceElevation> sheet) const {
    using namespace earthworks_parts;
    if (m_pads.empty ())
      return;
    const TerrainDomain& domain = surface.domain ();
    const std::size_t w = domain.width ();
    const std::size_t h = domain.height ();
    if (w == 0 || h == 0)
      return;
    const meters_t dx = domain.spacing_x ();
    const meters_t dz = domain.spacing_z ();
    auto& elev = spatial::get<surface_elevation> (surface);
    if (sheet.size () != elev.size ())
      throw std::invalid_argument ("earthworks: water and ground grids differ");
    auto& normals = spatial::get<terrain_normal> (surface);
    auto* erosion =
      readings ? &spatial::get<map::erosion_exposure> (*readings) : nullptr;
    auto* tread =
      readings ? &spatial::get<map::trail_influence> (*readings) : nullptr;

    std::vector<std::pair<int, int>> dirty_cells;
    for (const GradingPad& pad : m_pads) {
      const meters_t reach = pad_outer_radius (pad) + std::max (dx, dz) * 2.0f;
      const int rx =
        static_cast<int> (std::ceil ((reach / dx).numerical_value_in (one)));
      const int rz =
        static_cast<int> (std::ceil ((reach / dz).numerical_value_in (one)));
      const int cx = static_cast<int> (
        std::floor ((x_of (pad.center) / dx).numerical_value_in (one)));
      const int cz = static_cast<int> (
        std::floor ((z_of (pad.center) / dz).numerical_value_in (one)));
      for (int iz = cz - rz; iz <= cz + rz; ++iz) {
        const std::size_t wz = wrap_cell (iz, h);
        for (int ix = cx - rx; ix <= cx + rx; ++ix) {
          const std::size_t wx = wrap_cell (ix, w);
          const std::size_t idx = wz * w + wx;
          const plan_position_t pt = plan_position (
            static_cast<float> (wx) * dx, static_cast<float> (wz) * dz);
          const EarthworkSample s = eval_pad (pad, m_period, pt, elev[idx]);
          if (s.weight <= p0)
            continue;
          // Dry sheet samples encode the old ground, not a water level.
          // Follow the grade there; keep the submerged bank extension
          // below a cut without moving a real lake or stream.
          if (sheet[idx] <= elev[idx])
            sheet[idx] = sheet[idx] == elev[idx]
                           ? s.height
                           : std::min (sheet[idx], s.height);
          elev[idx] = s.height;
          dirty_cells.emplace_back (static_cast<int> (wx),
                                    static_cast<int> (wz));
          // Keep engineered pad interiors free of snowpack mantle lift.
          if (!pad.raise_bank && !pad.landscaped && tread &&
              idx < tread->size () && s.weight >= 0.75f * proportion[one]) {
            (*tread)[idx] = 1.0f * map::trail_influence[one];
          }
          if (!pad.landscaped && erosion && idx < erosion->size ()) {
            const meters_t cut_fill =
              abs (quantity_cast<isq::length> (s.delta));
            if (cut_fill > 0.12f * u::m) {
              const proportion_t scar =
                std::clamp (((cut_fill - 0.12f * u::m) / (0.65f * u::m))
                                .numerical_value_in (one) *
                              proportion[one],
                            p0,
                            0.85f * proportion[one]);
              const auto cur = (*erosion)[idx];
              const auto target =
                scar.numerical_value_in (one) * map::erosion_exposure[one];
              if (target > cur)
                (*erosion)[idx] = target;
            }
          }
        }
      }
    }

    const meters_t span_x = 2.0f * dx;
    const meters_t span_z = 2.0f * dz;
    for (const auto [cx, cz] : dirty_cells) {
      for (int oz = -1; oz <= 1; ++oz) {
        const std::size_t wz = wrap_cell (cz + oz, h);
        const std::size_t z_prev = wrap_cell (cz + oz - 1, h);
        const std::size_t z_next = wrap_cell (cz + oz + 1, h);
        for (int ox = -1; ox <= 1; ++ox) {
          const std::size_t wx = wrap_cell (cx + ox, w);
          const std::size_t x_prev = wrap_cell (cx + ox - 1, w);
          const std::size_t x_next = wrap_cell (cx + ox + 1, w);
          const grade_t dhdx =
            ((elev[wz * w + x_next] - elev[wz * w + x_prev]) / span_x)
              .numerical_value_in (one) *
            grade[one];
          const grade_t dhdz =
            ((elev[z_next * w + wx] - elev[z_prev * w + wx]) / span_z)
              .numerical_value_in (one) *
            grade[one];
          const direction_t n =
            unit_direction (normalized (Vec3 (-dhdx.numerical_value_in (one),
                                              1.0f,
                                              -dhdz.numerical_value_in (one))));
          normals[wz * w + wx] = direction_value (n) * terrain_normal[one];
        }
      }
    }
  }

  void SiteEarthworks::apply_to_tile (
    const TerrainDomain& coarse_domain,
    int tx,
    int tz,
    std::size_t tile_coarse,
    std::size_t factor,
    std::span<SurfaceElevation> tile_heights) const {
    using namespace earthworks_parts;
    if (m_pads.empty () || factor == 0 || tile_coarse == 0)
      return;
    const std::size_t side = tile_coarse * factor;
    if (tile_heights.size () < side * side)
      return;
    const meters_t coarse_dx = coarse_domain.spacing_x ();
    const meters_t coarse_dz = coarse_domain.spacing_z ();
    const meters_t fine_dx = coarse_dx / static_cast<float> (factor);
    const meters_t fine_dz = coarse_dz / static_cast<float> (factor);
    const meters_t tile_w = coarse_dx * static_cast<float> (tile_coarse);
    const meters_t tile_h = coarse_dz * static_cast<float> (tile_coarse);
    // Each coarse sample is the centroid of its fine cells. Start the
    // footprint half a coarse cell before it, including at the torus seam.
    const plan_position_t tile_origin =
      plan_position (static_cast<float> (tx) * tile_w - 0.5f * coarse_dx,
                     static_cast<float> (tz) * tile_h - 0.5f * coarse_dz);
    const plan_position_t tile_center = plan_position (
      x_of (tile_origin) + 0.5f * tile_w, z_of (tile_origin) + 0.5f * tile_h);
    // A station town can put a hundred small pads in one tile. Visit
    // them in grading order, skipping whole rows outside each footprint.
    for (const auto& pad : m_pads) {
      const meters_t reach = pad_outer_radius (pad);
      const plan_displacement_t d =
        torus_offset (pad.center, tile_center, m_period);
      if (abs (x_of (d)) > 0.5f * tile_w + reach ||
          abs (z_of (d)) > 0.5f * tile_h + reach)
        continue;
      for (std::size_t fz = 0; fz < side; ++fz) {
        const meters_t pz =
          z_of (tile_origin) + (static_cast<float> (fz) + 0.5f) * fine_dz;
        if (abs (minimum_image_delta (pz - z_of (pad.center),
                                      z_of (m_period))) > reach)
          continue;
        for (std::size_t fx = 0; fx < side; ++fx) {
          const meters_t px =
            x_of (tile_origin) + (static_cast<float> (fx) + 0.5f) * fine_dx;
          SurfaceElevation& cell = tile_heights[fz * side + fx];
          cell = eval_pad (pad, m_period, plan_position (px, pz), cell).height;
        }
      }
    }
  }

  SurfaceElevation
  SiteEarthworks::balanced_elevation (const ElevationField& ground,
                                      plan_position_t center,
                                      plan_direction_t forward,
                                      meters_t half_x,
                                      meters_t half_z,
                                      SurfaceElevation min_elevation) {
    using namespace earthworks_parts;
    const plan_direction_t fwd = level_dir (forward);
    const plan_direction_t left = spatial::left_of (fwd);
    std::vector<SurfaceElevation> samples;
    if (half_z <= m0) {
      samples.reserve (17);
      samples.push_back (ground (center));
      for (int ring = 1; ring <= 2; ++ring) {
        const meters_t r = half_x * (0.5f * static_cast<float> (ring));
        for (int k = 0; k < 8; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / 8.0f);
          const plan_position_t p =
            center +
            along (plan_unit_direction (Vec2 (libm::cos (a), libm::sin (a))),
                   r);
          samples.push_back (ground (p));
        }
      }
    } else {
      samples.reserve (25);
      for (int ix = -2; ix <= 2; ++ix) {
        const meters_t ox = half_x * (0.5f * static_cast<float> (ix));
        for (int iz = -2; iz <= 2; ++iz) {
          const meters_t oz = half_z * (0.5f * static_cast<float> (iz));
          const plan_position_t p = center + along (left, ox) + along (fwd, oz);
          samples.push_back (ground (p));
        }
      }
    }
    std::sort (samples.begin (), samples.end ());
    return std::max (samples[samples.size () / 2], min_elevation);
  }

  std::pair<SurfaceElevation, grade_t>
  SiteEarthworks::fitted_corridor_plane (const ElevationField& ground,
                                         plan_position_t center,
                                         plan_direction_t forward,
                                         meters_t half_x,
                                         meters_t half_z,
                                         grade_t max_grade,
                                         SurfaceElevation min_elevation) {
    using namespace earthworks_parts;
    const plan_direction_t fwd = level_dir (forward);
    const plan_direction_t left = spatial::left_of (fwd);
    meters_f64_t sum_z = 0.0 * u::m;
    quantity<pow<2> (si::metre), double> sum_zz = 0.0 * u::m2;
    meters_f64_t sum_h = 0.0 * u::m;
    quantity<pow<2> (si::metre), double> sum_zh = 0.0 * u::m2;
    int count = 0;
    constexpr int stations = 13;
    for (int s = 0; s < stations; ++s) {
      const scale_factor_t u = (-1.0f + 2.0f * static_cast<float> (s) /
                                          static_cast<float> (stations - 1)) *
                               scale_factor[one];
      const meters_t z = half_z * u.numerical_value_in (one);
      for (int lat = -1; lat <= 1; ++lat) {
        const meters_t x = half_x * static_cast<float> (lat);
        const plan_position_t p = center + along (left, x) + along (fwd, z);
        const meters_f64_t hv =
          static_cast<double> (surface_elevation_value (ground (p))) * u::m;
        const meters_f64_t zv = static_cast<double> (meters_value (z)) * u::m;
        sum_z += zv;
        sum_zz += zv * zv;
        sum_h += hv;
        sum_zh += zv * hv;
        ++count;
      }
    }
    const meters_f64_t mean_h =
      count > 0 ? sum_h / static_cast<double> (count) : 0.0 * u::m;
    const quantity<pow<2> (si::metre), double> denom =
      sum_zz - (sum_z * sum_z) / static_cast<double> (std::max (1, count));
    const grade_t raw_slope =
      denom > 1e-4 * u::m2
        ? static_cast<float> (
            ((sum_zh - sum_z * mean_h) / denom).numerical_value_in (one)) *
            grade[one]
        : 0.0f * grade[one];
    const grade_t lim = abs (max_grade);
    const grade_t clamped_g = std::clamp (raw_slope, -lim, lim);
    const ElevationChange end_drop = quantity_cast<surface_elevation> (
      half_z * abs (clamped_g).numerical_value_in (one));
    const SurfaceElevation min_center = min_elevation + end_drop;
    const SurfaceElevation mean_elev = surface_elevation_point (
      static_cast<float> (mean_h.numerical_value_in (u::m)) * u::m);
    return { std::max (mean_elev, min_center), clamped_g };
  }
}
