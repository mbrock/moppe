#include <moppe/game/rail_route.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/parallel.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace moppe::game {
  namespace rail_route {
    using terrain::SurfaceElevation;
    constexpr meters_t track_bed = 1.f * u::m;
    constexpr meters_t target_max = 12.f * u::m;
    constexpr meters_t infinity = 1e20f * u::m;

    // Price the survey in equivalent metres of track. One column is
    // about 80 m forward, one row half that to the side. Try both ways
    // round the world, always advancing (no self-intersections).
    struct Cell {
      SurfaceElevation level {};
      meters_t access = 350.0f * u::m;
      meters_t detour_penalty {};
      bool wet = false;
    };

    struct Survey {
      bool north;
      meters_t span, width;
      int n;
      meters_t step, pitch;
      std::vector<Cell> cells;
      int start = 0, row = 0;
      meters_t cost = infinity;
      std::vector<int> route;

      plan_position_t point (meters_t x, meters_t y) const {
        return north ? plan_position (y, x) : plan_position (x, y);
      }

      Cell& cell (int x, int y) {
        return cells[((x + n) % n) * 2 * n + (y + 2 * n) % (2 * n)];
      }

      std::pair<int, int> index (plan_position_t p) const {
        return {
          std::lround (
            ((north ? z_of (p) : x_of (p)) / step).numerical_value_in (one)),
          std::lround (
            ((north ? x_of (p) : z_of (p)) / pitch).numerical_value_in (one))
        };
      }

      Survey (const WorldGround& ground, const BusLine& bus, bool vertical)
          : north (vertical),
            span (north ? z_of (ground.period ()) : x_of (ground.period ())),
            width (north ? x_of (ground.period ()) : z_of (ground.period ())),
            n (std::clamp (int (meters_value (span) / 80), 16, 512)),
            step (span / n), pitch (width / (2 * n)), cells (2 * n * n) {
        // Prefer the settled corridor, without tracing the highway.
        auto mark = [&] (plan_position_t p, meters_t penalty) {
          const auto [x, y] = index (p);
          for (int i = x - 3; i <= x + 3; ++i)
            for (int j = y - 6; j <= y + 6; ++j) {
              auto& d = cell (i, j).access;
              d = std::min (d,
                            penalty + length (point (i * step, j * pitch) - p));
            }
        };
        for (const auto& road : ground.generated.roads ().roads) {
          if (road.kind != terrain::Road::Kind::Road)
            continue;
          plan_position_t last {};
          for (const auto& p : road.points) {
            if (&p != &road.points.front () && length (p - last) < 20.0f * u::m)
              continue;
            last = p;
            mark (terrain::wrap (p, ground.period ()),
                  road.loop || road.tier == terrain::WayTier::Highway
                    ? 0.0f * u::m
                    : 45.0f * u::m);
          }
        }
        for (const auto& stop : bus.stops ())
          mark (plan_position (
                  terrain::torus_plan_value (terrain::plan (stop.sign))),
                -60.0f * u::m);

        // Anchor the straight join in navigable water, preferably a
        // short crossing at sea level with low banks on either side.
        std::vector<meters_t> scores (cells.size ());
        // Every remote cell asks how far each stop is. Square that
        // distance an axis at a time, so a column only adds and compares.
        const auto stops = bus.stops ();
        const auto offset = [&] (std::size_t stop, meters_t x, meters_t y) {
          return terrain::torus_offset (
            point (x, y), terrain::plan (stops[stop].sign), ground.period ());
        };
        const auto along = [&] (const plan_displacement_t& d) {
          return north ? z_of (d) : x_of (d);
        };
        const auto across = [&] (const plan_displacement_t& d) {
          return north ? x_of (d) : z_of (d);
        };
        std::vector<square_meters_t> rows (stops.size () * 2 * n);
        for (std::size_t k = 0; k < stops.size (); ++k)
          for (int j = 0; j < 2 * n; ++j) {
            const auto d = across (offset (k, {}, j * pitch));
            rows[k * 2 * n + j] = d * d;
          }
        const auto price_column = [&] (int i) {
          std::vector<square_meters_t> nearest (2 * n, infinity * infinity);
          for (std::size_t k = 0; k < stops.size (); ++k) {
            const auto d = along (offset (k, i * step, {}));
            const square_meters_t column = d * d;
            const auto* row = &rows[k * 2 * n];
            for (int j = 0; j < 2 * n; ++j)
              nearest[j] = std::min (nearest[j], column + row[j]);
          }
          for (int j = 0; j < 2 * n; ++j) {
            const auto p = point (i * step, j * pitch);
            auto& c = cell (i, j);
            const auto h = ground.elevation (p), w = ground.still_water (p);
            // Outside the highway corridor, keep a gradient towards
            // transfers rather than treating all remote valleys alike.
            if (c.access >= 350.0f * u::m && !stops.empty ())
              c.access += 0.28f * meters_t (sqrt (nearest[j]));
            c.level = std::max (h, w);
            c.wet = w >= h;
            auto score = c.access + (c.wet ? 600.0f * u::m : 0.0f * u::m);
            if (w > h + 1.5f * u::m) {
              bool open = true;
              for (int k : { -3, -2, -1, 1, 2, 3 })
                if (ground.water_depth (point (i * step + k * 12.0f * u::m,
                                               j * pitch)) < 1.0f * u::m)
                  open = false;
              if (open) {
                score = c.access - 2000.0f * u::m;
                if (w <= terrain::surface_elevation_point (
                           ground.world.water_level) +
                           0.1f * u::m)
                  score -= 100.0f * u::m;
                for (int side : { -1, 1 }) {
                  const auto bank = ground.elevation (
                    point (i * step + side * 150.0f * u::m, j * pitch));
                  score +=
                    bank < w
                      ? 150.0f * u::m
                      : 8 * meters_t (quantity_cast<isq::height> (bank - w));
                }
              }
            }
            scores[i * 2 * n + j] = score;
          }
        };
        parallel_chunks (n, 8, [&] (std::size_t begin, std::size_t end) {
          for (auto i = begin; i < end; ++i)
            price_column (static_cast<int> (i));
        });
        const int best = std::ranges::min_element (scores) - scores.begin ();
        start = best / (2 * n);
        row = best % (2 * n);
      }

      // Shortest path in the strip from the anchor to its next copy.
      // Keep the incoming heading in the state: change it at most one
      // notch a column, and arrive and depart dead ahead.
      void solve () {
        const int stride = (2 * n + 1) * 5;
        std::vector<meters_t> prev (stride, infinity), next (stride);
        std::vector<signed char> parent ((n + 1) * stride);
        auto key = [this] (int j, int d) { return 5 * (n + j) + 2 + d; };
        prev[key (0, 0)] = 0.0f * u::m;
        for (int i = 1; i <= n; ++i) {
          std::ranges::fill (next, infinity);
          const int reach = 2 * std::min (i - 1, n - i);
          for (int j = -reach; j <= reach; ++j) {
            const auto& c = cell (start + i, row + j);
            for (int d = -2; d <= 2; ++d) {
              if (std::abs (j - d) > n)
                continue;
              const auto& a = cell (start + i - 1, row + j - d);
              const meters_t run = length (plan_displacement (step, d * pitch));
              const meters_t rise =
                quantity_cast<isq::height> (abs (c.level - a.level));
              // Leave grade in reserve for ridges between survey points.
              // Nearness to a bus stop cannot justify a mountain crossing.
              const meters_t price =
                run + 10 * rise + c.detour_penalty +
                250 * std::max (0.0f * u::m, rise - 0.025f * run) +
                0.12f * std::min (c.access, 500.f * u::m) +
                (c.wet ? 2.5f * run : 0.0f * u::m);
              for (int h = std::max (-2, d - 1); h <= std::min (2, d + 1);
                   ++h) {
                const auto trial = prev[key (j - d, h)] + price +
                                   (h == d ? 0.0f * u::m : 0.45f * step);
                if (trial < next[key (j, d)]) {
                  next[key (j, d)] = trial;
                  parent[i * stride + key (j, d)] = h;
                }
              }
            }
          }
          prev.swap (next);
        }
        cost = prev[key (0, 0)];
        route.resize (n);
        int j = 0, d = 0;
        for (int i = n; i > 0; --i) {
          int h = parent[i * stride + key (j, d)];
          j -= d;
          route[i - 1] = row + j;
          d = h;
        }
      }

      // Periodic uniform cubic B-spline. Only the transverse coordinate
      // needs smoothing; equal advances let us bound the vertical grade
      // conservatively even around a curve.
      terrain::Road alignment (const WorldGround& ground, meters_t& peak) {
        terrain::Road line;
        line.loop = true;
        const int pieces = std::ceil (meters_value (step) / 2.0f);
        const meters_t dx = step / pieces;
        const int count = n * pieces;
        std::vector<SurfaceElevation> floor (count), surface (count),
          land_only (count);
        std::vector<bool> wet_or_road (count, false);
        const auto& roads = ground.generated.road_surface ();
        for (int k = 0; k < count; ++k) {
          const int i = k / pieces;
          const auto t = static_cast<float> (k % pieces) / pieces;
          const auto a = route[(i + n - 1) % n], b = route[i],
                     c = route[(i + 1) % n], d = route[(i + 2) % n];
          const auto y = (a + 4 * b + c +
                          t * (3 * (c - a) + t * (3 * (a - 2 * b + c) +
                                                  t * (d - a + 3 * (b - c))))) /
                         6;
          const auto p = point (start * step + k * dx, y * pitch);
          line.points.push_back (p);
          auto h = ground.elevation (p) + track_bed;
          for (int side : { -1, 0, 1 }) {
            const auto q = p + (point (0.0f * u::m, side * 3.0f * u::m) -
                                plan_position_t {});
            const auto land = ground.elevation (q);
            const auto water = ground.still_water (q);
            if (side == 0) {
              surface[k] = std::max (land, water);
              land_only[k] = land;
            }
            h = std::max (h, land + track_bed);
            // The movable span needs at least 8 m above the ferry.
            if (water >= land) {
              h = std::max (h, water + 8.5f * u::m);
              wet_or_road[k] = true;
            }
            const auto road = roads.nearest (q);
            if (road.found && road.kind == terrain::Road::Kind::Road &&
                abs (road.across) <
                  road.half_width + road.shoulder + 2.0f * u::m) {
              h = std::max (h, road.centre + 7.5f * u::m);
              wet_or_road[k] = true;
            }
          }
          floor[k] = h;
        }
        // Civil-engineering railway tunnel pass: bore cleanly through steep
        // ridges when climbing over them would force heavy grades or flanking
        // viaducts, keeping stations, bridges, and road crossings clear.
        std::vector<bool> tunneled (count, false);
        std::vector<terrain::RoadTunnel> planned_tunnels;
        {
          constexpr meters_t min_bore = 90.0f * u::m;
          constexpr meters_t max_bore = 1100.0f * u::m;
          constexpr meters_t anchor_guard = 150.0f * u::m;
          constexpr meters_t min_spacing = 800.0f * u::m;
          constexpr meters_t min_peak_cover = 11.0f * u::m;
          constexpr meters_t min_peak_above_portals = 8.5f * u::m;
          constexpr meters_t min_mid_cover = 6.0f * u::m;
          constexpr meters_t min_shoulder_cover = 3.5f * u::m;
          constexpr grade_t max_rail_grade = 0.024f * grade[one];
          struct RailCand {
            int a = 0;
            int b = 0;
            meters_t score {};
          };
          const int anchor_k = std::max (
            4, int (std::ceil ((anchor_guard / dx).numerical_value_in (one))));
          const int step_k =
            std::max (1, int (std::lround (20.0f / meters_value (dx))));
          const int min_dk = std::max (
            4, int (std::ceil ((min_bore / dx).numerical_value_in (one))));
          const int max_dk = std::min (
            count / 6,
            int (std::floor ((max_bore / dx).numerical_value_in (one))));
          const int spacing_k = std::max (
            1, int (std::ceil ((min_spacing / dx).numerical_value_in (one))));
          std::vector<RailCand> cands;
          for (int a = anchor_k; a + min_dk < count - anchor_k; a += step_k) {
            if (wet_or_road[a])
              continue;
            const SurfaceElevation ha = floor[a];
            meters_t surf_climb = 0.0f * u::m;
            SurfaceElevation max_surf = ha;
            for (int b = a + 1; b <= std::min (a + max_dk, count - anchor_k);
                 ++b) {
              surf_climb +=
                quantity_cast<isq::length> (abs (floor[b] - floor[b - 1]));
              max_surf = std::max (max_surf, floor[b]);
              if (b - a < min_dk || (b - a) % step_k != 0)
                continue;
              if (wet_or_road[b])
                continue;
              const meters_t bore_len = static_cast<float> (b - a) * dx;
              const SurfaceElevation hb = floor[b];
              const meters_t end_diff =
                quantity_cast<isq::length> (abs (hb - ha));
              const grade_t bore_grade =
                (end_diff / bore_len).numerical_value_in (one) * grade[one];
              if (bore_grade > max_rail_grade)
                continue;
              const meters_t ridge_excess =
                std::max (0.0f * u::m,
                          meters_t (quantity_cast<isq::length> (
                            max_surf - std::max (ha, hb))));
              const meters_t climb_saved =
                std::max (0.0f * u::m, surf_climb - end_diff);
              const meters_t surf_cost =
                16.0f * ridge_excess + 10.0f * climb_saved;
              const meters_t bore_cost = 170.0f * u::m + 0.55f * bore_len;
              if (surf_cost <= bore_cost)
                continue;
              const int probe_step =
                std::max (1, int (std::lround (10.0f / meters_value (dx))));
              meters_t peak_cover = 0.0f * u::m;
              meters_t mid_min = 1e6f * u::m;
              meters_t cov_a = 0.0f * u::m;
              meters_t cov_b = 0.0f * u::m;
              bool ok = true;
              for (int k = a + probe_step; k < b; k += probe_step) {
                const blend_weight_t u_w =
                  (static_cast<float> (k - a) / static_cast<float> (b - a)) *
                  blend_weight[one];
                const SurfaceElevation bore_h = lerp (ha, hb, u_w);
                const meters_t cover =
                  quantity_cast<isq::length> (land_only[k] - bore_h);
                if (cover < -0.5f * u::m) {
                  ok = false;
                  break;
                }
                if (wet_or_road[k] && cover < 10.0f * u::m) {
                  ok = false;
                  break;
                }
                peak_cover = std::max (peak_cover, cover);
                if (u_w >= 0.22f * blend_weight[one] &&
                    u_w <= 0.78f * blend_weight[one])
                  mid_min = std::min (mid_min, cover);
                if (u_w >= 0.10f * blend_weight[one] &&
                    u_w <= 0.22f * blend_weight[one])
                  cov_a = std::max (cov_a, cover);
                if (u_w >= 0.78f * blend_weight[one] &&
                    u_w <= 0.90f * blend_weight[one])
                  cov_b = std::max (cov_b, cover);
              }
              if (!ok || peak_cover < min_peak_cover ||
                  ridge_excess < min_peak_above_portals ||
                  mid_min < min_mid_cover || cov_a < min_shoulder_cover ||
                  cov_b < min_shoulder_cover)
                continue;
              const meters_t score = (surf_cost - bore_cost) +
                                     6.0f * ridge_excess + 3.0f * peak_cover;
              cands.push_back ({ a, b, score });
            }
          }
          std::ranges::sort (cands, [] (const RailCand& x, const RailCand& y) {
            if (x.score != y.score)
              return x.score > y.score;
            return x.a < y.a;
          });
          std::vector<RailCand> chosen;
          for (const RailCand& c : cands) {
            if (chosen.size () >= 8)
              break;
            bool overlaps = false;
            for (const RailCand& k : chosen)
              if (c.a <= k.b + spacing_k && k.a <= c.b + spacing_k) {
                overlaps = true;
                break;
              }
            if (overlaps)
              continue;
            chosen.push_back (c);
            const SurfaceElevation ha = floor[c.a];
            const SurfaceElevation hb = floor[c.b];
            for (int k = c.a + 1; k < c.b; ++k) {
              const blend_weight_t u_w = (static_cast<float> (k - c.a) /
                                          static_cast<float> (c.b - c.a)) *
                                         blend_weight[one];
              floor[k] = lerp (ha, hb, u_w);
              tunneled[k] = true;
            }
            planned_tunnels.push_back ({ static_cast<std::uint32_t> (c.a),
                                         static_cast<std::uint32_t> (c.b) });
          }
        }
        // Two laps in each direction carry the 4% grade through the seam.
        for (int sign : { -1, 1 })
          for (int k = 0; k < 2 * count; ++k) {
            const int i = (2 * count + sign * k) % count;
            floor[i] = std::max (
              floor[i], floor[(i + count - sign) % count] - 0.04f * dx);
          }
        const int radius =
          std::min (count - 1, int (20.0f / meters_value (dx)));
        for (int i = 0; i < count; ++i) {
          terrain::ElevationChange delta {};
          for (int j = -radius; j <= radius; ++j)
            delta += floor[(i + count + j) % count] - floor[i];
          // Ease dips without cutting into the clearance at a crest.
          line.heights.push_back (
            std::max (floor[i], floor[i] + delta / (2 * radius + 1)));
          const meters_t gap =
            quantity_cast<isq::height> (line.heights.back () - surface[i]);
          peak = std::max (peak, gap);
          if (gap > target_max) {
            // Discourage both survey points bounding this high span.
            const int j = i / pieces;
            for (int k : { j, (j + 1) % n }) {
              auto& penalty = cell (start + k, route[k]).detour_penalty;
              penalty = std::max (penalty, 250 * (gap - target_max));
            }
          }
        }
        // Trim each tunnel inward so both portals meet the hillside right at
        // track level (>= 0.25 m cover, avoiding both floating viaduct portals
        // and buried open-air approach track), then keep substantial bores.
        for (terrain::RoadTunnel t : planned_tunnels) {
          constexpr meters_t portal_embed = 0.25f * u::m;
          while (t.first + 2 < t.last &&
                 quantity_cast<isq::length> (
                   land_only[t.first] - line.heights[t.first]) < portal_embed)
            ++t.first;
          while (t.last > t.first + 2 &&
                 quantity_cast<isq::length> (
                   land_only[t.last] - line.heights[t.last]) < portal_embed)
            --t.last;
          if (static_cast<float> (t.last - t.first) * dx < 75.0f * u::m)
            continue;
          meters_t peak_c = 0.0f * u::m;
          meters_t mid_c = 1e6f * u::m;
          for (std::uint32_t k = t.first + 1; k < t.last; ++k) {
            const meters_t cov =
              quantity_cast<isq::length> (land_only[k] - line.heights[k]);
            peak_c = std::max (peak_c, cov);
            const blend_weight_t u_w = (static_cast<float> (k - t.first) /
                                        static_cast<float> (t.last - t.first)) *
                                       blend_weight[one];
            if (u_w >= 0.25f * blend_weight[one] &&
                u_w <= 0.75f * blend_weight[one])
              mid_c = std::min (mid_c, cov);
          }
          if (peak_c >= 7.5f * u::m && mid_c >= 4.0f * u::m)
            line.tunnels.push_back (t);
        }
        std::ranges::sort (line.tunnels, {}, &terrain::RoadTunnel::first);
        return line;
      }
    };

    struct Site {
      int index;
      BusStop stop;
      meters_t rural, city;
    };

    BusLine stations (Survey& survey,
                      const WorldGround& ground,
                      const PlacesPlan& places,
                      const BusLine& bus,
                      terrain::Road line) {
      const int count = line.points.size ();
      const auto period = ground.period ();
      const auto lap =
        survey.point (survey.span, 0.0f * u::m) - plan_position_t {};
      // Keep railway stations well clear of rock tunnel bores and portals.
      std::vector<bool> near_tunnel (count, false);
      const int station_guard = std::max (
        16,
        int (std::ceil (130.0f /
                        std::max (1.0f, meters_value (survey.step) / 40.0f))));
      for (const terrain::RoadTunnel& t : line.tunnels) {
        const int lo = std::max (0, static_cast<int> (t.first) - station_guard);
        const int hi =
          std::min (count - 1, static_cast<int> (t.last) + station_guard);
        for (int k = lo; k <= hi; ++k)
          near_tunnel[k] = true;
      }
      const auto consider = [&] (int i) -> std::optional<Site> {
        if (near_tunnel[i])
          return {};
        const auto p = line.points[i];
        const auto f = direction_of (line.points[i + 1] - line.points[i - 1]);
        const auto& v = f.numerical_value_ref_in (one);
        const auto left = plan_unit_direction (Vec2 (v.z (), -v.x ()));
        const auto sign = p + along (left, 10.0f * u::m);
        const auto h = ground.elevation (sign);
        if (ground.still_water (sign) >= h - 0.6f * u::m ||
            ground.on_road (sign, 3.0f * u::m, true) ||
            !ground.open (sign, 2.0f * u::m, 0.7f * u::m))
          return {};
        meters_t room = 160.0f * u::m;
        for (const auto& clearing : places.clearings)
          room = std::min (room,
                           length (terrain::torus_offset (
                             sign, plan (clearing.centre), period)) -
                             clearing.radius);
        if (room < 10.0f * u::m)
          return {};
        const auto [x, y] = survey.index (sign);
        const auto access = survey.cell (x, y).access;
        const meters_t climb = quantity_cast<isq::height> (line.heights[i] - h);
        // Roads and stops share the survey's coarse access field. Once the
        // track is fixed, favor a short walk to an actual bus stop. The
        // benefit ends at 600 m and never relaxes the siting constraints.
        meters_t walk = 600.0f * u::m;
        for (const auto& stop : bus.stops ())
          walk = std::min (walk,
                           length (terrain::torus_offset (
                             sign, terrain::plan (stop.sign), period)));
        const meters_t rural = 20 * abs (climb - track_bed) + 0.1f * access +
                               0.25f * (walk - 600.0f * u::m);
        // A town needs whole blocks of dry, buildable land, not just
        // enough for a flight of stairs on the lip of a ravine.
        meters_t city = rural + 0.5f * access + 2 * (160.0f * u::m - room);
        for (int a = -2; a <= 2; ++a)
          for (int b = -2; b <= 2; ++b) {
            auto q =
              sign + plan_displacement (a * 45.0f * u::m, b * 45.0f * u::m);
            const auto level = ground.elevation (q);
            city += quantity_cast<isq::height> (abs (level - h));
            if (ground.still_water (q) >= level - 0.6f * u::m)
              city += 25.0f * u::m;
          }
        BusStop stop;
        stop.sign = terrain::at_elevation (p + along (left, 5.f * u::m),
                                           line.heights[i] + 1.f * u::m)
                      .point_for (terrain::torus_origin, period);
        stop.forward = unit_direction (Vec3 (v.x (), 0, v.z ()));
        return Site { i, stop, rural, city };
      };
      std::vector<std::optional<Site>> considered ((count + 1) / 4);
      parallel_chunks (
        considered.size (), 64, [&] (std::size_t begin, std::size_t end) {
          for (auto k = begin; k < end; ++k)
            considered[k] = consider (1 + 4 * static_cast<int> (k));
        });
      std::vector<Site> sites;
      for (auto& site : considered)
        if (site)
          sites.push_back (std::move (*site));

      // Slide four disjoint catchments together, so the best pair of
      // cities still leaves room for a country halt on each run.
      meters_t best = infinity;
      std::array<const Site*, 4> chosen {};
      for (int phase = 0; phase < 16; ++phase) {
        std::array<const Site*, 4> trial {};
        meters_t sum {};
        for (int j = 0; j < 4; ++j) {
          const int centre = (phase + 8 * j) % 32 * count / 32;
          meters_t low = infinity;
          for (const auto& site : sites) {
            const int d = std::abs (site.index - centre);
            if (std::min (d, count - d) > count / 10)
              continue;
            const auto score = j % 2 ? site.rural : site.city;
            if (score < low) {
              trial[j] = &site;
              low = score;
            }
          }
          if (!trial[j]) {
            sum = infinity;
            break;
          }
          sum += low;
        }
        if (sum < best) {
          best = sum;
          chosen = trial;
        }
      }
      if (best == infinity)
        return {};

      // Put Central at the origin of the timetable. Lift the wrapped
      // tail into the next copy and measure distance exactly as BusLine.
      const int first = chosen[0]->index;
      std::rotate (
        line.points.begin (), line.points.begin () + first, line.points.end ());
      std::rotate (line.heights.begin (),
                   line.heights.begin () + first,
                   line.heights.end ());
      for (int i = count - first; i < count; ++i)
        line.points[i] += lap;
      line.points.push_back (line.points.front () + lap);
      line.heights.push_back (line.heights.front ());
      // Remap tunnel station indices into the rotated loop frame (since
      // `first` is kept >= 130 m clear of every tunnel, no bore wraps index 0).
      std::vector<terrain::RoadTunnel> rotated_tunnels;
      for (const terrain::RoadTunnel& t : line.tunnels) {
        const int a = (static_cast<int> (t.first) - first + count) % count;
        const int b = (static_cast<int> (t.last) - first + count) % count;
        if (a < b)
          rotated_tunnels.push_back (
            { static_cast<std::uint32_t> (a), static_cast<std::uint32_t> (b) });
      }
      std::ranges::sort (rotated_tunnels, {}, &terrain::RoadTunnel::first);
      line.tunnels = std::move (rotated_tunnels);
      constexpr const char* names[] = {
        "Sundköping Central", "Björkheden", "Ålstad Central", "Lindås"
      };
      std::vector<BusStop> stops;
      meters_t distance {};
      int i = 0;
      for (auto site : chosen) {
        for (; i < (site->index - first + count) % count; ++i) {
          const auto d = line.points[i + 1] - line.points[i];
          distance +=
            std::hypot (plan_value (d).x (), plan_value (d).z ()) * u::m;
        }
        auto stop = site->stop;
        stop.name = names[stops.size ()];
        stop.along = distance;
        stops.push_back (stop);
      }
      return BusLine (line, std::move (stops), period, BusLine::Service::rail);
    }
  }

  BusLine plan_rail_route (const WorldGround& ground,
                           const PlacesPlan& places,
                           const BusLine& bus) {
    if (std::min (x_of (ground.period ()), z_of (ground.period ())) <=
        0.0f * u::m)
      return {};
    // Try the cheaper direction first. If a valley needs a tall span,
    // try a detour and the other direction before accepting it. Never
    // cut through a hillside or break the grade limit to meet the target.
    struct Proposal {
      meters_t peak {};
      BusLine line;
    };
    struct Direction {
      meters_t cost = rail_route::infinity;
      std::vector<Proposal> proposals;
    };
    // Most worlds need both directions, so survey them side by side.
    std::array<Direction, 2> directions;
    parallel_chunks (2, 1, [&] (std::size_t begin, std::size_t end) {
      for (auto i = begin; i < end; ++i) {
        rail_route::Survey survey (ground, bus, i == 1);
        survey.solve ();
        directions[i].cost = survey.cost;
        auto lowest_peak = rail_route::infinity;
        for (int attempt = 0; attempt < 2; ++attempt) {
          if (attempt)
            survey.solve ();
          meters_t peak {};
          auto track = survey.alignment (ground, peak);
          if (peak >= lowest_peak)
            continue;
          auto line = rail_route::stations (
            survey, ground, places, bus, std::move (track));
          if (line.empty ())
            continue;
          lowest_peak = peak;
          directions[i].proposals.push_back ({ peak, std::move (line) });
          if (peak <= rail_route::target_max)
            break;
        }
      }
    });
    if (directions[0].cost > directions[1].cost)
      std::swap (directions[0], directions[1]);
    BusLine best;
    meters_t lowest_peak = rail_route::infinity;
    for (auto& direction : directions)
      for (auto& [peak, line] : direction.proposals) {
        if (peak >= lowest_peak)
          continue;
        if (peak <= rail_route::target_max)
          return std::move (line);
        lowest_peak = peak;
        best = std::move (line);
      }
    return best;
  }
}
