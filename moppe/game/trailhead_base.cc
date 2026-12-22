// Renderer-free trailhead homestead & world landmark planning, balanced
// cut-and-fill earthworks generation, clearing registration, floor elevation,
// and camera room queries.
#include <moppe/game/trailhead_base.hh>

#include <moppe/game/garage_slab.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/spatial/geometry.hh>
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

      using spatial::level_dir;

      plan_direction_t plan_dir (const direction_t& d) {
        const Vec3& v = direction_value (level_dir (d));
        return plan_unit_direction (Vec2 (v[0], v[2]));
      }

      using spatial::left_of;

      using spatial::moved;

      meters_t flat_dist (const position_t& a,
                          const position_t& b,
                          const plan_extent_t& period) {
        return length (terrain::torus_offset (plan (a), plan (b), period));
      }

      meters_t point_to_segment_dist (const position_t& p,
                                      const position_t& a,
                                      const position_t& b,
                                      const plan_extent_t& period) {
        const position_t near_p = terrain::nearest_image (p, a, period);
        const plan_displacement_t ab = plan (b) - plan (a);
        const plan_displacement_t ap = plan (near_p) - plan (a);
        const square_meters_t ab2 = dot (ab, ab);
        if (ab2 < 1e-6f * u::m * u::m)
          return flat_dist (p, a, period);
        const proportion_t t =
          std::clamp (proportion_t (dot (ap, ab) / ab2), p0, p1);
        const plan_displacement_t proj = ap - ab * t.numerical_value_in (one);
        return length (proj);
      }

      bool dry_at_point (const PlaceGround& g,
                         const terrain::ElevationField& water_sheet,
                         const position_t& p,
                         meters_t margin) {
        const plan_position_t pp = plan (p);
        const terrain::SurfaceElevation h = g.ground (pp);
        if (g.water (pp) - h > -margin)
          return false;
        // WaterSheets stores terrain height where dry, so water stands there
        // only when the sheet rises above ground.
        if (water_sheet && water_sheet (pp) > h + 0.01f * u::m)
          return false;
        return true;
      }

      bool dry_footprint (const PlaceGround& g,
                          const terrain::ElevationField& water_sheet,
                          const position_t& centre,
                          meters_t radius,
                          meters_t margin) {
        if (!dry_at_point (g, water_sheet, centre, margin))
          return false;
        for (int ring = 1; ring <= 2; ++ring) {
          const meters_t r = radius * (static_cast<float> (ring) * 0.5f);
          for (int i = 0; i < 8; ++i) {
            const radians_t a = tau * (static_cast<float> (i) / 8.0f);
            const direction_t dir =
              unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            if (!dry_at_point (g, water_sheet, moved (centre, dir, r), margin))
              return false;
          }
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
              g.ground (plan (moved (centre, dir, r)));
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

      bool clear_of_roads (const PlaceGround& ground,
                           const position_t& at,
                           meters_t radius) {
        if (!ground.roads)
          return true;
        const auto hit = [&] (const position_t& probe) {
          const auto road = ground.roads->nearest (plan (probe));
          return road.found && road.kind == terrain::Road::Kind::Road &&
                 abs (road.across) < road.half_width + road.shoulder +
                                       terrain::RoadSurface::blend +
                                       radius * 0.6f;
        };
        if (hit (at))
          return false;
        for (int i = 0; i < 8; ++i) {
          const radians_t a = tau * (static_cast<float> (i) / 8.0f);
          const direction_t dir =
            unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          if (hit (moved (at, dir, radius * 0.5f)))
            return false;
        }
        return true;
      }

      // Distance from the neighbour to the concrete, reserving room
      // for fill running downhill from a higher foundation. Testing
      // centre-to-centre alone lets a cottage bury the staircase.
      bool slab_clear_of (const position_t& at,
                          const direction_t& facing,
                          const position_t& neighbour,
                          const terrain::GradingPad& pad,
                          const plan_extent_t& period) {
        const auto d =
          terrain::torus_offset (plan (at), plan (neighbour), period);
        const auto f = direction_value (facing);
        const auto x = x_of (d) * f[2] - z_of (d) * f[0];
        const auto z = x_of (d) * f[0] + z_of (d) * f[2];
        const auto dx = abs (x - garage_slab::centre_x) - garage_slab::half_x;
        const auto dz = abs (z - garage_slab::centre_z) - garage_slab::half_z;
        const auto gap = hypot (std::max (m0, dx), std::max (m0, dz));
        const auto width = std::max (pad.half_x, pad.apron_half_x);
        const auto fill = y_of (neighbour) - y_of (at);
        if (fill <= .03f * u::m)
          return gap >= width + 2.5f * u::m;
        // On the high side, allow for any orientation of the approach
        // ramp and for its fill slope reaching past the flat terrace.
        const auto radius = hypot (width, pad.half_z + pad.apron_forward);
        const auto run =
          std::clamp (fill / pad.fill_slope.numerical_value_in (one),
                      pad.min_batter,
                      pad.max_batter);
        return gap >= radius + run + 2.f * u::m;
      }

      // The centre probes can miss a road grazing the far end of the
      // apron. Leave room for the graded shoulder to meet the terrain
      // before it reaches any of the five bays.
      bool clear_apron (const PlaceGround& ground,
                        const position_t& at,
                        const direction_t& facing) {
        if (!ground.roads)
          return true;
        const auto lip = moved (at, facing, garage_slab::lip);
        for (std::size_t i = 0; i <= VehicleGaragePlan::bay_count; ++i) {
          const auto f = static_cast<float> (i) / VehicleGaragePlan::bay_count;
          const auto x = garage_slab::left + 2 * garage_slab::half_x * f;
          const auto p = moved (lip, left_of (facing), x);
          const auto road = ground.roads->nearest (plan (p));
          if (road.found && road.kind == terrain::Road::Kind::Road &&
              abs (road.across) < road.half_width + road.shoulder + 5.0f * u::m)
            return false;
        }
        return true;
      }

      bool clear_of_places (const PlacesPlan* places,
                            const terrain::RouteGraph* routes,
                            const position_t& at,
                            meters_t margin,
                            const plan_extent_t& period) {
        if (places) {
          if (places->landing &&
              flat_dist (at, places->landing->jetty.root, period) <
                margin + 18.0f * u::m)
            return false;
          for (const Farm& farm : places->farms)
            for (const Building& b : farm.buildings)
              if (flat_dist (at, b.at, period) < margin + 16.0f * u::m)
                return false;
          for (const Sanctuary& s : places->sanctuaries)
            if (flat_dist (at, s.centre, period) <
                margin + s.wall_radius + 10.0f * u::m)
              return false;
        }
        if (routes) {
          for (const terrain::RoutePlace& rp : routes->places) {
            using K = terrain::PlaceKind;
            if (rp.kind != K::Village && rp.kind != K::Crossroads &&
                rp.kind != K::Harbor && rp.kind != K::Beach &&
                rp.kind != K::Waterfall && rp.kind != K::Campsite &&
                rp.kind != K::Meadow && rp.kind != K::Garden)
              continue;
            const meters_t clear_r =
              (rp.kind == K::Village || rp.kind == K::Crossroads
                 ? 38.0f * u::m
                 : 24.0f * u::m) +
              margin;
            if (flat_dist (at, at_height (rp.at, m0), period) < clear_r)
              return false;
          }
        }
        return true;
      }

      // Evaluates a 55 m straight approach corridor out of the fire garage.
      meters_t corridor_cost (const PlaceGround& g,
                              const terrain::ElevationField& water_sheet,
                              const position_t& origin,
                              const direction_t& dir) {
        meters_t cost = m0;
        terrain::SurfaceElevation prev = g.ground (plan (origin));
        const direction_t side = left_of (dir);
        for (int s = 1; s <= 11; ++s) {
          const meters_t dist = static_cast<float> (s) * 5.0f * u::m;
          const position_t p = moved (origin, dir, dist);
          if (!dry_footprint (g, water_sheet, p, 3.2f * u::m, 0.8f * u::m))
            return 1e6f * u::m;
          const terrain::SurfaceElevation h = g.ground (plan (p));
          const meters_t step_dy = abs (quantity_cast<isq::height> (h - prev));
          if (step_dy > 1.35f * u::m)
            cost += (step_dy - 1.35f * u::m) * 40.0f;
          cost += step_dy * 1.4f;
          const terrain::SurfaceElevation hl =
            g.ground (plan (moved (p, side, 3.0f * u::m)));
          const terrain::SurfaceElevation hr =
            g.ground (plan (moved (p, -side, 3.0f * u::m)));
          cost += abs (quantity_cast<isq::height> (hl - hr)) * 1.2f;
          prev = h;
        }
        // Mildly prefer corridors reaching woodland at 45..60 m so the wildfire
        // ignites in real forest trees!
        if (g.forest) {
          const position_t woods = moved (origin, dir, 52.0f * u::m);
          const proportion_t cover = g.forest (plan (woods));
          cost -= cover.numerical_value_in (one) * 3.5f * u::m;
        }
        return cost;
      }

      // The scripted truck stops 32 m from the bay. Keep its tail and
      // nose on the forecourt, including the last metre of braking.
      constexpr auto bay_setback = 42.f * u::m;

      terrain::GradingPad
      fire_pad (const PlaceGround& g, position_t at, direction_t out) {
        return {
          .center = plan (at),
          .forward = plan_dir (out),
          .half_x = garage_half_width + 4.5f * u::m,
          .half_z = garage_half_depth + 4.5f * u::m,
          .corner_radius = 1.2f * u::m,
          .elevation = terrain::SiteEarthworks::balanced_elevation (
            g.ground,
            plan (at),
            plan_dir (out),
            garage_half_width + 2.f * u::m,
            garage_half_depth + 2.f * u::m,
            g.sea_level + 1.25f * u::m),
          .min_batter = 4.f * u::m,
          .max_batter = 14.f * u::m,
          .apron_forward = 4.f * u::m,
          .apron_half_x = 7.6f * u::m,
        };
      }

      terrain::GradingPad
      workshop_pad (const PlaceGround& g, position_t at, direction_t out) {
        // One continuous terrace under the whole asymmetric slab. Cover
        // the vertices of the terrain triangles that cross its edges too.
        // A separate strip leaves notches at the corners of the apron.
        constexpr auto margin = 6.5f * u::m;
        const auto centre =
          moved (moved (at, left_of (out), garage_slab::centre_x),
                 out,
                 garage_slab::centre_z);
        return {
          .center = plan (centre),
          .forward = plan_dir (out),
          .half_x = garage_slab::half_x + margin,
          .half_z = garage_slab::half_z + margin,
          .corner_radius = 1.6f * u::m,
          .elevation = terrain::SiteEarthworks::balanced_elevation (
            g.ground,
            plan (at),
            plan_dir (out),
            vehicle_garage_half_width + 2.f * u::m,
            vehicle_garage_half_depth + 2.f * u::m,
            g.sea_level + 1.25f * u::m),
          .min_batter = 4.5f * u::m,
          .max_batter = 14.f * u::m,
        };
      }

      // Survey the same tracks coming and going. A good centreline on
      // the raw field can still have a ditch or a lip on the formed road.
      bool road_access (const PlaceGround& g,
                        position_t at,
                        direction_t out,
                        const terrain::GradingPad& terrace,
                        const terrain::ElevationField& sheet = {}) {
        const auto& roads = *g.roads;
        const auto join = plan (moved (at, out, bay_setback));
        const auto main = roads.link (roads.nearest (join));
        if (!main)
          return false;
        for (const auto span : roads.guardrail_spans_near (join, 12.f * u::m)) {
          const auto& post = roads.guardrails ()[span.run].posts[span.post];
          if (length (terrain::torus_offset (join, post.at, g.period)) <
              12.f * u::m)
            return false;
        }

        terrain::SiteEarthworks pad (g.period);
        pad.add (terrace);
        const auto f = plan_dir (out);
        const auto l = left_of (f);
        const auto wheel = [&] (plan_position_t p) {
          return roads.ground (
            p, pad.ground (p, g.ground (p)), terrain::RoadSurface::Bed::Formed);
        };
        // One metre steps on the straight, a little under a metre on
        // each 8 m bend. The truck has a 2.08 m track and a 3.7 m wheelbase.
        for (const int turn : { -1, 1 }) {
          const auto side = turn > 0 ? l : -l;
          const auto bend = join - along (f, 8.f * u::m);
          auto prev = terrace.elevation;
          auto other = prev;
          for (int i = -26; i <= 21; ++i) {
            const auto theta = tau * (std::clamp (i, 0, 13) / 52.f);
            const auto sn = libm::sin (theta), cs = libm::cos (theta);
            const auto p =
              bend + along (f, (8.f * sn + std::min (i, 0)) * u::m) +
              along (side, (8.f * (1.f - cs) + std::max (i - 13, 0)) * u::m);
            const auto axle =
              along (side, cs * 1.04f * u::m) - along (f, sn * 1.04f * u::m);
            const auto a = wheel (p + axle), b = wheel (p - axle);
            if (abs (a - prev) > .21f * u::m || abs (b - other) > .21f * u::m ||
                abs (a - b) > .25f * u::m || g.water (p) >= std::min (a, b))
              return false;
            if (sheet)
              for (const auto q : { p - axle, p, p + axle })
                if (!dry_at_point (g, sheet, at_height (q, m0), m0))
                  return false;
            prev = a;
            other = b;
            const auto road = roads.nearest (p);
            if (i >= 13 && (!road.found || road.bridge || road.tunnel ||
                            abs (road.across) + 1.3f * u::m > road.half_width))
              return false;
            if (road.found &&
                abs (road.across) <= road.half_width + road.shoulder) {
              const auto link = roads.link (road);
              if (!link || link->road != main->road || i < 0)
                return false;
            }
          }
        }
        return true;
      }

      // World span used to scale remote landmark search bands gracefully on
      // both full 10 km worlds and compact unit-test worlds.
      meters_t world_span (const plan_extent_t& period) {
        const meters_t px = x_of (period);
        const meters_t pz = z_of (period);
        if (px > 100.0f * u::m && pz > 100.0f * u::m)
          return std::min (px, pz);
        return 2000.0f * u::m;
      }

      // Check the whole terrace including the stair end, room for the
      // outer bays to turn in, and the toe of the batter. Keep the fill
      // shallow enough to run out within the 4.5 m we survey here.
      bool workshop_ground (const PlaceGround& g,
                            const terrain::ElevationField& sheet,
                            const terrain::GradingPad& pad) {
        const auto left = left_of (pad.forward);
        const auto clear = [&] (meters_t x, meters_t z) {
          const auto p = pad.center + along (left, x) + along (pad.forward, z);
          const auto h = g.ground (p);
          if (abs (h - pad.elevation) > 2.f * u::m ||
              g.water (p) + .8f * u::m > std::min (pad.elevation, h) ||
              (sheet && sheet (p) > h + .01f * u::m))
            return false;
          const auto road = g.roads->nearest (p);
          return !road.found || abs (road.across) >=
                                  road.half_width + road.shoulder + 4.f * u::m;
        };
        // Hit the slab corners and the foot of the stairs exactly.
        for (const auto x : { -garage_slab::half_x, garage_slab::half_x })
          for (const auto z : { -garage_slab::half_z, garage_slab::half_z })
            if (!clear (x, z))
              return false;
        if (!clear (vehicle_garage_half_width + .9f * u::m -
                      garage_slab::centre_x,
                    garage_slab::front - garage_slab::centre_z))
          return false;
        for (int i = -5; i <= 5; ++i)
          for (int j = -4; j <= 4; ++j)
            if (!clear ((pad.half_x + pad.min_batter) * (i / 5.f),
                        (pad.half_z + pad.min_batter) * (j / 4.f)))
              return false;
        return true;
      }

      // The centre dish disappears at 650 m. Look from a driver's seat
      // to its swivelling hub, counting the metres of low ray in canopy
      // as in route_moments. Favour an open valley under that same ray.
      std::optional<meters_t> radar_view (const PlaceGround& g,
                                          const position_t& eye,
                                          const position_t& at,
                                          const direction_t& out) {
        const auto dish = moved (at, out, programming_house_radar_z);
        const auto ray =
          terrain::torus_offset (plan (eye), plan (dish), g.period);
        const auto range = length (ray);
        if (range < 150.f * u::m || range > 600.f * u::m)
          return {};
        const auto hub =
          y_of (at) + programming_house_roof_deck_y + 2.79f * u::m;
        const auto rise = hub - y_of (eye);
        // A steep line from below goes into the edge of the roof.
        if (rise > range * .18f)
          return {};
        const auto steps =
          int (std::ceil (scalar_value (range / (5.f * u::m))));
        meters_t leaves {}, hollow {};
        for (int i = 1; i < steps; ++i) {
          const auto share = float (i) / steps;
          const auto p = plan (eye) + ray * share;
          const auto bed =
            terrain::surface_elevation_value (g.ground (p)) * u::m;
          const auto gap = y_of (eye) + rise * share - bed;
          if (gap < .60f * u::m)
            return {};
          if (gap < 8.f * u::m && g.forest && range * share > 6.f * u::m) {
            leaves += range / steps * g.forest (p).numerical_value_in (one);
            if (leaves > 20.f * u::m)
              return {};
          }
          hollow += std::min (40.f * u::m, gap) / steps;
        }
        const auto facing =
          dot (plan_value (direction_of (ray)), plan_value (plan_dir (out)));
        return hollow - leaves - 6.f * u::m * facing +
               std::min (rise, 30.f * u::m) * .25f;
      }

      struct WorkshopSite {
        position_t at;
        direction_t out;
        plan_position_t viewpoint;
      };

      std::optional<WorkshopSite>
      workshop_site (const PlaceGround& g,
                     const terrain::ElevationField& sheet,
                     const PlacesPlan* places,
                     const terrain::RouteGraph* routes,
                     position_t spawn,
                     position_t station) {
        if (!routes || !g.roads || world_span (g.period) < 5000.f * u::m)
          return {};
        // One sparse set of road readings supplies both the mouths of
        // drives and the views from other bends, including across a seam.
        struct Stop {
          position_t at;
          direction_t across;
          bool approach;
          bool track;
        };
        std::vector<Stop> stops;
        using Tier = terrain::WayTier;
        for (const auto& way : routes->ways) {
          if (way.abandoned > age_t {} || way.tier > Tier::ForestTrack)
            continue;
          std::optional<plan_position_t> last;
          for (const auto p : way.points) {
            if (last && length (p - *last) < 32.f * u::m)
              continue;
            last = p;
            const auto range =
              length (terrain::torus_offset (plan (spawn), p, g.period));
            if (range < 1800.f * u::m || range > 6000.f * u::m)
              continue;
            const auto lane = g.roads->nearest (p);
            if (!lane.found || lane.kind != terrain::Road::Kind::Road ||
                lane.tunnel || abs (lane.across) > 1.f * u::m ||
                !g.roads->link (lane))
              continue;
            const auto across =
              left_of (unit_direction (lift (plan_value (lane.direction))));
            const auto mid = moved (
              terrain::at_elevation (p, lane.centre), across, lane.across);
            stops.push_back ({ terrain::nearest_image (mid, spawn, g.period),
                               across,
                               way.tier != Tier::Highway &&
                                 lane.tier != Tier::Highway && !lane.bridge &&
                                 lane.to_end >= 20.f * u::m,
                               way.tier == Tier::ForestTrack });
          }
        }

        std::optional<WorkshopSite> best;
        meters_t score {};
        for (const auto& stop : stops) {
          if (!stop.approach)
            continue;
          for (const auto out : { stop.across, -stop.across }) {
            const auto site = moved (stop.at, -out, bay_setback);
            // Even the outermost runway (1.5 * 1450 m) and its flying
            // field, and both launch complexes, stay inside 2.5 km.
            if (flat_dist (site, spawn, g.period) < 2500.f * u::m ||
                flat_dist (site, station, g.period) < 130.f * u::m ||
                !dry_at_point (g, sheet, site, 1.2f * u::m))
              continue;
            const auto relief = footprint_relief (g, site, 14.f * u::m);
            if (relief > 2.8f * u::m || !clear_apron (g, site, out))
              continue;
            const auto pad = workshop_pad (g, site, out);
            if (!workshop_ground (g, sheet, pad) ||
                !clear_of_places (
                  places, routes, site, 36.f * u::m, g.period) ||
                !clear_of_places (
                  places, routes, stop.at, 20.f * u::m, g.period) ||
                !road_access (g, site, out, pad, sheet))
              continue;
            const auto at = terrain::at_elevation (plan (site), pad.elevation);
            for (const auto& other : stops) {
              const auto eye = moved (other.at, world_up, 1.6f * u::m);
              const auto view = radar_view (g, eye, at, out);
              if (!view)
                continue;
              const auto merit =
                *view - 3.f * relief + (stop.track ? 3.f * u::m : m0);
              if (!best || merit > score) {
                best = WorkshopSite { at, out, plan (eye) };
                score = merit;
              }
            }
          }
        }
        return best;
      }

      // Searches concentric rings around `origin` for a dry, flat, road-free
      // remote site well clear of `avoid` points.
      std::optional<position_t> find_remote_pad (
        const PlaceGround& ground,
        const terrain::ElevationField& water_sheet,
        const PlacesPlan* places,
        const terrain::RouteGraph* routes,
        const position_t& origin,
        meters_t r_min,
        meters_t r_max,
        meters_t foot_radius,
        const std::vector<std::pair<position_t, meters_t>>& avoid,
        meters_t preferred_r,
        scale_factor_t forest_bias = 0.0f * scale_factor[one]) {
        const plan_extent_t period = ground.period;
        const meters_t step = std::max (20.0f * u::m, (r_max - r_min) / 14.0f);
        meters_t best_score = 1e9f * u::m;
        std::optional<position_t> best;
        for (meters_t r = r_min; r <= r_max; r += step) {
          const int spokes = 24;
          for (int k = 0; k < spokes; ++k) {
            const radians_t a = tau * (static_cast<float> (k) / spokes);
            const direction_t dir =
              unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            const position_t cand_raw = moved (origin, dir, r);
            bool clear = true;
            for (const auto& [pt, min_sep] : avoid) {
              if (flat_dist (cand_raw, pt, period) < min_sep) {
                clear = false;
                break;
              }
            }
            if (!clear)
              continue;
            if (!clear_of_places (
                  places, routes, cand_raw, foot_radius + 8.0f * u::m, period))
              continue;
            if (!clear_of_roads (ground, cand_raw, foot_radius + 3.0f * u::m))
              continue;
            const position_t cand = terrain::at_elevation (
              plan (cand_raw), ground.ground (plan (cand_raw)));
            if (!dry_footprint (ground,
                                water_sheet,
                                cand,
                                foot_radius + 2.0f * u::m,
                                1.2f * u::m))
              continue;
            const meters_t rel = footprint_relief (ground, cand, foot_radius);
            meters_t score = rel * 10.0f + abs (r - preferred_r) * 0.015f;
            if (ground.forest && forest_bias != 0.0f * scale_factor[one]) {
              const proportion_t cov = ground.forest (plan (cand));
              score += (forest_bias.numerical_value_in (one) *
                        cov.numerical_value_in (one)) *
                       14.0f * u::m;
            }
            if (score < best_score) {
              best_score = score;
              best = cand;
            }
          }
        }
        return best;
      }

      // Evaluates dry, flat, road-free pads around a set of RouteGraph anchor
      // points (e.g., ForestTrack logging stations, Meadow/Pass bowls, or
      // Campsite/Trail glades), returning the best candidate within [r_min,
      // r_max] of `spawn`.
      std::optional<position_t> find_anchored_pad (
        const PlaceGround& ground,
        const terrain::ElevationField& water_sheet,
        const PlacesPlan* places,
        const terrain::RouteGraph* routes,
        const position_t& spawn,
        std::span<const position_t> anchors,
        meters_t r_min,
        meters_t r_max,
        meters_t offset_min,
        meters_t offset_max,
        meters_t foot_radius,
        const std::vector<std::pair<position_t, meters_t>>& avoid,
        scale_factor_t forest_bias = 0.0f * scale_factor[one]) {
        if (anchors.empty ())
          return std::nullopt;
        const plan_extent_t period = ground.period;
        meters_t best_score = 1e9f * u::m;
        std::optional<position_t> best;
        const meters_t preferred_r = r_min + 0.40f * (r_max - r_min);
        for (const position_t& anchor : anchors) {
          const meters_t ad = flat_dist (anchor, spawn, period);
          if (ad < r_min - offset_max || ad > r_max + offset_max)
            continue;
          for (const meters_t off_r :
               { offset_min, 0.5f * (offset_min + offset_max), offset_max }) {
            for (int k = 0; k < 8; ++k) {
              const radians_t a = tau * (static_cast<float> (k) / 8.0f);
              const direction_t dir =
                unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
              const position_t cand_raw = moved (anchor, dir, off_r);
              const meters_t dist = flat_dist (cand_raw, spawn, period);
              if (dist < r_min || dist > r_max)
                continue;
              bool clear = true;
              for (const auto& [pt, min_sep] : avoid) {
                if (flat_dist (cand_raw, pt, period) < min_sep) {
                  clear = false;
                  break;
                }
              }
              if (!clear)
                continue;
              if (!clear_of_places (places,
                                    routes,
                                    cand_raw,
                                    foot_radius + 8.0f * u::m,
                                    period))
                continue;
              if (!clear_of_roads (ground, cand_raw, foot_radius + 3.0f * u::m))
                continue;
              const position_t cand = terrain::at_elevation (
                plan (cand_raw), ground.ground (plan (cand_raw)));
              if (!dry_footprint (ground,
                                  water_sheet,
                                  cand,
                                  foot_radius + 2.0f * u::m,
                                  1.2f * u::m))
                continue;
              const meters_t rel = footprint_relief (ground, cand, foot_radius);
              if (rel > 2.8f * u::m)
                continue;
              meters_t score = rel * 10.0f + abs (dist - preferred_r) * 0.012f;
              if (ground.forest && forest_bias != 0.0f * scale_factor[one]) {
                const proportion_t cov = ground.forest (plan (cand));
                score += (forest_bias.numerical_value_in (one) *
                          cov.numerical_value_in (one)) *
                         14.0f * u::m;
              }
              if (score < best_score) {
                best_score = score;
                best = cand;
              }
            }
          }
        }
        return best;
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
    return model_mesh::body_frame (at,
                                   trailhead_plan_parts::level_dir (forward),
                                   trailhead_plan_parts::world_up);
  }

  bool clear_of_trailhead_base (const TrailheadBasePlan& base,
                                const position_t& at,
                                meters_t margin) {
    using namespace trailhead_plan_parts;
    const auto dist_to = [&] (const position_t& other) {
      return flat_dist (at, other, base.period);
    };
    const auto seg_dist = [&] (const position_t& a, const position_t& b) {
      return point_to_segment_dist (at, a, b, base.period);
    };
    const auto& vg = base.vehicle_garage;
    if (vg.valid) {
      if (dist_to (vg.at) < vehicle_garage_half_width + 4.5f * u::m + margin)
        return false;
      if (!vg.driveway.empty ()) {
        const auto mouth = at_height (vg.driveway.front (), m0);
        const auto yard = at_height (vg.driveway.back (), m0);
        if (dist_to (yard) < 14.f * u::m + margin ||
            dist_to (mouth) < 11.f * u::m + margin ||
            seg_dist (yard, mouth) < 6.f * u::m + margin)
          return false;
      }
    }
    if (base.garage.valid) {
      if (dist_to (base.garage.at) < 9.5f * u::m + margin)
        return false;
      const position_t drive_end =
        moved (base.garage.at, base.garage.forward, 48.0f * u::m);
      if (seg_dist (base.garage.at, drive_end) < 5.2f * u::m + margin)
        return false;
    }
    if (base.house.valid &&
        dist_to (base.house.building.at) < 7.5f * u::m + margin)
      return false;
    if (base.helipad.valid &&
        dist_to (base.helipad.at) < base.helipad.radius + 3.5f * u::m + margin)
      return false;
    if (base.runway.valid) {
      const position_t rw_end =
        moved (base.runway.start, base.runway.forward, base.runway.length);
      if (seg_dist (base.runway.start, rw_end) <
          base.runway.half_width + 4.0f * u::m + margin)
        return false;
    }
    if (base.launch_site.valid &&
        dist_to (base.launch_site.at) <
          base.launch_site.half_extent + 4.0f * u::m + margin)
      return false;
    if (base.nasa_site.valid &&
        dist_to (base.nasa_site.at) <
          base.nasa_site.half_extent + 5.0f * u::m + margin)
      return false;
    if (base.has_harvester_spot &&
        dist_to (base.harvester_spot) < 5.0f * u::m + margin)
      return false;
    return true;
  }

  TrailheadBasePlan
  plan_trailhead_base (const PlaceGround& ground,
                       const position_t& spawn,
                       const direction_t& trail_heading,
                       const terrain::ElevationField& water_sheet,
                       const PlacesPlan* places,
                       const terrain::RouteGraph* routes) {
    using namespace trailhead_plan_parts;
    TrailheadBasePlan plan;
    plan.period = ground.period;
    plan.earthworks.set_period (ground.period);

    const direction_t fwd = level_dir (trail_heading);
    const direction_t left = left_of (fwd);
    const terrain::SurfaceElevation min_dry = ground.sea_level + 1.25f * u::m;
    const meters_t span = world_span (ground.period);

    // 1. Fire station with a clean 55 m drive lane
    // toward woodland for the Fire Rescue cutscene and its own cut-and-fill
    // foundation terrace.
    terrain::GradingPad fire_terrace;
    {
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        moved (moved (spawn, left, 22.0f * u::m), fwd, 14.0f * u::m);
      direction_t best_dir = fwd;
      // Face the doors across a short forecourt onto a working road.
      // Only accept a way where the built tread agrees with the graph.
      // The rescue scene continues into the trees on the far side.
      if (routes && ground.roads) {
        for (const auto& way : routes->ways) {
          if (way.tier != terrain::WayTier::CountryRoad ||
              way.abandoned > age_t {})
            continue;
          for (std::size_t i = 1; i + 1 < way.points.size (); i += 5) {
            const auto p = way.points[i];
            const auto mid =
              terrain::nearest_image (at_height (p, m0), spawn, plan.period);
            const auto range = flat_dist (mid, spawn, plan.period);
            if (range < 200.f * u::m || range > 5000.f * u::m)
              continue;
            const auto lane = ground.roads->nearest (p);
            if (!lane.found || lane.bridge || lane.tunnel ||
                lane.kind != terrain::Road::Kind::Road ||
                abs (lane.across) > 1.f * u::m || lane.to_end < 20.f * u::m)
              continue;
            const auto across =
              left_of (unit_direction (lift (plan_value (lane.direction))));
            for (const auto dir : { across, -across }) {
              const auto centre = moved (mid, across, lane.across);
              const auto raw = moved (centre, -dir, bay_setback);
              const auto at = terrain::at_elevation (
                moppe::plan (raw), ground.ground (moppe::plan (raw)));
              if (!clear_of_roads (ground, at, 10.f * u::m) ||
                  !dry_footprint (
                    ground, water_sheet, at, 10.f * u::m, 1.2f * u::m))
                continue;
              const auto relief = footprint_relief (ground, at, 10.f * u::m);
              if (relief > 1.5f * u::m)
                continue;
              const auto cost = corridor_cost (ground, water_sheet, at, dir);
              const auto score = relief * 6.f + cost + range * .002f;
              if (cost > 12.f * u::m || score >= best_score ||
                  !clear_of_places (
                    places, routes, at, 20.f * u::m, plan.period) ||
                  !clear_of_places (
                    places, routes, centre, 34.f * u::m, plan.period) ||
                  !dry_footprint (ground,
                                  water_sheet,
                                  moved (centre, dir, 18.f * u::m),
                                  4.5f * u::m,
                                  .8f * u::m) ||
                  !clear_of_roads (
                    ground, moved (centre, dir, 18.f * u::m), 4.f * u::m) ||
                  !road_access (ground, at, dir, fire_pad (ground, at, dir)))
                continue;
              best_score = score;
              best_at = at;
              best_dir = dir;
              plan.garage.driveway.clear ();
              for (auto d = bay_setback; d >= 8.f * u::m; d -= 2.f * u::m)
                plan.garage.driveway.push_back (
                  moppe::plan (moved (at, dir, d)));
            }
          }
        }
      }
      // Small or roadless worlds retain the trailhead rescue scene.
      const position_t anchor = best_at;
      if (plan.garage.driveway.empty ()) {
        for (int ring = 0; ring <= 4; ++ring) {
          const meters_t r = static_cast<float> (ring) * 5.0f * u::m;
          const int steps = ring == 0 ? 1 : 12;
          for (int k = 0; k < steps; ++k) {
            const radians_t a = tau * (static_cast<float> (k) / steps);
            const direction_t off =
              unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            const position_t cand_raw = moved (anchor, off, r);
            const meters_t from_spawn =
              flat_dist (cand_raw, spawn, plan.period);
            if (from_spawn < 15.0f * u::m || from_spawn > 48.0f * u::m)
              continue;
            if (!clear_of_roads (ground, cand_raw, 6.5f * u::m))
              continue;
            const position_t cand = terrain::at_elevation (
              moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
            if (!dry_footprint (
                  ground, water_sheet, cand, 6.0f * u::m, 1.2f * u::m))
              continue;
            const meters_t rel = footprint_relief (ground, cand, 5.5f * u::m);
            if (rel > 2.4f * u::m)
              continue;

            for (int b = 0; b < 12; ++b) {
              const radians_t ba = tau * (static_cast<float> (b) / 12.0f);
              const direction_t dir =
                unit_direction (Vec3 (libm::cos (ba), 0.0f, libm::sin (ba)));
              const position_t drive_end = moved (cand, dir, 50.0f * u::m);
              if (point_to_segment_dist (spawn, cand, drive_end, plan.period) <
                  9.5f * u::m)
                continue;
              const meters_t cc =
                corridor_cost (ground, water_sheet, cand, dir);
              if (cc > 5e5f * u::m)
                continue;
              const meters_t score =
                rel * 6.0f + cc * 0.45f + from_spawn * 0.15f;
              if (score < best_score) {
                best_score = score;
                best_at = cand;
                best_dir = dir;
              }
            }
          }
        }
      }
      fire_terrace = fire_pad (ground, best_at, best_dir);
      plan.garage.at =
        terrain::at_elevation (moppe::plan (best_at), fire_terrace.elevation);
      plan.garage.forward = best_dir;
      plan.garage.floor_height = 0.06f * u::m;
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
      moved (plan.garage.at, plan.garage.forward, 56.0f * u::m);

    // 2. Keep the workshop, Programming House and all three dishes on
    // one terrace. Only bring them back to the yard if the land says no.
    {
      auto& vg = plan.vehicle_garage;
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        moved (moved (spawn, -left, 18.0f * u::m), -fwd, 12.0f * u::m);
      direction_t best_dir = level_dir (displacement_t (spawn - best_at));
      bool best_clear = false;

      if (const auto site = workshop_site (
            ground, water_sheet, places, routes, spawn, plan.garage.at)) {
        best_at = site->at;
        best_dir = site->out;
        vg.viewpoint = site->viewpoint;
        for (auto d = bay_setback; d >= 16.f * u::m; d -= 2.f * u::m)
          vg.driveway.push_back (moppe::plan (moved (best_at, best_dir, d)));
      } else {
        for (meters_t r = 18.0f * u::m; r <= 48.0f * u::m; r += 5.0f * u::m) {
          const int steps = 16;
          for (int k = 0; k < steps; ++k) {
            const radians_t a = tau * (static_cast<float> (k) / steps);
            const direction_t off =
              unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            const position_t cand_raw = moved (spawn, off, r);
            if (flat_dist (cand_raw, plan.garage.at, plan.period) <
                22.0f * u::m)
              continue;
            if (point_to_segment_dist (
                  cand_raw, drive_start, drive_end, plan.period) < 17.0f * u::m)
              continue;
            if (!clear_of_roads (ground, cand_raw, 13.0f * u::m))
              continue;
            const position_t cand = terrain::at_elevation (
              moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
            if (!dry_footprint (
                  ground, water_sheet, cand, 13.0f * u::m, 1.2f * u::m))
              continue;
            const meters_t rel = footprint_relief (ground, cand, 12.0f * u::m);
            if (rel > 2.8f * u::m)
              continue;
            const direction_t dir = level_dir (displacement_t (spawn - cand));
            // Make sure the front apron stays clear of the fire lane & road.
            const position_t apron_mid = moved (cand, dir, 9.0f * u::m);
            if (point_to_segment_dist (
                  apron_mid, drive_start, drive_end, plan.period) <
                13.0f * u::m)
              continue;
            // Prefer a free apron but keep the best viable fallback in a
            // constrained yard, rather than reverting to an untested site.
            const bool clear =
              clear_apron (ground, cand, dir) &&
              slab_clear_of (
                cand, dir, plan.garage.at, fire_terrace, plan.period);
            const meters_t score = rel * 9.0f + abs (r - 24.0f * u::m) * 0.25f;
            if (clear != best_clear ? clear : score < best_score) {
              best_score = score;
              best_at = cand;
              best_dir = dir;
              best_clear = clear;
            }
          }
        }
      }

      const auto terrace = workshop_pad (ground, best_at, best_dir);
      vg.at = terrain::at_elevation (moppe::plan (best_at), terrace.elevation);
      vg.forward = best_dir;
      vg.floor_height = 0.06f * u::m;
      const Mat4 vgf = structure_frame (vg.at, vg.forward);
      for (std::size_t col = 0; col < VehicleGaragePlan::bay_count; ++col) {
        const meters_t bx = vehicle_garage_bay_x (col);
        // Tractor pulls a trailer behind its hitch (~5.1 m to tailgate), so
        // park it forward inside the 9.6 m deep bay with clean clearance at
        // both back wall and front roof eave.
        const meters_t bz = vg.bay_machines[col] == Machine::tractor
                              ? 1.95f * u::m
                              : 0.30f * u::m;
        vg.bay_spots[col] =
          position (vgf.transform_point (Vec3 (meters_value (bx),
                                               meters_value (vg.floor_height),
                                               meters_value (bz))));
      }
      vg.valid = true;

      plan.earthworks.add (terrace);
      // Resolve overlapping slopes in favour of the narrower fire bay.
      plan.earthworks.add (fire_terrace);
    }

    // 3. Walkable Little Swedish Cottage beside the trailhead yard, facing the
    // yard, levelled on its own compact cut-and-fill foundation pad.
    {
      meters_t best_score = 1e9f * u::m;
      position_t best_at =
        moved (moved (spawn, -left, 16.0f * u::m), fwd, 14.0f * u::m);
      bool best_clear = false;
      terrain::GradingPad terrace {
        .half_x = 5.0f * u::m,
        .half_z = 4.2f * u::m,
        .corner_radius = 1.4f * u::m,
        .min_batter = 3.5f * u::m,
        .max_batter = 12.0f * u::m,
        .apron_forward = 3.2f * u::m,
        .apron_half_x = 3.2f * u::m,
      };

      const position_t anchor = best_at;
      for (int ring = 0; ring <= 5; ++ring) {
        const meters_t r = static_cast<float> (ring) * 5.0f * u::m;
        const int steps = ring == 0 ? 1 : 12;
        for (int k = 0; k < steps; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / steps);
          const direction_t off =
            unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          const position_t cand_raw = moved (anchor, off, r);
          const meters_t from_spawn = flat_dist (cand_raw, spawn, plan.period);
          if (from_spawn < 13.0f * u::m || from_spawn > 48.0f * u::m)
            continue;
          if (flat_dist (cand_raw, plan.garage.at, plan.period) < 18.0f * u::m)
            continue;
          if (flat_dist (cand_raw, plan.vehicle_garage.at, plan.period) <
              20.0f * u::m)
            continue;
          if (point_to_segment_dist (
                cand_raw, drive_start, drive_end, plan.period) < 13.5f * u::m)
            continue;
          if (!clear_of_roads (ground, cand_raw, 6.0f * u::m))
            continue;
          const position_t cand = terrain::at_elevation (
            moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
          if (!dry_footprint (
                ground, water_sheet, cand, 4.5f * u::m, 1.0f * u::m))
            continue;
          const meters_t rel = footprint_relief (ground, cand, 4.5f * u::m);
          // Keep the walk to the bays open only when they share this yard.
          const auto& vg = plan.vehicle_garage;
          const bool clear =
            !vg.driveway.empty () ||
            (point_to_segment_dist (cand, spawn, vg.at, plan.period) >=
               10.f * u::m &&
             slab_clear_of (vg.at, vg.forward, cand, terrace, plan.period));
          const meters_t score =
            rel * 8.0f + abs (from_spawn - 20.0f * u::m) * 0.25f;
          if (clear != best_clear ? clear : score < best_score) {
            best_score = score;
            best_at = cand;
            best_clear = clear;
          }
        }
      }
      const direction_t h_fwd =
        plan.garage.driveway.empty ()
          ? level_dir (displacement_t (spawn - best_at) * .5f +
                       displacement_t (plan.garage.at - best_at) * .5f)
          : level_dir (displacement_t (spawn - best_at));
      const terrain::SurfaceElevation pad_y =
        terrain::SiteEarthworks::balanced_elevation (ground.ground,
                                                     moppe::plan (best_at),
                                                     plan_dir (h_fwd),
                                                     terrace.half_x,
                                                     terrace.half_z,
                                                     min_dry);
      plan.house.building.kind = Building::Kind::house;
      plan.house.building.at =
        terrain::at_elevation (moppe::plan (best_at), pad_y);
      plan.house.building.forward = h_fwd;
      const Mat4 hf = building_frame (plan.house.building);
      plan.house.chimney_top =
        position (hf.transform_point (Vec3 (0.6f, 5.15f, -0.3f)));
      plan.house.valid = true;

      terrace.center = moppe::plan (plan.house.building.at);
      terrace.forward = plan_dir (h_fwd);
      terrace.elevation = pad_y;
      plan.earthworks.add (terrace);
    }

    // 4. Fire Rescue cutscene harvester staging spot beside the fire garage's
    // driveway (harvester itself parks at the forest logging landing during
    // regular play; the cutscene stages it here when triggered).
    {
      const direction_t g_fwd = plan.garage.forward;
      const direction_t g_left = left_of (g_fwd);
      position_t best_at = moved (
        moved (plan.garage.at, -g_left, 13.5f * u::m), g_fwd, 13.0f * u::m);
      meters_t best_score = 1e9f * u::m;
      for (const int side : { -1, 1 }) {
        for (const meters_t lat : { 12.5f * u::m, 15.5f * u::m }) {
          for (const meters_t along_d : { 11.0f * u::m, 15.0f * u::m }) {
            const position_t cand_raw = moved (
              moved (plan.garage.at, g_left, static_cast<float> (side) * lat),
              g_fwd,
              along_d);
            if (flat_dist (cand_raw, plan.house.building.at, plan.period) <
                  12.0f * u::m ||
                flat_dist (cand_raw, plan.vehicle_garage.at, plan.period) <
                  16.0f * u::m ||
                flat_dist (cand_raw, spawn, plan.period) < 9.0f * u::m)
              continue;
            const position_t cand = terrain::at_elevation (
              moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
            if (!dry_footprint (
                  ground, water_sheet, cand, 4.0f * u::m, 0.8f * u::m))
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
        moved (plan.garage.at, g_fwd, 28.0f * u::m);
      plan.harvester_spot = best_at;
      plan.harvester_forward =
        level_dir (displacement_t (corridor_mid - best_at));
      plan.has_harvester_spot = true;
    }

    std::vector<std::pair<position_t, meters_t>> remote_avoid {
      { spawn, span >= 3000.0f * u::m ? 260.0f * u::m : 72.0f * u::m },
      { plan.garage.at, 75.0f * u::m },
      { plan.vehicle_garage.at, 75.0f * u::m },
    };

    // 5. Remote Bush Airfield: an 80 m graded asphalt runway in a flat, dry
    // valley/meadow well away from the trailhead spawn, paired with a levelled
    // concrete helipad beside its threshold.
    {
      constexpr meters_t rw_len = 80.0f * u::m;
      constexpr meters_t rw_hw = 5.5f * u::m;
      const meters_t r_min = span >= 3000.0f * u::m
                               ? 320.0f * u::m
                               : std::max (80.0f * u::m, span * 0.14f);
      const meters_t r_max = span >= 3000.0f * u::m
                               ? 1450.0f * u::m
                               : std::max (150.0f * u::m, span * 0.30f);
      const meters_t r_step = std::max (25.0f * u::m, (r_max - r_min) / 10.0f);

      meters_t best_score = 1e9f * u::m;
      position_t best_mid = moved (spawn, left, r_min + 20.0f * u::m);
      direction_t best_dir = fwd;
      bool found = false;

      const auto try_runway_mid = [&] (const position_t& mid_raw,
                                       meters_t r_from_spawn,
                                       meters_t route_bonus) {
        if (!clear_of_places (
              places, routes, mid_raw, 50.0f * u::m, plan.period))
          return;
        if (!dry_at_point (ground, water_sheet, mid_raw, 1.2f * u::m))
          return;
        for (int b = 0; b < 6; ++b) {
          const radians_t ba = tau * (static_cast<float> (b) / 12.0f);
          const direction_t dir =
            unit_direction (Vec3 (libm::cos (ba), 0.0f, libm::sin (ba)));
          const direction_t r_left = left_of (dir);
          const position_t start_raw = moved (mid_raw, -dir, 0.5f * rw_len);
          bool ok = true;
          meters_t cross_sum = m0;
          meters_t dev_sum = m0;
          const auto [plane_h, plane_g] =
            terrain::SiteEarthworks::fitted_corridor_plane (
              ground.ground,
              moppe::plan (mid_raw),
              plan_dir (dir),
              rw_hw + 1.5f * u::m,
              0.5f * rw_len,
              0.02f * grade[one],
              min_dry);
          for (int s = 0; s <= 10; ++s) {
            const meters_t z = rw_len * (static_cast<float> (s) / 10.0f);
            const position_t p = moved (start_raw, dir, z);
            if (!dry_footprint (
                  ground, water_sheet, p, rw_hw + 14.0f * u::m, 1.6f * u::m) ||
                !clear_of_roads (ground, p, rw_hw + 3.0f * u::m)) {
              ok = false;
              break;
            }
            const terrain::SurfaceElevation hc =
              ground.ground (moppe::plan (p));
            const terrain::SurfaceElevation hl =
              ground.ground (moppe::plan (moved (p, r_left, rw_hw)));
            const terrain::SurfaceElevation hr =
              ground.ground (moppe::plan (moved (p, -r_left, rw_hw)));
            cross_sum += abs (quantity_cast<isq::height> (hl - hr));
            const meters_t lz = z - 0.5f * rw_len;
            const terrain::SurfaceElevation target =
              plane_h + quantity_cast<terrain::surface_elevation> (
                          lz * plane_g.numerical_value_in (one));
            if (water_sheet &&
                water_sheet (moppe::plan (p)) > hc + 0.01f * u::m) {
              ok = false;
              break;
            }
            if (target < ground.water (moppe::plan (p)) + 1.5f * u::m) {
              ok = false;
              break;
            }
            const meters_t cut_fill =
              abs (quantity_cast<isq::height> (hc - target));
            dev_sum += cut_fill;
          }
          if (!ok)
            continue;
          meters_t forest_pen = m0;
          if (ground.forest) {
            const proportion_t cov = ground.forest (moppe::plan (mid_raw));
            forest_pen = cov.numerical_value_in (one) * 10.0f * u::m;
          }
          const meters_t score =
            dev_sum * 3.5f + cross_sum * 2.5f + forest_pen +
            abs (r_from_spawn - (r_min + 0.35f * (r_max - r_min))) * 0.015f -
            route_bonus;
          if (score < best_score) {
            best_score = score;
            best_mid = mid_raw;
            best_dir = dir;
            found = true;
          }
        }
      };

      // Prefer bush-airfield sites served by RouteGraph villages, crossroads,
      // or meadows so drivers can reach the strip from the road network.
      if (routes && !routes->places.empty ()) {
        for (const terrain::RoutePlace& rp : routes->places) {
          using K = terrain::PlaceKind;
          if (rp.kind != K::Village && rp.kind != K::Crossroads &&
              rp.kind != K::Meadow)
            continue;
          const position_t rp_pos = at_height (rp.at, m0);
          const meters_t d = flat_dist (rp_pos, spawn, plan.period);
          if (d < r_min || d > r_max * 1.4f)
            continue;
          for (const meters_t off_r : { 105.0f * u::m, 165.0f * u::m }) {
            for (int k = 0; k < 8; ++k) {
              const radians_t a = tau * (static_cast<float> (k) / 8.0f);
              const direction_t off =
                unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
              const position_t mid_raw = moved (rp_pos, off, off_r);
              const meters_t md = flat_dist (mid_raw, spawn, plan.period);
              if (md >= r_min && md <= r_max * 1.5f)
                try_runway_mid (mid_raw, md, 6.0f * u::m);
            }
          }
        }
      }

      for (meters_t r = r_min; r <= r_max; r += r_step) {
        for (int k = 0; k < 20; ++k) {
          const radians_t a = tau * (static_cast<float> (k) / 20.0f);
          const direction_t off =
            unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
          try_runway_mid (moved (spawn, off, r), r, m0);
        }
      }

      const auto [plane_h, plane_g] =
        terrain::SiteEarthworks::fitted_corridor_plane (ground.ground,
                                                        moppe::plan (best_mid),
                                                        plan_dir (best_dir),
                                                        rw_hw + 1.5f * u::m,
                                                        0.5f * rw_len,
                                                        0.02f * grade[one],
                                                        min_dry);

      const position_t start_xz = moved (best_mid, -best_dir, 0.5f * rw_len);
      const terrain::SurfaceElevation start_y =
        plane_h + quantity_cast<terrain::surface_elevation> (
                    (-0.5f * rw_len) * plane_g.numerical_value_in (one));
      plan.runway.start =
        terrain::at_elevation (moppe::plan (start_xz), start_y);
      plan.runway.forward = best_dir;
      plan.runway.length = rw_len;
      plan.runway.half_width = rw_hw;
      plan.runway.deck_height = 0.08f * u::m;
      plan.runway.taxiway_side = 1;

      constexpr std::size_t N = RunwayPlan::stations;
      for (std::size_t i = 0; i < N; ++i) {
        const meters_t z =
          rw_len * (static_cast<float> (i) / static_cast<float> (N - 1));
        const meters_t lz = z - 0.5f * rw_len;
        const terrain::SurfaceElevation y =
          plane_h + quantity_cast<terrain::surface_elevation> (
                      lz * plane_g.numerical_value_in (one));
        plan.runway.profile[i] =
          terrain::surface_elevation_value (y) * u::m + plan.runway.deck_height;
      }

      const meters_t spot_z = 10.0f * u::m;
      const position_t spot_xz = moved (plan.runway.start, best_dir, spot_z);
      plan.runway.plane_spot = at_height (
        moppe::plan (spot_xz), runway_elevation_at (plan.runway, spot_z));
      plan.runway.valid = true;

      plan.earthworks.add ({
        .center = moppe::plan (best_mid),
        .forward = plan_dir (best_dir),
        .half_x = rw_hw + 2.2f * u::m,
        .half_z = 0.5f * rw_len + 3.5f * u::m,
        .corner_radius = 1.5f * u::m,
        .elevation = plane_h,
        .along_grade = plane_g,
        .min_batter = 5.0f * u::m,
        .max_batter = 16.0f * u::m,
      });

      remote_avoid.push_back (
        { best_mid, span >= 3000.0f * u::m ? 180.0f * u::m : 65.0f * u::m });
      (void)found;
    }

    // 6. Airfield Helipad beside the runway threshold, on its own circular
    // cut-and-fill foundation pad, kept well clear of any road shoulder.
    {
      constexpr meters_t radius = 6.0f * u::m;
      const direction_t rw_fwd = plan.runway.forward;
      const direction_t rw_left = left_of (rw_fwd);
      meters_t best_score = 1e9f * u::m;
      position_t best_at = moved (
        moved (plan.runway.start, rw_left, 28.0f * u::m), rw_fwd, 14.0f * u::m);
      int best_side = 1;
      bool found = false;

      for (const int side : { 1, -1 }) {
        for (const meters_t lat :
             { 24.0f * u::m, 30.0f * u::m, 38.0f * u::m, 48.0f * u::m }) {
          for (const meters_t along_rw :
               { 8.0f * u::m, 18.0f * u::m, 30.0f * u::m, 44.0f * u::m }) {
            const position_t cand_raw = moved (
              moved (
                plan.runway.start, rw_left, static_cast<float> (side) * lat),
              rw_fwd,
              along_rw);
            if (!clear_of_roads (ground, cand_raw, radius + 3.0f * u::m))
              continue;
            const position_t cand = terrain::at_elevation (
              moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
            if (!dry_footprint (
                  ground, water_sheet, cand, radius + 1.5f * u::m, 1.2f * u::m))
              continue;
            const meters_t rel = footprint_relief (ground, cand, radius);
            const meters_t score = rel * 10.0f + lat * 0.15f;
            if (score < best_score) {
              best_score = score;
              best_at = cand;
              best_side = side;
              found = true;
            }
          }
        }
      }
      // Fallback search around the runway start if near slots hit roads/water.
      if (!found) {
        const position_t rw_end =
          moved (plan.runway.start, rw_fwd, plan.runway.length);
        for (meters_t r = 24.0f * u::m; r <= 120.0f * u::m; r += 8.0f * u::m) {
          for (int k = 0; k < 16; ++k) {
            const radians_t a = tau * (static_cast<float> (k) / 16.0f);
            const direction_t off =
              unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
            const position_t cand_raw = moved (plan.runway.start, off, r);
            if (point_to_segment_dist (
                  cand_raw, plan.runway.start, rw_end, plan.period) <
                18.0f * u::m)
              continue;
            if (!clear_of_roads (ground, cand_raw, radius + 3.0f * u::m))
              continue;
            const position_t cand = terrain::at_elevation (
              moppe::plan (cand_raw), ground.ground (moppe::plan (cand_raw)));
            if (!dry_footprint (
                  ground, water_sheet, cand, radius + 1.5f * u::m, 1.2f * u::m))
              continue;
            const meters_t rel = footprint_relief (ground, cand, radius);
            const meters_t score = rel * 10.0f + r * 0.15f;
            if (score < best_score) {
              best_score = score;
              best_at = cand;
              found = true;
            }
          }
        }
      }

      plan.runway.taxiway_side = best_side;
      const terrain::SurfaceElevation pad_y =
        terrain::SiteEarthworks::balanced_elevation (ground.ground,
                                                     moppe::plan (best_at),
                                                     plan_dir (rw_fwd),
                                                     radius + 2.0f * u::m,
                                                     m0,
                                                     min_dry);
      plan.helipad.at = terrain::at_elevation (moppe::plan (best_at), pad_y);
      plan.helipad.forward = rw_fwd;
      plan.helipad.radius = radius;
      plan.helipad.deck_height = 0.10f * u::m;
      const Mat4 pf = structure_frame (plan.helipad.at, plan.helipad.forward);
      plan.helipad.windsock_top = position (pf.transform_point (
        Vec3 (meters_value (plan.helipad.radius) + 0.45f,
              meters_value (plan.helipad.deck_height) + 4.20f,
              0.8f)));
      plan.helipad.valid = true;

      plan.earthworks.add ({
        .center = moppe::plan (plan.helipad.at),
        .forward = plan_dir (plan.helipad.forward),
        .half_x = radius + 2.2f * u::m,
        .half_z = m0,
        .elevation = pad_y,
        .min_batter = 4.0f * u::m,
        .max_batter = 14.0f * u::m,
      });
    }

    // 7. Remote Survey Shuttle Launch Site (open flat plateau away from spawn
    // and airfield, on a level cut-and-fill concrete apron).
    {
      constexpr meters_t he = 9.5f * u::m;
      const meters_t r_min = span >= 3000.0f * u::m
                               ? 450.0f * u::m
                               : std::max (85.0f * u::m, span * 0.16f);
      const meters_t r_max = span >= 3000.0f * u::m
                               ? 1850.0f * u::m
                               : std::max (180.0f * u::m, span * 0.34f);
      const std::optional<position_t> picked =
        find_remote_pad (ground,
                         water_sheet,
                         places,
                         routes,
                         spawn,
                         r_min,
                         r_max,
                         he + 3.0f * u::m,
                         remote_avoid,
                         r_min + 0.45f * (r_max - r_min),
                         0.5f * scale_factor[one]);
      const position_t site_xz =
        picked.value_or (moved (spawn, -fwd, r_min + 25.0f * u::m));
      const terrain::SurfaceElevation pad_y =
        terrain::SiteEarthworks::balanced_elevation (ground.ground,
                                                     moppe::plan (site_xz),
                                                     plan_dir (fwd),
                                                     he + 2.0f * u::m,
                                                     he + 2.0f * u::m,
                                                     min_dry);
      plan.launch_site.at =
        terrain::at_elevation (moppe::plan (site_xz), pad_y);
      plan.launch_site.forward = fwd;
      plan.launch_site.half_extent = he;
      plan.launch_site.deck_height = 0.16f * u::m;
      plan.launch_site.pad_spot = terrain::at_elevation (
        moppe::plan (site_xz), pad_y + plan.launch_site.deck_height);
      plan.launch_site.valid = true;

      plan.earthworks.add ({
        .center = moppe::plan (plan.launch_site.at),
        .forward = plan_dir (fwd),
        .half_x = he + 2.0f * u::m,
        .half_z = he + 2.0f * u::m,
        .corner_radius = 1.5f * u::m,
        .elevation = pad_y,
        .min_batter = 4.5f * u::m,
        .max_batter = 16.0f * u::m,
      });
      remote_avoid.push_back (
        { plan.launch_site.at,
          span >= 3000.0f * u::m ? 220.0f * u::m : 70.0f * u::m });
    }

    // 8. Remote NASA LC-39A Launch Complex (broad flat open site well separated
    // from spawn, airfield, and the survey launch pad).
    {
      constexpr meters_t he = 13.0f * u::m;
      const meters_t r_min = span >= 3000.0f * u::m
                               ? 600.0f * u::m
                               : std::max (95.0f * u::m, span * 0.18f);
      const meters_t r_max = span >= 3000.0f * u::m
                               ? 2300.0f * u::m
                               : std::max (210.0f * u::m, span * 0.38f);
      const std::optional<position_t> picked =
        find_remote_pad (ground,
                         water_sheet,
                         places,
                         routes,
                         spawn,
                         r_min,
                         r_max,
                         he + 4.0f * u::m,
                         remote_avoid,
                         r_min + 0.5f * (r_max - r_min),
                         0.6f * scale_factor[one]);
      const position_t site_xz =
        picked.value_or (moved (spawn, -left, r_min + 35.0f * u::m));
      const terrain::SurfaceElevation pad_y =
        terrain::SiteEarthworks::balanced_elevation (ground.ground,
                                                     moppe::plan (site_xz),
                                                     plan_dir (fwd),
                                                     he + 2.5f * u::m,
                                                     he + 2.5f * u::m,
                                                     min_dry);
      plan.nasa_site.at = terrain::at_elevation (moppe::plan (site_xz), pad_y);
      plan.nasa_site.forward = fwd;
      plan.nasa_site.half_extent = he;
      plan.nasa_site.deck_height = 0.16f * u::m;
      plan.nasa_site.pad_spot = terrain::at_elevation (
        moppe::plan (site_xz), pad_y + plan.nasa_site.deck_height);
      plan.nasa_site.valid = true;

      plan.earthworks.add ({
        .center = moppe::plan (plan.nasa_site.at),
        .forward = plan_dir (fwd),
        .half_x = he + 2.5f * u::m,
        .half_z = he + 2.5f * u::m,
        .corner_radius = 1.8f * u::m,
        .elevation = pad_y,
        .min_batter = 5.0f * u::m,
        .max_batter = 18.0f * u::m,
      });
      remote_avoid.push_back (
        { plan.nasa_site.at,
          span >= 3000.0f * u::m ? 200.0f * u::m : 65.0f * u::m });
    }

    // 9. Remote Thematic Natural Clearings anchored into RouteGraph ways and
    // places (logging landing along a ForestTrack, highland bowl near a Meadow
    // or Pass, woodland glade near a Campsite or Trail, and high clearing near
    // a Summit or Sanctuary).
    {
      const meters_t log_min =
        span >= 3000.0f * u::m ? 240.0f * u::m : 60.0f * u::m;
      const meters_t log_max = span >= 3000.0f * u::m
                                 ? 1450.0f * u::m
                                 : std::max (140.0f * u::m, span * 0.28f);
      std::vector<position_t> track_anchors;
      if (routes) {
        for (const terrain::RouteWay& way : routes->ways) {
          if (way.tier != terrain::WayTier::ForestTrack ||
              way.points.size () < 3)
            continue;
          const std::size_t step =
            std::max<std::size_t> (1, way.points.size () / 4);
          for (std::size_t idx = step; idx + 1 < way.points.size ();
               idx += step)
            track_anchors.push_back (at_height (way.points[idx], m0));
        }
      }
      // Negative forest_bias prefers real woodland for the logging landing.
      std::optional<position_t> log_at =
        find_anchored_pad (ground,
                           water_sheet,
                           places,
                           routes,
                           spawn,
                           track_anchors,
                           log_min,
                           log_max,
                           24.0f * u::m,
                           52.0f * u::m,
                           10.0f * u::m,
                           remote_avoid,
                           -0.9f * scale_factor[one]);
      if (!log_at)
        log_at = find_remote_pad (ground,
                                  water_sheet,
                                  places,
                                  routes,
                                  spawn,
                                  log_min,
                                  log_max,
                                  10.0f * u::m,
                                  remote_avoid,
                                  log_min + 0.35f * (log_max - log_min),
                                  -0.9f * scale_factor[one]);
      if (log_at) {
        plan.logging_spot = *log_at;
        plan.logging_forward = fwd;
        plan.has_logging_spot = true;
        const position_t timber_raw = moved (*log_at, left, 13.0f * u::m);
        plan.timber_spot = terrain::at_elevation (
          moppe::plan (timber_raw), ground.ground (moppe::plan (timber_raw)));
        // Park with the rear crane facing the forest machine's rack.
        plan.timber_forward = left;
        plan.has_timber_spot = true;
        remote_avoid.push_back ({ *log_at, 90.0f * u::m });
      }
    }

    {
      const meters_t m_min =
        span >= 3000.0f * u::m ? 320.0f * u::m : 65.0f * u::m;
      const meters_t m_max = span >= 3000.0f * u::m
                               ? 1650.0f * u::m
                               : std::max (160.0f * u::m, span * 0.32f);
      std::vector<position_t> bowl_anchors;
      if (routes)
        for (const terrain::RoutePlace& rp : routes->places)
          if (rp.kind == terrain::PlaceKind::Meadow ||
              rp.kind == terrain::PlaceKind::Pass)
            bowl_anchors.push_back (at_height (rp.at, m0));
      // Open meadow/highland bowl (positive forest_bias shuns dense trees).
      std::optional<position_t> m_at =
        find_anchored_pad (ground,
                           water_sheet,
                           places,
                           routes,
                           spawn,
                           bowl_anchors,
                           m_min,
                           m_max,
                           38.0f * u::m,
                           96.0f * u::m,
                           8.0f * u::m,
                           remote_avoid,
                           0.8f * scale_factor[one]);
      if (!m_at)
        m_at = find_remote_pad (ground,
                                water_sheet,
                                places,
                                routes,
                                spawn,
                                m_min,
                                m_max,
                                8.0f * u::m,
                                remote_avoid,
                                m_min + 0.45f * (m_max - m_min),
                                0.8f * scale_factor[one]);
      if (m_at) {
        plan.monster_spot = *m_at;
        plan.monster_forward = level_dir (displacement_t (spawn - *m_at));
        plan.has_monster_spot = true;
      }
    }

    if (const auto view = plan.vehicle_garage.viewpoint)
      std::cerr << "moppe: radar seen from road at "
                << meters_value (x_of (*view)) << ", "
                << meters_value (z_of (*view)) << '\n';
    std::cerr << "moppe: base: vehicle garage at "
              << std::lround (position_value (plan.vehicle_garage.at)[0])
              << ", "
              << std::lround (position_value (plan.vehicle_garage.at)[2])
              << "; fire garage at "
              << std::lround (position_value (plan.garage.at)[0]) << ", "
              << std::lround (position_value (plan.garage.at)[2])
              << "; little house at "
              << std::lround (position_value (plan.house.building.at)[0])
              << ", "
              << std::lround (position_value (plan.house.building.at)[2])
              << "; airfield runway at "
              << std::lround (position_value (plan.runway.start)[0]) << ", "
              << std::lround (position_value (plan.runway.start)[2])
              << "; helipad at "
              << std::lround (position_value (plan.helipad.at)[0]) << ", "
              << std::lround (position_value (plan.helipad.at)[2])
              << "; launch site at "
              << std::lround (position_value (plan.launch_site.at)[0]) << ", "
              << std::lround (position_value (plan.launch_site.at)[2])
              << "; LC-39A at "
              << std::lround (position_value (plan.nasa_site.at)[0]) << ", "
              << std::lround (position_value (plan.nasa_site.at)[2]) << '\n';
    return plan;
  }

  void append_base_clearings (const TrailheadBasePlan& base,
                              PlacesPlan& places) {
    using namespace trailhead_plan_parts;
    if (base.vehicle_garage.valid) {
      const direction_t f = base.vehicle_garage.forward;
      const direction_t l = left_of (f);
      // The exterior staircase occupies the end of the apron. A walk
      // may cross in front of the bays but must go around the stringers.
      const auto stairs = moved (
        moved (
          base.vehicle_garage.at, l, vehicle_garage_half_width + .9f * u::m),
        f,
        .5f * (programming_house_balcony_front_z + garage_slab::front));
      places.clearings.push_back ({ stairs, 4.8f * u::m });
      for (const meters_t x : { -9.0f * u::m, 0.0f * u::m, 9.0f * u::m }) {
        places.clearings.push_back (
          { moved (base.vehicle_garage.at, l, x), 10.0f * u::m });
        places.clearings.push_back (
          { moved (moved (base.vehicle_garage.at, l, x), f, 7.5f * u::m),
            9.0f * u::m,
            true });
        if (!base.vehicle_garage.driveway.empty ())
          places.clearings.push_back (
            { moved (moved (base.vehicle_garage.at, l, x), f, 16.f * u::m),
              8.f * u::m,
              true });
      }
      if (!base.vehicle_garage.driveway.empty ()) {
        const auto& vg = base.vehicle_garage;
        for (auto d = 22.f * u::m; d <= bay_setback; d += 6.f * u::m)
          places.clearings.push_back (
            { moved (vg.at, f, d), 6.f * u::m, true });
        const auto mouth = moved (vg.at, f, bay_setback - 4.f * u::m);
        for (auto side : { -6.f * u::m, 6.f * u::m })
          places.clearings.push_back (
            { moved (mouth, l, side), 5.f * u::m, true });
      }
    }
    if (base.garage.valid) {
      places.clearings.push_back ({ base.garage.at, 13.5f * u::m });
      places.clearings.push_back (
        { moved (base.garage.at, base.garage.forward, 9.0f * u::m),
          8.5f * u::m,
          true });
      // Straight drive corridor out from the fire garage toward woodland.
      for (const meters_t d : { 16.0f * u::m,
                                22.0f * u::m,
                                28.0f * u::m,
                                34.0f * u::m,
                                40.0f * u::m }) {
        places.clearings.push_back (
          { moved (base.garage.at, base.garage.forward, d),
            6.0f * u::m,
            true });
      }
      if (base.garage.driveway.empty ())
        places.clearings.push_back (
          { moved (base.garage.at, base.garage.forward, 44.f * u::m),
            4.8f * u::m,
            true });
      else {
        // Clear the inside of both turns for the rear axle, overhang
        // and a view up the road before the cab enters traffic.
        const auto mouth =
          moved (base.garage.at, base.garage.forward, bay_setback - 4.f * u::m);
        for (auto side : { -6.f * u::m, 6.f * u::m })
          places.clearings.push_back (
            { moved (mouth, left_of (base.garage.forward), side),
              5.f * u::m,
              true });
      }
    }
    if (base.house.valid)
      places.clearings.push_back ({ base.house.building.at, 10.5f * u::m });
    if (base.helipad.valid)
      places.clearings.push_back ({ base.helipad.at, 15.5f * u::m });
    if (base.runway.valid) {
      for (meters_t d = -12.0f * u::m; d <= base.runway.length + 26.0f * u::m;
           d += 8.0f * u::m) {
        places.clearings.push_back (
          { moved (base.runway.start, base.runway.forward, d), 11.5f * u::m });
      }
    }
    if (base.launch_site.valid)
      places.clearings.push_back ({ base.launch_site.at, 18.0f * u::m });
    if (base.nasa_site.valid) {
      places.clearings.push_back ({ base.nasa_site.at, 32.0f * u::m });
      places.clearings.push_back (
        { moved (base.nasa_site.at, base.nasa_site.forward, 24.0f * u::m),
          20.0f * u::m });
    }
    if (base.has_harvester_spot) {
      places.clearings.push_back ({ base.harvester_spot, 8.0f * u::m });
      if (base.garage.valid) {
        const position_t meet =
          moved (base.garage.at, base.garage.forward, 24.0f * u::m);
        const position_t mid =
          position (position_value (base.harvester_spot) * 0.5f +
                    position_value (meet) * 0.5f);
        places.clearings.push_back ({ mid, 6.5f * u::m, true });
      }
    }
    if (base.has_logging_spot)
      places.clearings.push_back ({ base.logging_spot, 11.0f * u::m });
    if (base.has_timber_spot)
      places.clearings.push_back ({ base.timber_spot, 10.0f * u::m });
    if (base.has_monster_spot)
      places.clearings.push_back ({ base.monster_spot, 14.0f * u::m });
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
      const direction_t f = level_dir (forward);
      const direction_t l = left_of (f);
      const meters_t lx = (meters_value (x_of (d)) * direction_value (l)[0] +
                           meters_value (z_of (d)) * direction_value (l)[2]) *
                          u::m;
      const meters_t lz = (meters_value (x_of (d)) * direction_value (f)[0] +
                           meters_value (z_of (d)) * direction_value (f)[2]) *
                          u::m;
      return std::pair { lx, lz };
    };

    if (base.vehicle_garage.valid) {
      const auto& vg = base.vehicle_garage;
      const auto [lx, lz] = local_of (vg.at, vg.forward);
      if (lx >= garage_slab::left && lx <= garage_slab::right &&
          lz >= garage_slab::back && lz <= garage_slab::lip) {
        raise (terrain::surface_elevation_point (
          y_of (vg.at) + garage_slab::height (vg.floor_height, lz)));
      }
    }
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
      if (const auto height = farmhouse_floor (lx, lz))
        raise (terrain::surface_elevation_point (y_of (base.house.building.at) +
                                                 *height));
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
    if (base.launch_site.valid) {
      const auto [lx, lz] =
        local_of (base.launch_site.at, base.launch_site.forward);
      if (abs (lx) <= base.launch_site.half_extent &&
          abs (lz) <= base.launch_site.half_extent) {
        raise (terrain::surface_elevation_point (
          position_value (base.launch_site.at)[1] * u::m +
          base.launch_site.deck_height));
      }
    }
    if (base.nasa_site.valid) {
      const auto [lx, lz] =
        local_of (base.nasa_site.at, base.nasa_site.forward);
      if (abs (lx) <= base.nasa_site.half_extent &&
          abs (lz) <= base.nasa_site.half_extent) {
        raise (terrain::surface_elevation_point (
          position_value (base.nasa_site.at)[1] * u::m +
          base.nasa_site.deck_height));
      }
    }
    return out;
  }

  std::vector<IndoorRoom> base_rooms (const TrailheadBasePlan& base) {
    using namespace trailhead_plan_parts;
    std::vector<IndoorRoom> rooms;
    if (base.garage.valid) {
      const direction_t f = level_dir (base.garage.forward);
      rooms.push_back ({
        .centre = base.garage.at,
        .x = left_of (f),
        .half_x = garage_half_width - 0.35f * u::m,
        .half_z = garage_half_depth - 0.35f * u::m,
        .floor = base.garage.floor_height,
        .ceiling = garage_wall_height - 0.15f * u::m,
      });
    }
    if (base.vehicle_garage.valid) {
      const direction_t f = level_dir (base.vehicle_garage.forward);
      rooms.push_back ({
        .centre = base.vehicle_garage.at,
        .x = left_of (f),
        .half_x = vehicle_garage_half_width - 0.35f * u::m,
        .half_z = vehicle_garage_half_depth - 0.35f * u::m,
        .floor = base.vehicle_garage.floor_height,
        .ceiling = vehicle_garage_wall_height - 0.15f * u::m,
      });
      // Second-story Programming House loft directly above the 5-bay garage.
      rooms.push_back ({
        .centre = base.vehicle_garage.at,
        .x = left_of (f),
        .half_x = programming_house_half_width,
        .half_z = programming_house_half_depth,
        .floor = programming_house_floor_y,
        .ceiling = programming_house_roof_y - .44f * u::m,
        .cutaway = true,
      });
    }
    if (base.house.valid) {
      const direction_t f = level_dir (base.house.building.forward);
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

  std::optional<ComputerStationKind>
  programming_house_station_at (const TrailheadBasePlan& base,
                                const position_t& feet) {
    using namespace trailhead_plan_parts;
    if (!base.vehicle_garage.valid)
      return std::nullopt;
    const VehicleGaragePlan& vg = base.vehicle_garage;
    const position_t near_vg =
      x_of (base.period) > 1.0f * u::m && z_of (base.period) > 1.0f * u::m
        ? terrain::nearest_image (vg.at, feet, base.period)
        : vg.at;
    const direction_t fwd = level_dir (vg.forward);
    const direction_t left = left_of (fwd);
    const displacement_t rel =
      quantity_cast<isq::displacement> (feet - near_vg);
    const Vec3 rv = displacement_value (rel);
    const meters_t lx = dot (rv, direction_value (left)) * u::m;
    const meters_t ly = rv[1] * u::m;
    const meters_t lz = dot (rv, direction_value (fwd)) * u::m;

    // Rooftop radar deck check (when standing beside any of the 3 radar
    // towers).
    if (abs (ly - programming_house_roof_deck_y) <= 1.3f * u::m &&
        abs (lx) <= vehicle_garage_half_width + 0.5f * u::m &&
        abs (lz) <= programming_house_balcony_front_z + 0.5f * u::m) {
      for (const meters_t rx : programming_house_radar_x) {
        const meters_t d =
          libm::hypot (lx - rx, lz - programming_house_radar_z);
        if (d <= 3.6f * u::m)
          return ComputerStationKind::radar;
      }
      return std::nullopt;
    }

    // Second-story Programming House interior floor check.
    if (abs (ly - programming_house_floor_y) > 1.25f * u::m)
      return std::nullopt;
    if (abs (lx) > programming_house_half_width + 0.4f * u::m ||
        abs (lz) > programming_house_half_depth + 0.4f * u::m)
      return std::nullopt;

    struct StationSpot {
      meters_t x;
      meters_t z;
      ComputerStationKind kind;
    };
    constexpr std::array<StationSpot, 19> stations { {
      // Zone A: Front panoramic window coding row (6 workstations).
      { -8.95f * u::m, 2.80f * u::m, ComputerStationKind::coding },
      { -5.55f * u::m, 3.48f * u::m, ComputerStationKind::coding },
      { -2.85f * u::m, 3.48f * u::m, ComputerStationKind::coding },
      { -0.15f * u::m, 3.48f * u::m, ComputerStationKind::coding },
      { 2.55f * u::m, 3.48f * u::m, ComputerStationKind::coding },
      { 5.25f * u::m, 3.05f * u::m, ComputerStationKind::coding },
      // Zone B: Center back-to-back coding island (6 workstations).
      { -5.40f * u::m, 0.95f * u::m, ComputerStationKind::coding },
      { -1.60f * u::m, 0.95f * u::m, ComputerStationKind::coding },
      { 2.20f * u::m, 0.95f * u::m, ComputerStationKind::coding },
      { -5.40f * u::m, 0.05f * u::m, ComputerStationKind::coding },
      { -1.60f * u::m, 0.05f * u::m, ComputerStationKind::coding },
      { 2.20f * u::m, 0.05f * u::m, ComputerStationKind::coding },
      // Zone C: Back Mission Control & Radar Telemetry row (4 workstations).
      { -5.25f * u::m, -3.05f * u::m, ComputerStationKind::radar },
      { -1.85f * u::m, -3.05f * u::m, ComputerStationKind::radar },
      { 1.55f * u::m, -3.05f * u::m, ComputerStationKind::radar },
      { 4.95f * u::m, -3.05f * u::m, ComputerStationKind::radar },
      // Zone E: Giant 8.3 m Mission Control & Radar Wall Dashboard.
      { -3.00f * u::m, -4.10f * u::m, ComputerStationKind::radar },
      { 0.00f * u::m, -4.10f * u::m, ComputerStationKind::radar },
      { 3.00f * u::m, -4.10f * u::m, ComputerStationKind::radar },
    } };

    std::optional<ComputerStationKind> best;
    meters_t best_d = 2.45f * u::m;
    for (const StationSpot& s : stations) {
      const meters_t d = libm::hypot (lx - s.x, lz - s.z);
      if (d < best_d) {
        best_d = d;
        best = s.kind;
      }
    }
    return best;
  }
}
