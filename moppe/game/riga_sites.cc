#include <moppe/game/riga_sites.hh>

#include <moppe/environment.hh>
#include <moppe/game/places.hh>
#include <moppe/game/site_trail.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/shared/riga_model.hh>
#include <moppe/shared/waterworks.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/site_earthworks.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <memory>

namespace moppe::game {
  namespace riga_survey {
    using namespace riga_model;
    using terrain::SiteEarthworks;
    using terrain::SurfaceElevation;
    constexpr auto m = u::m;
    constexpr auto infinity = std::numeric_limits<float>::max () * m;

    // The daylight model and map both measure north along -Z. Preserve
    // the real compass bearings, including the survey grid convergence.
    plan_direction_t river_view () {
      return plan_unit_direction (Vec2 (-.9768085f, -.2141148f));
    }

    plan_direction_t garden_view () {
      return plan_unit_direction (Vec2 (-.0020845f, .99999783f));
    }

    // Keep the house facing the afternoon sun, even on a bend.
    auto western_banks () {
      return std::array {
        plan_unit_direction (Vec2 (-1.f, 0.f)),
        plan_unit_direction (Vec2 (-.98480775f, .17364818f)),
        plan_unit_direction (Vec2 (-.93969262f, -.34202014f)),
        plan_unit_direction (Vec2 (-.8660254f, -.5f)),
      };
    }

    plan_direction_t side (plan_direction_t f) {
      const auto& v = plan_value (f);
      return plan_unit_direction (Vec2 (v.z (), -v.x ()));
    }

    direction_t level (plan_direction_t f) {
      return unit_direction (lift (plan_value (f), 0.f));
    }

    // Translate the kit as a whole; at a joint, change heading while
    // keeping the same point on the preceding segment.
    struct Basis {
      plan_position_t origin;
      plan_direction_t f;

      plan_position_t point (meters_t x, meters_t z) const {
        return origin + along (side (f), x) + along (f, z);
      }

      plan_position_t point (displacement_t pivot) const {
        return point (x_of (pivot), z_of (pivot));
      }

      Basis bend (displacement_t pivot, grade_t tangent) const {
        const auto turn = plan_unit_direction (
          normalized (plan_value (f) - plan_value (side (f)) *
                                         tangent.numerical_value_in (one)));
        return { point (pivot) - along (turn, z_of (pivot)) -
                   along (side (turn), x_of (pivot)),
                 turn };
      }

      RigaFrame frame (displacement_t pivot, SurfaceElevation h) const {
        return { terrain::at_elevation (point (pivot), h), level (f) };
      }
    };

    // Coordinates in a kit's own survey frame, including a walkable
    // margin around the occupied parts of this parcel.
    struct Plot {
      Basis basis;
      meters_t x, z, hx, hz;

      plan_position_t centre () const {
        return basis.point (x, z);
      }

      template <class Check>
      bool grid (meters_t pitch, const Check& check) const {
        const auto count = [pitch] (meters_t half) {
          return std::max (1,
                           static_cast<int> (std::ceil (
                             (2 * half / pitch).numerical_value_in (one))));
        };
        const int nx = count (hx), nz = count (hz);
        const auto a = along (side (basis.f), 2 * hx / nx);
        const auto b = along (basis.f, 2 * hz / nz);
        const auto corner = basis.point (x - hx, z - hz);
        for (int i = 0; i <= nx; ++i)
          for (int j = 0; j <= nz; ++j)
            if (!check (corner + a * i + b * j))
              return false;
        return true;
      }

      void pad (SiteEarthworks& works,
                SurfaceElevation h,
                bool landscaped = false) const {
        works.add ({ .center = centre (),
                     .forward = basis.f,
                     .half_x = hx,
                     .half_z = hz,
                     .corner_radius = 1.f * m,
                     .elevation = h,
                     .min_batter = 1.8f * m,
                     .max_batter = 3.5f * m,
                     .landscaped = landscaped });
      }

      void clear (PlacesPlan& places) const {
        // Overlapping discs for the existing periodic forest/rock mask.
        grid (7.f * m, [&] (plan_position_t p) {
          places.clearings.push_back ({ at_height (p, {}), 5.2f * m });
          return true;
        });
      }
    };

    struct Survey {
      const PlaceGround& land;
      PlacesPlan& places;
      SiteEarthworks& works;
      plan_position_t home;

      meters_t distance (plan_position_t p) const {
        return distance_between (home, p);
      }

      meters_t distance_between (plan_position_t a, plan_position_t b) const {
        return length (terrain::torus_offset (a, b, land.period));
      }

      meters_t depth (plan_position_t p) const {
        return meters_t (land.water (p) - land.ground (p));
      }

      bool room (const Plot& plot, bool dry = true) const {
        const auto c = plot.centre ();
        for (const auto& other : places.clearings) {
          const auto d =
            terrain::torus_offset (c, plan (other.centre), land.period);
          const auto margin = other.radius + 2.f * m;
          if (abs (dot (d, plot.basis.f)) < plot.hz + margin &&
              abs (dot (d, side (plot.basis.f))) < plot.hx + margin)
            return false;
        }
        const auto near =
          works.overlapping (c, plot.hx + plot.hz, plot.hx + plot.hz);
        return plot.grid (3.f * m, [&] (plan_position_t p) {
          if (!places.track.empty () &&
              places.track[places.track_cell (at_height (p, {}))])
            return false;
          if (land.roads && !land.roads->empty ()) {
            const auto road = land.roads->nearest (p);
            if (road.found &&
                abs (road.across) < road.half_width + road.shoulder + 2.3f * m)
              return false;
          }
          if (!near.empty () &&
              near.sample (p, land.ground (p)).weight > proportion_t {})
            return false;
          return !dry || depth (p) < meters_t {};
        });
      }

      position_t ground (plan_position_t p) const {
        return terrain::at_elevation (p, works.ground (p, land.ground (p)));
      }

      template <class Check>
      void inland (std::uint32_t seed, const Check& check) const {
        const auto width = x_of (land.period);
        const auto depth = z_of (land.period);
        const auto pitch = std::max (22.f * m, std::max (width, depth) / 72);
        for (auto x = (seed % 19) * 1.f * m; x < width; x += pitch)
          for (auto z = (seed % 17) * 1.f * m; z < depth; z += pitch)
            check (plan_position (x, z));
      }

      // Sample at walking scale and keep the path unwrapped for the
      // renderer and for adding a tread to the road surface.
      void trail (std::vector<position_t>& path,
                  std::initializer_list<plan_position_t> line) const {
        // Fit the turns between the authored landmarks before dividing
        // long straights into footsteps. Check the finished pads as well
        // as the natural bank, through the whole width of the tread.
        const auto dry = [&] (plan_position_t a, plan_position_t b) {
          const auto right = side (direction_of (b - a));
          for (int j = -1; j <= 1; ++j) {
            const auto across = along (right, j * .57f * m);
            const auto p = a + across, q = b + across;
            const auto y = works.ground (p, land.ground (p));
            const auto z = works.ground (q, land.ground (q));
            if (abs (z - y) > .5f * length (b - a) || y <= land.water (p) ||
                z <= land.water (q))
              return false;
          }
          return true;
        };
        for (const auto p : round_site_walk (line, dry)) {
          if (!path.empty ()) {
            const auto from = plan (path.back ());
            const auto d = p - from;
            const auto count = std::ceil (meters_value (length (d)));
            for (int i = 1; i < count; ++i)
              path.push_back (ground (from + d * (i / count)));
          }
          path.push_back (ground (p));
        }
      }
    };

    struct Bank {
      Basis yard, tail;
      SurfaceElevation house, lounge, fire, tree;
      SurfaceElevation landing, raft;
      meters_t shore, pier;
      bool river;
      bool waterfront;

      // Preserve the clear strips behind the swing, seaward of the bus,
      // around the barrel and along the far side of the serving counter.
      auto plots () const {
        return std::array {
          Plot { yard, .5f * m, -2.5f * m, 22.5f * m, 12.f * m },
          Plot { yard, -18.f * m, -13.f * m, 9.5f * m, 5.f * m },
          Plot { yard, 25.5f * m, 5.f * m, 4.f * m, 7.5f * m },
          Plot { tail, 40.f * m, 7.8f * m, 13.f * m, 6.8f * m },
        };
      }

      Plot approach () const {
        return {
          yard, 6.f * m, (pier + 7.f * m) / 2, 3.2f * m, (pier - 1.f * m) / 2
        };
      }

      // Score the *finished* walk. Two individually flat pads on a
      // hillside can leave a steep lip where their batters meet. A wall
      // spanning them can be buried at one end or hang in the air.
      meters_t walk_cost (const Survey& s) const {
        PlacesPlan trial;
        SiteEarthworks pads (s.land.period);
        const auto site = build ({ s.land, trial, pads, s.home });
        meters_t cost {};
        for (const auto* path : { &site.approach, &site.path }) {
          for (std::size_t i = 1; i < path->size (); ++i) {
            const auto a = (*path)[i - 1], b = (*path)[i];
            const auto run = length (plan (b) - plan (a));
            const auto rise = abs (y_of (b) - y_of (a));
            if (rise > run * .5f)
              return infinity;
            cost = std::max (cost, rise * 2.f);
            const auto offset =
              along (side (direction_of (plan (b) - plan (a))), 1.2f * m);
            for (const auto p : { plan (b) + offset, plan (b) - offset })
              if (pads.ground (p, s.land.ground (p)) <= s.land.water (p))
                return infinity;
          }
        }
        meters_t wall {};
        for (int i = 0; i <= 12; ++i) {
          const auto p =
            tail.point ((28.491f + i * 1.968f) * m, (6.14f - i * .358f) * m);
          const auto y = pads.ground (p, s.land.ground (p));
          // A little soil against the masonry is better than a void.
          const auto error = meters_t (y - fire);
          wall = std::max (wall, std::max (error, -2.f * error));
        }
        return cost + wall * 3.f;
      }

      FukusimaSite build (const Survey& s) const {
        for (const auto& plot : plots ())
          plot.clear (s.places);

        // Independent, level footings, with a loose footpath between the
        // working yard and the clearing at the far end of the wall.
        const auto pad = [&s] (Plot p, SurfaceElevation h) {
          p.pad (s.works, h);
        };
        pad ({ yard, -15.f * m, -4.f * m, 6.5f * m, 6.f * m }, lounge);
        pad ({ yard, 17.f * m, 1.f * m, 5.7f * m, 3.9f * m }, house);
        pad ({ yard, 2.f * m, -4.5f * m, 10.f * m, 9.3f * m }, house);
        pad ({ yard, 26.f * m, 8.f * m, 3.1f * m, 2.5f * m }, fire);
        pad ({ tail, 31.f * m, 7.5f * m, 4.1f * m, 2.7f * m }, fire);
        pad ({ tail, 44.f * m, 10.f * m, 7.5f * m, 4.4f * m }, tree);

        // Stop the stair cutting on dry land. Leave the submerged bank
        // and the river's original water sheet intact under the raft.
        const auto foot = shore - 2.2f * m;
        if (waterfront) {
          approach ().clear (s.places);
          const auto run = foot - 5.f * m;
          s.works.add ({
            .center = yard.point (6.f * m, foot - run / 2),
            .forward = yard.f,
            .half_x = 1.4f * m,
            .half_z = run / 2,
            .corner_radius = .6f * m,
            .elevation = house + (landing - house) / 2 - .15f * m,
            .along_grade =
              (meters_t (landing - house) / run).numerical_value_in (one) *
              grade[one],
            .min_batter = 1.f * m,
            .max_batter = 1.8f * m,
          });
        }

        FukusimaSite site;
        const auto at = [&] (displacement_t p) {
          return RigaFrame { s.ground (yard.point (p)), level (yard.f) };
        };
        site.sauna = site.yard =
          yard.frame (displacement (f_sauna_origin), house);
        site.garden = yard.frame (displacement (f_garden_origin), house);
        site.furnace = yard.frame (displacement (f_furnace_origin), house);
        site.picnic =
          yard.frame (displacement (f_picnic_origin), house + .013f * m);
        site.container = yard.frame (displacement (f_container_origin), lounge);
        site.camp = at (displacement (f_camp_origin));
        site.hammock = at (displacement (f_hammock_origin));
        site.swing = at (displacement (f_swing_origin));
        site.bus = yard.frame (displacement (f_bus_origin), house - .03f * m);
        site.wall = yard.frame (displacement (f_wall_origin), house);
        site.corner = yard.frame (displacement (f_return_origin), house);
        site.tail = tail.frame (displacement (f_tail_origin), fire);
        site.fire = yard.frame (displacement (f_fire_origin), fire);
        site.bar = tail.frame (displacement (f_bar_origin), fire + .13f * m);
        site.pallets = tail.frame (displacement (f_pallets_origin), tree);
        site.treehouse = tail.frame (displacement (f_treehouse_origin), tree);
        const auto step = [&] (meters_t z, SurfaceElevation y) {
          return RigaFrame { terrain::at_elevation (yard.point (6.f * m, z), y),
                             level (yard.f) };
        };
        site.steps = step (4.13f * m, house + .06f * m);
        site.boardwalk = waterfront ? step (foot, landing) : site.steps;
        site.pier = waterfront ? step (pier, raft) : site.steps;
        site.river = river;
        site.waterfront = waterfront;
        s.trail (site.approach,
                 {
                   yard.point (-11.f * m, -15.f * m),
                   yard.point (-8.4f * m, -10.5f * m),
                   yard.point (-8.3f * m, -6.2f * m),
                   yard.point (-7.9f * m, -.4f * m),
                   yard.point (-4.f * m, .7f * m),
                 });
        site.arrival = site.approach.back ();
        site.facing = level (
          direction_of (yard.point (7.f * m, 1.f * m) - plan (site.arrival)));
        s.trail (site.path,
                 {
                   yard.point (8.f * m, 2.8f * m),
                   yard.point (11.4f * m, 4.9f * m),
                   yard.point (14.f * m, 6.2f * m),
                   yard.point (18.6f * m, 7.1f * m),
                   yard.point (22.f * m, 9.1f * m),
                   yard.point (25.5f * m, 10.7f * m),
                   tail.point (29.5f * m, 11.2f * m),
                   tail.point (33.f * m, 10.9f * m),
                   tail.point (37.5f * m, 9.8f * m),
                   tail.point (40.4f * m, 9.55f * m),
                 });
        return site;
      }
    };

    // Look out from the back of the yard for a short, dry line to a
    // working road. This is a private gravel drive. It follows the
    // existing ground and confers no through traffic on the house.
    struct Frontages {
      using Cell = std::pair<int, int>;
      std::map<Cell, std::vector<plan_position_t>> roads;
      static constexpr auto reach = 400.f * m;
      int nx, nz;
      plan_extent_t period;

      Cell cell (plan_position_t p) const {
        const auto q = terrain::wrap (p, period);
        return {
          int ((x_of (q) * nx / x_of (period)).numerical_value_in (one)) % nx,
          int ((z_of (q) * nz / z_of (period)).numerical_value_in (one)) % nz
        };
      }

      Frontages (const terrain::RoadNetwork& network, plan_extent_t size)
          : nx (std::max (
              1, int ((x_of (size) / reach).numerical_value_in (one)))),
            nz (std::max (
              1, int ((z_of (size) / reach).numerical_value_in (one)))),
            period (size) {
        for (const auto& road : network.roads) {
          if (road.kind != terrain::Road::Kind::Road ||
              road.tier == terrain::WayTier::Highway ||
              road.abandoned > age_t::zero ())
            continue;
          meters_t next {};
          for (std::size_t i = 1; i < road.points.size (); ++i) {
            const auto a = road.points[i - 1];
            const auto d = road.points[i] - a;
            const auto run = length (d);
            for (; next < run; next += 18.f * m) {
              const auto p = a + along (direction_of (d), next);
              roads[cell (p)].push_back (p);
            }
            next -= run;
          }
        }
      }

      bool nearby (plan_position_t at) const {
        const auto [x, z] = cell (at);
        for (int i = 0; i < std::min (3, nx); ++i)
          for (int j = 0; j < std::min (3, nz); ++j) {
            const auto it =
              roads.find ({ (x + nx + i - 1) % nx, (z + nz + j - 1) % nz });
            if (it == roads.end ())
              continue;
            for (const auto p : it->second)
              if (length (terrain::torus_offset (at, p, period)) < reach)
                return true;
          }
        return false;
      }

      std::vector<plan_position_t> driveway (const Survey& s,
                                             const Basis& yard) const {
        if (!s.land.roads || roads.empty ())
          return {};
        const auto gate = yard.point (-11.f * m, -15.f * m);
        const auto [x, z] = cell (gate);
        std::vector<std::pair<meters_t, plan_position_t>> options;
        for (int i = 0; i < std::min (3, nx); ++i)
          for (int j = 0; j < std::min (3, nz); ++j) {
            const auto it =
              roads.find ({ (x + nx + i - 1) % nx, (z + nz + j - 1) % nz });
            if (it == roads.end ())
              continue;
            for (const auto p : it->second) {
              const auto d = terrain::torus_offset (gate, p, period);
              const auto run = length (d);
              if (run >= 14.f * m && run < reach &&
                  dot (d, yard.f) < -.32f * run)
                options.emplace_back (run, gate + d);
            }
          }
        std::ranges::stable_sort (
          options, {}, &decltype (options)::value_type::first);
        for (const auto& [run, start] : options) {
          const auto lane = s.land.roads->nearest (start);
          const auto dir = direction_of (gate - start);
          if (!lane.found || lane.bridge || lane.tunnel ||
              lane.kind != terrain::Road::Kind::Road ||
              lane.tier == terrain::WayTier::Highway ||
              std::abs (dot (plan_value (dir), plan_value (lane.direction))) >
                .88f)
            continue;
          const auto n = int (std::ceil (meters_value (run) / 2.f));
          const auto step = run / n;
          const auto across = along (side (dir), 2.f * m);
          auto last = s.land.ground (start);
          std::vector<plan_position_t> path;
          for (int j = 0; j <= n; ++j) {
            const auto p = j == n ? gate : start + along (dir, j * step);
            const auto h = s.land.ground (p);
            if (abs (h - last) > step * .16f || h <= s.land.water (p) ||
                (!s.places.track.empty () &&
                 s.places.track[s.places.track_cell (at_height (p, {}))]))
              break;
            const auto dry = [&] (plan_position_t q) {
              const auto y = s.land.ground (q);
              return y > s.land.water (q) && abs (y - h) < .35f * m;
            };
            if (!dry (p + across) || !dry (p - across))
              break;
            path.push_back (p);
            last = h;
          }
          if (path.size () != std::size_t (n + 1))
            continue;
          const auto obstructed = [&] (const auto& clearing) {
            const auto d =
              terrain::torus_offset (start, plan (clearing.centre), period);
            return length (d - along (dir,
                                      std::clamp (meters_t (dot (d, dir)),
                                                  meters_t {},
                                                  run))) <
                   clearing.radius + 2.5f * m;
          };
          if (!std::ranges::any_of (s.places.clearings, obstructed))
            return path;
        }
        return {};
      }

      // On the chosen bank there is room to do a second survey. Enter
      // square to the lane where the rider needs to see both ways, then
      // swing into line with the yard. Keep the two thresholds fixed.
      void turn_in (const Survey& s,
                    std::span<const PlacesPlan::Clearing> neighbours,
                    plan_direction_t inward,
                    std::vector<plan_position_t>& drive) const {
        if (drive.size () < 2)
          return;
        const auto a = drive.front (), b = drive.back ();
        const auto run = length (b - a);
        if (run < 40.f * m)
          return;
        const auto& surface = *s.land.roads;
        const auto lane = surface.nearest (a);
        const auto dir = direction_of (b - a);
        auto off = side (lane.direction);
        if (dot (b - a, off) < meters_t {})
          off = -off;
        const auto handle = std::min (55.f * m, run * .32f);
        // The two control points stay within one handle of the old line.
        // Only a few of the world's clearings can touch that corridor.
        std::vector<std::pair<plan_position_t, meters_t>> near;
        for (const auto& plot : neighbours) {
          const auto d = terrain::torus_offset (a, plan (plot.centre), period);
          const auto radius = plot.radius + 2.5f * m;
          if (length (d - along (dir,
                                 std::clamp (meters_t (dot (d, dir)),
                                             meters_t {},
                                             run))) < radius + handle)
            near.emplace_back (a + d, radius);
        }

        const auto height = [&] (plan_position_t p) {
          return surface.ground (p, s.works.ground (p, s.land.ground (p)));
        };
        // At a ditch or a neighbour's fence try less deflection, then
        // retain the original crossing if the curve never fits.
        const int n = int (std::ceil (meters_value (run)));
        for (const auto pull : { 1.f, .65f, .35f }) {
          const auto tangent = [&] (plan_direction_t heading) {
            return along (dir, (1.f - pull) * handle) +
                   along (heading, pull * handle);
          };
          const auto from = tangent (off), to = tangent (inward);
          std::vector<plan_position_t> line;
          line.reserve (n + 1);
          for (int i = 0; i <= n; ++i) {
            const auto t = float (i) / n, u = 1.f - t;
            line.push_back (i == n ? b
                                   : a + ((b - a) * (t * t * (3 - 2 * t)) +
                                          (from * u - to * t) * (3 * t * u)));
          }
          RideBarriers barriers;
          auto focus = a;
          barriers.gather (surface, period, focus);
          std::array<SurfaceElevation, 5> prev {};
          const auto clear = [&] (int i) {
            const auto p = line[i], q = line[std::max (0, i - 1)];
            if (length (p - focus) > 50.f * m) {
              focus = p;
              barriers.gather (surface, period, p);
            }
            if (i && !barriers.clear (q, p, 2.25f * m))
              return false;
            for (const auto& [c, radius] : near)
              if (length (p - c) < radius)
                return false;
            const auto right =
              side (direction_of (line[std::min (n, i + 1)] - q));
            const auto h = height (p);
            for (int j = -2; j <= 2; ++j) {
              const auto at = p + along (right, j * 1.f * m);
              const auto y = j ? height (at) : h;
              if (y <= s.land.water (at) ||
                  abs (y - h) > .175f * m * std::abs (j) ||
                  (i && abs (prev[j + 2] - y) >
                          (j ? .21f : .16f) * length (p - q)) ||
                  (!s.places.track.empty () &&
                   s.places.track[s.places.track_cell (at_height (at, {}))]))
                return false;
              prev[j + 2] = y;
            }
            return true;
          };
          int i = 0;
          while (i <= n && clear (i))
            ++i;
          if (i > n) {
            drive = std::move (line);
            return;
          }
        }
      }
    };

    struct BankSearch {
      const Survey& s;
      const Frontages& frontages;
      std::vector<plan_position_t> drive;
      meters_t best = infinity;
      std::optional<Bank> chosen;

      // Try a little further inland where the bank bows into the path.
      // Let the wall and distant clearing turn at the final joint.
      void fit (plan_position_t edge,
                plan_direction_t f,
                meters_t reach,
                meters_t setback,
                std::optional<SurfaceElevation> water,
                meters_t cost,
                bool river) {
        const Basis yard {
          edge - along (f, setback) - along (side (f), 6.f * m), f
        };
        const auto h = [&] (meters_t x, meters_t z) {
          return s.land.ground (yard.point (x, z));
        };
        auto house = h (3.f * m, -3.f * m);
        if (water) {
          house = std::max (*water + .72f * m, house);
          const auto drop = meters_t (house - *water);
          if (drop > 4.f * m)
            return;
          cost += abs (drop - 1.8f * m) * .55f + setback * .06f;
        }
        if (cost >= best)
          return;
        const auto lounge = h (-15.f * m, -4.f * m);
        const auto fire = h (26.f * m, 8.f * m);
        if (abs (lounge - house) > 1.3f * m || abs (fire - house) > 1.3f * m ||
            (water && fire < *water + .25f * m))
          return;

        const auto landing =
          water ? std::max (*water + .48f * m, house - .74f * m) : house;
        const auto raft =
          water ? std::max (*water + .40f * m, landing - .55f * m) : house;
        const auto pier = setback + reach;
        // A jutting bank must not break through the gangway or trap
        // the swimmer behind a second spit of dry land.
        for (auto z = setback - 1.f * m; water && z < pier; z += 1.f * m) {
          const auto t =
            ((z - setback + 2.2f * m) / reach).numerical_value_in (one);
          const auto y = landing + (raft - landing) * std::min (1.f, t);
          if (h (6.f * m, z) > y - .10f * m)
            return;
        }

        // Bound excavation where buildings must stand level. A natural
        // rise along the path itself need not be levelled away.
        const auto fit_pad =
          [&] (const Plot& plot, SurfaceElevation y, meters_t& score) {
            meters_t worst {};
            const auto ok = plot.grid (7.f * m, [&] (plan_position_t p) {
              const auto delta = meters_t (abs (s.land.ground (p) - y));
              worst = std::max (worst, delta);
              return delta < 1.65f * m;
            });
            score += worst;
            return ok && score < best;
          };
        if (!fit_pad (
              { yard, 7.f * m, -4.f * m, 15.f * m, 9.f * m }, house, cost) ||
            !fit_pad (
              { yard, -15.f * m, -4.f * m, 6.f * m, 6.f * m }, lounge, cost))
          return;
        for (auto bend : { 0.f, -.27f, .27f, -.47f }) {
          const Basis tail =
            yard.bend (displacement (f_tail_origin), bend * grade[one]);
          const auto tree =
            s.land.ground (tail.point (displacement (f_pallets_origin)));
          if (abs (tree - fire) > 1.8f * m ||
              (water && tree < *water + .28f * m))
            continue;
          auto score = cost + std::abs (bend) * .7f * m +
                       meters_t (abs (tree - fire)) * .7f +
                       abs (meters_t (fire - house) + .43f * m) * .8f;
          if (!fit_pad (
                { tail, 31.f * m, 7.f * m, 4.f * m, 3.f * m }, fire, score) ||
              !fit_pad (
                { tail, 44.f * m, 10.f * m, 7.5f * m, 4.4f * m }, tree, score))
            continue;

          Bank bank {
            yard,    tail, house,   lounge, fire,  tree,
            landing, raft, setback, pier,   river, water.has_value ()
          };
          if (!std::ranges::all_of (
                bank.plots (), [&] (const Plot& p) { return s.room (p); }) ||
              (water && !s.room (bank.approach (), false)))
            continue;
          auto driveway = frontages.driveway (s, yard);
          score += driveway.empty () ? 15.f * m : driveway.size () * .01f * m;
          if (score >= best)
            continue;
          const auto walk = bank.walk_cost (s);
          if (walk >= best - score)
            continue;
          score += walk;
          best = score;
          drive = std::move (driveway);
          chosen = bank;
        }
      }

      // Refine from a wet sample *inside* the channel towards its bank.
      // The dry side may report sea level beside an elevated river.
      void shore (plan_position_t wet,
                  plan_position_t dry,
                  plan_direction_t out,
                  bool river) {
        for (int i = 0; i < 8; ++i) {
          const auto mid = wet + (dry - wet) / 2;
          (s.depth (mid) > .04f * m ? wet : dry) = mid;
        }
        const auto edge = terrain::wrap (wet, s.land.period);
        const auto across = along (side (out), 2.f * m);
        for (const auto reach : { 5.2f * m, 8.f * m, 3.f * m }) {
          const auto dock = edge + along (out, reach);
          const auto water = s.land.water (dock);
          const auto depth = meters_t (water - s.land.ground (dock));
          if (depth < .44f * m)
            continue;
          const auto swim = dock + along (out, 2.7f * m);
          if (s.depth (swim) < .33f * m)
            continue;
          const auto wet_enough = [&] (plan_position_t p) {
            return s.depth (p) > .10f * m &&
                   abs (s.land.water (p) - water) < .36f * m;
          };
          const auto shift = along (out, 1.95f * m);
          if (!wet_enough (dock + across - shift) ||
              !wet_enough (dock - across - shift) ||
              !wet_enough (dock + across + shift) ||
              !wet_enough (dock - across + shift))
            continue;
          auto cost =
            s.distance (edge) * .00035f + abs (reach - 5.2f * m) * .08f;
          cost -= std::min (depth, 1.6f * m);
          if (s.depth (swim + along (out, 8.f * m)) > .5f * m)
            cost -= .75f * m;
          for (auto inland : { 14.f * m, 18.f * m, 23.f * m })
            fit (edge, out, reach, inland, water, cost, river);
        }
      }

      void riverbank (plan_position_t p, plan_direction_t f) {
        // The channel may be many cells wide in an estuary.
        auto wet = p;
        for (auto step = 2.f * m; step <= 98.f * m; step += 3.f * m) {
          const auto q = p - along (f, step);
          if (s.depth (q) < .04f * m) {
            shore (wet, q, f, true);
            return;
          }
          wet = q;
        }
      }

      void rivers (const terrain::RiverNetwork& network,
                   std::uint32_t seed,
                   bool aligned) {
        const auto n = network.reaches.size ();
        const auto radius = std::min (3200.f * m, x_of (s.land.period) * .36f);
        // Large maps can have over a million alignment samples. Inspect
        // local reaches first. Widen only if no habitable bank is nearby.
        for (auto limit : { radius, infinity }) {
          int tested = 0;
          for (std::size_t j = 0; j < n; ++j) {
            if (chosen && (tested >= 840 || (!drive.empty () && tested >= 120)))
              break;
            const auto& points =
              network.reaches[(seed + j) % n].alignment.points;
            if (points.size () < 2)
              continue;
            meters_t next {};
            for (std::size_t i = 0; i < points.size (); ++i) {
              const auto& p = points[i];
              if (p.distance < next || p.waterfall > .1f * proportion[one] ||
                  p.standing_water > .5f * proportion[one] ||
                  p.slope > .18f * terrain::terrain_slope[one])
                continue;
              const auto distance = s.distance (p.place);
              if (distance > limit || (limit != radius && distance <= radius))
                continue;
              next = p.distance + 17.f * m;
              if (limit != radius && chosen &&
                  (distance > 18000.f * m || !frontages.nearby (p.place)))
                continue;
              if (s.depth (p.place) < .24f * m)
                continue;
              const auto axis =
                points[std::min (points.size () - 1, i + 2)].place -
                points[i > 2 ? i - 2 : 0].place;
              if (length (axis) < .1f * m)
                continue;
              auto f = side (direction_of (axis));
              if (dot (plan_value (f), plan_value (river_view ())) < 0.f)
                f = -f;
              if (aligned &&
                  dot (plan_value (f), plan_value (river_view ())) < .74f)
                continue;
              if (s.land.current) {
                const auto flow =
                  s.land.current (p.place).numerical_value_in (u::m / u::s);
                if (length2 (plan (flow)) < .001f)
                  continue;
              }
              if (aligned)
                riverbank (p.place, river_view ());
              else
                for (auto out : western_banks ())
                  if (std::abs (dot (plan_value (f), plan_value (out))) > .60f)
                    riverbank (p.place, out);
              ++tested;
              if (chosen &&
                  (tested >= 840 || (!drive.empty () && tested >= 120)))
                break;
            }
          }
          if (!drive.empty () || (chosen && frontages.roads.empty ()))
            return;
        }
      }

      // For a riverless island or a world whose channels are too shallow,
      // find actual shoreline crossings. Never put a raft on a dry meadow.
      void lakes (bool aligned) {
        const auto width = x_of (s.land.period);
        const auto depth = z_of (s.land.period);
        const auto step = std::max (9.f * m, std::max (width, depth) / 192);
        for (meters_t x {}; x < width; x += step)
          for (meters_t z {}; z < depth; z += step) {
            const auto p = plan_position (x, z);
            if (s.depth (p) <= .1f * m)
              continue;
            if (aligned) {
              const auto q = p - along (river_view (), step * 1.6f);
              if (s.depth (q) <= meters_t {})
                shore (p, q, river_view (), false);
              continue;
            }
            for (const auto f : western_banks ()) {
              const auto q = p - along (f, step * 1.6f);
              if (s.depth (q) <= meters_t {})
                shore (p, q, f, false);
            }
          }
      }
    };

    struct Garden {
      Basis plot;
      bool roadside, across_road;
      meters_t road_z, verge;

      // The cadastral frontage is oblique to the garden. Neither the
      // lane nor the gate runs along a world cardinal axis.
      Basis frontage () const {
        return plot.bend (displacement (k_gate_origin), -.13287f * grade[one]);
      }

      auto plots () const {
        return std::array {
          Plot { plot, 7.5f * m, -5.f * m, 17.5f * m, 32.f * m },
          Plot { frontage (), 8.5f * m, 29.f * m, 18.5f * m, 6.f * m },
          Plot { frontage (), -15.5f * m, 33.f * m, 6.5f * m, 1.5f * m },
          Plot { plot, -14.f * m, -9.f * m, 5.5f * m, 7.5f * m },
        };
      }

      Plot opposite () const {
        return { frontage (), -3.5f * m, 58.6f * m, 25.5f * m, 7.9f * m };
      }

      std::vector<plan_position_t> driveway {};

      std::vector<plan_position_t> door_walk {};

      plan_position_t arrival () const {
        if (!roadside)
          return plot.point (.18f * m, road_z - verge);
        return plot.point (displacement (k_gate_origin)) +
               along (plot.f, 1.65f * m);
      }

      // Leave the opening in the fence to the walker. On its east side
      // the fence recedes towards the oak. A car pointing in can stop
      // here with room to open the door and walk across to the gate.
      bool pull_in (const Survey& s) {
        return parking (s,
                        plot,
                        road_z,
                        plot.point (4.7f * m, 36.3f * m),
                        arrival (),
                        driveway,
                        door_walk);
      }

      static bool parking (const Survey& s,
                           Basis plot,
                           meters_t road_z,
                           plan_position_t at,
                           plan_position_t join,
                           std::vector<plan_position_t>& driveway,
                           std::vector<plan_position_t>& door_walk) {
        const auto* roads = s.land.roads;
        if (!roads)
          return false;
        const auto edge = roads->nearest (at);
        if (!edge.found ||
            abs (edge.across) < edge.half_width + edge.shoulder + 2.6f * m)
          return false;

        // Project to the actual oblique lane. Near an end cap the
        // signed distance can include a longitudinal component.
        const auto joint = at + along (side (edge.direction), edge.across);
        const auto lane = roads->nearest (joint);
        const auto link = roads->link (lane);
        const auto street =
          roads->link (roads->nearest (plot.point ({}, road_z)));
        if (!link || !street || street->road != link->road ||
            !RoadRide::selectable (lane) || lane.bridge || lane.tunnel ||
            abs (lane.across) > .03f * m)
          return false;
        const auto run = length (at - joint);
        if (run < 5.f * m || run > 14.f * m)
          return false;
        const auto dir = direction_of (at - joint);
        RideBarriers walls;
        walls.gather (*roads, s.land.period, joint);
        if (!walls.clear (joint, at, 2.2f * m) ||
            !walls.clear (plot.point ({}, road_z), join, .65f * m))
          return false;

        // Read both wheel tracks and the margins down to a half metre.
        // Include the nose beyond the stop, where the road batter
        // can still hide a wet ditch or a raised lip.
        const auto height = [&] (plan_position_t p) {
          return roads->ground (p,
                                s.works.ground (p, s.land.ground (p)),
                                terrain::RoadSurface::Bed::Formed);
        };
        const auto count = int (std::ceil (2.f * meters_value (run)));
        const auto step = run / count;
        std::array<SurfaceElevation, 5> prev {};
        for (int i = 0; i <= count + 5; ++i) {
          const auto centre = i == count ? at : joint + along (dir, i * step);
          const auto h = height (centre);
          for (int j = -2; j <= 2; ++j) {
            const auto p = centre + along (side (dir), j * 1.f * m);
            const auto y = height (p);
            if (s.land.water (p) >= y || abs (y - h) > .1f * m * std::abs (j) ||
                (i && abs (prev[j + 2] - y) > .21f * step) ||
                (!s.places.track.empty () &&
                 s.places.track[s.places.track_cell (at_height (p, {}))]))
              return false;
            prev[j + 2] = y;
          }
          if (i <= count)
            driveway.push_back (centre);
        }
        // A person leaving the car first walks across the bay,
        // then turns in through the gate. Round that turn with a
        // quadratic ending tangent to the public walk. Sweep the
        // full width over the same soil we inspected for the wheels.
        const auto bend =
          join + along (plot.f, meters_t (dot (at - join, plot.f)));
        door_walk.push_back (at);
        constexpr int steps = 20;
        for (int i = 1; i <= steps; ++i) {
          const auto t = float (i) / steps;
          const auto p = i == steps ? join
                                    : at + t * (2.f - t) * (bend - at) +
                                        (t * t) * (join - bend);
          const auto q = door_walk.back ();
          if (!walls.clear (q, p, .65f * m))
            return false;
          const auto right = side (direction_of (p - q));
          for (int j = -1; j <= 1; ++j) {
            const auto across = along (right, j * .57f * m);
            const auto h = height (p + across);
            if (h <= s.land.water (p + across) ||
                abs (h - height (q + across)) > .2f * length (p - q))
              return false;
          }
          door_walk.push_back (p);
        }
        return true;
      }

      KalnaSite build (const Survey& s) const {
        for (const auto& p : plots ())
          p.clear (s.places);
        if (across_road)
          opposite ().clear (s.places);

        // Only level the individual foundations. Leave the long rise
        // through the vegetable garden in the local terrain.
        for (const auto& p : {
               Plot { plot, -13.6f * m, -9.5f * m, 5.3f * m, 7.f * m },
               Plot { plot, -4.7f * m, -18.3f * m, 3.8f * m, 3.8f * m },
               Plot { plot, -6.3f * m, -5.2f * m, 2.f * m, 2.6f * m },
               Plot { plot, -8.2f * m, -10.8f * m, 1.2f * m, 3.f * m },
               Plot { plot, -1.1f * m, -9.7f * m, 1.6f * m, 1.5f * m },
               Plot { plot, 7.f * m, -27.6f * m, 2.f * m, 3.f * m },
               Plot { plot, -2.5f * m, 10.f * m, 2.5f * m, 2.8f * m },
               Plot { plot, .2f * m, 32.9f * m, 3.f * m, 1.4f * m },
             })
          p.pad (s.works, s.land.ground (p.centre ()));

        const auto at = [&] (displacement_t pivot) {
          return RigaFrame { s.ground (plot.point (pivot)), level (plot.f) };
        };
        KalnaSite site;
        site.plot = site.fences = site.sheds =
          at (displacement (k_fences_origin));
        site.gate = at (displacement (k_gate_origin));
        site.container = at (displacement (k_container_origin));
        site.toilet = at (displacement (k_toilet_origin));
        site.workbench = at (displacement (k_workbench_origin));
        site.picnic = at (displacement (k_picnic_origin));
        site.playhouse = at (displacement (k_playhouse_origin));
        site.platforms = at (displacement (k_platforms_origin));
        site.hammock = at (displacement (k_hammock_origin));
        site.tunnel = at (displacement (k_tunnel_origin));
        site.beds = at (displacement (k_beds_origin));
        site.second_bed = at (displacement (k_second_bed_origin));
        site.rear_beds = at (displacement (k_rear_beds_origin));
        site.sand = at (displacement (k_sand_origin));
        site.branches = at (displacement (k_branches_origin));
        site.bench = at (displacement (k_bench_origin));
        site.house = at (displacement (k_house_origin));
        site.streetfront = at (displacement (k_streetfront_origin));
        site.driveway = driveway;
        for (const auto p : site.driveway)
          s.places.clearings.push_back ({ at_height (p, {}), 3.4f * m });
        site.roadside = roadside;
        site.across_road = across_road;
        const auto gate = plan (site.gate.at);
        auto start = arrival ();
        if (roadside) {
          // Carry the historic walk right to the shoulder. Keep the
          // meeting point outside the fence free of parked vehicles.
          start = plot.point (.18f * m, road_z - verge);
          const auto edge = s.land.roads->nearest (start);
          const auto spare =
            abs (edge.across) - edge.half_width - edge.shoulder;
          if (edge.found && spare > .08f * m && spare < 2.f * m)
            start = start + along (plot.f, spare - .08f * m);
          for (const auto p : door_walk)
            site.door_walk.push_back (s.ground (p));
        }
        s.trail (site.approach, { start, gate });
        // The last few metres to the lane can extend beyond the
        // surveyed fence plots. Reserve both legs all the way out.
        for (const auto* walk : { &site.approach, &site.door_walk })
          for (const auto p : *walk)
            s.places.clearings.push_back ({ p, 1.8f * m });
        site.arrival = s.ground (arrival ());
        site.facing = level (-plot.f);
        // Follow the mown track. Skirt the picnic table on the west
        // before turning around the slide towards the raised beds.
        s.trail (site.path,
                 {
                   gate,
                   plot.point (.15f * m, 25.f * m),
                   plot.point (-.05f * m, 13.f * m),
                   plot.point (.08f * m, 8.f * m),
                   plot.point (-1.4f * m, 3.f * m),
                   plot.point (-1.5f * m, -2.f * m),
                   plot.point (-2.8f * m, -6.7f * m),
                   plot.point (-3.f * m, -10.8f * m),
                   plot.point (.73f * m, -15.25f * m),
                   plot.point (1.f * m, -20.2f * m),
                   plot.point (2.5f * m, -24.7f * m),
                   plot.point (4.8f * m, -28.8f * m),
                   plot.point (5.4f * m, -33.8f * m),
                 });
        return site;
      }
    };

    // Keep the measured crown radii. The afternoon shadows on the beds
    // depend on both the tree height above its own roots and its spread.
    void keep_trees (PlacesPlan& places,
                     plan_extent_t period,
                     const RigaSites& sites) {
      using Species = render::ForestSpecies;
      const auto tree = [&] (const RigaFrame& base,
                             meters_t x,
                             meters_t z,
                             meters_t height,
                             meters_t radius,
                             Species species = Species::Broadleaf) {
        const auto p = plan (base.world (displacement (x, {}, z)));
        places.plantings.push_back (
          { terrain::wrap (p, period), height, radius, species });
      };
      if (const auto& bank = sites.fukusima) {
        // The last four turn with the wall, leaving the pallet square
        // and the line of the stairs open. Shade trees sit just outside
        // the permanent posts that still carry the ropes after felling.
        tree (bank->hammock, -3.99f * m, .41f * m, 10.2f * m, 2.45f * m);
        tree (bank->hammock, 3.99f * m, .41f * m, 11.4f * m, 2.56f * m);
        tree (bank->swing, -1.9f * m, .26f * m, 12.6f * m, 2.74f * m);
        tree (bank->treehouse, -2.93f * m, -3.82f * m, 13.2f * m, 2.9f * m);
        tree (bank->treehouse, -3.19f * m, 4.576f * m, 11.4f * m, 2.5f * m);
        tree (bank->treehouse, 4.31f * m, -2.526f * m, 17.4f * m, 3.6f * m);
        tree (bank->treehouse, 1.41f * m, -4.406f * m, 12.2f * m, 2.6f * m);
      }
      if (const auto& h = sites.hola; h && h->terraces) {
        // Shade the hammocks and the approach, keeping the long view
        // between the saunas open from the lodge all the way to water.
        const auto& p = h->plot;
        const auto first = places.plantings.size ();
        tree (p, 12.f * m, -6.f * m, 12.f * m, 3.2f * m, Species::Oak);
        tree (p, 21.8f * m, -10.3f * m, 9.f * m, 2.1f * m);
        tree (p, 22.7f * m, -7.8f * m, 6.f * m, 1.6f * m);
        tree (p, -14.9f * m, 8.8f * m, 11.f * m, 2.8f * m);
        tree (p, -15.2f * m, -3.6f * m, 8.f * m, 2.1f * m);
        tree (p, 4.f * m, 11.5f * m, 9.f * m, 2.3f * m);
        for (const auto& sapling : std::span (places.plantings).subspan (first))
          places.clearings.push_back ({ at_height (sapling.at, {}), 1.5f * m });
      }
      if (const auto& garden = sites.kalna) {
        const auto& p = garden->plot;
        // Keep the roadside oak just inside the fence, clear of the
        // road shoulder. The fallen maple is part of the ground kit.
        tree (p, 9.332f * m, 30.4f * m, 17.45f * m, 4.314f * m, Species::Oak);
        // Use the native broadleaf form for the hammock maples,
        // volunteer trees, birches and the two small plum trees.
        tree (p, 6.751f * m, -5.132f * m, 15.82f * m, 3.81f * m);
        tree (p, 2.851f * m, 1.944f * m, 13.59f * m, 3.67f * m);
        tree (p, 5.299f * m, 7.32f * m, 10.76f * m, 3.484f * m);
        tree (p, 9.75f * m, 20.765f * m, 13.2f * m, 4.772f * m);
        tree (p, -8.24f * m, -14.70f * m, 13.22f * m, 2.741f * m);
        // Keep the trunk clear of the lower concrete landing.
        tree (p, -5.892f * m, -17.148f * m, 5.96f * m, 1.813f * m);
        tree (p, 11.296f * m, -19.364f * m, 7.52f * m, 3.01f * m);
        tree (p, 18.324f * m, -21.316f * m, 5.24f * m, 2.447f * m);
        tree (p, -7.28f * m, -33.713f * m, 9.32f * m, 3.413f * m);
        tree (p, .224f * m, -33.723f * m, 12.62f * m, 4.392f * m);
      }
    }

    // What a guest sees from the plunge pools, in metres of grading it
    // is worth: open water, a skyline of hills and a horizon that is
    // not hemmed in. The gate side counts half; the lodge fills it.
    meters_t outlook (const Survey& s,
                      Basis b,
                      SurfaceElevation floor,
                      int azimuths,
                      int samples) {
      const auto eye = b.point ({}, -5.f * m);
      const auto y = floor + 1.7f * m;
      // Geometric steps from beyond the pad to four kilometres, so
      // each step covers about the same angle of the view.
      const auto reach = std::min (
        4000.f * m, std::min (x_of (s.land.period), z_of (s.land.period)) / 3);
      const auto ratio = cr::pow ((reach / (32.f * m)).numerical_value_in (one),
                                  1.f / (samples - 1));
      proportion_t water {}, skyline {}, closed {}, weights {};
      auto shore = 900.f * m;
      for (int a = 0; a < azimuths; ++a) {
        const radians_t turn = 6.2831853f * u::rad * a / azimuths;
        const auto dir = plan_unit_direction (
          plan_value (b.f) * cos (turn) + plan_value (side (b.f)) * sin (turn));
        const auto weight = (.75f - .25f * cos (turn)) * proportion[one];
        auto horizon = -std::numeric_limits<float>::max () * grade[one];
        int wet = 0;
        grade_t far {};
        auto d = 32.f * m;
        for (int i = 0; i < samples; ++i, d *= ratio) {
          const auto p = terrain::wrap (eye + along (dir, d), s.land.period);
          const auto ground = s.land.ground (p);
          const auto surface = s.land.water (p);
          const auto pool = surface > ground + .3f * m;
          const auto rise = (meters_t ((pool ? surface : ground) - y) / d)
                              .numerical_value_in (one) *
                            grade[one];
          if (rise > horizon) {
            if (pool) {
              ++wet;
              shore = std::min (shore, d);
            }
            if (d > 500.f * m)
              far = std::max (far, rise);
          }
          horizon = std::max (horizon, rise);
          if (d < 140.f * m && rise > .14f * grade[one])
            closed = std::max (closed, weight);
        }
        water += weight * wet / samples;
        skyline += weight * std::min (far.numerical_value_in (one) / .16f, 1.f);
        weights += weight;
      }
      const auto sky = (skyline / weights).numerical_value_in (one);
      // Water and hills together make the setting; either alone less.
      // A quarter of the view in open water is a lake setting already.
      const auto lake =
        std::min (1.f, 4.f * (water / weights).numerical_value_in (one));
      const auto view =
        24.f * lake + 20.f * sky + 18.f * std::sqrt (lake * sky) +
        10.f * (1.f - (shore / (900.f * m)).numerical_value_in (one)) -
        8.f * closed.numerical_value_in (one);
      return view * m;
    }

    // Survey and construction must agree on which ground gets disturbed.
    template <class Visit>
    bool islands (Basis b, const HolaSite& site, Visit visit) {
      const auto bed = [&] (int x, int z, int w, int d, const RigaFrame& f) {
        return visit (Plot { b, x * m, z * m, w * m / 2, d * m / 2 },
                      terrain::surface_elevation_point (y_of (f.at)));
      };
      const auto& lodge = site.terraces->lodge;
      return bed (-7, 14, 13, 8, lodge) && bed (7, 17, 7, 4, lodge) &&
             bed (-5, -6, 13, 13, site.plot) && bed (11, 4, 22, 9, site.plot) &&
             bed (17, -8, 7, 6, site.plot) && bed (17, 14, 11, 5, site.plot) &&
             bed (-18, 14, 8, 5, site.plot);
    }

    meters_t loss (const Survey& s, plan_position_t p) {
      // Avoid mature canopy, but don't mistake a naturally open meadow
      // for a cut verge. Recovery records fires, grazing and road work.
      const auto trees =
        s.land.forest ? s.land.forest (p).numerical_value_in (one) : 0.f;
      const auto reused = s.land.opening ? s.land.opening (p) : proportion_t {};
      return (2.f * trees + 1.f - reused.numerical_value_in (one)) * m;
    }

    meters_t
    terraces (const Survey& s, const Basis& b, HolaSite& site, bool repair) {
      auto& plan = site.terraces.emplace ();
      const auto floor = s.land.ground (b.point ({}, -2.f * m));
      site.plot = b.frame ({}, floor);
      const auto welcome = s.land.ground (b.point (-5.f * m, 15.f * m));
      plan.lodge = b.frame ({}, welcome);
      meters_t total {};
      if (repair &&
          !islands (b, site, [&] (const Plot& plot, SurfaceElevation h) {
            return plot.grid (3.f * m, [&] (plan_position_t p) {
              const auto cut = abs (meters_t (s.land.ground (p) - h));
              total += cut + loss (s, p);
              return cut < 2.f * m && s.land.water (p) < h - .35f * m;
            }) && s.room (plot);
          }))
        return infinity;

      // From each landing look for a quiet shoulder. Price the whole
      // circumference, not just the centre: a flat spot on a spur can
      // mean a deep cut on one side and a high plinth on the other.
      struct Fan {
        int x, z, left, right, back, front;
      };
      constexpr Fan fans[] { { -10, -5, -25, -18, -18, -11 },
                             { 0, -5, 7, 10, -20, -14 },
                             { -11, 3, -26, -20, 2, 5 } };
      for (std::size_t i = 0; i < std::size (fans); ++i) {
        const auto fan = fans[i];
        const auto start = b.point (fan.x * m, fan.z * m);
        plan.landings[i] = terrain::at_elevation (start, floor + .1f * m);
        const auto r = hola::tents[i].radius * hola::mm + .6f * m;
        auto best = infinity;
        for (int x = fan.left; x <= fan.right; ++x)
          for (int z = fan.back; z <= fan.front; ++z) {
            const auto p = b.point (x * m, z * m);
            const auto h = s.land.ground (p);
            const auto run = length (start - p);
            if (repair && abs (meters_t (h - floor)) > .25f * (run - r))
              continue;
            auto cost = run * .025f + abs (meters_t (h - floor)) * .4f;
            const Plot foot { b, x * m, z * m, r, r };
            if (!foot.grid (
                  3.f * m,
                  [&] (plan_position_t q) {
                    const auto cut = abs (meters_t (s.land.ground (q) - h));
                    if (repair &&
                        (cut > 1.f * m || s.land.water (q) >= h - .35f * m))
                      return false;
                    cost += cut;
                    if (repair)
                      cost += loss (s, q);
                    else if (s.land.forest)
                      cost += s.land.forest (q).numerical_value_in (one) * m;
                    return cost < best;
                  }) ||
                !s.room (foot))
              continue;
            best = cost;
            plan.rooms[i] = { terrain::at_elevation (p, h),
                              level (direction_of (start - p)) };
          }
        if (best == infinity) {
          site.terraces.reset ();
          return infinity;
        }
        total += best;
      }

      // Find the first swimmable water. Carry the deck above the bank
      // on piles, without filling the shallows or cutting a beach.
      std::vector<position_t> span;
      span.push_back (
        terrain::at_elevation (b.point (-5.f * m, -11.f * m), floor + .1f * m));
      for (int z = -13; z >= -65; z -= 2) {
        const auto p = b.point (-5.f * m, z * m);
        const auto h =
          std::max (s.land.ground (p) + .24f * m, s.land.water (p) + .48f * m);
        const auto q = terrain::at_elevation (p, h);
        if (!s.room ({ b, -5.f * m, z * m, 1.f * m, 1.f * m }, false) ||
            abs (y_of (q) - y_of (span.back ())) > .6f * m ||
            s.depth (p) > 2.8f * m)
          break;
        span.push_back (q);
        if (s.depth (p) > .9f * m) {
          plan.pier = std::move (span);
          break;
        }
      }
      return total;
    }

    void build_terraces (const Survey& s, Basis b, const HolaSite& site) {
      const auto& plan = *site.terraces;
      const auto clear = [&] (plan_position_t p, meters_t radius) {
        s.places.clearings.push_back ({ at_height (p, {}), radius });
      };
      for (const auto at : plan.pier)
        clear (moppe::plan (at), 1.4f * m);
      islands (b, site, [&] (const Plot& plot, SurfaceElevation h) {
        plot.pad (s.works, h, true);
        return plot.grid (4.f * m, [&] (plan_position_t p) {
          clear (p, 3.f * m);
          return true;
        });
      });
      for (int z = 2; z <= 23; z += 3)
        clear (b.point ({}, z * m), 2.5f * m);
      for (int x = -12; x < 0; x += 3)
        clear (b.point (x * m, 3.f * m), 3.f * m);
      for (std::size_t i = 0; i < plan.rooms.size (); ++i) {
        const auto p = moppe::plan (plan.rooms[i].at);
        const auto start = moppe::plan (plan.landings[i]);
        const auto r = hola::tents[i].radius * hola::mm + .6f * m;
        s.works.add ({ .center = p,
                       .half_x = r,
                       .elevation = s.land.ground (p),
                       .min_batter = 1.f * m,
                       .max_batter = 2.f * m,
                       .landscaped = true });
        clear (p, r + .8f * m);
        for (int j = 0; j < 8; ++j)
          clear (start + (p - start) * j / 8, 1.7f * m);
      }
    }

    plan_direction_t heading (int k, int of) {
      const radians_t a = 6.2831853f * u::rad * k / of;
      return plan_unit_direction (Vec2 (cos (a), sin (a)));
    }

    // Where there is no road to set the bearing, turn the gate away
    // from the nearest deep water within reach of a jetty.
    plan_direction_t bath_bearing (const Survey& s,
                                   plan_position_t p,
                                   plan_direction_t fallback) {
      auto nearest = 70.f * m;
      for (int k = 0; k < 16; ++k) {
        const auto dir = heading (k, 16);
        for (auto d = 24.f * m; d < nearest; d += 8.f * m)
          if (s.depth (p - along (dir, d)) > .9f * m) {
            fallback = dir;
            nearest = d;
            break;
          }
      }
      return fallback;
    }

    // A common across an inlet isn't a short walk. Trace the ground
    // between the two, without cutting a path through the reserve.
    bool dry_walk (const Survey& s, plan_position_t from, plan_position_t to) {
      const auto d = terrain::torus_offset (from, to, s.land.period);
      const auto steps = int (std::ceil (meters_value (length (d)) / 3.f));
      auto h = s.land.ground (from);
      for (int j = 1; j <= steps; ++j) {
        const auto q = from + d * j / steps;
        const auto next = s.land.ground (q);
        if (next <= s.land.water (q) || abs (next - h) > 1.5f * m)
          return false;
        h = next;
      }
      return true;
    }

    // The plan on holasauna.com is a 50 by 40 metre prototype, without
    // a geographic address. Turn its south gate towards the local road,
    // and choose the lot with the finest outlook a car can still reach.
    std::optional<HolaSite> ranch (const Survey& s,
                                   const terrain::RoadNetwork& roads,
                                   std::uint32_t seed) {
      MOPPE_PROFILE_ZONE ("startup.hola");
      struct Lot {
        Basis b;
        meters_t road_z, cost;
      };
      std::vector<Lot> lots, frontages;
      const auto rate = [&] (Lot l) -> std::optional<Lot> {
        const auto& b = l.b;
        const Plot pad { b, {}, {}, 27.f * m, 22.f * m };
        // Match the gate rather than the centre so the graded pad never
        // ends in a step on the walk from the parking bay.
        const auto gate = b.point ({}, 23.f * m);
        const auto h = s.land.ground (gate);
        auto cost = s.distance (b.origin) * .0005f;
        if (!pad.grid (9.f * m,
                       [&] (plan_position_t p) {
                         const auto rise =
                           abs (meters_t (s.land.ground (p) - h));
                         cost += rise * .08f;
                         return rise < 4.f * m &&
                                s.land.water (p) < h - .3f * m;
                       }) ||
            s.depth (gate) >= meters_t {} || !s.room (pad))
          return {};
        l.cost = cost - outlook (s, b, h, 12, 14);
        return l;
      };
      // Most of the search is here, over tens of thousands of gates. They
      // are rated side by side and kept in the order they were found, so
      // the choice does not depend on the number of threads.
      const auto consider = [&] (std::span<const Lot> candidates) {
        std::vector<std::optional<Lot>> rated (candidates.size ());
        parallel_chunks (
          candidates.size (), 32, [&] (std::size_t begin, std::size_t end) {
            for (auto i = begin; i < end; ++i)
              rated[i] = rate (candidates[i]);
          });
        for (const auto& l : rated)
          if (l)
            lots.push_back (*l);
      };
      const auto height = [&] (const Lot& l) {
        return s.land.ground (l.b.point ({}, 23.f * m));
      };
      std::optional<HolaSite> site;
      std::optional<Plot> chosen;
      const auto by_cost = [] (const Lot& a, const Lot& b) {
        return a.cost < b.cost;
      };
      const auto approach = [&] (const Lot& l) -> std::optional<HolaSite> {
        const auto gate = l.b.point ({}, 23.f * m);
        HolaSite candidate {
          l.b.frame ({}, height (l)), s.ground (gate), -level (l.b.f), {}, {}
        };
        if (l.road_z > meters_t {}) {
          std::vector<plan_position_t> walk;
          if (!Garden::parking (s,
                                l.b,
                                l.road_z,
                                l.b.point (4.f * m, 26.f * m),
                                gate,
                                candidate.driveway,
                                walk))
            return {};
          for (const auto p : walk)
            candidate.approach.push_back (s.ground (p));
        }
        return candidate;
      };
      const auto settle = [&] {
        // Every lot had a coarse look. Take a closer one at the best.
        std::ranges::stable_sort (lots, by_cost);
        const auto best =
          std::span (lots).first (std::min<std::size_t> (lots.size (), 48));
        parallel_chunks (
          best.size (), 1, [&] (std::size_t begin, std::size_t end) {
            for (auto& l : best.subspan (begin, end - begin))
              l.cost += outlook (s, l.b, height (l), 12, 14) -
                        outlook (s, l.b, height (l), 36, 40);
          });
        std::ranges::stable_sort (best, by_cost);
        for (const auto& l : lots) {
          site = approach (l);
          if (!site)
            continue;
          chosen = Plot { l.b, {}, {}, 27.f * m, 22.f * m };
          return;
        }
      };
      for (const auto& road : roads.roads) {
        if (!s.land.roads || road.kind != terrain::Road::Kind::Road ||
            road.tier == terrain::WayTier::Highway || road.abandoned > age_t {})
          continue;
        meters_t next {};
        for (std::size_t i = 1; i < road.points.size (); ++i) {
          const auto d = road.points[i] - road.points[i - 1];
          const auto run = length (d);
          for (; next < run; next += 14.f * m) {
            const auto p = terrain::wrap (road.points[i - 1] +
                                            along (direction_of (d), next),
                                          s.land.period);
            const auto lane = s.land.roads->nearest (p);
            if (!lane.found || lane.bridge || lane.tunnel)
              continue;
            const auto z = 31.f * m + lane.half_width + lane.shoulder;
            const auto normal = side (lane.direction);
            for (auto f : { normal, -normal }) {
              frontages.push_back ({ { p - along (f, z), f }, z, {} });
            }
          }
          next -= run;
        }
      }
      consider (frontages);
      settle ();
      if (!site) {
        // Without a road the gate may turn any way. Survey the whole map
        // coarsely, then shift and turn the finest few until the pools
        // face their view squarely.
        lots.clear ();
        std::vector<Lot> fields;
        s.inland (seed, [&] (plan_position_t p) {
          for (int k = 0; k < 8; ++k)
            fields.push_back ({ { p, heading (k, 8) }, {}, {} });
        });
        consider (fields);
        std::ranges::stable_sort (lots, by_cost);
        const auto pitch = std::max (
          22.f * m, std::max (x_of (s.land.period), z_of (s.land.period)) / 72);
        std::vector<plan_position_t> spots;
        for (const auto& l : lots) {
          if (spots.size () == 6)
            break;
          if (std::ranges::none_of (spots, [&] (plan_position_t p) {
                return s.distance_between (p, l.b.origin) < 2 * pitch;
              }))
            spots.push_back (l.b.origin);
        }
        fields.clear ();
        for (const auto spot : spots)
          for (int i = -3; i <= 3; ++i)
            for (int j = -3; j <= 3; ++j)
              for (int k = 0; k < 16; ++k)
                fields.push_back (
                  { { terrain::wrap (
                        spot + plan_displacement (i * pitch / 6, j * pitch / 6),
                        s.land.period),
                      heading (k, 16) },
                    {},
                    {} });
        consider (fields);
        settle ();
      }
      const auto* layout = environment ("MOPPE_HOLA");
      const std::string_view mode = layout ? layout : "";
      if (site && mode != "original" && mode != "terraces") {
        // The first survey found the common, not the building site. Leave
        // its whole garden and the view out to the water in public hands.
        const auto common = chosen->basis;
        const auto outside = [&] (plan_position_t p, meters_t radius) {
          const auto d =
            terrain::torus_offset (common.origin, p, s.land.period);
          const auto z = dot (d, common.f);
          // Stop at the gate. A yard across the lane can share its
          // stopping place without intruding on the outlook.
          return z > 24.f * m + radius || z < -120.f * m - radius ||
                 abs (dot (d, side (common.f))) > 36.f * m + radius;
        };
        constexpr auto neighbourhood = 320.f * m;
        constexpr auto reach = 42.f * m; // farthest footing and its batter
        // Search independently of the old rectangle, including shoulders
        // it could never have fitted.
        if (site->driveway.empty ()) {
          frontages.clear ();
          constexpr auto pitch = 16.f * m;
          for (auto x = -neighbourhood; x <= neighbourhood; x += pitch)
            for (auto z = -neighbourhood; z <= neighbourhood; z += pitch) {
              const auto p = terrain::wrap (common.point (x, z), s.land.period);
              if (!outside (p, reach) ||
                  s.distance_between (common.origin, p) > neighbourhood ||
                  s.depth (p) >= meters_t {})
                continue;
              frontages.push_back (
                { { p, bath_bearing (s, p, common.f) }, {}, {} });
            }
        }
        constexpr auto missing_pier = 90.f * m;
        std::vector<Lot> edges;
        for (auto l : frontages) {
          const auto& b = l.b;
          const auto distance = s.distance_between (common.origin, b.origin);
          if (distance > neighbourhood || !outside (b.origin, reach) ||
              s.depth (b.point ({}, 23.f * m)) >= meters_t {} ||
              !dry_walk (s, common.origin, b.origin))
            continue;
          // Put the back of the lodge against a stand, leaving the open
          // centre of the meadow free. Never count trees under the roof.
          l.cost = distance * .12f;
          if (s.land.forest)
            for (int x : { -24, -12, 0, 12, 24 })
              l.cost -= 10.f * m *
                        s.land.forest (b.point (x * m, 29.f * m))
                          .numerical_value_in (one);
          if (s.depth (b.point (-5.f * m, -63.f * m)) < .9f * m)
            l.cost += missing_pier;
          edges.push_back (l);
        }
        std::ranges::stable_sort (edges, by_cost);
        // Fit a lodge to each of the best frontages, at three angles. The
        // first of the cheapest wins, as if they were tried in turn.
        struct Trial {
          Basis b;
          std::optional<HolaSite> site;
          meters_t cost = infinity;
        };
        const auto shortlist =
          std::span (edges).first (std::min<std::size_t> (96, edges.size ()));
        constexpr std::array turns { 0, -1, 1 };
        std::vector<Trial> trials (shortlist.size () * turns.size ());
        const auto fit = [&] (const Lot& l, int turn, Trial& out) {
          const auto b = l.b.bend (displacement ({}, {}, 23.f * m),
                                   turn * .18f * grade[one]);
          if (!outside (b.origin, reach) ||
              (turn &&
               (s.distance_between (common.origin, b.origin) > neighbourhood ||
                !dry_walk (s, common.origin, b.origin))) ||
              !s.room ({ b, {}, 4.f * m, 22.f * m, 17.f * m }))
            return;
          auto trial = approach ({ b, l.road_z, {} });
          if (!trial)
            return;
          auto cost = terraces (s, b, *trial, true);
          if (cost == infinity)
            return;
          const auto& pier = trial->terraces->pier;
          if (!std::ranges::all_of (pier, [&] (position_t p) {
                return outside (plan (p), 3.f * m);
              }))
            return;
          // Replace the coarse shore estimate with the actual walk.
          cost += l.cost;
          if (s.depth (l.b.point (-5.f * m, -63.f * m)) < .9f * m)
            cost -= missing_pier;
          if (pier.empty ())
            cost += missing_pier;
          out = { b, std::move (trial), cost };
        };
        parallel_chunks (
          trials.size (), 1, [&] (std::size_t begin, std::size_t end) {
            for (auto i = begin; i < end; ++i)
              fit (shortlist[i / turns.size ()],
                   turns[i % turns.size ()],
                   trials[i]);
          });
        const auto best = std::ranges::min_element (trials, {}, &Trial::cost);
        if (best == trials.end () || best->cost == infinity)
          return {};
        site = std::move (best->site);
        site->terraces->common =
          common.frame ({}, s.land.ground (common.origin));
        chosen->basis = best->b;
      }
      if (site) {
        const auto& pad = *chosen;
        const auto& b = pad.basis;
        if (!site->terraces && mode != "original")
          terraces (s, b, *site, false);
        if (site->terraces)
          build_terraces (s, b, *site);
        else {
          site->plot = b.frame ({}, s.land.ground (plan (site->arrival)));
          pad.pad (s.works, s.land.ground (plan (site->arrival)), true);
          pad.clear (s.places);
        }
        for (const auto p : site->driveway)
          s.places.clearings.push_back ({ at_height (p, {}), 3.4f * m });
        if (site->driveway.empty ())
          s.trail (site->approach,
                   { plan (site->arrival), b.point ({}, 18.f * m) });
      }
      return site;
    }

    struct GardenSearch {
      const Survey& s;
      meters_t best = infinity;
      std::optional<Garden> chosen;

      void consider (Garden g, meters_t cost) {
        const auto& b = g.plot;
        const auto gate = b.point (displacement (k_gate_origin));
        cost += s.distance (gate) * .00016f;
        if (cost >= best || s.depth (gate) > -.35f * m)
          return;
        const auto front = s.land.ground (gate);
        const auto rise =
          meters_t (s.land.ground (b.point (5.4f * m, -33.8f * m)) - front);
        if (rise < -2.f * m || rise > 6.f * m)
          return;
        // The real walk rises by about 2.3 m in 71 m. Prefer that
        // modest slope and small crossfalls over expensive grading.
        cost += abs (rise - 2.3f * m) * 1.8f;
        if (cost >= best)
          return;
        meters_t roughness {};
        for (auto z : { -32.f * m, -17.f * m, -5.f * m, 10.f * m, 29.f * m })
          for (auto x : { -8.f * m, 0.f * m, 10.f * m, 20.f * m }) {
            const auto p = b.point (x, z);
            const auto t =
              ((33.f * m - z) / (67.f * m)).numerical_value_in (one);
            const auto y = s.land.ground (p);
            const auto error = abs (meters_t (y - front) - rise * t);
            if (error > 2.f * m || s.land.water (p) > y - .20f * m)
              return;
            roughness = std::max (roughness, error);
            cost += error * .16f;
          }
        cost += roughness * 1.2f;
        if (cost >= best ||
            !std::ranges::all_of (g.plots (),
                                  [&] (const Plot& p) { return s.room (p); }))
          return;
        if (g.roadside) {
          // A flat garden can still be separated from its road by an
          // impassable cutting or a wet strip on the verge.
          const auto road = b.point ({}, g.road_z);
          const auto run = length (road - gate);
          const auto count = int (std::ceil (meters_value (run)));
          auto last = front;
          for (int i = 1; i <= count; ++i) {
            const auto p = gate + (road - gate) * i / count;
            const auto y = s.land.ground (p);
            if (y <= s.land.water (p) || abs (y - last) > .25f * run / count)
              return;
            last = y;
          }
        }
        if (g.roadside && !g.pull_in (s))
          return;
        if (g.roadside && s.room (g.opposite ())) {
          auto y = s.land.ground (g.opposite ().centre ());
          g.across_road = g.opposite ().grid (9.f * m, [&] (plan_position_t p) {
            return abs (s.land.ground (p) - y) < 1.f * m;
          });
        }
        if (!g.across_road)
          cost += .6f * m;
        if (cost < best) {
          chosen = g;
          best = cost;
        }
      }

      void roads (const terrain::RoadNetwork& network, std::uint32_t seed) {
        const auto f = garden_view ();
        const auto n = network.roads.size ();
        const auto lane =
          normalized (plan_value (side (f)) - plan_value (f) * .13287f);
        for (std::size_t j = 0; j < n; ++j) {
          const auto& road = network.roads[(seed + j) % n];
          if (road.kind != terrain::Road::Kind::Road ||
              road.tier == terrain::WayTier::Highway ||
              road.abandoned > age_t::zero ())
            continue;
          meters_t next {};
          for (std::size_t i = 1; i < road.points.size (); ++i) {
            const auto d = road.points[i] - road.points[i - 1];
            const auto run = length (d);
            if (run <= next) {
              next -= run;
              continue;
            }
            const auto tangent = direction_of (d);
            const auto alignment = std::abs (dot (plan_value (tangent), lane));
            for (; next < run; next += 21.f * m) {
              if (alignment < .91f)
                continue;
              const auto p = terrain::wrap (
                road.points[i - 1] + along (tangent, next), s.land.period);
              const auto sample = s.land.roads ? s.land.roads->nearest (p)
                                               : terrain::RoadSample {};
              if (sample.bridge || sample.tunnel)
                continue;
              const auto width = sample.half_width + sample.shoulder;
              const auto z = std::max (42.074f * m, 40.f * m + width);
              const auto cost =
                (1.f - alignment) * 18.f * m +
                (road.loop || sample.paved ? .8f * m : meters_t {});
              consider (
                { { p - along (f, z), f }, true, false, z, width + .9f * m },
                cost);
            }
            next -= run;
          }
        }
      }
    };
  }

  RigaSites plan_riga_sites (const PlaceGround& ground,
                             const terrain::RiverNetwork& rivers,
                             const terrain::RoadNetwork& roads,
                             PlacesPlan& places,
                             terrain::SiteEarthworks& works,
                             position_t spawn,
                             std::uint32_t seed) {
    using namespace riga_survey;
    RigaSites sites;
    if (std::min (x_of (ground.period), z_of (ground.period)) < 100.f * m)
      return sites;
    Survey s { ground, places, works, plan (spawn) };
    Frontages frontages (roads, ground.period);
    BankSearch bank { s, frontages, {} };
    bank.rivers (rivers, seed, true);
    if (!bank.chosen)
      bank.rivers (rivers, seed, false);
    if (!bank.chosen)
      bank.lakes (true);
    if (!bank.chosen)
      bank.lakes (false);
    if (!bank.chosen)
      s.inland (seed, [&] (plan_position_t p) {
        if (s.depth (p) < -.25f * m)
          bank.fit (p,
                    river_view (),
                    {},
                    {},
                    std::nullopt,
                    s.distance (p) * .001f,
                    false);
      });
    if (bank.chosen) {
      const auto count = places.clearings.size ();
      sites.fukusima = bank.chosen->build (s);
      frontages.turn_in (s,
                         std::span (places.clearings).first (count),
                         bank.chosen->yard.f,
                         bank.drive);
      sites.fukusima->driveway = std::move (bank.drive);
      for (const auto p : sites.fukusima->driveway)
        places.clearings.push_back ({ at_height (p, {}), 3.4f * m });
    }
    GardenSearch garden { s };
    garden.roads (roads, seed);
    if (!garden.chosen)
      s.inland (seed, [&] (plan_position_t p) {
        garden.consider (
          { { p, garden_view () }, false, false, 40.f * m, 4.f * m }, {});
      });
    if (garden.chosen)
      sites.kalna = garden.chosen->build (s);
    sites.hola = ranch (s, roads, seed);
    keep_trees (places, ground.period, sites);
    return sites;
  }

  RigaSites plan_riga_sites (const WorldGround& ground,
                             PlacesPlan& places,
                             terrain::SiteEarthworks& works,
                             position_t spawn,
                             std::uint32_t seed) {
    return plan_riga_sites (ground.place_ground (),
                            ground.generated.rivers (),
                            ground.generated.roads (),
                            places,
                            works,
                            spawn,
                            seed);
  }

  PlaceGround fit_riga_sites (const WorldGround& ground, RigaSites& sites) {
    // At 80 km the near mesh vertices are nearly five metres apart. A
    // small pad may fall entirely between vertices. Fit to the triangles
    // that actually support a walker, even if the player starts far away.
    constexpr auto m = u::m;
    auto land = ground.place_ground ();
    const auto* cache = mov::attached_refinement (ground.surface ());
    struct Patch {
      plan_position_t centre;
      std::shared_ptr<const terrain::FineTerrainSnapshot> tiles;
    };
    std::vector<Patch> patches;
    if (cache && cache->active ()) {
      const auto& d = cache->coarse_domain ();
      const auto step = std::max (d.spacing_x (), d.spacing_z ()) / 4;
      const auto add = [&] (position_t p, meters_t radius) {
        patches.push_back (
          { plan (p), cache->snapshot_around (plan (p), radius + step) });
      };
      if (const auto& f = sites.fukusima)
        add (f->yard.world (displacement (12.f * m, {}, {})), 56.f * m);
      if (const auto& k = sites.kalna)
        add (k->plot.world (displacement ({}, {}, 15.f * m)), 57.f * m);
      if (const auto& h = sites.hola)
        add (h->plot.at, 36.f * m);
    }
    land.ground = [ground, patches = std::move (patches)] (plan_position_t p) {
      const auto distance = [&] (const Patch& patch) {
        const auto d =
          terrain::torus_offset (p, patch.centre, ground.period ());
        return dot (d, d);
      };
      const auto at = std::ranges::min_element (patches, {}, distance);
      const auto* fine = at == patches.end () ? nullptr : at->tiles.get ();
      return terrain::surface_elevation_point (
        mov::mesh_triangle (
          ground.surface (), p, fine, &ground.generated.road_surface ())
          .height);
    };

    const auto fit = [&] (position_t& p) {
      p = terrain::at_elevation (plan (p), land.ground (plan (p)));
    };
    const auto path = [&] (auto& site) {
      fit (site.arrival);
      for (auto* trail : { &site.approach, &site.path })
        for (auto& p : *trail)
          fit (p);
    };
    if (auto& h = sites.hola) {
      fit (h->arrival);
      for (auto& p : h->approach)
        fit (p);
    }
    if (auto& f = sites.fukusima) {
      path (*f);
      for (auto* part : { &f->fire,
                          &f->bar,
                          &f->camp,
                          &f->picnic,
                          &f->furnace,
                          &f->hammock,
                          &f->swing,
                          &f->container,
                          &f->bus,
                          &f->corner,
                          &f->tail })
        fit (part->at);
      // The first wall starts against the sauna. Match its exposed end
      // to the corner without changing the level interior or the stairs.
      f->wall.at = at_height (plan (f->wall.at), y_of (f->corner.at));
      // The short inland pole ends 20 cm above the hammock datum. Seat
      // it on shallow banks without lowering the ropes into the slope.
      const auto pole =
        f->hammock.world (displacement (.605f * m, {}, -5.14f * m));
      const auto foot = meters_t (land.ground (plan (pole)).delta_from_zero ());
      const auto h = y_of (f->hammock.at);
      f->hammock.at = at_height (plan (f->hammock.at),
                                 std::clamp (foot - .22f * m, h - .15f * m, h));
    }
    if (auto& k = sites.kalna) {
      path (*k);
      for (auto& p : k->door_walk)
        fit (p);
      for (auto* part : { &k->gate,
                          &k->container,
                          &k->workbench,
                          &k->toilet,
                          &k->picnic,
                          &k->playhouse,
                          &k->tunnel,
                          &k->beds,
                          &k->second_bed,
                          &k->rear_beds,
                          &k->sand,
                          &k->bench,
                          &k->hammock,
                          &k->branches,
                          &k->streetfront })
        fit (part->at);
      k->platforms.at =
        at_height (plan (k->platforms.at), y_of (k->playhouse.at));
      k->water = waterworks (*k, [&] (plan_position_t p) {
        return meters_t (land.ground (p).delta_from_zero ());
      });
    }
    return land;
  }
}
