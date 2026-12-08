// Renderer-free trailhead base layout planning, corridor scoring,
// clearing registration, floor elevation, and camera room queries.
#include <moppe/game/trailhead_base.hh>

#include <moppe/game/model_mesh.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace trailhead_plan_parts {
      constexpr radians_t tau = 6.2831853f * u::rad;
      constexpr proportion_t p0 = 0.0f * proportion[one];
      constexpr proportion_t p1 = 1.0f * proportion[one];
      constexpr meters_t m0 = 0.0f * u::m;
      const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t axis_x = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      const direction_t axis_z = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

      direction_t level_dir (const Vec3& v) {
        return unit_direction (length2 (Vec3 (v[0], 0.0f, v[2])) > 1e-8f
                                 ? normalized (Vec3 (v[0], 0.0f, v[2]))
                                 : Vec3 (0.0f, 0.0f, 1.0f));
      }

      direction_t left_of (const direction_t& fwd) {
        const Vec3& f = direction_value (fwd);
        return unit_direction (Vec3 (f[2], 0.0f, -f[0]));
      }

      position_t shift (const position_t& at, const displacement_t& by) {
        return at + quantity_cast<isq::position_vector> (by);
      }

      position_t
      ahead (const position_t& at, const direction_t& dir, meters_t d) {
        return shift (at, along (dir, d));
      }

      meters_t flat_dist (const position_t& a, const position_t& b) {
        const plan_displacement_t d = plan (a) - plan (b);
        return hypot (x_of (d), z_of (d));
      }

      meters_t point_to_segment_dist (const position_t& p,
                                      const position_t& a,
                                      const position_t& b) {
        const plan_displacement_t ab = plan (b) - plan (a);
        const plan_displacement_t ap = plan (p) - plan (a);
        const square_meters_t ab2 = dot (ab, ab);
        if (ab2 < 1e-6f * u::m * u::m)
          return flat_dist (p, a);
        const proportion_t t =
          std::clamp (proportion_t (dot (ap, ab) / ab2), p0, p1);
        const plan_displacement_t proj = ap - ab * t.numerical_value_in (one);
        return length (proj);
      }

      bool dry_footprint (const PlaceGround& g,
                          const position_t& centre,
                          meters_t radius,
                          meters_t margin) {
        const auto dry_at = [&] (const position_t& p) {
          const plan_position_t pp = plan (p);
          return g.water (pp) - g.ground (pp) < -margin;
        };
        if (!dry_at (centre))
          return false;
        for (int i = 0; i < 8; ++i) {
          const radians_t a = tau * (static_cast<float> (i) / 8.0f);
          const direction_t dir =
            unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          if (!dry_at (ahead (centre, dir, radius)))
            return false;
        }
        return true;
      }

      std::pair<terrain::SurfaceElevation, terrain::SurfaceElevation>
      footprint_heights (const PlaceGround& g,
                         const position_t& centre,
                         meters_t radius) {
        terrain::SurfaceElevation lo = g.ground (plan (centre));
        terrain::SurfaceElevation hi = lo;
        for (int ring = 1; ring <= 2; ++ring) {
          const meters_t r = radius * (static_cast<float> (ring) * 0.5f);
          for (int i = 0; i < 8; ++i) {
            const radians_t a = tau * (static_cast<float> (i) / 8.0f);
            const direction_t dir =
              unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            const terrain::SurfaceElevation h =
              g.ground (plan (ahead (centre, dir, r)));
            lo = std::min (lo, h);
            hi = std::max (hi, h);
          }
        }
        return { lo, hi };
      }

      meters_t footprint_relief (const PlaceGround& g,
                                 const position_t& centre,
                                 meters_t radius) {
        const auto [lo, hi] = footprint_heights (g, centre, radius);
        return quantity_cast<isq::height> (hi - lo);
      }

      bool helipad_clear_of_road (const PlaceGround& ground,
                                  const position_t& at,
                                  meters_t radius) {
        if (!ground.roads)
          return true;
        // Eight overlapping probe discs cover the slab, fill and ramp toe.
        // Querying from inside the footprint keeps even a wide road's
        // centreline within RoadSurface's finite search distance.
        for (int i = 0; i < 8; ++i) {
          const auto a = tau * i / 8;
          const auto dir =
            unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          const auto road =
            ground.roads->nearest (plan (ahead (at, dir, radius / 2)));
          if (road.found && road.kind == terrain::Road::Kind::Road &&
              abs (road.across) < road.half_width + road.shoulder +
                                    terrain::RoadSurface::blend + radius * .6f)
            return false;
        }
        return true;
      }

      // Evaluates a 55 m straight approach corridor out of the garage. Lower
      // score is better; returns a huge score if the corridor hits water or
      // cliffs.
      meters_t corridor_cost (const PlaceGround& g,
                              const position_t& origin,
                              const direction_t& dir) {
        meters_t cost = m0;
        terrain::SurfaceElevation prev = g.ground (plan (origin));
        const direction_t side = left_of (dir);
        for (int s = 1; s <= 11; ++s) {
          const meters_t dist = static_cast<float> (s) * 5.0f * u::m;
          const position_t p = ahead (origin, dir, dist);
          if (!dry_footprint (g, p, 3.2f * u::m, 0.8f * u::m))
            return 1e6f * u::m;
          const terrain::SurfaceElevation h = g.ground (plan (p));
          const meters_t step_dy = abs (quantity_cast<isq::height> (h - prev));
          if (step_dy > 1.35f * u::m)
            cost += (step_dy - 1.35f * u::m) * 40.0f;
          cost += step_dy * 1.4f;
          const terrain::SurfaceElevation hl =
            g.ground (plan (ahead (p, side, 3.0f * u::m)));
          const terrain::SurfaceElevation hr =
            g.ground (plan (ahead (p, -side, 3.0f * u::m)));
          cost += abs (quantity_cast<isq::height> (hl - hr)) * 1.2f;
          prev = h;
        }
        // Mildly prefer corridors reaching woodland at 45..60 m so the wildfire
        // ignites in real forest trees!
        if (g.forest) {
          const position_t woods = ahead (origin, dir, 52.0f * u::m);
          const proportion_t cover = g.forest (plan (woods));
          cost -= cover.numerical_value_in (one) * 3.5f * u::m;
        }
        return cost;
      }

      meters_t depot_bay_x (std::size_t col) {
        // Eight six-metre bays, followed by three thirteen-metre bays.
        return -depot_half_width +
               (col < 8 ? 3.0f + 6.0f * col : 54.5f + 13.0f * (col - 8)) * u::m;
      }

      // Finds an open, gentle, dry pad near the compound avoiding every
      // existing landmark, drive corridor, runway, and claimed staging pad.
      std::pair<position_t, direction_t>
      pick_open_pad (const PlaceGround& ground,
                     const position_t& spawn,
                     const position_t& anchor,
                     const position_t& drive_start,
                     const position_t& drive_end,
                     const position_t& runway_start,
                     const position_t& runway_end,
                     const std::vector<std::pair<position_t, meters_t>>& avoid,
                     meters_t foot_radius,
                     meters_t min_from_spawn,
                     meters_t max_from_spawn) {
        meters_t best_score = 1e9f * u::m;
        position_t best_at =
          terrain::at_elevation (plan (anchor), ground.ground (plan (anchor)));
        for (int ring = 0; ring <= 6; ++ring) {
          const meters_t r = static_cast<float> (ring) * 5.0f * u::m;
          const int steps = ring == 0 ? 1 : 16;
          for (int k = 0; k < steps; ++k) {
            const radians_t a = tau * (static_cast<float> (k) / steps);
            const direction_t off =
              unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            const position_t cand_raw = ahead (anchor, off, r);
            const meters_t from_spawn = flat_dist (cand_raw, spawn);
            if (from_spawn < min_from_spawn || from_spawn > max_from_spawn)
              continue;
            if (point_to_segment_dist (cand_raw, drive_start, drive_end) <
                13.5f * u::m)
              continue;
            if (point_to_segment_dist (cand_raw, runway_start, runway_end) <
                13.5f * u::m)
              continue;
            bool ok = true;
            for (const auto& [pt, clearance] : avoid) {
              if (flat_dist (cand_raw, pt) < clearance) {
                ok = false;
                break;
              }
            }
            if (!ok)
              continue;
            const position_t cand = terrain::at_elevation (
              plan (cand_raw), ground.ground (plan (cand_raw)));
            if (!dry_footprint (ground, cand, foot_radius, 0.9f * u::m))
              continue;
            const meters_t rel = footprint_relief (ground, cand, foot_radius);
            const meters_t score = rel * 8.0f + from_spawn * 0.12f;
            if (score < best_score) {
              best_score = score;
              best_at = cand;
            }
          }
        }
        const direction_t to_spawn =
          level_dir (position_value (spawn) - position_value (best_at));
        return { best_at, left_of (to_spawn) };
      }
    }
  }

  meters_t runway_elevation_at (const RunwayPlan& rw, meters_t z) {
    using namespace trailhead_plan_parts;
    if (rw.length <= m0)
      return rw.profile[0];
    constexpr std::size_t n = RunwayPlan::stations - 1;
    const proportion_t u = std::clamp (proportion_t (z / rw.length), p0, p1);
    const scale_factor_t scaled =
      (u.numerical_value_in (one) * static_cast<float> (n)) * scale_factor[one];
    const std::size_t idx = std::min<std::size_t> (
      n - 1, static_cast<std::size_t> (scaled.numerical_value_in (one)));
    const proportion_t frac =
      (scaled.numerical_value_in (one) - static_cast<float> (idx)) *
      proportion[one];
    return rw.profile[idx] + (rw.profile[idx + 1] - rw.profile[idx]) *
                               frac.numerical_value_in (one);
  }

  Mat4 structure_frame (const position_t& at, const direction_t& forward) {
    return model_mesh::body_frame (
      at,
      trailhead_plan_parts::level_dir (direction_value (forward)),
      trailhead_plan_parts::world_up);
  }

  bool clear_of_trailhead_base (const TrailheadBasePlan& base,
                                const position_t& at,
                                meters_t margin) {
    using namespace trailhead_plan_parts;
    const auto dist_to = [&] (const position_t& other) {
      return length (
        terrain::torus_offset (plan (at), plan (other), base.period));
    };
    const auto seg_dist = [&] (const position_t& a, const position_t& b) {
      return point_to_segment_dist (
        terrain::nearest_image (at, a, base.period), a, b);
    };
    if (base.depot.valid &&
        (dist_to (base.depot.centre) < 48.0f * u::m + margin ||
         dist_to (base.depot.launch_pad) < 12.0f * u::m + margin ||
         dist_to (base.depot.nasa_pad) < 15.0f * u::m + margin))
      return false;
    if (base.garage.valid) {
      if (dist_to (base.garage.at) < 9.5f * u::m + margin)
        return false;
      const position_t drive_end =
        ahead (base.garage.at, base.garage.forward, 48.0f * u::m);
      if (seg_dist (base.garage.at, drive_end) < 5.2f * u::m + margin)
        return false;
    }
    if (base.house.valid &&
        dist_to (base.house.building.at) < 7.5f * u::m + margin)
      return false;
    if (base.helipad.valid &&
        dist_to (base.helipad.at) < base.helipad.radius + 3.0f * u::m + margin)
      return false;
    if (base.runway.valid) {
      const position_t rw_end =
        ahead (base.runway.start, base.runway.forward, base.runway.length);
      if (seg_dist (base.runway.start, rw_end) <
          base.runway.half_width + 3.5f * u::m + margin)
        return false;
    }
    if (base.has_harvester_spot &&
        dist_to (base.harvester_spot) < 5.0f * u::m + margin)
      return false;
    if (base.has_garbage_spot &&
        dist_to (base.garbage_spot) < 5.0f * u::m + margin)
      return false;
    if (base.has_timber_spot &&
        dist_to (base.timber_spot) < 5.0f * u::m + margin)
      return false;
    if (base.has_x_wing_spot &&
        dist_to (base.x_wing_spot) < 6.0f * u::m + margin)
      return false;
    if (base.has_monster_spot &&
        dist_to (base.monster_spot) < 5.5f * u::m + margin)
      return false;
    if (base.has_ice_cream_spot &&
        dist_to (base.ice_cream_spot) < 5.0f * u::m + margin)
      return false;
    if (base.has_ufo_spot && dist_to (base.ufo_spot) < 6.0f * u::m + margin)
      return false;
    return true;
  }

  TrailheadBasePlan
  plan_trailhead_base (const PlaceGround& ground,
                       const position_t& spawn,
                       const direction_t& trail_heading,
                       const terrain::ElevationField& water_sheet) {
    using namespace trailhead_plan_parts;
    TrailheadBasePlan plan;
    plan.period = ground.period;

    const direction_t fwd = level_dir (direction_value (trail_heading));
    const direction_t left = left_of (fwd);

    // 1. Place the Garage near the trailhead with the flattest footprint and
    // cleanest 55 m straight drive corridor toward dry woodland.
    {
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        ahead (ahead (spawn, left, 18.0f * u::m), fwd, 12.0f * u::m);
      direction_t best_dir = fwd;
      bool found = false;

      const position_t anchor =
        ahead (ahead (spawn, left, 18.0f * u::m), fwd, 12.0f * u::m);
      for (int ring = 0; ring <= 4; ++ring) {
        const meters_t r = static_cast<float> (ring) * 5.0f * u::m;
        const int steps = ring == 0 ? 1 : 12;
        for (int k = 0; k < steps; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / steps);
          const direction_t off =
            unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          const position_t cand_raw = ahead (anchor, off, r);
          const meters_t from_spawn = flat_dist (cand_raw, spawn);
          if (from_spawn < 13.0f * u::m || from_spawn > 44.0f * u::m)
            continue;
          const position_t cand = terrain::at_elevation (
            moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
          if (!dry_footprint (ground, cand, 5.5f * u::m, 1.2f * u::m))
            continue;
          const meters_t rel = footprint_relief (ground, cand, 5.0f * u::m);
          if (rel > 2.2f * u::m)
            continue;

          for (int b = 0; b < 12; ++b) {
            const radians_t ba = tau * (static_cast<float> (b) / 12.0f);
            const direction_t dir =
              unit_direction (Vec3 (libm::cos (ba), 0.0f, libm::sin (ba)));
            const position_t drive_end = ahead (cand, dir, 50.0f * u::m);
            if (point_to_segment_dist (spawn, cand, drive_end) < 8.5f * u::m)
              continue;
            const meters_t cc = corridor_cost (ground, cand, dir);
            if (cc > 5e5f * u::m)
              continue;
            const meters_t score = rel * 6.0f + cc * 0.45f + from_spawn * 0.15f;
            if (score < best_score) {
              best_score = score;
              best_at = cand;
              best_dir = dir;
              found = true;
            }
          }
        }
      }

      if (!found) {
        best_at = terrain::at_elevation (moppe::plan (best_at),
                                         ground.ground (moppe::plan (best_at)));
      }
      plan.garage.at = best_at;
      plan.garage.forward = best_dir;
      plan.garage.floor_height = 0.08f * u::m;
      const Mat4 gf = structure_frame (plan.garage.at, plan.garage.forward);
      plan.garage.bay_spot = position (gf.transform_point (
        Vec3 (0.0f, meters_value (plan.garage.floor_height), -0.45f)));
      plan.garage.alarm_box = position (gf.transform_point (
        Vec3 (meters_value (garage_bay_half_width) + 0.64f,
              meters_value (plan.garage.floor_height) + 1.33f,
              meters_value (garage_half_depth) + 0.25f)));
      plan.garage.valid = true;
    }

    const position_t drive_start = plan.garage.at;
    const position_t drive_end =
      ahead (plan.garage.at, plan.garage.forward, 56.0f * u::m);

    // 1b. Place a 68 m Asphalt Runway right beside the Garage (with the
    // propeller plane parked right by the garage end facing down the strip!).
    {
      const direction_t g_fwd = plan.garage.forward;
      const direction_t g_left = left_of (g_fwd);
      constexpr meters_t rw_len = 68.0f * u::m;
      constexpr meters_t rw_hw = 4.8f * u::m;

      meters_t best_score = 1e9f * u::m;
      position_t best_start = ahead (
        ahead (plan.garage.at, g_left, 15.5f * u::m), -g_fwd, 4.0f * u::m);
      direction_t best_dir = -g_fwd;
      bool found = false;

      for (const int side : { 1, -1 }) {
        for (const meters_t lat : { 14.5f * u::m, 17.5f * u::m }) {
          for (const meters_t shift_z :
               { -6.0f * u::m, 0.0f * u::m, 4.0f * u::m }) {
            const position_t cand_start_raw = ahead (
              ahead (plan.garage.at, g_left, static_cast<float> (side) * lat),
              g_fwd,
              shift_z);
            if (flat_dist (cand_start_raw, spawn) < 9.5f * u::m)
              continue;
            for (int b = 0; b < 12; ++b) {
              const radians_t ba = tau * (static_cast<float> (b) / 12.0f);
              const direction_t dir =
                unit_direction (Vec3 (libm::cos (ba), 0.0f, libm::sin (ba)));
              const position_t cand_end = ahead (cand_start_raw, dir, rw_len);
              // Runway must stay well clear of the garage and its forward
              // fire-truck drive corridor along its whole length!
              if (point_to_segment_dist (
                    plan.garage.at, cand_start_raw, cand_end) < 11.5f * u::m)
                continue;
              if (point_to_segment_dist (spawn, cand_start_raw, cand_end) <
                  9.0f * u::m)
                continue;
              bool clear_drive = true;
              for (int s = 0; s <= 12; ++s) {
                const position_t p =
                  ahead (cand_start_raw,
                         dir,
                         rw_len * (static_cast<float> (s) / 12.0f));
                if (point_to_segment_dist (p, drive_start, drive_end) <
                    11.5f * u::m) {
                  clear_drive = false;
                  break;
                }
              }
              if (!clear_drive)
                continue;

              // Evaluate dryness, longitudinal smoothness, and cross-slope.
              const direction_t r_left = left_of (dir);
              meters_t cost = m0;
              bool dry = true;
              terrain::SurfaceElevation prev =
                ground.ground (moppe::plan (cand_start_raw));
              for (int s = 0; s <= 12; ++s) {
                const position_t p =
                  ahead (cand_start_raw,
                         dir,
                         rw_len * (static_cast<float> (s) / 12.0f));
                if (!dry_footprint (ground, p, rw_hw, 0.8f * u::m)) {
                  dry = false;
                  break;
                }
                const terrain::SurfaceElevation hc =
                  ground.ground (moppe::plan (p));
                const terrain::SurfaceElevation hl =
                  ground.ground (moppe::plan (ahead (p, r_left, rw_hw)));
                const terrain::SurfaceElevation hr =
                  ground.ground (moppe::plan (ahead (p, -r_left, rw_hw)));
                const meters_t cross =
                  abs (quantity_cast<isq::height> (hl - hr));
                cost += cross * 3.5f;
                if (s > 0) {
                  const meters_t dy =
                    abs (quantity_cast<isq::height> (hc - prev));
                  if (dy > 1.2f * u::m)
                    cost += (dy - 1.2f * u::m) * 28.0f;
                  cost += dy * 1.5f;
                }
                prev = hc;
              }
              if (!dry)
                continue;
              // Gently favor putting the start close to the garage.
              cost += flat_dist (cand_start_raw, plan.garage.at) * 0.25f;
              if (cost < best_score) {
                best_score = cost;
                best_start = cand_start_raw;
                best_dir = dir;
                found = true;
              }
            }
          }
        }
      }

      plan.runway.start = terrain::at_elevation (
        moppe::plan (best_start), ground.ground (moppe::plan (best_start)));
      plan.runway.forward = best_dir;
      plan.runway.length = rw_len;
      plan.runway.half_width = rw_hw;
      plan.runway.deck_height = 0.14f * u::m;

      // Determine which side of the runway faces the garage for the taxiway.
      const direction_t rw_left = left_of (best_dir);
      const displacement_t to_gar =
        quantity_cast<isq::displacement> (plan.garage.at - plan.runway.start);
      const meters_t lat_gar =
        (displacement_value (to_gar)[0] * direction_value (rw_left)[0] +
         displacement_value (to_gar)[2] * direction_value (rw_left)[2]) *
        u::m;
      plan.runway.taxiway_side = lat_gar >= m0 ? 1 : -1;

      // Sample and smooth the 25 runway deck elevations so the asphalt conforms
      // cleanly to gentle hills without floating or burying under terrain!
      constexpr std::size_t N = RunwayPlan::stations;
      std::array<meters_t, N> floor_min {};
      for (std::size_t i = 0; i < N; ++i) {
        const meters_t z =
          rw_len * (static_cast<float> (i) / static_cast<float> (N - 1));
        const position_t p = ahead (plan.runway.start, best_dir, z);
        const terrain::SurfaceElevation hc = ground.ground (moppe::plan (p));
        const terrain::SurfaceElevation hl =
          ground.ground (moppe::plan (ahead (p, rw_left, rw_hw)));
        const terrain::SurfaceElevation hr =
          ground.ground (moppe::plan (ahead (p, -rw_left, rw_hw)));
        const terrain::SurfaceElevation top = std::max ({ hc, hl, hr });
        const meters_t y = terrain::surface_elevation_value (top) * u::m;
        floor_min[i] = y + 0.08f * u::m;
        plan.runway.profile[i] = y + plan.runway.deck_height;
      }
      for (int pass = 0; pass < 4; ++pass) {
        std::array<meters_t, N> next = plan.runway.profile;
        for (std::size_t i = 1; i + 1 < N; ++i) {
          const meters_t avg = 0.25f * plan.runway.profile[i - 1] +
                               0.50f * plan.runway.profile[i] +
                               0.25f * plan.runway.profile[i + 1];
          next[i] = std::max (avg, floor_min[i]);
        }
        plan.runway.profile = next;
      }

      const meters_t spot_z = 9.0f * u::m;
      const position_t spot_xz = ahead (plan.runway.start, best_dir, spot_z);
      plan.runway.plane_spot = at_height (
        moppe::plan (spot_xz), runway_elevation_at (plan.runway, spot_z));
      plan.runway.valid = true;
      (void)found;
    }

    const position_t runway_start = plan.runway.start;
    const position_t runway_end =
      ahead (plan.runway.start, plan.runway.forward, plan.runway.length);

    // 2. Place the Little House across the trailhead yard from the garage,
    // facing inward toward the yard & garage.
    {
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        ahead (ahead (spawn, -left, 16.0f * u::m), fwd, 10.0f * u::m);
      bool found = false;

      const position_t anchor =
        ahead (ahead (spawn, -left, 16.0f * u::m), fwd, 10.0f * u::m);
      for (int ring = 0; ring <= 5; ++ring) {
        const meters_t r = static_cast<float> (ring) * 5.0f * u::m;
        const int steps = ring == 0 ? 1 : 12;
        for (int k = 0; k < steps; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / steps);
          const direction_t off =
            unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          const position_t cand_raw = ahead (anchor, off, r);
          const meters_t from_spawn = flat_dist (cand_raw, spawn);
          if (from_spawn < 12.0f * u::m || from_spawn > 48.0f * u::m)
            continue;
          if (flat_dist (cand_raw, plan.garage.at) < 18.0f * u::m)
            continue;
          if (point_to_segment_dist (cand_raw, drive_start, drive_end) <
              13.5f * u::m)
            continue;
          if (point_to_segment_dist (cand_raw, runway_start, runway_end) <
              13.5f * u::m)
            continue;
          const position_t cand = terrain::at_elevation (
            moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
          if (!dry_footprint (ground, cand, 4.5f * u::m, 1.0f * u::m))
            continue;
          const meters_t rel = footprint_relief (ground, cand, 4.0f * u::m);
          const meters_t score =
            rel * 8.0f + abs (from_spawn - 20.0f * u::m) * 0.25f;
          if (score < best_score) {
            best_score = score;
            best_at = cand;
            found = true;
          }
        }
      }
      if (!found) {
        best_at = terrain::at_elevation (moppe::plan (best_at),
                                         ground.ground (moppe::plan (best_at)));
      }
      plan.house.building.kind = Building::Kind::house;
      plan.house.building.at = best_at;
      plan.house.building.forward = level_dir (
        position_value (spawn) * 0.5f + position_value (plan.garage.at) * 0.5f -
        position_value (best_at));
      const Mat4 hf = building_frame (plan.house.building);
      plan.house.chimney_top =
        position (hf.transform_point (Vec3 (0.6f, 5.15f, -0.3f)));
      plan.house.valid = true;
    }

    // 3. Place the Helipad on the levellest dry open ground near the compound
    // and search farther out if the near sites overlap lanes or buildings.
    {
      constexpr auto radius = 5.6f * u::m;
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        ahead (ahead (spawn, -left, 30.0f * u::m), -fwd, 14.0f * u::m);
      bool found = false;

      for (meters_t r = 26.0f * u::m;
           r <= 132.0f * u::m && (!found || r <= 72.0f * u::m);
           r += 6.0f * u::m) {
        const int around = std::max (
          12, static_cast<int> (6.2831853f * meters_value (r) / 8.0f));
        for (int k = 0; k < around; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / around);
          const direction_t off =
            unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          const position_t cand_raw = ahead (spawn, off, r);
          if (flat_dist (cand_raw, plan.garage.at) < 22.0f * u::m)
            continue;
          if (flat_dist (cand_raw, plan.house.building.at) < 20.0f * u::m)
            continue;
          if (point_to_segment_dist (cand_raw, drive_start, drive_end) <
              16.5f * u::m)
            continue;
          if (point_to_segment_dist (cand_raw, runway_start, runway_end) <
              15.5f * u::m)
            continue;
          const position_t cand = terrain::at_elevation (
            moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
          if (!helipad_clear_of_road (ground, cand, radius + 1.9f * u::m) ||
              !dry_footprint (ground, cand, 6.2f * u::m, 1.2f * u::m))
            continue;
          const meters_t rel = footprint_relief (ground, cand, radius);
          const meters_t score = rel * 10.0f + abs (r - 38.0f * u::m) * 0.14f;
          if (score < best_score) {
            best_score = score;
            best_at = cand;
            found = true;
          }
        }
      }
      if (!found) {
        best_at = terrain::at_elevation (moppe::plan (best_at),
                                         ground.ground (moppe::plan (best_at)));
      }
      plan.helipad.at = best_at;
      const direction_t from_spawn_dir =
        level_dir (position_value (best_at) - position_value (spawn));
      plan.helipad.forward = left_of (from_spawn_dir);
      plan.helipad.radius = radius;
      const auto high = footprint_heights (ground, best_at, radius).second;
      plan.helipad.deck_height =
        quantity_cast<isq::height> (high -
                                    ground.ground (moppe::plan (best_at))) +
        0.14f * u::m;
      const Mat4 pf = structure_frame (plan.helipad.at, plan.helipad.forward);
      plan.helipad.windsock_top = position (pf.transform_point (
        Vec3 (meters_value (plan.helipad.radius) + 0.45f,
              meters_value (plan.helipad.deck_height) + 4.20f,
              0.8f)));
      plan.helipad.valid = true;
    }

    // 4. Stage the Forest Machine (harvester) beside the garage's driveway
    // (preferring the -left side so it drives directly to the fallen trunk).
    {
      const direction_t g_fwd = plan.garage.forward;
      const direction_t g_left = left_of (g_fwd);
      position_t best_at = ahead (
        ahead (plan.garage.at, -g_left, 13.5f * u::m), g_fwd, 13.0f * u::m);
      meters_t best_score = 1e9f * u::m;
      for (const int side : { -1, 1 }) {
        for (const meters_t lat : { 12.5f * u::m, 15.5f * u::m }) {
          for (const meters_t along_d : { 11.0f * u::m, 15.0f * u::m }) {
            const position_t cand_raw = ahead (
              ahead (plan.garage.at, g_left, static_cast<float> (side) * lat),
              g_fwd,
              along_d);
            if (flat_dist (cand_raw, plan.house.building.at) < 12.0f * u::m ||
                flat_dist (cand_raw, plan.helipad.at) < 14.0f * u::m ||
                flat_dist (cand_raw, spawn) < 9.0f * u::m ||
                point_to_segment_dist (cand_raw, runway_start, runway_end) <
                  12.5f * u::m)
              continue;
            const position_t cand = terrain::at_elevation (
              moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
            if (!dry_footprint (ground, cand, 4.0f * u::m, 0.8f * u::m))
              continue;
            const meters_t side_bias = side < 0 ? m0 : 0.8f * u::m;
            const meters_t rel =
              footprint_relief (ground, cand, 3.8f * u::m) + side_bias;
            if (rel < best_score) {
              best_score = rel;
              best_at = cand;
            }
          }
        }
      }
      best_at = terrain::at_elevation (moppe::plan (best_at),
                                       ground.ground (moppe::plan (best_at)));
      const position_t corridor_mid =
        ahead (plan.garage.at, g_fwd, 28.0f * u::m);
      plan.harvester_spot = best_at;
      plan.harvester_forward =
        level_dir (position_value (corridor_mid) - position_value (best_at));
      plan.has_harvester_spot = true;
    }

    // 5. Dedicated open cleared pads for the Garbage Truck, Timber Truck, and
    // LEGO X-Wing so none of them ever park inside spruce/birch trees!
    std::vector<std::pair<position_t, meters_t>> avoid {
      { plan.garage.at, 16.0f * u::m },
      { plan.house.building.at, 14.0f * u::m },
      { plan.helipad.at, 16.5f * u::m },
      { plan.harvester_spot, 13.5f * u::m },
    };

    {
      const position_t anchor =
        ahead (ahead (spawn, -left, 20.0f * u::m), -fwd, 12.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            4.5f * u::m,
                                            13.0f * u::m,
                                            48.0f * u::m);
      plan.garbage_spot = at;
      plan.garbage_forward = dir;
      plan.has_garbage_spot = true;
      avoid.push_back ({ at, 13.5f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, left, 24.0f * u::m), -fwd, 14.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            4.5f * u::m,
                                            15.0f * u::m,
                                            54.0f * u::m);
      plan.timber_spot = at;
      plan.timber_forward = dir;
      plan.has_timber_spot = true;
      avoid.push_back ({ at, 14.5f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, -left, 10.0f * u::m), -fwd, 26.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            5.6f * u::m,
                                            18.0f * u::m,
                                            60.0f * u::m);
      plan.x_wing_spot = at;
      plan.x_wing_forward = dir;
      plan.has_x_wing_spot = true;
      avoid.push_back ({ at, 14.5f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, left, 22.0f * u::m), fwd, 26.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            4.8f * u::m,
                                            16.0f * u::m,
                                            62.0f * u::m);
      plan.monster_spot = at;
      plan.monster_forward = dir;
      plan.has_monster_spot = true;
      avoid.push_back ({ at, 14.0f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, -left, 24.0f * u::m), fwd, 24.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            4.4f * u::m,
                                            15.0f * u::m,
                                            62.0f * u::m);
      plan.ice_cream_spot = at;
      plan.ice_cream_forward = dir;
      plan.has_ice_cream_spot = true;
      avoid.push_back ({ at, 14.0f * u::m });
    }

    {
      const position_t anchor =
        ahead (ahead (spawn, left, 10.0f * u::m), -fwd, 32.0f * u::m);
      const auto [at, dir] = pick_open_pad (ground,
                                            spawn,
                                            anchor,
                                            drive_start,
                                            drive_end,
                                            runway_start,
                                            runway_end,
                                            avoid,
                                            5.5f * u::m,
                                            20.0f * u::m,
                                            68.0f * u::m);
      plan.ufo_spot = at;
      plan.ufo_forward = dir;
      plan.has_ufo_spot = true;
    }

    // Two rows open onto opposite aprons. Aircraft share the broad end
    // bays, with clearance for the rotor and the bush plane's wingtips.
    constexpr std::array front { Machine::bike,          Machine::mountain_bike,
                                 Machine::long_john,     Machine::caddy,
                                 Machine::rally_car,     Machine::pickup,
                                 Machine::monster_truck, Machine::garbage_truck,
                                 Machine::harvester,     Machine::x_wing,
                                 Machine::helicopter };
    constexpr std::array rear { Machine::jet_ski,
                                Machine::boat,
                                Machine::jeep,
                                Machine::snowmobile,
                                Machine::tractor,
                                Machine::police_car,
                                Machine::ice_cream_truck,
                                Machine::fire_truck,
                                Machine::timber_truck,
                                Machine::ufo,
                                Machine::plane };
    auto& depot = plan.depot;
    depot.forward = fwd;
    // Search outside the existing station and runway for the shortest
    // dry, level walk to a footprint large enough for both rows.
    const auto site = [&] (meters_t radius,
                           const position_t& avoid_site,
                           meters_t separation,
                           std::optional<position_t> avoid_extra = std::nullopt,
                           meters_t extra_sep = 0.0f * u::m) {
      meters_t best = 1e9f * u::m;
      position_t chosen = spawn;
      for (int ring = 1; ring <= 9; ++ring) {
        for (int i = 0; i < 24; ++i) {
          const auto angle = tau * (static_cast<float> (i) / 24);
          const auto dir =
            unit_direction (Vec3 (libm::cos (angle), 0, libm::sin (angle)));
          const meters_t dist = radius + (16.0f * ring) * u::m;
          const auto p = ahead (spawn, dir, dist);
          if (flat_dist (p, avoid_site) < separation)
            continue;
          if (avoid_extra && flat_dist (p, *avoid_extra) < extra_sep)
            continue;
          meters_t cost = dist * 0.06f + footprint_relief (ground, p, radius);
          // Check both aprons and the aisle, including the interior of
          // the footprint, where a shallow stream could cross the bays.
          for (int col = -8; col <= 8; ++col)
            for (int row = -2; row <= 2; ++row) {
              const auto sample = ahead (ahead (p, left, radius * col * 0.115f),
                                         fwd,
                                         radius * row * 0.16f);
              const auto pt = moppe::plan (sample);
              const auto field = ground.ground (pt);
              const auto wet = ground.water (pt) - field;
              // At coarse resolutions the refined ground can dip below
              // a sheet sample that was dry on the source heightfield.
              if (wet > -0.5f * u::m ||
                  (water_sheet && water_sheet (pt) > field + 0.01f * u::m))
                cost += 50.0f * u::m;
              if (ground.roads && ground.roads->ground (pt, field) != field)
                cost += 30.0f * u::m;
            }
          if (!dry_footprint (ground, p, radius, 0.5f * u::m))
            cost += 100.0f * u::m;
          if (!clear_of_trailhead_base (plan, p, radius))
            cost += 1000.0f * u::m;
          if (cost < best) {
            best = cost;
            chosen = terrain::at_elevation (moppe::plan (p),
                                            ground.ground (moppe::plan (p)));
          }
        }
      }
      return chosen;
    };
    depot.centre = site (48.0f * u::m, spawn, 50.0f * u::m);
    depot.launch_pad = site (12.0f * u::m, depot.centre, 70.0f * u::m);
    depot.nasa_pad = site (
      15.0f * u::m, depot.centre, 74.0f * u::m, depot.launch_pad, 48.0f * u::m);
    for (std::size_t col = 0; col < front.size (); ++col) {
      const auto x = depot_bay_x (col);
      for (int row = 0; row < 2; ++row) {
        if (row && col >= rear.size ())
          continue;
        const auto i = static_cast<std::size_t> (row ? rear[col] : front[col]);
        const auto dir = row ? -fwd : fwd;
        const auto p = ahead (ahead (depot.centre, left, x), dir, 5.5f * u::m);
        const auto h = ground.ground (moppe::plan (p));
        depot.parking[i] = terrain::at_elevation (moppe::plan (p), h);
        depot.heading[i] = dir;
      }
    }
    depot.valid = true;

    std::cerr << "moppe: base: garage at "
              << std::lround (position_value (plan.garage.at)[0]) << ", "
              << std::lround (position_value (plan.garage.at)[2])
              << "; depot at " << position_value (depot.centre)[0] << " "
              << position_value (depot.centre)[1] << " "
              << position_value (depot.centre)[2] << "; runway at "
              << std::lround (position_value (plan.runway.start)[0]) << ", "
              << std::lround (position_value (plan.runway.start)[2])
              << "; little house at "
              << std::lround (position_value (plan.house.building.at)[0])
              << ", "
              << std::lround (position_value (plan.house.building.at)[2])
              << "; helipad at "
              << std::lround (position_value (plan.helipad.at)[0]) << ", "
              << std::lround (position_value (plan.helipad.at)[2]) << '\n';
    return plan;
  }

  void append_base_clearings (const TrailheadBasePlan& base,
                              PlacesPlan& places) {
    using namespace trailhead_plan_parts;
    if (base.depot.valid) {
      for (int i = 0; i < machine_count; ++i)
        if (static_cast<Machine> (i) != Machine::spaceship &&
            static_cast<Machine> (i) != Machine::nasa_shuttle)
          places.clearings.push_back ({ base.depot.parking[i], 15.0f * u::m });
      places.clearings.push_back ({ base.depot.launch_pad, 15.0f * u::m });
      places.clearings.push_back ({ base.depot.nasa_pad, 36.0f * u::m });
      places.clearings.push_back (
        { ahead (base.depot.nasa_pad, base.depot.forward, 26.0f * u::m),
          22.0f * u::m });
      places.clearings.push_back (
        { ahead (base.depot.nasa_pad, base.depot.forward, 48.0f * u::m),
          20.0f * u::m });
    }
    if (base.garage.valid) {
      places.clearings.push_back ({ base.garage.at, 13.5f * u::m });
      places.clearings.push_back (
        { ahead (base.garage.at, base.garage.forward, 9.0f * u::m),
          8.5f * u::m });
      // Wide straight drive corridor out from the garage toward the woods
      // while leaving tall burning forest trees standing around 49 m!
      for (const meters_t d : { 16.0f * u::m,
                                22.0f * u::m,
                                28.0f * u::m,
                                34.0f * u::m,
                                40.0f * u::m }) {
        places.clearings.push_back (
          { ahead (base.garage.at, base.garage.forward, d), 6.0f * u::m });
      }
      places.clearings.push_back (
        { ahead (base.garage.at, base.garage.forward, 44.0f * u::m),
          4.8f * u::m });
    }
    if (base.house.valid)
      places.clearings.push_back ({ base.house.building.at, 10.5f * u::m });
    if (base.helipad.valid)
      places.clearings.push_back ({ base.helipad.at, 14.5f * u::m });
    if (base.runway.valid) {
      // Clear trees and boulders along the entire runway plus approach and
      // takeoff climb-out corridors at both ends!
      for (meters_t d = -8.0f * u::m; d <= base.runway.length + 22.0f * u::m;
           d += 8.0f * u::m) {
        places.clearings.push_back (
          { ahead (base.runway.start, base.runway.forward, d), 9.5f * u::m });
      }
    }
    if (base.has_harvester_spot) {
      places.clearings.push_back ({ base.harvester_spot, 8.0f * u::m });
      if (base.garage.valid) {
        const position_t meet =
          ahead (base.garage.at, base.garage.forward, 24.0f * u::m);
        const position_t mid =
          position (position_value (base.harvester_spot) * 0.5f +
                    position_value (meet) * 0.5f);
        places.clearings.push_back ({ mid, 6.5f * u::m });
      }
    }
    if (base.has_garbage_spot)
      places.clearings.push_back ({ base.garbage_spot, 9.0f * u::m });
    if (base.has_timber_spot)
      places.clearings.push_back ({ base.timber_spot, 9.0f * u::m });
    if (base.has_x_wing_spot)
      places.clearings.push_back ({ base.x_wing_spot, 10.5f * u::m });
    if (base.has_monster_spot)
      places.clearings.push_back ({ base.monster_spot, 9.0f * u::m });
    if (base.has_ice_cream_spot)
      places.clearings.push_back ({ base.ice_cream_spot, 9.0f * u::m });
    if (base.has_ufo_spot)
      places.clearings.push_back ({ base.ufo_spot, 10.5f * u::m });
  }

  std::optional<terrain::SurfaceElevation>
  base_floor_at (const TrailheadBasePlan& base, const plan_position_t& at) {
    using namespace trailhead_plan_parts;
    std::optional<terrain::SurfaceElevation> out;
    const auto raise = [&] (terrain::SurfaceElevation h) {
      if (!out || h > *out)
        out = h;
    };
    const auto local_of = [&] (const position_t& origin,
                               const direction_t& forward) {
      const plan_displacement_t d =
        terrain::torus_offset (plan (origin), at, base.period);
      const direction_t f = level_dir (direction_value (forward));
      const direction_t l = left_of (f);
      const meters_t lx = (meters_value (x_of (d)) * direction_value (l)[0] +
                           meters_value (z_of (d)) * direction_value (l)[2]) *
                          u::m;
      const meters_t lz = (meters_value (x_of (d)) * direction_value (f)[0] +
                           meters_value (z_of (d)) * direction_value (f)[2]) *
                          u::m;
      return std::pair { lx, lz };
    };

    if (base.garage.valid) {
      const auto [lx, lz] = local_of (base.garage.at, base.garage.forward);
      if (abs (lx) <= garage_half_width && lz >= -garage_half_depth &&
          lz <= garage_half_depth + 3.6f * u::m) {
        raise (terrain::surface_elevation_point (
          position_value (base.garage.at)[1] * u::m +
          base.garage.floor_height));
      }
    }
    if (base.house.valid) {
      const auto [lx, lz] =
        local_of (base.house.building.at, base.house.building.forward);
      if (abs (lx) <= 3.45f * u::m && abs (lz) <= 2.45f * u::m) {
        raise (terrain::surface_elevation_point (
          position_value (base.house.building.at)[1] * u::m + 0.64f * u::m));
      }
    }
    if (base.helipad.valid) {
      const plan_displacement_t d =
        terrain::torus_offset (at, plan (base.helipad.at), base.period);
      if (dot (d, d) <= base.helipad.radius * base.helipad.radius) {
        raise (terrain::surface_elevation_point (
          position_value (base.helipad.at)[1] * u::m +
          base.helipad.deck_height));
      }
    }
    if (base.runway.valid) {
      const auto [lx, lz] = local_of (base.runway.start, base.runway.forward);
      if (abs (lx) <= base.runway.half_width + 0.45f * u::m && lz >= m0 &&
          lz <= base.runway.length) {
        raise (terrain::surface_elevation_point (
          runway_elevation_at (base.runway, lz)));
      }
    }
    return out;
  }

  std::vector<ChaseCamera::Room> base_rooms (const TrailheadBasePlan& base) {
    using namespace trailhead_plan_parts;
    std::vector<ChaseCamera::Room> rooms;
    if (base.garage.valid) {
      const direction_t f = level_dir (direction_value (base.garage.forward));
      rooms.push_back ({
        .centre = base.garage.at,
        .x = left_of (f),
        .half_x = garage_half_width - 0.35f * u::m,
        .half_z = garage_half_depth - 0.35f * u::m,
        .floor = base.garage.floor_height,
        .ceiling = garage_wall_height - 0.15f * u::m,
      });
    }
    if (base.house.valid) {
      const direction_t f =
        level_dir (direction_value (base.house.building.forward));
      rooms.push_back ({
        .centre = base.house.building.at,
        .x = left_of (f),
        .half_x = 3.38f * u::m,
        .half_z = 2.38f * u::m,
        .floor = 0.6f * u::m,
        .ceiling = 2.96f * u::m,
      });
    }
    return rooms;
  }
}
