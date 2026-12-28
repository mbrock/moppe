// Where the machines stand when a world begins, the boats' moorings, the
// water autopilot, and the stuck tractor's rescue scene (parking.hh).

#include <moppe/environment.hh>
#include <moppe/game/cinematic_flight.hh>
#include <moppe/game/parking.hh>
#include <moppe/game/school.hh>
#include <moppe/game/trailhead_start.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/helicopter.hh>
#include <moppe/parallel.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/river.hh>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iostream>
#include <string_view>
#include <vector>

namespace moppe::game {
  namespace {
    using spatial::level_dir;
    using spatial::moved;

    // The level way along a plan displacement.
    direction_t heading_along (const plan_displacement_t& way) {
      return dot (way, way) > 1e-10f * u::m2
               ? unit_direction (lift (normalized (plan_value (way))))
               : unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    }

    using spatial::left_of;

    // `way` turned toward `other` by `share` of it.
    direction_t
    toward (const direction_t& way, const direction_t& other, float share) {
      const Vec3 sum = direction_value (way) + direction_value (other) * share;
      return length2 (sum) > 1e-10f ? unit_direction (normalized (sum)) : way;
    }

    // The land and water as a search across the whole world reads them:
    // the finished world, and its ground as graded by the building sites.
    // The finer tiles over it follow from that ground, but arrive in their
    // own time. The patch at the spawn is always there, and changes
    // whenever the way they are refined does.
    void mix_ground (WorkKey& key, const ParkingLot& lot) {
      const auto& ground = lot.ground;
      key.mix (ground.generated.world_tag ())
        .mix (world_cache_version ())
        .mix (meters_value (ground.world.water_level))
        .mix (std::span (
          spatial::get<terrain::surface_elevation> (ground.surface ())));
      for (int z = -8; z <= 8; ++z)
        for (int x = -8; x <= 8; ++x)
          key.mix (terrain::surface_elevation_value (ground.elevation (
            plan (lot.spawn) +
            plan_displacement (x * 1.7f * u::m, z * 1.7f * u::m))));
    }

    // The open ground nearest `want`.
    position_t open_ground_near (const WorldGround& ground,
                                 const position_t& want,
                                 meters_t room,
                                 meters_t relief,
                                 meters_t search = 30.0f * u::m) {
      return ground.trail_point (
        ground.open_near (plan (want), room, relief, search));
    }

    // Open ground near `want` that also stays clear of the trailhead garage,
    // its forward drive corridor, the little house, and the helipad.
    position_t open_ground_clear_of_base (const ParkingLot& lot,
                                          const position_t& want,
                                          meters_t room,
                                          meters_t relief,
                                          meters_t search = 30.0f * u::m) {
      const position_t direct =
        open_ground_near (lot.ground, want, room, relief, search);
      if (!lot.base ||
          clear_of_trailhead_base (*lot.base, direct, room + 2.5f * u::m))
        return direct;
      for (meters_t r = 10.0f * u::m; r <= 70.0f * u::m; r += 6.0f * u::m) {
        for (int k = 0; k < 16; ++k) {
          const radians_t a =
            (6.2831853f * static_cast<float> (k) / 16.0f) * u::rad;
          const position_t cand = moved (
            want,
            along (unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a))),
                   r));
          if (!clear_of_trailhead_base (*lot.base, cand, room + 2.5f * u::m))
            continue;
          if (!lot.ground.open (plan (cand), room, relief))
            continue;
          return terrain::at_elevation (plan (cand),
                                        lot.ground.elevation (plan (cand)));
        }
      }
      return direct;
    }

    // The still water's level over `at`, as its depth over the ground
    // and the ground's height again.
    meters_t afloat_level (const WorldGround& ground,
                           const plan_position_t& at) {
      return terrain::surface_elevation_value (ground.water_depth (at) +
                                               ground.elevation (at)) *
             u::m;
    }

    // Where a bike's frame stands at `at`: its ride height and a little
    // over the ground.
    position_t on_wheels (const WorldGround& ground,
                          const plan_position_t& at,
                          meters_t ride_height) {
      return terrain::at_elevation (
        at, ground.elevation (at) + ride_height + 0.02f * u::m);
    }
    // Whether `at` stays clear of every position in `avoid` by `room` on the
    // level (across torus wraps).
    bool clear_of_avoid (const WorldGround& ground,
                         const position_t& at,
                         std::span<const position_t> avoid,
                         meters_t room) {
      const square_meters_t limit = room * room;
      for (const position_t& other : avoid) {
        const plan_displacement_t apart =
          terrain::torus_offset (plan (at), plan (other), ground.period ());
        if (dot (apart, apart) < limit)
          return false;
      }
      return true;
    }
    bool parking_ground (const ParkingLot& lot, position_t at, meters_t room) {
      const auto p = plan (at);
      return (!lot.base || clear_of_trailhead_base (*lot.base, at, room)) &&
             !lot.ground.on_road (p, room, true) &&
             lot.ground.water_depth (p) <= 0.0f * u::m &&
             lot.ground.open (p, room, 0.15f * room + 0.4f * u::m);
    }

    // At a shore a water sample can be below the coarse field yet
    // above refined ground. Follow wet-cell in terrain.lisp: if any
    // corner carries water, leave room above its interpolated level
    // for the reeds. Else dry sites carrying their own old elevation
    // would turn every dip in the fine surface into a phantom pond.
    bool dry_bike_space (const WorldGround& ground,
                         const PlaceGround& drawn,
                         plan_position_t bike,
                         plan_displacement_t beside) {
      const auto sheet = ground.generated.water_view ();
      const auto& surface = ground.surface ();
      const auto& grid = surface.domain ();
      const auto dry = [&] (plan_position_t p) {
        const auto bed = std::min (ground.elevation (p), drawn.ground (p));
        const auto limit = bed - .18f * u::m;
        if (limit <=
            terrain::surface_elevation_point (ground.world.water_level))
          return false;
        const auto at = at_height (p, meters_t {});
        if (!sheet || sheet.sample<terrain::surface_elevation> (at) < limit)
          return true;
        bool wet = false;
        grid.visit_interpolation_stencil (at, [&] (auto index, auto) {
          const auto corner =
            at_height (plan_position (grid.spacing_x () * float (index.column),
                                      grid.spacing_z () * float (index.row)),
                       meters_t {});
          wet |= sheet.sample<terrain::surface_elevation> (corner) >
                 spatial::sample<terrain::surface_elevation> (surface, corner);
        });
        return !wet;
      };
      // Check both wheels, the outside edges and the walk between.
      const auto reach = plan_displacement (-z_of (beside), x_of (beside));
      return dry (bike) && dry (bike + beside) && dry (bike + .5f * beside) &&
             dry (bike - .5f * beside) && dry (bike + 1.4f * beside) &&
             dry (bike + .75f * reach) && dry (bike - .75f * reach);
    }

    // Search parallel rows, starting beside the original space. Keep the
    // same grid across players, even when the first few spaces are blocked.
    std::optional<position_t> free_space (const ParkingLot& lot,
                                          position_t origin,
                                          direction_t heading,
                                          meters_t room,
                                          int skip,
                                          bool afloat,
                                          const auto& clear) {
      const auto side = left_of (heading);
      const meters_t pitch = 2 * room + 1.0f * u::m;
      std::optional<position_t> first;
      for (int ring = 0; ring <= (afloat ? 16 : 32); ++ring) {
        for (int i = 0; i <= 2 * ring; ++i) {
          const int row = i % 2 ? -(i + 1) / 2 : i / 2;
          for (int col = -ring; col <= ring; ++col) {
            if (std::max (std::abs (row), std::abs (col)) != ring)
              continue;
            const auto at = moved (moved (origin, along (side, pitch * col)),
                                   along (heading, pitch * row));
            const auto p = plan (at);
            if (afloat) {
              if (lot.ground.water_depth (p) < 0.8f * u::m)
                continue;
            } else if (!parking_ground (lot, at, room))
              continue;
            const auto spot = afloat
                                ? at_height (p, afloat_level (lot.ground, p))
                                : lot.ground.trail_point (p);
            if (!clear (spot))
              continue;
            if (skip-- <= 0)
              return spot;
            if (!first)
              first = spot;
          }
        }
      }
      return first;
    }

    // Looks up a machine's assigned bay in the 5-bay trailhead garage.
    std::optional<std::pair<position_t, direction_t>>
    garage_bay_for (const ParkingLot& lot, Machine m) {
      if (!lot.base || !lot.base->vehicle_garage.valid)
        return std::nullopt;
      const auto& vg = lot.base->vehicle_garage;
      for (std::size_t col = 0; col < VehicleGaragePlan::bay_count; ++col)
        if (vg.bay_machines[col] == m)
          return std::pair { vg.bay_spots[col], vg.forward };
      return std::nullopt;
    }

    // Finds a dry, open roadside pull-out along an active cart road (optionally
    // preferring the paved bus loop) between `r_min` and `r_max` from spawn.
    std::optional<std::pair<position_t, direction_t>>
    find_roadside_pullout (const ParkingLot& lot,
                           meters_t r_min,
                           meters_t r_max,
                           meters_t target_r,
                           meters_t room,
                           bool prefer_loop,
                           std::span<const position_t> avoid_pts) {
      std::optional<std::pair<position_t, direction_t>> best;
      meters_t best_score = 1e30f * u::m;
      const auto try_polyline = [&] (
                                  std::span<const plan_position_t> pts,
                                  std::span<const terrain::RoadBridge> bridges,
                                  bool abandoned,
                                  bool loop) {
        const auto point = [&] (std::size_t p) {
          return near_spawn (
            lot.ground, lot.spawn, at_height (pts[p], 0.0f * u::m));
        };
        for (std::size_t p = 1; p + 1 < pts.size (); p += 3) {
          bool on_bridge = false;
          for (const terrain::RoadBridge& br : bridges) {
            if (p + 2 >= br.first && p <= br.last + 2) {
              on_bridge = true;
              break;
            }
          }
          if (on_bridge)
            continue;
          const position_t a = point (p - 1);
          const position_t b = point (p + 1);
          const plan_displacement_t run = plan (b) - plan (a);
          if (length2 (plan_value (run)) < 1e-4f)
            continue;
          const direction_t way = heading_along (run);
          const position_t mid = point (p);
          const meters_t r = from_spawn (lot.spawn, mid);
          if (r < r_min || r > r_max)
            continue;
          const meters_t score = abs (r - target_r) +
                                 (abandoned ? 700.0f : 0.0f) * u::m +
                                 (prefer_loop && !loop ? 350.0f : 0.0f) * u::m;
          if (score >= best_score)
            continue;
          const direction_t across = left_of (way);
          const auto& road = lot.ground.generated.road_surface ().formation ();
          const auto verge = road.half_width + road.shoulder + 2.0f * u::m;
          for (const meters_t offset :
               { -verge, verge, -verge - room, verge + room }) {
            const position_t at = moved (mid, along (across, offset));
            if (lot.base &&
                !clear_of_trailhead_base (*lot.base, at, room + 4.0f * u::m))
              continue;
            if (!clear_of_avoid (lot.ground, at, avoid_pts, 18.0f * u::m))
              continue;
            if (lot.ground.on_road (plan (at), 1.5f * u::m, true) ||
                !lot.ground.open (plan (at), room, 0.9f * u::m))
              continue;
            best_score = score;
            best = { lot.ground.trail_point (plan (at)),
                     offset < 0.0f * u::m ? way : -way };
            break;
          }
        }
      };

      for (const terrain::Road& road : lot.ground.generated.roads ().roads) {
        if (road.kind != terrain::Road::Kind::Road)
          continue;
        try_polyline (
          road.points, road.bridges, road.abandoned > age_t {}, road.loop);
      }
      if (!best) {
        for (const terrain::RouteWay& way :
             lot.ground.generated.route_graph ().ways) {
          if (way.tier != terrain::WayTier::Highway &&
              way.tier != terrain::WayTier::CountryRoad &&
              way.tier != terrain::WayTier::ForestTrack)
            continue;
          try_polyline (way.points, {}, way.abandoned > age_t {}, way.loop);
        }
      }
      return best;
    }

    // Finds open ground beside a kept farmhouse or hamlet (LakeOutlet/Landing)
    // trying the next farm when the nearest yard is already occupied.
    std::optional<std::pair<position_t, direction_t>>
    find_hamlet_spot (const ParkingLot& lot,
                      meters_t room,
                      std::span<const position_t> avoid_pts,
                      bool farms_only = false) {
      std::vector<std::pair<meters_t, position_t>> candidates;
      for (const Farm& farm : lot.places.farms) {
        if (!farm.kept || farm.ruined)
          continue;
        for (const Building& b : farm.buildings) {
          if (b.kind != Building::Kind::house)
            continue;
          const position_t yard =
            near_spawn (lot.ground,
                        lot.spawn,
                        moppe::position (position_value (b.at) +
                                         direction_value (b.forward) *
                                           (farms_only ? 23.f : 11.f)));
          const meters_t r = from_spawn (lot.spawn, yard);
          if (!farms_only && r > 3200.0f * u::m)
            continue;
          candidates.emplace_back (r, yard);
          break;
        }
      }
      std::sort (
        candidates.begin (),
        candidates.end (),
        [] (const auto& a, const auto& b) { return a.first < b.first; });
      for (const terrain::RoadPlace& place :
           lot.ground.generated.roads ().places) {
        if (farms_only)
          break;
        using Kind = terrain::RoadPlace::Kind;
        if (place.kind != Kind::LakeOutlet && place.kind != Kind::Landing)
          continue;
        const position_t seed =
          near_spawn (lot.ground, lot.spawn, at_height (place.at, 0.0f * u::m));
        const meters_t r = from_spawn (lot.spawn, seed);
        if (r < 120.0f * u::m || r > 3200.0f * u::m)
          continue;
        candidates.emplace_back (r, seed);
      }
      for (const auto& [range, seed] : candidates) {
        const position_t at = open_ground_clear_of_base (
          lot, seed, room, 0.85f * u::m, 50.0f * u::m);
        if (clear_of_avoid (lot.ground, at, avoid_pts, 14.0f * u::m) &&
            !lot.ground.on_road (plan (at), room, true) &&
            lot.ground.open (plan (at), room, 0.85f * u::m)) {
          const direction_t face = heading_along (plan (lot.spawn) - plan (at));
          return std::pair { at, face };
        }
      }
      return std::nullopt;
    }
  }

  void Parking::park_boat (const ParkingLot& lot, bool outward) {
    static const bool lakes_first = [] {
      const char* water = moppe::environment ("MOPPE_BOAT");
      return water && std::string_view (water) == "lake";
    }();
    static const bool river = [] {
      const char* water = moppe::environment ("MOPPE_BOAT");
      return water && std::string_view (water) == "river";
    }();
    m_mooring.reset ();
    m_mooring_out.reset ();
    m_boat_route.clear ();
    m_boat_route_at = 0;
    if (river && moor_on_river (lot))
      return;
    if (!lakes_first && lot.places.landing) {
      const Landing& landing = *lot.places.landing;
      mov::Boat& boat = lot.session.boat ();
      boat.set_trunks (&lot.trunks);
      const position_t moored = landing.berth.point_for (
        terrain::world_origin, lot.spawn, lot.ground.period ());
      boat.place (moored,
                  outward ? -landing.berth_forward : landing.berth_forward,
                  y_of (moored));
      m_mooring = terrain::nearest_image (
        landing.jetty.root, moored, lot.ground.period ());
      m_mooring_out = landing.jetty.out;
      report_parked (lot, "boat", moored, "at the landing's jetty");
      return;
    }
    if (!moor_boat (lot, !lakes_first, outward))
      std::cerr << "moppe: boat: no open water near the spawn\n";
  }

  void Parking::park_snowmobile (const ParkingLot& lot) const {
    // Park in the heart of the largest contiguous high snowfield (wide 2D
    // snowpack, gentle cross-slope, obstacle-free) facing along its longest
    // open powder run rather than on a narrow ridge tip or bare scree.
    const auto& domain = lot.ground.surface ().domain ();
    constexpr int samples = 128;
    constexpr proportion_t min_spawn_snow = 0.65f * proportion[one];
    constexpr proportion_t min_run_snow = 0.50f * proportion[one];
    const auto heading_score = [&] (plan_position_t p,
                                    meters_t h,
                                    plan_direction_t way) -> scale_factor_t {
      meters_t last = h;
      scale_factor_t run = 0.0f * scale_factor[one];
      for (int j = 1; j <= 10; ++j) {
        const plan_position_t q = p + along (way, j * 24.0f * u::m);
        if (lot.ground.water_depth (q) > terrain::ElevationChange {} &&
            !lot.ground.frozen_water (q))
          break;
        const proportion_t snow = lot.ground.snow_cover (q);
        if (snow < min_run_snow)
          break;
        const terrain::SurfaceElevation surface_q =
          lot.ground.frozen_water (q) ? lot.ground.still_water (q)
                                      : lot.ground.elevation (q);
        const meters_t next (surface_q.delta_from_zero ());
        const meters_t step_drop = abs (next - last);
        if (step_drop > 7.5f * u::m)
          break;
        if (j <= 4 && !lot.ground.frozen_water (q) &&
            !lot.ground.open (q, 2.6f * u::m, 1.5f * u::m))
          break;
        // Favor wide snowy runs with smooth grades (slightly preferring
        // gentle downhill launches across the plateau or into a snow valley).
        const proportion_t smooth =
          1.0f * proportion[one] -
          std::clamp (proportion_t (step_drop / (7.5f * u::m)),
                      0.0f * proportion[one],
                      1.0f * proportion[one]);
        const scale_factor_t downhill =
          (next <= last ? 0.12f : 0.0f) * scale_factor[one];
        run += scale_factor_t (
          snow * (0.65f * scale_factor[one] +
                  0.35f * smooth.numerical_value_in (one) * scale_factor[one] +
                  downhill));
        last = next;
      }
      return run;
    };

    struct Spot {
      scale_factor_t score = -1e9f * scale_factor[one];
      proportion_t snow {};
      plan_position_t at {};
      direction_t heading = unit_direction (Vec3 (0, 0, 1));
    };
    const auto search = [&] {
      // Each row keeps its first best spot, and the rows are then compared
      // in order. Sharing the best score so far only skips spots that could
      // not win, so the choice is the same on any number of threads.
      std::vector<Spot> rows (samples);
      std::atomic<scale_factor_t> best_score = Spot {}.score;
      const auto survey_row = [&] (int z) {
        Spot& best = rows[z];
        for (int x = 0; x < samples; ++x) {
          const auto p = plan_position (domain.period_x () * x / samples,
                                        domain.period_z () * z / samples);
          const proportion_t snow_here = lot.ground.snow_cover (p);
          if (snow_here < min_spawn_snow)
            continue;
          if (!lot.ground.open (p, 4.0f * u::m, 1.3f * u::m))
            continue;
          const auto h = meters_t (lot.ground.elevation (p).delta_from_zero ());
          // Measure 2D contiguous riding area across three rings (45/100/180 m)
          // so broad kalfjäll plateaus win over isolated summit spurs.
          scale_factor_t area_score =
            snow_here.numerical_value_in (one) * scale_factor[one];
          for (const meters_t ring :
               { 45.0f * u::m, 100.0f * u::m, 180.0f * u::m }) {
            for (int k = 0; k < 8; ++k) {
              const radians_t a = k * (PI / 4.0f) * u::rad;
              const plan_position_t q =
                p + along (
                      plan_unit_direction (Vec2 (std::cos (radians_value (a)),
                                                 std::sin (radians_value (a)))),
                      ring);
              if (lot.ground.water_depth (q) > terrain::ElevationChange {} &&
                  !lot.ground.frozen_water (q))
                continue;
              const proportion_t sq = lot.ground.snow_cover (q);
              if (sq < min_run_snow)
                continue;
              const terrain::SurfaceElevation surface_q =
                lot.ground.frozen_water (q) ? lot.ground.still_water (q)
                                            : lot.ground.elevation (q);
              const meters_t hq (surface_q.delta_from_zero ());
              if (abs (hq - h) > 0.28f * ring)
                continue;
              area_score += sq.numerical_value_in (one) * scale_factor[one];
            }
          }
          // Quick upper-bound prune before casting 16 launch rays.
          if (area_score + 18.0f * scale_factor[one] <= best_score.load ())
            continue;
          scale_factor_t best_ray = -1.0f * scale_factor[one];
          direction_t ray_heading = best.heading;
          for (int bearing = 0; bearing < 16; ++bearing) {
            const radians_t a = bearing * (PI / 8.0f) * u::rad;
            const auto way = plan_unit_direction (Vec2 (
              std::cos (radians_value (a)), std::sin (radians_value (a))));
            const scale_factor_t ray = heading_score (p, h, way);
            if (ray > best_ray) {
              best_ray = ray;
              ray_heading = heading_along (along (way, 1.0f * u::m));
            }
          }
          const scale_factor_t total = area_score + 1.5f * best_ray;
          if (total > best.score) {
            best = { total, snow_here, p, ray_heading };
            auto seen = best_score.load ();
            while (total > seen &&
                   !best_score.compare_exchange_weak (seen, total))
              ;
          }
        }
      };
      parallel_chunks (samples, 1, [&] (std::size_t begin, std::size_t end) {
        for (auto z = begin; z < end; ++z)
          survey_row (static_cast<int> (z));
      });
      return *std::ranges::max_element (rows, {}, &Spot::score);
    };
    WorkKey key ("snowmobile spot", 1);
    mix_ground (key, lot);
    key.mix (lot.trunks.digest ())
      .mix (lot.ground.winter)
      .mix (meters_value (lot.ground.land_relief));
    for (std::size_t i = 0; i < lot.ground.snow_melt.count; ++i) {
      const auto& patch = lot.ground.snow_melt.patches[i];
      key.mix (meters_value (x_of (patch.center)))
        .mix (meters_value (z_of (patch.center)))
        .mix (meters_value (patch.radius));
    }
    WorkCache forgetful;
    const auto kept = (lot.work ? *lot.work : forgetful).recall<7> (key, [&] {
      const Spot spot = search ();
      const Vec3& way = direction_value (spot.heading);
      return std::array { spot.score.numerical_value_in (one),
                          spot.snow.numerical_value_in (one),
                          meters_value (x_of (spot.at)),
                          meters_value (z_of (spot.at)),
                          way[0],
                          way[1],
                          way[2] };
    });
    const Spot best { kept[0] * scale_factor[one],
                      kept[1] * proportion[one],
                      plan_position (kept[2] * u::m, kept[3] * u::m),
                      unit_direction (Vec3 (kept[4], kept[5], kept[6])) };
    const bool found_snow = best.score > Spot {}.score;
    proportion_t best_snow = best.snow;
    auto pick = found_snow ? best.at : plan (lot.spawn);
    const auto heading = best.heading;

    // Fallback for low/synthetic worlds without a snow line: highest gentle
    // shelf with open room ahead.
    if (!found_snow) {
      meters_t best = -1e6f * u::m;
      for (int z = 0; z < 64; ++z)
        for (int x = 0; x < 64; ++x) {
          const auto p = plan_position (domain.period_x () * x / 64,
                                        domain.period_z () * z / 64);
          const auto h = meters_t (lot.ground.elevation (p).delta_from_zero ());
          if (h > best && lot.ground.open (p, 2.5f * u::m, 1.0f * u::m)) {
            best = h;
            pick = p;
            best_snow = lot.ground.snow_cover (p);
          }
        }
    }

    const auto at =
      near_spawn (lot.ground,
                  lot.spawn,
                  terrain::at_elevation (pick, lot.ground.elevation (pick)));
    lot.session.fleet ().snowmobile.set_trunks (&lot.trunks);
    lot.session.fleet ().snowmobile.place (at, heading);
    std::cerr << "moppe: snowmobile parked "
              << std::lround (meters_value (from_spawn (lot.spawn, at)))
              << " m from the spawn, on the "
              << (found_snow ? "snowfield" : "fell") << " ("
              << std::lround (best_snow.numerical_value_in (one) * 100.0f)
              << "% snow), at " << std::lround (position_value (at)[0]) << ", "
              << std::lround (position_value (at)[1]) << ", "
              << std::lround (position_value (at)[2]) << std::endl;
  }

  void Parking::park_jet_ski (const ParkingLot& lot, bool outward) {
    mov::JetSki& ski = lot.session.jet_ski ();
    ski.set_trunks (&lot.trunks);
    const mov::Boat& boat = lot.session.boat ();
    const position_t berth = boat.position ();
    const direction_t bow = level_dir (boat.forward ());
    const direction_t beam = left_of (bow);
    std::vector<position_t> berths;
    if (lot.places.landing && m_mooring &&
        length (terrain::torus_offset (plan (*m_mooring),
                                       plan (lot.places.landing->jetty.root),
                                       lot.ground.period ())) < 1.0f * u::m) {
      // Across the jetty from the boat, a little nearer its head.
      const Jetty& jetty = lot.places.landing->jetty;
      const position_t root =
        terrain::nearest_image (jetty.root, berth, lot.ground.period ());
      const direction_t out = jetty.out;
      const direction_t side = left_of (out);
      const meters_t across =
        dot (position_value (berth) - position_value (root),
             direction_value (side)) *
        u::m;
      const meters_t beyond =
        across + std::copysign (meters_value (jetty.half_width) + 0.8f,
                                meters_value (across)) *
                   u::m;
      berths.push_back (
        moved (moved (berth, along (side, -beyond)), along (out, 0.9f * u::m)));
    }
    for (const meters_t aside : { 3.2f * u::m,
                                  -3.2f * u::m,
                                  5.5f * u::m,
                                  -5.5f * u::m,
                                  8.5f * u::m,
                                  -8.5f * u::m })
      berths.push_back (moved (berth, along (beam, aside)));
    for (const meters_t ahead :
         { -5.0f * u::m, 5.5f * u::m, -9.0f * u::m, 9.5f * u::m })
      berths.push_back (moved (berth, along (bow, ahead)));
    const direction_t facing = outward && m_mooring_out ? *m_mooring_out : bow;
    for (const position_t& at : berths)
      if (lot.ground.water_depth (plan (at)) > 0.5f * u::m) {
        ski.place (at, facing, afloat_level (lot.ground, plan (at)));
        std::cerr << "moppe: jet ski afloat "
                  << std::lround (meters_value (from_spawn (lot.spawn, at)))
                  << " m from the spawn, at " << position_value (at)[0] << ' '
                  << position_value (at)[2] << std::endl;
        return;
      }
    if (!m_mooring) {
      std::cerr << "moppe: jet ski: no water near the spawn\n";
      return;
    }
    // No water round the boat deep enough: drawn up on its shore.
    ski.place (*m_mooring, facing, -1e6f * u::m);
    std::cerr << "moppe: jet ski drawn up on the boat's shore, at "
              << position_value (*m_mooring)[0] << ' '
              << position_value (*m_mooring)[2] << std::endl;
  }

  bool Parking::moor_on_river (const ParkingLot& lot) {
    // The course from its head down to the mouth, unwrapped about the
    // periodic world.
    const Vec2 period = plan_value (lot.ground.period ());
    const auto course = greatest_river_course (
      lot.ground.generated.water_bodies (), lot.ground.generated.rivers ());
    std::vector<plan_position_t> line;
    std::vector<bool> waterfall_point;
    for (auto reach = course.rbegin (); reach != course.rend (); ++reach)
      for (const terrain::RiverAlignmentPoint& point :
           (*reach)->alignment.points) {
        plan_position_t at = point.place;
        if (!line.empty ()) {
          Vec2& p = plan_value (at);
          const Vec2& last = plan_value (line.back ());
          for (std::size_t axis : { 0u, 1u })
            p[axis] -=
              terrain::whole_periods (p[axis] - last[axis], period[axis]);
        }
        const bool is_fall = point.waterfall >= 0.45f * proportion[one];
        if (line.empty () || length (at - line.back ()) > 4.0f * u::m) {
          line.push_back (at);
          waterfall_point.push_back (is_fall);
        } else if (is_fall) {
          waterfall_point.back () = true;
        }
      }
    if (line.size () < 3)
      return false;
    // Walk upstream from the sea mouth along the continuous navigable river
    // stretch, stopping safely downstream of any far-headwater waterfall so a
    // river boat run never launches straight over a cliff.
    std::size_t safe_head = 0;
    for (std::size_t i = line.size (); i-- > 0;)
      if (waterfall_point[i]) {
        meters_t buffer = 0.0f * u::m;
        std::size_t clear = i + 1;
        while (clear + 1 < line.size () && buffer < 120.0f * u::m) {
          buffer += length (line[clear + 1] - line[clear]);
          ++clear;
        }
        safe_head = std::min (clear, line.size () - 1);
        break;
      }
    const meters_t most = 1800.0f * u::m;
    std::size_t start = line.size () - 1;
    meters_t up = 0.0f * u::m;
    while (start > safe_head &&
           (up < most || lot.ground.water_depth (line[start]) < 0.6f * u::m)) {
      up += length (line[start] - line[start - 1]);
      --start;
    }
    if (start + 2 >= line.size ())
      return false;
    const plan_position_t on = line[start];
    const position_t at = at_height (on, 0.0f * u::m);
    const direction_t ahead = heading_along (line[start + 1] - on);
    mov::Boat& boat = lot.session.boat ();
    boat.set_trunks (&lot.trunks);
    boat.place (at, ahead, afloat_level (lot.ground, on));
    m_mooring = at;
    m_mooring_out = ahead;
    for (auto next = line.begin () + start + 1; next != line.end (); ++next)
      m_boat_route.push_back (at_height (*next, 0.0f * u::m));
    std::cerr << "moppe: boat moored on the river " << meters_value (up)
              << " m above its mouth, at " << plan_value (on).x () << ' '
              << plan_value (on).z () << std::endl;
    return true;
  }

  InputFrame Parking::water_autopilot (const WorldGround& ground,
                                       seconds_t t,
                                       const position_t& at,
                                       direction_t heading,
                                       const WaterPilot& craft) {
    const speed_t speed = craft.speed;
    heading = level_dir (heading);
    const auto turned = [] (const direction_t& way, radians_t angle) {
      const Vec3& v = direction_value (way);
      return unit_direction (
        Vec3 (v[0] * libm::cos (angle) - v[2] * libm::sin (angle),
              0.0f,
              v[0] * libm::sin (angle) + v[2] * libm::cos (angle)));
    };
    // How far open water runs along `way`, as far as it looks.
    const bool river =
      craft.follow_route && m_boat_route_at < m_boat_route.size ();
    const meters_t shallow = river ? 0.12f * u::m : 0.8f * u::m;
    const auto open_reach = [&] (const direction_t& way) {
      for (meters_t reach = 6.0f * u::m; reach <= craft.sight;
           reach += 6.0f * u::m)
        if (ground.water_depth (plan (moved (at, along (way, reach)))) <
            shallow)
          return reach;
      return craft.sight + 10.0f * u::m;
    };
    direction_t want {};
    control_signal_t drive = 1.0f * control_signal[one];
    while (river && m_boat_route_at < m_boat_route.size ()) {
      const plan_displacement_t to = terrain::torus_offset (
        plan (at), plan (m_boat_route[m_boat_route_at]), ground.period ());
      if (length (to) > 22.0f * u::m &&
          dot (plan_value (to), plan (direction_value (heading))) > -5.0f)
        break;
      ++m_boat_route_at;
    }
    if (river && m_boat_route_at < m_boat_route.size ()) {
      want = heading_along (terrain::torus_offset (
        plan (at), plan (m_boat_route[m_boat_route_at]), ground.period ()));
      drive = 0.85f * control_signal[one];
    } else {
      // Over open water: the way that runs open furthest near a
      // slowly wandering course.
      const radians_t wander =
        0.5f * std::sin (seconds_value (t) * 0.21f) * u::rad;
      meters_t best = -1e9f * u::m;
      for (int k = -8; k <= 8; ++k) {
        const radians_t a = k * (PI / 16.0f) * u::rad;
        const meters_t score =
          std::min (open_reach (turned (heading, a)), craft.room) -
          40.0f * radians_value (abs (a - wander * 0.6f)) * u::m;
        if (score > best) {
          best = score;
          want = turned (heading, a);
        }
      }
    }
    // Shallows close ahead win over the course; what goes fast sees
    // them from further off and slows to come round.
    const meters_t seen = 2.6f * u::s * speed;
    const meters_t near = std::max (river ? 13.0f * u::m : 20.0f * u::m,
                                    std::min (seen, 60.0f * u::m));
    const meters_t ahead = open_reach (heading);
    if (ahead < near) {
      const meters_t left = open_reach (turned (heading, -0.6f * u::rad));
      const meters_t right = open_reach (turned (heading, 0.6f * u::rad));
      want = turned (heading, (right >= left ? 0.9f : -0.9f) * u::rad);
      if (speed > 8.0f * u::m / u::s)
        drive = (ahead < 0.5f * near ? 0.3f : 0.6f) * control_signal[one];
    }
    const direction_t right = -left_of (heading);
    const radians_t bearing =
      std::atan2 (dot (want, right).numerical_value_in (one),
                  dot (want, heading).numerical_value_in (one)) *
      u::rad;
    return {
      .turn = std::clamp (2.2f * radians_value (bearing), -1.0f, 1.0f) *
              control_signal[one],
      .drive = std::abs (radians_value (bearing)) > 1.2f
                 ? 0.5f * control_signal[one]
                 : drive,
    };
  }

  bool
  Parking::moor_boat (const ParkingLot& lot, bool prefer_sea, bool outward) {
    const auto sheets = lot.ground.generated.water_view ();
    const terrain::SurfaceElevation sea =
      terrain::surface_elevation_point (lot.ground.world.water_level);
    const auto level_at = [&] (const position_t& at) {
      return lot.ground.still_water (plan (at));
    };
    // A single, stable view for the whole shoreline search. Taking the
    // cache lock separately at every five-metre sample serialises the rings.
    const auto& surface = lot.ground.surface ();
    const auto* cache = mov::attached_refinement (surface);
    const auto fine = cache ? cache->snapshot () : nullptr;
    const auto depth_at = [&] (const position_t& at) {
      const auto level = level_at (at);
      if (fine)
        if (const auto h = fine->sample_height (plan (at)))
          return level - *h;
      return level - spatial::sample<terrain::surface_elevation> (surface, at);
    };
    const auto still = [&] (const position_t& at) {
      const Vec3 current =
        sheets.sample<terrain::water_velocity> (at).numerical_value_in (u::m /
                                                                        u::s);
      return length (plan (current)) * u::m / u::s < 0.1f * u::m / u::s;
    };
    // Open water ahead: deep enough to drive in over a good stretch.
    const auto open = [&] (const position_t& from, const direction_t& out) {
      const Vec3& o = direction_value (out);
      int wet = 0;
      for (int k = 0; k < 9; ++k) {
        const float b = 0.6f * (k - 4) / 4.0f;
        const direction_t dir =
          unit_direction (Vec3 (o[0] * std::cos (b) - o[2] * std::sin (b),
                                0.0f,
                                o[0] * std::sin (b) + o[2] * std::cos (b)));
        bool through = true;
        for (const meters_t reach :
             { 15.0f * u::m, 35.0f * u::m, 60.0f * u::m })
          through = through &&
                    depth_at (moved (from, along (dir, reach))) > 0.8f * u::m;
        wet += through;
      }
      return wet >= 7;
    };
    const meters_t step = 5.0f * u::m;
    struct Berth {
      position_t shore, at;
      direction_t out;
      bool coast;
    };
    const auto search = [&] (int ring) -> std::optional<Berth> {
      std::optional<Berth> lake;
      const meters_t radius = step * ring;
      const int count =
        std::max (1,
                  static_cast<int> (2.0f * PI * meters_value (radius) /
                                    meters_value (step)));
      for (int k = 0; k < count; ++k) {
        const float a = 2.0f * PI * k / count;
        const position_t shore = moved (
          lot.spawn,
          along (unit_direction (Vec3 (std::cos (a), 0.0f, std::sin (a))),
                 radius));
        // Dry ground just above the water, not a cliff.
        const terrain::ElevationChange d = depth_at (shore);
        if (d > -0.05f * u::m || d < -0.6f * u::m)
          continue;
        for (int e = 0; e < 16; ++e) {
          const float b = 2.0f * PI * e / 16;
          const direction_t out =
            unit_direction (Vec3 (std::cos (b), 0.0f, std::sin (b)));
          const position_t at = moved (shore, along (out, 5.0f * u::m));
          if (depth_at (at) < 0.45f * u::m ||
              depth_at (moved (shore, along (out, 2.0f * u::m))) > 0.4f * u::m)
            continue;
          const bool coast = level_at (at) <= sea + .05f * u::m;
          if ((!coast && (lake || !still (at))) || !open (at, out))
            continue;
          const Berth berth { shore, at, out, coast };
          if (coast || !prefer_sea)
            return berth;
          lake = berth;
        }
      }
      return lake;
    };
    // Visit far rings in batches. Reduce in the original ring and angle
    // order, so the chosen berth is independent of the worker count. If
    // no sea berth is available, the nearest lake is already known.
    const auto survey = [&] {
      std::optional<Berth> best;
      constexpr int rings = 800;
      constexpr int batch = 80;
      for (int first = 0; first < rings; first += batch) {
        std::array<std::optional<Berth>, batch> found;
        const int count = std::min (batch, rings - first);
        parallel_chunks (count, 4, [&] (std::size_t begin, std::size_t end) {
          for (auto k = begin; k < end; ++k)
            found[k] = search (first + int (k));
        });
        for (const auto& berth : found) {
          if (!berth)
            continue;
          if (!best || (prefer_sea && berth->coast))
            best = berth;
          if (!prefer_sea || best->coast)
            break;
        }
        if (best && (!prefer_sea || best->coast))
          break;
      }
      return best;
    };
    WorkKey key ("boat berth", 1);
    mix_ground (key, lot);
    const Vec3& spawn = position_value (lot.spawn);
    key.mix (spawn[0]).mix (spawn[1]).mix (spawn[2]).mix (prefer_sea);
    // Whether there is any berth, whether it is on the coast, and the berth.
    WorkCache forgetful;
    const auto kept = (lot.work ? *lot.work : forgetful).recall<11> (key, [&] {
      std::array<float, 11> out {};
      if (const auto found = survey ()) {
        out[0] = 1;
        out[1] = found->coast;
        const Vec3 parts[] { position_value (found->shore),
                             position_value (found->at),
                             direction_value (found->out) };
        for (int i = 0; i < 9; ++i)
          out[2 + i] = parts[i / 3][i % 3];
      }
      return out;
    });
    if (!kept[0])
      return false;
    const bool coast = kept[1] != 0;
    const auto part = [&kept] (int i) {
      return Vec3 (kept[i], kept[i + 1], kept[i + 2]);
    };
    const auto shore = position (part (2)), at = position (part (5));
    const auto out = unit_direction (part (8));
    const auto further = moved (shore, along (out, 9.f * u::m));
    const auto moor = outward && depth_at (further) > .7f * u::m ? further : at;
    auto& boat = lot.session.boat ();
    boat.set_trunks (&lot.trunks);
    boat.place (moor,
                outward ? out : -out,
                terrain::surface_elevation_value (level_at (moor)) * u::m);
    m_mooring = shore;
    m_mooring_out = out;
    std::cerr << "moppe: boat moored "
              << meters_value (from_spawn (lot.spawn, at))
              << " m from the spawn, on " << (coast ? "the sea" : "a lake")
              << std::endl;
    return true;
  }

  void stage_rescue (const ParkingLot& lot) {
    auto& session = lot.session;
    const auto& ground = lot.ground;
    const char* walk = moppe::environment ("MOPPE_WALK");
    if (!walk || session.logic ().m_doing != Doing::on_foot ())
      return;
    const std::string_view script (walk);
    const mov::Tractor& tractor = session.tractor ();
    if (script == "haul") {
      session.logic ()
        .m_trouble[static_cast<std::size_t> (Machine::tractor)] = {
        .anchor = tractor.position (), .strain = 4.0f * u::s, .stuck = true
      };
      const direction_t ahead = level_dir (tractor.forward ());
      const plan_position_t stand =
        plan (moved (tractor.position (), along (ahead, 3.0f * u::m)));
      session.walker ().spawn (
        terrain::at_elevation (stand, ground.elevation (stand) + 0.1f * u::m),
        ahead);
    } else if (script == "bump" || script == "trailer") {
      // The garage neighbours block the run-up. Use the empty end of
      // the runway, with the plane behind the jeep.
      if (lot.base && lot.base->runway.valid) {
        const auto& strip = lot.base->runway;
        session.tractor ().place (
          moved (strip.start, along (strip.forward, 55.f * u::m)),
          left_of (strip.forward));
      }
      const direction_t across =
        level_dir (tractor.left (), unit_direction (Vec3 (1, 0, 0)));
      const auto target =
        script == "trailer" ? tractor.trailer_position () : tractor.position ();
      session.jeep ().place (moved (target, along (across, 18.0f * u::m)),
                             -across);
      const plan_position_t stand =
        plan (session.jeep ().point (displacement (Vec3 (1.75f, 0.0f, -0.1f))));
      session.walker ().spawn (
        terrain::at_elevation (stand, ground.elevation (stand) + 0.1f * u::m),
        -across);
    } else {
      return;
    }
    session.logic ().m_fp_eye = session.walker ().eye_position ();
    session.settle_camera (ground.surface ());
    std::cerr << "moppe: walk: " << script << " beside the tractor at "
              << position_value (tractor.position ())[0] << ", "
              << position_value (tractor.position ())[2] << std::endl;
  }

  std::pair<direction_t, direction_t>
  Parking::bike_frame (const ParkingLot& lot) {
    const direction_t heading = level_dir (lot.session.bike ().forward ());
    return { heading, left_of (heading) };
  }

  position_t near_spawn (const WorldGround& ground,
                         const position_t& spawn,
                         const position_t& at) {
    const plan_position_t on =
      terrain::nearest_image (plan (at), plan (spawn), ground.period ());
    return terrain::at_elevation (on, ground.elevation (on));
  }

  bool Parking::clear_of_machines (const ParkingLot& lot,
                                   const position_t& at,
                                   meters_t room) {
    for (const position_t& other :
         { lot.session.jeep ().position (),
           lot.session.fire_truck ().position (),
           lot.session.pickup ().position (),
           lot.session.harvester ().position (),
           lot.session.rally_car ().position (),
           lot.session.police_car ().position (),
           lot.session.garbage_truck ().position (),
           lot.session.school_bus ().position (),
           lot.session.crane_truck ().position (),
           lot.session.timber_truck ().position (),
           lot.session.plane ().position (),
           lot.session.monster_truck ().position (),
           lot.session.ice_cream_truck ().position (),
           lot.session.long_john ().position (),
           lot.session.mountain_bike ().position () }) {
      const plan_displacement_t apart =
        terrain::torus_offset (plan (at), plan (other), lot.ground.period ());
      if (dot (apart, apart) < (room + 3.0f * u::m) * (room + 3.0f * u::m))
        return false;
    }
    return true;
  }

  meters_t from_spawn (const position_t& spawn, const position_t& at) {
    return length (plan (at) - plan (spawn));
  }

  void Parking::report_parked (const ParkingLot& lot,
                               const char* name,
                               const position_t& at,
                               const char* where) {
    std::cerr << "moppe: " << name << " parked "
              << std::lround (meters_value (from_spawn (lot.spawn, at)))
              << " m from the spawn, " << where << ", at "
              << std::lround (position_value (at)[0]) << ", "
              << std::lround (terrain::surface_elevation_value (
                   lot.ground.elevation (plan (at))))
              << ", " << std::lround (position_value (at)[2]) << std::endl;
  }

  void Parking::park_jeep (const ParkingLot& lot) const {
    lot.session.jeep ().set_trunks (&lot.trunks);
    const std::array taken { lot.session.tractor ().position (),
                             lot.session.long_john ().position () };
    if (const auto turn = find_roadside_pullout (lot,
                                                 180.f * u::m,
                                                 3600.f * u::m,
                                                 950.f * u::m,
                                                 3.f * u::m,
                                                 true,
                                                 taken)) {
      lot.session.jeep ().place (turn->first, turn->second);
      report_parked (lot, "jeep", turn->first, "ready for the road loop");
      return;
    }
    if (const auto bay = garage_bay_for (lot, Machine::jeep)) {
      lot.session.jeep ().place (bay->first, bay->second);
      report_parked (lot, "jeep", bay->first, "in the trailhead garage");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const position_t at =
      open_ground_clear_of_base (lot,
                                 moved (moved (lot.session.bike ().position (),
                                               along (side, -14.0f * u::m)),
                                        along (heading, -8.0f * u::m)),
                                 2.6f * u::m,
                                 0.7f * u::m);
    lot.session.jeep ().place (at, toward (heading, side, 0.35f));
    report_parked (lot, "jeep", at, "at the trailhead");
  }

  void Parking::park_tractor (const ParkingLot& lot) const {
    lot.session.tractor ().set_trunks (&lot.trunks);
    // Give the trailer room behind the cab. The cargo bike gets first
    // choice of the doorstep, so the two can share a working farm.
    const std::array taken { lot.session.long_john ().position () };
    if (const auto yard = find_hamlet_spot (lot, 6.f * u::m, taken, true)) {
      lot.session.tractor ().place (yard->first, yard->second);
      report_parked (lot, "tractor", yard->first, "in a farmyard");
      return;
    }
    if (const auto bay = garage_bay_for (lot, Machine::tractor)) {
      lot.session.tractor ().place (bay->first, bay->second);
      report_parked (
        lot, "tractor", bay->first, "in the trailhead garage with its trailer");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const direction_t facing = toward (-side, heading, -0.6f);
    const position_t clearing =
      open_ground_clear_of_base (lot,
                                 moved (moved (lot.session.bike ().position (),
                                               along (side, -17.0f * u::m)),
                                        along (heading, 15.0f * u::m)),
                                 3.4f * u::m,
                                 0.8f * u::m,
                                 40.0f * u::m);
    const position_t at = moved (clearing, along (facing, 1.7f * u::m));
    lot.session.tractor ().place (at, facing);
    report_parked (lot, "tractor", at, "at the trailhead with its trailer");
  }

  void Parking::park_fire_truck (const ParkingLot& lot) const {
    lot.session.fire_truck ().set_trunks (&lot.trunks);
    if (lot.base && lot.base->garage.valid) {
      lot.session.fire_truck ().place (lot.base->garage.bay_spot,
                                       lot.base->garage.forward);
      report_parked (
        lot, "fire truck", lot.base->garage.bay_spot, "inside the fire garage");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const direction_t facing = toward (heading, side, -0.35f);
    const position_t seed = moved (
      moved (lot.session.bike ().position (), along (side, 16.0f * u::m)),
      along (heading, 14.0f * u::m));
    const position_t at = open_ground_near (
      lot.ground, seed, 3.8f * u::m, 0.8f * u::m, 65.0f * u::m);
    lot.session.fire_truck ().place (at, facing);
    report_parked (lot, "fire truck", at, "ready at the trailhead");
  }

  void Parking::park_pickup (const ParkingLot& lot) const {
    lot.session.pickup ().set_trunks (&lot.trunks);
    if (const auto bay = garage_bay_for (lot, Machine::pickup)) {
      lot.session.pickup ().place (bay->first, bay->second);
      report_parked (lot, "pickup", bay->first, "in the trailhead garage");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const direction_t facing = toward (heading, -side, 0.25f);
    const position_t seed = moved (
      moved (lot.session.bike ().position (), along (side, -11.0f * u::m)),
      along (heading, -12.0f * u::m));
    const position_t at = open_ground_clear_of_base (
      lot, seed, 3.2f * u::m, 0.8f * u::m, 55.0f * u::m);
    lot.session.pickup ().place (at, facing);
    report_parked (lot, "pickup", at, "parked at the trailhead");
  }

  void Parking::park_harvester (const ParkingLot& lot) const {
    lot.session.harvester ().set_trunks (&lot.trunks);
    if (lot.base && lot.base->has_logging_spot) {
      lot.session.harvester ().place (lot.base->logging_spot,
                                      lot.base->logging_forward);
      report_parked (lot,
                     "forest machine",
                     lot.base->logging_spot,
                     "at the forest logging landing");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const direction_t facing = toward (heading, side, -0.25f);
    const position_t seed = moved (
      moved (lot.session.bike ().position (), along (side, 18.0f * u::m)),
      along (heading, -18.0f * u::m));
    const position_t at = open_ground_clear_of_base (
      lot, seed, 4.2f * u::m, 0.9f * u::m, 70.0f * u::m);
    lot.session.harvester ().place (at, facing);
    report_parked (lot, "forest machine", at, "ready at the forest edge");
  }

  void Parking::park_rally_car (const ParkingLot& lot) const {
    lot.session.rally_car ().set_trunks (&lot.trunks);
    for (const auto& run : lot.ground.generated.trails ().downhills) {
      if (!run.rally)
        continue;
      const auto at = lot.ground.on_ground (run.points[run.start]);
      lot.session.rally_car ().place (
        at, unit_direction (lift (plan_value (run.heading ()))));
      report_parked (lot, "rally car", at, "on the rally grid");
      return;
    }
    if (const auto bay = garage_bay_for (lot, Machine::rally_car)) {
      lot.session.rally_car ().place (bay->first, bay->second);
      report_parked (lot, "rally car", bay->first, "in the trailhead garage");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const direction_t facing = toward (heading, -side, 0.35f);
    const position_t seed = moved (
      moved (lot.session.bike ().position (), along (side, 10.0f * u::m)),
      along (heading, 4.0f * u::m));
    const position_t at = open_ground_clear_of_base (
      lot, seed, 3.0f * u::m, 0.7f * u::m, 55.0f * u::m);
    lot.session.rally_car ().place (at, facing);
    report_parked (lot, "rally car", at, "staged at the trailhead");
  }

  void Parking::park_crane_truck (const ParkingLot& lot) const {
    lot.session.crane_truck ().set_trunks (&lot.trunks);
    if (lot.base && lot.base->has_timber_spot) {
      lot.session.crane_truck ().place (lot.base->timber_spot,
                                        lot.base->timber_forward);
      report_parked (lot,
                     "crane truck",
                     lot.base->timber_spot,
                     "at the forest logging landing");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const direction_t facing = toward (heading, -side, -0.35f);
    const position_t seed = moved (
      moved (lot.session.bike ().position (), along (side, 32.0f * u::m)),
      along (heading, -22.0f * u::m));
    const position_t at = open_ground_clear_of_base (
      lot, seed, 4.2f * u::m, 0.9f * u::m, 85.0f * u::m);
    lot.session.crane_truck ().place (at, facing);
    report_parked (lot, "crane truck", at, "at the forest edge");
  }

  void Parking::park_plane (const ParkingLot& lot) const {
    lot.session.plane ().set_trunks (&lot.trunks);
    if (lot.base && lot.base->runway.valid) {
      lot.session.plane ().place (lot.base->runway.plane_spot,
                                  lot.base->runway.forward);
      report_parked (lot,
                     "plane",
                     lot.base->runway.plane_spot,
                     "on the bush airfield runway");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const direction_t facing = toward (heading, side, 0.2f);
    const position_t seed = moved (
      moved (lot.session.bike ().position (), along (side, 28.0f * u::m)),
      along (heading, 18.0f * u::m));
    const position_t at = open_ground_clear_of_base (
      lot, seed, 5.5f * u::m, 1.0f * u::m, 95.0f * u::m);
    lot.session.plane ().place (at, facing);
    report_parked (lot, "plane", at, "at the airfield");
  }

  void Parking::park_spaceship (const ParkingLot& lot) const {
    auto& shuttle = lot.session.fleet ().spaceship;
    shuttle.set_trunks (&lot.trunks);
    if (lot.base && lot.base->launch_site.valid) {
      const position_t at = lot.base->launch_site.pad_spot;
      shuttle.place (at, lot.base->launch_site.forward);
      report_parked (lot, "survey shuttle", at, "at the remote launch site");
    }
  }

  void Parking::park_nasa_shuttle (const ParkingLot& lot) const {
    auto& orbiter = lot.session.nasa_shuttle ();
    orbiter.set_trunks (&lot.trunks);
    if (lot.base && lot.base->nasa_site.valid) {
      const position_t at = lot.base->nasa_site.pad_spot;
      orbiter.place (at, lot.base->nasa_site.forward);
      report_parked (lot, "NASA Space Shuttle", at, "at NASA LC-39A");
    }
  }

  void Parking::park_land_and_air (const ParkingLot& lot) {
    park_long_john (lot);
    park_tractor (lot);
    park_jeep (lot);
    park_caddy (lot);
    park_rally_car (lot);
    park_pickup (lot);
    park_fire_truck (lot);
    park_mountain_bike (lot);
    park_helicopter (lot);
    park_plane (lot);
    park_snowmobile (lot);
    park_crane_truck (lot);
    lot.session.harvester ().set_enabled (false);
    lot.session.timber_truck ().set_enabled (false);
    lot.session.garbage_truck ().set_enabled (false);
    lot.session.monster_truck ().set_enabled (false);

    // The service vehicles share a row outside the trailhead when
    // there are too few village stops or safe pull-outs along the roads.
    std::vector<position_t> taken;
    for_each_machine (lot.session.fleet (), [&] (Machine m, const auto& body) {
      if (m != Machine::police_car && m != Machine::garbage_truck &&
          m != Machine::ice_cream_truck && m != Machine::school_bus)
        taken.push_back (body.position ());
    });
    std::vector<std::pair<mov::Car*, Machine>> overflow;
    const auto park_service = [&] (mov::Car& car,
                                   Machine machine,
                                   meters_t target) {
      car.set_trunks (&lot.trunks);
      const meters_t room = bay_radius (machine);
      const bool patrol = machine == Machine::police_car;
      const auto road = [&] {
        return find_roadside_pullout (lot,
                                      180.0f * u::m,
                                      3600.0f * u::m,
                                      target,
                                      room,
                                      patrol ||
                                        machine == Machine::ice_cream_truck,
                                      taken);
      };
      const auto village = [&] { return find_hamlet_spot (lot, room, taken); };
      auto spot = patrol ? road () : village ();
      if (machine == Machine::school_bus)
        if (const auto* b = school_at (lot.places)) {
          auto at = lot.ground.on_ground (
            plan (moved (b->at, along (b->forward, 12.f * u::m))));
          spot = std::pair { at, spatial::left_of (b->forward) };
        }
      if (!spot)
        spot = patrol ? village () : road ();
      if (!spot) {
        overflow.emplace_back (&car, machine);
        return;
      }
      car.place (spot->first, spot->second);
      taken.push_back (spot->first);
      report_parked (
        lot, machine_kind (machine).name, spot->first, "on the rounds");
    };
    park_service (
      lot.session.ice_cream_truck (), Machine::ice_cream_truck, 780.0f * u::m);

    park_service (
      lot.session.police_car (), Machine::police_car, 480.0f * u::m);
    park_service (lot.session.school_bus (), Machine::school_bus, 920.f * u::m);
    if (!overflow.empty ()) {
      const auto [heading, side] = bike_frame (lot);
      const position_t yard = moved (lot.spawn, along (side, -42.0f * u::m));
      const displacement_t spacing = along (side, 5.5f * u::m);
      const auto vacant = [&] (position_t p) {
        return clear_of_avoid (lot.ground, p, taken, 10.0f * u::m);
      };
      const auto row = free_space (
        lot, yard, heading, 4.8f * u::m, 0, false, [&] (position_t p) {
          for (int i = 0; i < static_cast<int> (overflow.size ()); ++i) {
            const position_t bay = moved (p, spacing * i);
            if (!vacant (bay) || !parking_ground (lot, bay, 4.8f * u::m))
              return false;
          }
          return true;
        });
      position_t bay = row.value_or (yard);
      for (auto [car, machine] : overflow) {
        const meters_t room = bay_radius (machine);
        const auto spot =
          row ? std::optional { lot.ground.trail_point (plan (bay)) }
              : free_space (lot, bay, heading, room, 0, false, vacant);
        const position_t at =
          spot ? *spot
               : open_ground_clear_of_base (lot, bay, room, 1.0f * u::m);
        car->place (at, heading);
        taken.push_back (at);
        report_parked (
          lot, machine_kind (machine).name, at, "in the trailhead service row");
        bay = moved (bay, spacing);
      }
    }
  }

  plan_position_t trailhead_bike_spot (const WorldGround& ground,
                                       const TrailheadBasePlan& base,
                                       plan_position_t anchor,
                                       plan_displacement_t beside) {
    const auto drawn = ground.structure_ground ();
    const auto dry = [&] (plan_position_t p) {
      return dry_bike_space (ground, drawn, p, beside);
    };
    if (dry (anchor) && ground.open (anchor, 2.6f * u::m, 1.4f * u::m))
      return anchor;
    return ground.open_near (
      anchor, 2.6f * u::m, 1.4f * u::m, 66.f * u::m, [&] (plan_position_t p) {
        return !ground.on_road (p, 1.6f * u::m, true) &&
               clear_of_trailhead_base (
                 base, at_height (p, meters_t {}), 2.6f * u::m) &&
               dry (p);
      });
  }

  meters_t Parking::bay_radius (Machine m) {
    switch (m) {
    case Machine::tractor:
      return 5.5f * u::m; // Include the trailer.
    case Machine::helicopter:
      return mov::Helicopter::rotor_radius + 1.0f * u::m;
    case Machine::bike:
      return 3.0f * u::m; // Room to stand beside it.
    case Machine::boat:
      return 2.6f * u::m;
    case Machine::jet_ski:
      return 1.6f * u::m;
    default:
      return machine_kind (m).shadow_radius;
    }
  }

  meters_t Parking::clearance (Machine m, scale_factor_t size) {
    return bay_radius (m) * size.numerical_value_in (one);
  }

  namespace {
    bool blocked (const ParkingLot& lot, position_t at, meters_t room) {
      for (const auto& trunk : lot.trunks.gather (at, room + 2.f * u::m)) {
        const meters_t along_axis = quantity_cast<isq::length> (
          dot (displacement_t (at - trunk.root), trunk.axis));
        const auto near =
          trunk.point (std::clamp (along_axis, meters_t {}, trunk.height));
        if ((at - near).magnitude () < room + trunk.radius)
          return true;
      }
      for (const auto& box : lot.trunks.gather_boxes (at, room + 32.f * u::m)) {
        if (box.walkable_floor)
          continue;
        const displacement_t delta = at - box.center;
        const auto gap = [&] (direction_t axis, int i) {
          const meters_t projection =
            quantity_cast<isq::length> (dot (delta, axis));
          return std::max (meters_t {},
                           abs (projection) -
                             extent_value (box.half_extents)[i] * u::m);
        };
        const auto x = gap (box.x_axis, 0), y = gap (box.y_axis, 1),
                   z = gap (box.z_axis, 2);
        if (x * x + y * y + z * z < room * room)
          return true;
      }
      return false;
    }

    // Trailer and tractor each have their own scaled physics frame.
    bool
    touches (const MachineBody& body, scale_factor_t size, const auto& test) {
      const auto& kind = machine_kind (body.machine);
      const auto scale = size.numerical_value_in (one);
      const auto hits = [&] (const MachineBody& frame,
                             std::span<const Bumper> bumpers) {
        for (const auto& b : bumpers) {
          if (test (frame.point (b.centre * scale), b.radius * scale))
            return true;
        }
        return false;
      };
      return hits (body, kind.bumpers) ||
             (body.towing && hits ({ .position = body.towed_position,
                                     .forward = body.towed_forward,
                                     .up = body.towed_up },
                                   kind.towed_bumpers));
    }
  }

  std::optional<position_t>
  Parking::landing (const ParkingLot& lot,
                    Machine m,
                    position_t origin,
                    direction_t heading,
                    std::span<const Neighbour> neighbours,
                    int rank) {
    const auto& session = lot.session;
    const auto& avatar = session.logic ().m_customization.avatar;
    const auto room = clearance (m, avatar.vehicle_scale (m));
    // A bike needs space beside it for the rider, but its wheels only
    // need a short patch of level ground, even on a giant's bike.
    const auto footprint = m == Machine::bike ? .4f * room : room;
    const auto clear = [&] (position_t at) {
      const auto overlaps = [&] (position_t other, meters_t radius) {
        return length (terrain::torus_offset (
                 plan (at), plan (other), lot.ground.period ())) <
               room + radius;
      };
      for (const auto& n : neighbours)
        if (overlaps (n.at, clearance (n.machine, n.scale)))
          return false;
      for (int i = 0; i < machine_count; ++i) {
        const auto other = static_cast<Machine> (i);
        if (other != m &&
            !session.logic ().m_equip.water_cargo.carries (other) &&
            !(other == Machine::jeep && session.jeep_in_pickup ()) &&
            overlaps (session.machine_body (other).position,
                      clearance (other, avatar.vehicle_scale (other))))
          return false;
      }
      if (session.logic ().m_doing == Doing::on_foot () &&
          overlaps (session.walker ().position (),
                    mov::Character::radius *
                      avatar.scale ().numerical_value_in (one)))
        return false;
      return !blocked (lot, at, footprint);
    };
    const bool afloat = machine_kind (m).medium == Medium::water;
    if (!rank && clear (origin) &&
        (afloat || avatar.vehicle_scale (m) <= 1.f * scale_factor[one] ||
         parking_ground (lot, origin, footprint)))
      return origin;
    const auto bay = free_space (
      lot, origin, heading, footprint, rank - 1, afloat, [&] (position_t at) {
        return clear (at) &&
               (m != Machine::bike ||
                dry_bike_space (
                  lot.ground,
                  lot.ground.structure_ground (),
                  plan (at),
                  plan (along (
                    left_of (heading),
                    x_of (*machine_kind (m).step_out) *
                      avatar.vehicle_scale (m).numerical_value_in (one)))));
      });
    // A crowded pond can leave no second berth. Draw a parked craft
    // up on shore, but never send a driver there on a water rescue.
    if (!bay && afloat && rank &&
        driven_machine (session.logic ().m_doing) != m)
      return free_space (lot, origin, heading, room, 0, false, clear);
    return bay;
  }

  std::uint32_t Parking::make_room (const ParkingLot& lot,
                                    std::span<const Neighbour> neighbours,
                                    int rank,
                                    bool placing) {
    std::uint32_t moved_bays = 0;
    const auto period = lot.ground.period ();
    const auto distance = [&] (position_t a, position_t b) {
      return length (terrain::torus_offset (plan (a), plan (b), period));
    };
    auto& session = lot.session;
    auto& logic = session.logic ();
    const auto& avatar = logic.m_customization.avatar;
    const auto driven = driven_machine (logic.m_doing);
    if (placing)
      session.apply_avatar_scale ();
    std::array<MachineBody, machine_count> bodies;
    for (int i = 0; i < machine_count; ++i)
      bodies[i] = session.machine_body (static_cast<Machine> (i));
    for_each_machine (session.fleet (), [&] (Machine m, auto& body) {
      if (logic.m_equip.water_cargo.carries (m) ||
          (m == Machine::jeep && session.jeep_in_pickup ()) ||
          (logic.m_haul.active && logic.m_haul.machine == m) || logic.slung (m))
        return;
      const auto size = avatar.vehicle_scale (m);
      const auto room = clearance (m, size);
      const bool large = size > 1.f * scale_factor[one];
      auto& current = bodies[static_cast<int> (m)];
      // A large model can meet a wall before its chassis does. Slide
      // the whole rig, preserving wheel joints, speed and heading.
      if (!placing) {
        touches (current, size, [&] (position_t at, meters_t radius) {
          const auto hit = lot.trunks.collide (at, at, radius);
          if (!hit.hit ||
              length (plan (hit.push)) < (large ? .01f * u::m : .4f * radius))
            return false;
          body.shift (plan (hit.push));
          current = session.machine_body (m);
          return true;
        });
      }
      // Two drivers keep steering. Only the junior rig yields if their
      // centres coincide, even before the first shared physics tick.
      if (driven == m) {
        const auto core = [] (Machine machine, scale_factor_t scale) {
          meters_t radius {};
          for (const auto& b : machine_kind (machine).bumpers)
            radius = std::max (radius, b.radius);
          return radius * scale.numerical_value_in (one);
        };
        for (const auto& n : neighbours) {
          if (!n.priority_driver)
            continue;
          const auto limit = core (m, size) + core (n.machine, n.scale);
          const auto away = terrain::torus_offset (
            plan (n.at), plan (current.position), period);
          const auto gap = length (away);
          if (gap >= limit ||
              abs (y_of (current.position) - y_of (n.at)) >= limit)
            continue;
          const auto out = gap > .01f * u::m
                             ? heading_along (away)
                             : left_of (level_dir (body.forward ()));
          body.shift (plan (along (out, limit - gap)));
          current = session.machine_body (m);
        }
      }
      const position_t origin = current.position;
      const auto conflict = [&] {
        if (placing && large &&
            (blocked (lot, origin, room) ||
             (logic.m_doing == Doing::on_foot () &&
              distance (origin, session.walker ().position ()) < room)))
          return true;
        if (placing && !large &&
            touches (current, size, [&] (position_t p, meters_t r) {
              return blocked (lot, p, .85f * r);
            }))
          return true;
        if (driven == m)
          return false;
        for (const auto& n : neighbours)
          if (n.senior &&
              distance (origin, n.at) < room + clearance (n.machine, n.scale))
            return true;
        for (const auto& b : bodies) {
          if (b.machine == m || logic.m_equip.water_cargo.carries (b.machine) ||
              (b.machine == Machine::jeep && session.jeep_in_pickup ()))
            continue;
          const auto other = avatar.vehicle_scale (b.machine);
          const auto limit = room + clearance (b.machine, other);
          if (distance (origin, b.position) >= limit ||
              abs (y_of (origin) - y_of (b.position)) >= limit)
            continue;
          const bool enlarged = large || other > 1.f * scale_factor[one];
          if (placing && enlarged)
            return true;
          // Leave ordinary glancing contacts to the shared physics world.
          if (touches (current, size, [&] (position_t p, meters_t r) {
                return touches (b, other, [&] (position_t q, meters_t s) {
                  return (p - terrain::nearest_image (q, p, period))
                           .magnitude () <
                         (r + s) * (enlarged || placing ? 1.f : .8f);
                });
              }))
            return true;
        }
        return false;
      };
      if (!conflict ())
        return;
      const auto heading = level_dir (body.forward ());
      const auto spot =
        landing (lot, m, origin, heading, neighbours, std::max (1, rank));
      if (!spot) {
        std::cerr << "moppe: no free space near " << machine_kind (m).name
                  << '\n';
        return;
      }
      if constexpr (std::same_as<std::remove_cvref_t<decltype (body)>,
                                 mov::Vehicle>) {
        const auto& rig = m == Machine::mountain_bike ? mov::mountain_bike_rig
                          : m == Machine::long_john   ? mov::long_john_rig
                                                      : mov::trail90_rig;
        body.set_heading (direction_value (heading));
        body.reset (position_value (
          on_wheels (lot.ground,
                     plan (*spot),
                     rig.ride_height () * size.numerical_value_in (one))));
      } else if constexpr (requires { body.place (*spot, heading); }) {
        body.place (*spot, heading);
      } else {
        body.place (*spot, heading, y_of (*spot));
      }
      current = session.machine_body (m);
      logic.m_trouble[static_cast<int> (m)] = { .anchor = body.position () };
      moved_bays |= 1u << static_cast<unsigned> (m);
      report_parked (
        lot, machine_kind (m).name, body.position (), "in a free bay");
    });
    return moved_bays;
  }

  void Parking::park_caddy (const ParkingLot& lot) const {
    // Off the helicopter's line.
    lot.session.logic ().m_sling = {};
    lot.session.caddy ().set_trunks (&lot.trunks);
    const terrain::SurfaceElevation water =
      terrain::surface_elevation_point (lot.ground.world.water_level);
    if (m_mooring) {
      // Level ground near the shore first; failing that, out to a few
      // hundred metres along the coast, on ground a little less level.
      const position_t shore = *m_mooring;
      for (const auto [reach, relief] :
           { std::pair (90.0f * u::m, 0.45f * u::m),
             std::pair (320.0f * u::m, 0.8f * u::m) })
        for (meters_t r = 12.0f * u::m; r <= reach; r += 2.0f * u::m) {
          const int around =
            static_cast<int> (6.2831853f * meters_value (r) / 2.0f);
          for (int k = 0; k < around; ++k) {
            const float a = 6.2831853f * k / around;
            const position_t at = moved (
              shore,
              along (unit_direction (Vec3 (std::cos (a), 0.0f, std::sin (a))),
                     r));
            if (lot.ground.elevation (plan (at)) < water + 1.0f * u::m ||
                !lot.ground.open (plan (at), 3.2f * u::m, relief) ||
                !clear_of_machines (lot, at, 3.2f * u::m))
              continue;
            const direction_t to_sea = heading_along (plan (shore) - plan (at));
            lot.session.caddy ().place (at, to_sea);
            report_parked (lot, "Caddy", at, "up from the boat's shore");
            return;
          }
        }
    }
    if (const auto bay = garage_bay_for (lot, Machine::caddy)) {
      lot.session.caddy ().place (bay->first, bay->second);
      report_parked (lot, "Caddy", bay->first, "in the trailhead garage");
      return;
    }
    const auto [heading, side] = bike_frame (lot);
    const position_t at =
      open_ground_near (lot.ground,
                        moved (moved (lot.session.bike ().position (),
                                      along (side, 11.0f * u::m)),
                               along (heading, -11.0f * u::m)),
                        3.2f * u::m,
                        0.6f * u::m);
    lot.session.caddy ().place (at, toward (heading, side, -0.12f));
    report_parked (lot, "Caddy", at, "at the trailhead (no shore found)");
  }

  void Parking::park_mountain_bike (const ParkingLot& lot) const {
    const auto [heading, side] = bike_frame (lot);
    const auto& points = lot.ground.generated.trails ().alignment.points;
    const terrain::SurfaceElevation start =
      lot.ground.elevation (plan (lot.spawn));
    const auto point = [&] (std::size_t p) {
      return near_spawn (
        lot.ground, lot.spawn, at_height (points[p], 0.0f * u::m));
    };
    std::optional<std::pair<position_t, direction_t>> top;
    terrain::SurfaceElevation best = start + 15.0f * u::m;
    for (std::size_t p = 0; p + 1 < points.size (); ++p) {
      const position_t at = point (p);
      const meters_t r = from_spawn (lot.spawn, at);
      if (r < 120.0f * u::m || r > 1000.0f * u::m)
        continue;
      // Higher is better, but not at the price of a long walk.
      const terrain::SurfaceElevation score =
        terrain::surface_elevation_point (y_of (at)) - 0.03f * r;
      if (score <= best)
        continue;
      const position_t next = point (p + 1);
      const plan_displacement_t run = plan (next) - plan (at);
      if (length2 (plan_value (run)) < 1e-4f)
        continue;
      const direction_t way = heading_along (run);
      const direction_t across = left_of (way);
      // Down the way the trail falls from here.
      const direction_t down = y_of (next) < y_of (at) ? way : -way;
      for (const meters_t offset :
           { 3.0f * u::m, -3.0f * u::m, 4.5f * u::m, -4.5f * u::m }) {
        const position_t stand = moved (at, along (across, offset));
        if (!lot.ground.open (plan (stand), 1.0f * u::m, 0.5f * u::m))
          continue;
        best = score;
        top = { stand, toward (down, across, 0.3f) };
        break;
      }
    }
    // Without a climb on the trail, a lookout: the highest open ground
    // within a walk, facing back down toward the trailhead.
    const char* where = "at the top of the trail's climb";
    if (!top) {
      terrain::SurfaceElevation highest = start + 8.0f * u::m;
      for (meters_t r = 150.0f * u::m; r <= 700.0f * u::m; r += 25.0f * u::m)
        for (int k = 0; k < 32; ++k) {
          const float a = 6.2831853f * k / 32.0f;
          const plan_position_t on = plan (moved (
            lot.spawn,
            along (unit_direction (Vec3 (std::cos (a), 0.0f, std::sin (a))),
                   r)));
          const terrain::SurfaceElevation h = lot.ground.elevation (on);
          if (h - 0.03f * r <= highest ||
              !lot.ground.open (on, 1.0f * u::m, 0.5f * u::m))
            continue;
          highest = h - 0.03f * r;
          top = { terrain::at_elevation (on, h),
                  heading_along (plan (lot.spawn) - on) };
          where = "at a lookout above the trailhead";
        }
    }
    mov::Vehicle& mtb = lot.session.mountain_bike ();
    mtb.set_trunks (&lot.trunks);
    const meters_t ride = mov::mountain_bike_rig.ride_height ();
    if (top) {
      const position_t at = open_ground_near (
        lot.ground, top->first, 1.0f * u::m, 0.5f * u::m, 8.0f * u::m);
      report_parked (lot, "mountainbike", at, where);
      const position_t frame = on_wheels (lot.ground, plan (at), ride);
      mtb.set_heading (direction_value (top->second));
      mtb.reset (position_value (frame));
      return;
    }
    const position_t at =
      open_ground_near (lot.ground,
                        moved (moved (lot.session.bike ().position (),
                                      along (side, -5.5f * u::m)),
                               along (heading, -3.5f * u::m)),
                        1.0f * u::m,
                        0.4f * u::m,
                        12.0f * u::m);
    const position_t frame = on_wheels (lot.ground, plan (at), ride);
    mtb.set_heading (direction_value (toward (heading, side, 0.2f)));
    report_parked (
      lot, "mountainbike", frame, "beside the bike (the trail does not climb)");
    mtb.reset (position_value (frame));
  }

  void Parking::park_long_john (const ParkingLot& lot) const {
    const auto [heading, side] = bike_frame (lot);
    mov::Vehicle& lj = lot.session.long_john ();
    lj.set_trunks (&lot.trunks);
    std::optional<position_t> hamlet;
    const char* where = "in the nearest hamlet";
    // Best of all outside the door of a farmhouse still lived in.
    for (const Farm& farm : lot.places.farms) {
      if (!farm.kept || farm.ruined)
        continue;
      for (const Building& building : farm.buildings) {
        if (building.kind != Building::Kind::house)
          continue;
        const position_t door = near_spawn (
          lot.ground,
          lot.spawn,
          moppe::position (position_value (building.at) +
                           direction_value (building.forward) * 6.0f));
        const meters_t r = from_spawn (lot.spawn, door);
        if (r > 3000.0f * u::m ||
            (hamlet && r >= from_spawn (lot.spawn, *hamlet)))
          continue;
        hamlet = door;
        where = "outside a farmhouse";
      }
    }
    for (const terrain::RoadPlace& place :
         lot.ground.generated.roads ().places) {
      if (hamlet && std::string_view (where) == "outside a farmhouse")
        break;
      using Kind = terrain::RoadPlace::Kind;
      if (place.kind != Kind::LakeOutlet && place.kind != Kind::Landing)
        continue;
      const position_t at =
        near_spawn (lot.ground, lot.spawn, at_height (place.at, 0.0f * u::m));
      const meters_t r = from_spawn (lot.spawn, at);
      if (r > 3000.0f * u::m ||
          (hamlet && r >= from_spawn (lot.spawn, *hamlet)))
        continue;
      hamlet = at;
    }
    const meters_t ride = mov::long_john_rig.ride_height ();
    if (hamlet) {
      const position_t at = open_ground_near (
        lot.ground, *hamlet, 1.8f * u::m, 0.4f * u::m, 60.0f * u::m);
      if (lot.ground.open (plan (at), 1.8f * u::m, 0.4f * u::m)) {
        report_parked (lot, "Long John", at, where);
        const plan_displacement_t home = plan (lot.spawn) - plan (at);
        lj.set_heading (direction_value (length2 (plan_value (home)) > 1e-4f
                                           ? heading_along (home)
                                           : heading));
        lj.reset (position_value (on_wheels (lot.ground, plan (at), ride)));
        return;
      }
    }
    const position_t at =
      open_ground_near (lot.ground,
                        moved (moved (lot.session.bike ().position (),
                                      along (heading, -24.0f * u::m)),
                               along (side, 4.0f * u::m)),
                        1.8f * u::m,
                        0.3f * u::m,
                        20.0f * u::m);
    const position_t frame = on_wheels (lot.ground, plan (at), ride);
    lj.set_heading (direction_value (toward (heading, side, -0.15f)));
    report_parked (lot, "Long John", frame, "down the trail (no hamlet near)");
    lj.reset (position_value (frame));
  }

  void Parking::park_helicopter (const ParkingLot& lot) const {
    const position_t centre = lot.spawn;
    if (lot.base && lot.base->helipad.valid) {
      const position_t on_pad = position (
        position_value (lot.base->helipad.at) +
        Vec3 (0.0f, meters_value (lot.base->helipad.deck_height), 0.0f));
      lot.session.helicopter ().set_trunks (&lot.trunks);
      lot.session.helicopter ().place (on_pad, lot.base->helipad.forward);
      report_parked (lot, "helicopter", on_pad, "on the helipad");
      return;
    }
    const terrain::SurfaceElevation water =
      terrain::surface_elevation_point (lot.ground.world.water_level);
    const meters_t reach = mov::Helicopter::rotor_radius + 2.5f * u::m;
    std::optional<position_t> best;
    meters_t best_score = 1e30f * u::m;
    for (meters_t r = 220.0f * u::m; r <= 600.0f * u::m; r += 6.0f * u::m) {
      const float metres = meters_value (r);
      const int around = static_cast<int> (6.2831853f * metres / 6.0f);
      for (int k = 0; k < around; ++k) {
        const float a = 6.2831853f * (k + 0.5f * (int (metres) % 2)) / around;
        const plan_position_t on = plan (moved (
          centre,
          along (unit_direction (Vec3 (std::cos (a), 0.0f, std::sin (a))), r)));
        const terrain::SurfaceElevation h = lot.ground.elevation (on);
        if (h < water + 1.0f * u::m)
          continue;
        // Level under the skids and the tail, and not much less so
        // under the rotor's reach.
        terrain::SurfaceElevation low = h, high = h;
        terrain::ElevationChange wide = 0.0f * u::m;
        for (int i = 0; i < 12; ++i) {
          const float b = 6.2831853f * i / 12.0f;
          const plan_direction_t out =
            plan_unit_direction (Vec2 (std::cos (b), std::sin (b)));
          const terrain::SurfaceElevation inner =
            lot.ground.elevation (on + along (out, 3.0f * u::m));
          const terrain::SurfaceElevation outer =
            lot.ground.elevation (on + along (out, 6.5f * u::m));
          low = std::min (low, inner);
          high = std::max (high, inner);
          wide = std::max (wide, abs (outer - h));
        }
        if (high - low > 0.6f * u::m || wide > 1.6f * u::m)
          continue;
        // How far it stands over the ground some way round.
        terrain::ElevationChange around_it = 0.0f * u::m;
        for (int i = 0; i < 8; ++i) {
          const float b = 6.2831853f * (i + 0.5f) / 8.0f;
          around_it += lot.ground
                         .elevation (on + along (plan_unit_direction (Vec2 (
                                                   std::cos (b), std::sin (b))),
                                                 30.0f * u::m))
                         .delta_from_zero ();
        }
        const terrain::ElevationChange rise =
          h.delta_from_zero () - around_it / 8.0f;
        const meters_t score ((r - 220.0f * u::m) * 0.004f +
                              (high - low) * 4.0f + wide -
                              std::clamp<terrain::ElevationChange> (
                                rise, -2.0f * u::m, 6.0f * u::m) *
                                0.25f);
        if (score >= best_score)
          continue;
        const position_t at = terrain::at_elevation (on, h);
        bool clear = true;
        for (const mov::Trunk& trunk :
             lot.trunks.gather (at, reach + 1.0f * u::m)) {
          const plan_displacement_t apart = plan (trunk.root) - on;
          const meters_t room = reach + trunk.radius;
          if (dot (apart, apart) < room * room) {
            clear = false;
            break;
          }
        }
        if (!clear)
          continue;
        best_score = score;
        best = at;
      }
      // Somewhere in the nearer half of the band wins over a far
      // better one further off.
      if (best && r > 380.0f * u::m)
        break;
    }
    direction_t heading = level_dir (lot.ground.trail_heading ());
    position_t at = moved (centre, along (left_of (heading), -14.0f * u::m));
    if (best) {
      at = *best;
      // Side on to the spawn, so it shows its whole length from there.
      heading = left_of (heading_along (plan (at) - plan (centre)));
    }
    lot.session.helicopter ().set_trunks (&lot.trunks);
    lot.session.helicopter ().place (at, heading);
    std::cerr << "moppe: helicopter parked "
              << meters_value (from_spawn (centre, at)) << " m from the spawn"
              << (best ? "" : " (no clear site found)") << std::endl;
  }
}
