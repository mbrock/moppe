#include <moppe/game/shore_plan.hh>

#include <moppe/game/convivial_places.hh>
#include <moppe/mov/boat.hh>
#include <moppe/shared/place_ground.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <functional>
#include <istream>
#include <limits>
#include <optional>
#include <queue>
#include <stdexcept>
#include <string>
#include <vector>

namespace moppe::game {
  std::optional<position_t> shore_skiff_berth (const Jetty& pier,
                                               const PlaceGround& ground,
                                               meters_t clearance) {
    // Keep the rowboat on its side. Test both gunwales and the keel
    // from the propeller past the bow, then the first boat lengths of
    // open water. A wide cove can still have an impassable shallow lip.
    const auto side = spatial::left_of (pier.out);
    // The origin is a metre from the transom. Leave the helm beside
    // the end of the pier, with the propeller in at least 30 cm of
    // water for the skeg, bottom clearance and a useful bite.
    const auto at = spatial::moved (
      spatial::moved (pier.root, pier.out, pier.length + .50f * u::m),
      side,
      pier.half_width + 1.05f * u::m);
    const auto lake = ground.water (plan (at));
    const auto half = mov::Boat::half_beam;
    for (auto d = z_of (mov::Boat::hub); d <= mov::Boat::stem + 20.f * u::m;
         d += .5f * u::m) {
      const auto mid = spatial::moved (at, pier.out, d);
      for (auto x : { -half, meters_t {}, half }) {
        const auto p =
          terrain::wrap (plan (spatial::moved (mid, side, x)), ground.period);
        if (abs (ground.water (p) - lake) > .05f * u::m ||
            lake - ground.ground (p) < clearance)
          return std::nullopt;
      }
    }
    return terrain::at_elevation (plan (at), lake);
  }

  proportion_t shore_care (const std::optional<ShoreDelivery>& delivery) {
    if (!delivery)
      return .1f * proportion[one];
    // An illustrative half hour each way puts a visit halfway between
    // the two studies in the imagery brief. Keep the actual time too.
    const auto trips = scalar_value (delivery->time / (1800.f * u::s));
    return (.1f + .8f / (1.f + trips)) * proportion[one];
  }

  namespace {
    speed_t delivery_speed (terrain::WayTier tier) {
      using Tier = terrain::WayTier;
      constexpr auto mps = u::m / u::s;
      switch (tier) {
      case Tier::Highway:
      case Tier::CountryRoad:
        return 5.f * mps;
      case Tier::ForestTrack:
        return 3.f * mps;
      case Tier::Trail:
        return 1.4f * mps;
      default:
        return 1.f * mps;
      }
    }

    // Two seeds split the actual way at the new junction. Nearby villages
    // across a channel have to come round by the bridge like everyone else.
    std::optional<ShoreDelivery>
    find_delivery (const terrain::RouteGraph& graph,
                   const terrain::RouteWay& split,
                   meters_t before,
                   meters_t after,
                   meters_t walk) {
      using Stop = std::pair<seconds_t, std::uint32_t>;
      std::priority_queue<Stop, std::vector<Stop>, std::greater<>> queue;
      const auto never = std::numeric_limits<float>::infinity () * u::s;
      std::vector<seconds_t> times (graph.nodes.size (), never);
      std::vector<meters_t> lengths (graph.nodes.size ());
      const auto visit = [&] (std::uint32_t node, meters_t d, seconds_t t) {
        if (node < times.size () && t < times[node]) {
          times[node] = t;
          lengths[node] = d;
          queue.emplace (t, node);
        }
      };
      if (split.abandoned > age_t {})
        return std::nullopt;
      const auto on_foot = walk / (1.25f * u::m / u::s);
      const auto speed = delivery_speed (split.tier);
      visit (split.from, walk + before, on_foot + before / speed);
      visit (split.to, walk + after, on_foot + after / speed);
      while (!queue.empty ()) {
        const auto [time, here] = queue.top ();
        queue.pop ();
        if (time > times[here] || here >= graph.incident.size ())
          continue;
        for (auto index : graph.incident[here]) {
          const auto& way = graph.ways[index];
          if (way.abandoned > age_t {})
            continue;
          visit (way.from == here ? way.to : way.from,
                 lengths[here] + way.length,
                 time + way.length / delivery_speed (way.tier));
        }
      }
      std::optional<ShoreDelivery> best;
      for (const auto& place : graph.places) {
        using Kind = terrain::PlaceKind;
        if ((place.kind != Kind::Harbor && place.kind != Kind::Village) ||
            place.abandoned > age_t {} || place.node >= times.size ())
          continue;
        const auto time = times[place.node];
        if (time < (best ? best->time : never))
          best = ShoreDelivery { place.at, lengths[place.node], time };
      }
      return best;
    }
  }

  // The field only identifies a cell in the trail corridor. Project
  // back onto the real survey line before cutting or posting the turn.
  std::optional<ShoreDelivery>
  join_shore_trail (SiteTrail& trail,
                    const terrain::RouteGraph& graph,
                    const PlaceGround& ground,
                    meters_t reach) {
    auto& path = trail.points;
    if (path.size () < 2)
      throw std::runtime_error ("missing shore approach");
    const auto from = path.front ();
    std::optional<plan_direction_t> tangent;
    auto junction = from;
    const terrain::RouteWay* split = nullptr;
    meters_t before {}, after {};
    for (const auto& way : graph.ways) {
      meters_t run {};
      for (std::size_t i = 1; i < way.points.size (); ++i) {
        const auto a = way.points[i - 1];
        const auto line =
          terrain::torus_offset (a, way.points[i], ground.period);
        const auto span = length (line);
        if (span < .01f * u::m)
          continue;
        run += span;
        const auto d = terrain::torus_offset (a, from, ground.period);
        const auto t = std::clamp (
          scalar_value (dot (d, line) / dot (line, line)), 0.f, 1.f);
        const auto offset = line * t - d;
        if (length (offset) > reach)
          continue;
        junction = from + offset;
        reach = length (offset);
        tangent = direction_of (line);
        split = &way;
        before = run - (1.f - t) * span;
      }
      if (split == &way)
        after = run - before;
    }
    if (!tangent)
      throw std::runtime_error ("shore plan misses the route graph");
    if (reach > .25f * u::m)
      path.insert (path.begin (), junction);
    else
      path.front () = junction;
    if (length (path[1] - path.front ()) < .01f * u::m)
      throw std::runtime_error ("empty turn into shore plan");
    trail.distance = meters_t {};
    for (std::size_t i = 1; i < path.size (); ++i)
      trail.distance += length (path[i] - path[i - 1]);
    trail.place_post (ground, *tangent);
    trail.post = terrain::wrap (trail.post, ground.period);
    return find_delivery (graph, *split, before, after, trail.distance);
  }

  namespace {
    std::optional<Jetty>
    fit_shore_pier (plan_position_t bank,
                    plan_direction_t out,
                    const PlaceGround& ground,
                    const terrain::SiteEarthworks& shelves,
                    meters_t pitch,
                    std::optional<meters_t> from_water = {}) {
      const auto shaped = [&] (plan_position_t p) {
        return shelves.ground (p, ground.ground (p));
      };
      // Fine tiles grade the interpolated bed, while the coarse surface
      // interpolates graded nodes. Fit the walk and berth on both.
      const auto coarse = [&] (plan_position_t p) {
        if (shelves.empty ())
          return shaped (p);
        auto u = scalar_value (x_of (p) / pitch);
        auto v = scalar_value (z_of (p) / pitch);
        const auto x = std::floor (u), z = std::floor (v);
        const auto row = [&] (int j) {
          const auto node = [&] (int i) {
            return shaped (terrain::wrap (
              plan_position ((x + i) * pitch, (z + j) * pitch), ground.period));
          };
          const auto a = node (0);
          return a + (node (1) - a) * (u - x);
        };
        const auto a = row (0);
        return a + (row (1) - a) * (v - z);
      };
      const auto upper = [&] (plan_position_t p) {
        return std::max (shaped (p), coarse (p));
      };
      const auto bed = std::min (shaped (bank), coarse (bank));
      auto highest = upper (bank);
      const auto forward = unit_direction (lift (plan_value (out)));
      // WaterColumn returns sea level on dry ground, even at a high
      // mountain lake. Measure the deck from the wet end of the pier.
      const auto limit = (from_water ? 80.f : 28.f) * u::m;
      for (auto reach = 1.f * u::m; reach <= limit; reach += 1.f * u::m) {
        const auto p = terrain::wrap (bank + along (out, reach), ground.period);
        const auto floor = upper (p);
        const auto water = ground.water (p);
        highest = std::max (highest, floor);
        const auto depth = from_water.value_or (.30f * u::m);
        if (reach < 6.f * u::m || water - floor < depth + .06f * u::m)
          continue;
        const auto deck = water + shore_freeboard;
        if (highest > deck ||
            (from_water ? bed < water : deck - bed > .25f * u::m))
          break;
        const Jetty pier {
          .root = terrain::at_elevation (bank, deck),
          .out = forward,
          .length = reach,
          .deck = deck,
          .half_width = 0.78f * u::m,
        };
        const auto boat =
          terrain::wrap (pier.rowboat_position (), ground.period);
        if (ground.water (boat) - upper (boat) < std::min (depth, .25f * u::m))
          continue;
        return pier;
      }
      return std::nullopt;
    }
  }

  std::optional<Jetty> shore_pier_between (plan_position_t dry,
                                           plan_position_t wet,
                                           terrain::SurfaceElevation lake,
                                           const PlaceGround& ground,
                                           meters_t clearance) {
    const auto target = std::min (ground.ground (dry), lake + .19f * u::m);
    if (ground.ground (dry) < lake || ground.ground (wet) >= lake)
      return std::nullopt;
    const auto step = terrain::torus_offset (dry, wet, ground.period);
    const auto out = direction_of (step);
    auto low = meters_t {}, high = length (step);
    const auto at = [&] (meters_t d) {
      return terrain::wrap (dry + along (out, d), ground.period);
    };
    while (high - low > .01f * u::m) {
      const auto mid = (low + high) / 2;
      (ground.ground (at (mid)) >= target ? low : high) = mid;
    }
    const auto root = at (low);
    if (ground.water (root) > ground.ground (root))
      return std::nullopt;
    auto pier = fit_shore_pier (root,
                                out,
                                ground,
                                terrain::SiteEarthworks (ground.period),
                                {},
                                clearance);
    if (!pier || abs (pier->deck - shore_freeboard - lake) > .05f * u::m)
      return std::nullopt;
    return pier;
  }

  std::optional<Jetty> fit_shore_trees (const Jetty& pier,
                                        const PlaceGround& ground,
                                        std::span<const mov::Trunk> trees,
                                        meters_t setback) {
    // The survey knew forest cover. Now an actual trunk can turn the
    // pier. Keep the shore end on the path. Try the two tangents to
    // the trunk offset by half a deck and room to grow, then keep the
    // least movement of the two ends that still leaves a usable berth.
    const auto period = ground.period;
    const auto gap = [&] (const Jetty& j, const mov::Trunk& tree) {
      const auto d =
        terrain::torus_offset (plan (j.root), plan (tree.root), period);
      const auto out = plan_unit_direction (plan (direction_value (j.out)));
      const auto s =
        std::clamp (meters_t (dot (d, out)), meters_t {}, j.length);
      return length (d - along (out, s)) - j.half_width - tree.radius;
    };
    const auto root = plan (pier.root);
    const auto out = plan_unit_direction (plan (direction_value (pier.out)));
    const auto tip = root + along (out, pier.length);
    const auto clearance = .30f * u::m;
    const terrain::SiteEarthworks graded (period);
    auto cost = 1e6f * u::m;
    std::optional<Jetty> best;
    bool conflict = false;
    for (const auto& tree : trees) {
      if (gap (pier, tree) >= clearance)
        continue;
      conflict = true;
      const auto offset =
        pier.half_width + tree.radius + clearance + .01f * u::m;
      for (auto back = meters_t {}; back <= std::min (setback, 5.f * u::m);
           back += .25f * u::m) {
        const auto start = root - along (out, back);
        const auto d = terrain::torus_offset (start, plan (tree.root), period);
        if (length (d) <= offset)
          continue;
        const auto sine = scalar_value (offset / length (d));
        const auto base = d * std::sqrt (1.f - sine * sine);
        const auto side = spatial::left_of (direction_of (d));
        for (auto sign : { -1.f, 1.f }) {
          const auto way = direction_of (base + along (side, offset * sign));
          if (dot (plan_value (out), plan_value (way)) < .80f)
            continue;
          const auto changed = fit_shore_pier (
            terrain::wrap (start, period), way, ground, graded, meters_t {});
          if (!changed || abs (changed->deck - pier.deck) > .05f * u::m)
            continue;
          const auto movement =
            back + length (start + along (way, changed->length) - tip);
          if (movement >= cost ||
              std::ranges::any_of (trees, [&] (const auto& other) {
                return gap (*changed, other) < clearance;
              }))
            continue;
          cost = movement;
          best = changed;
        }
      }
    }
    return conflict ? best : std::optional (pier);
  }

  // Validate the entire survey before adding anything to the layout.
  ShoreVisit read_shore_plan (std::istream& in,
                              const PlaceGround& ground,
                              std::uint32_t seed,
                              int resolution,
                              ConvivialPlacesPlan& places,
                              const terrain::RouteGraph* routes) {
    std::string version;
    std::uint32_t expected;
    int size;
    const auto metres = [&] {
      meters_t value {};
      if (!(in >> value.numerical_value_ref_in (u::m)) ||
          !std::isfinite (meters_value (value)))
        throw std::runtime_error ("invalid shore plan measurement");
      return value;
    };
    if (!(in >> version >> expected >> size) || resolution <= 0 ||
        (version != "shore-v1" && version != "shore-v2") || seed != expected ||
        size != resolution)
      throw std::runtime_error ("shore plan does not match this world");
    const meters_t extent = metres ();
    if (extent <= meters_t {} || extent != x_of (ground.period) ||
        extent != z_of (ground.period))
      throw std::runtime_error ("shore plan has a different extent");
    const auto pitch = extent / resolution;

    const auto point = [&] {
      const meters_t x = metres ();
      const meters_t z = metres ();
      if (x < meters_t {} || z < meters_t {} || x >= extent || z >= extent)
        throw std::runtime_error ("invalid shore plan point");
      return plan_position (x, z);
    };
    terrain::SiteEarthworks shelves (ground.period);
    if (version == "shore-v2") {
      // The unedited lake must agree with the survey at its wet
      // witness. Only allow the shallow, fill-only circular operation.
      const auto witness = point ();
      const auto lake = terrain::surface_elevation_point (metres ());
      int pads;
      if (!(in >> pads) || pads < 1 || pads > 2 ||
          ground.ground (witness) >= lake ||
          abs (ground.water (witness) - lake) > .05f * u::m)
        throw std::runtime_error ("shore shelf lake mismatch");
      for (int i = 0; i < pads; ++i) {
        const auto center = point ();
        const auto radius = metres ();
        if (radius <= meters_t {} || radius > 1000.f * u::m ||
            radius * 2 >= extent)
          throw std::runtime_error ("invalid shore shelf radius");
        shelves.add ({ .center = center,
                       .half_x = radius,
                       .elevation = lake + .36f * u::m,
                       .min_batter = 8.f * u::m,
                       .max_batter = 8.f * u::m,
                       .raise_bank = true });
      }
      // Check the actual map nodes, including across a world seam.
      // A stale survey must not fill a deep channel or another lake.
      for (const auto& pad : shelves.pads ()) {
        const auto bound = pad.half_x + pad.max_batter;
        const auto n = int (std::ceil (scalar_value (bound / pitch)));
        const auto cx = int (scalar_value (x_of (pad.center) / pitch));
        const auto cz = int (scalar_value (z_of (pad.center) / pitch));
        for (int z = cz - n; z <= cz + n; ++z) {
          for (int x = cx - n; x <= cx + n; ++x) {
            const auto p = terrain::wrap (plan_position (x * pitch, z * pitch),
                                          ground.period);
            const auto h = ground.ground (p);
            const auto lift = shelves.ground (p, h) - h;
            if (lift <= terrain::ElevationChange {})
              continue;
            const auto sheet = ground.water (p);
            if (lift > 2.51f * u::m ||
                (sheet > h && abs (sheet - lake) > .05f * u::m))
              throw std::runtime_error ("shore shelf exceeds its survey");
          }
        }
      }
    }
    const auto shaped = [&] (plan_position_t p) {
      return shelves.ground (p, ground.ground (p));
    };
    const auto seat = point ();
    const auto view = point ();
    const auto toward = terrain::torus_offset (seat, view, ground.period);
    const auto elevation = terrain::surface_elevation_point (metres ());
    int count;
    if (!(in >> count) || length (toward) < 1.f * u::m || count < 2 ||
        count > 2048)
      throw std::runtime_error ("invalid shore plan approach");
    const auto height = shaped (seat);
    if (abs (height - elevation) > 1.f * u::m || height <= ground.water (seat))
      throw std::runtime_error ("shore plan needs a dry matching site");

    ShoreVisit result;
    auto& path = result.trail.points;
    for (int i = 0; i < count; ++i) {
      auto p = point ();
      if (i) {
        const auto step =
          terrain::torus_offset (path.back (), p, ground.period);
        if (length (step) > 100.f * u::m || length (step) < .01f * u::m)
          throw std::runtime_error ("shore path has a discontinuity");
        p = path.back () + step;
      }
      path.push_back (p);
    }
    if (!(in >> std::ws).eof ()) {
      std::string tag;
      if (!(in >> tag) || tag != "glade")
        throw std::runtime_error ("unknown shore plan feature");
      const Glade glade { point (), metres (), point () };
      if (glade.radius <= meters_t {} || glade.radius >= extent / 2 ||
          ground.water (glade.cove) <= shaped (glade.cove) ||
          ground.water (glade.center) > shaped (glade.center))
        throw std::runtime_error ("shore plan glade or cove mismatch");
      result.glade = glade;
    }
    if (!(in >> std::ws).eof ())
      throw std::runtime_error ("extra data after shore plan");
    if (length (terrain::torus_offset (seat, path.back (), ground.period)) >
        100.f * u::m)
      throw std::runtime_error ("shore path misses the landing");

    if (routes)
      result.delivery =
        join_shore_trail (result.trail, *routes, ground, 1.5f * pitch);

    // The survey sees ungraded ground. A changed world, or the link
    // back to the real way, may now take the tread across open water.
    // Validate before extending any of the ordinary placement lists.
    std::vector<PlacesPlan::Clearing> clearings;
    for (std::size_t i = 1; i < path.size (); ++i) {
      const auto step = path[i] - path[i - 1];
      const int n = std::max (
        1, int (std::ceil (scalar_value (length (step) / (2.f * u::m)))));
      for (int j = 0; j < n; ++j) {
        const auto p =
          terrain::wrap (path[i - 1] + step * (float (j) / n), ground.period);
        const auto bed = shaped (p);
        if (ground.water (p) > bed + .01f * u::m)
          throw std::runtime_error ("water across the shore approach");
        clearings.push_back ({ terrain::at_elevation (p, bed), 1.8f * u::m });
      }
    }
    const auto end = terrain::wrap (path.back (), ground.period);
    if (ground.water (end) > shaped (end))
      throw std::runtime_error ("shore path ends in water");

    ConvivialProp bench;
    bench.at = terrain::at_elevation (seat, height);
    bench.forward = direction_of (at_height (seat + toward, meters_t {}) -
                                  at_height (seat, meters_t {}));
    bench.clearing_radius = 4.5f * u::m;
    result.jetty =
      fit_shore_pier (end,
                      direction_of (path.back () - path[path.size () - 2]),
                      ground,
                      shelves,
                      pitch);
    for (const auto& pad : shelves.pads ())
      places.earthworks.add (pad);
    result.seat = places.props.size ();
    places.props.push_back (bench);
    places.center_clearings.insert (
      places.center_clearings.end (), clearings.begin (), clearings.end ());
    return result;
  }
}
