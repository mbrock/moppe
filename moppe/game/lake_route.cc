#include <moppe/game/lake_route.hh>

#include <moppe/game/places.hh>
#include <moppe/mov/boat.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <tuple>

namespace moppe::game {
  std::vector<terrain::RiverReachId>
  river_lake_outlets (std::span<const terrain::WaterBody> bodies,
                      const terrain::RiverNetwork& rivers) {
    using namespace terrain;
    std::vector<RiverReachId> spills (bodies.size (), no_river_reach);
    for (const auto& reach : rivers.reaches)
      if (reach.upstream_body != no_water_body)
        spills[reach.upstream_body] = reach.id;

    std::vector<RiverReachId> outlets;
    for (const auto& lake : bodies) {
      if (lake.classification != WaterBodyClass::Lake || lake.channel_like)
        continue;
      const auto outlet = spills[lake.id];
      auto next = outlet;
      for (std::size_t n = 0;
           next != no_river_reach && n < rivers.reaches.size ();
           ++n) {
        const auto& reach = rivers.reaches[next];
        next = reach.downstream_reach;
        if (next != no_river_reach)
          continue;
        const auto body = reach.downstream_body;
        if (reach.downstream_ocean ||
            (body != no_water_body && bodies[body].ocean_connected)) {
          outlets.push_back (outlet);
          break;
        }
        if (body != no_water_body)
          next = spills[body];
      }
    }
    return outlets;
  }

  std::optional<meters_t> lake_opening (std::span<const plan_position_t> line,
                                        plan_position_t outlet,
                                        const PlaceGround& ground) {
    // Approximate the shore survey's clearance disk on the finished
    // water sheet. Looking only abeam mistakes a bend for open water.
    constexpr auto stride = 4.f * u::m;
    const auto clearance = [&] (plan_position_t at) {
      auto radius = 64.f * u::m;
      for (int i = 0; i < 12; ++i) {
        const auto angle = (PI2 * i / 12) * u::rad;
        const auto ray = plan_unit_direction (Vec2 (cos (angle), sin (angle)));
        for (auto r = stride; r < radius; r += stride) {
          const auto p = terrain::wrap (at + along (ray, r), ground.period);
          if (ground.ground (p) >= ground.water (p)) {
            radius = r;
            break;
          }
        }
      }
      return radius;
    };
    // Compare disks 24 m apart near this outlet only. Keep the first
    // equally strong widening so a bay on the approach can't retitle it.
    std::array<meters_t, 6> widths {};
    std::size_t count = 0;
    meters_t station {}, sample {}, gain = 4.f * u::m;
    std::optional<meters_t> opening;
    for (std::size_t i = 1; i < line.size (); ++i) {
      const auto leg = line[i] - line[i - 1];
      const auto run = length (leg);
      const auto miss =
        length (terrain::torus_offset (line[i], outlet, ground.period));
      if (miss > run + 240.f * u::m) {
        count = 0;
        sample = station += run;
        continue;
      }
      for (; sample < station + run; sample += stride) {
        const auto p =
          line[i - 1] + leg * scalar_value ((sample - station) / run);
        const auto room = clearance (p);
        auto& before = widths[count % widths.size ()];
        if (count >= widths.size () && room - before > gain &&
            room >= 1.5f * before) {
          gain = room - before;
          opening = sample - 3 * stride;
        }
        before = room;
        ++count;
      }
      station += run;
    }
    return opening;
  }

  namespace pilotage {
    constexpr auto lead = 18.f * u::m;
    constexpr auto step = 16.f * u::m;
    constexpr auto half_lane = 2.5f * u::m;
    constexpr auto reach = 4000.f * u::m;
    constexpr auto infinity = std::numeric_limits<float>::infinity () * u::m;

    struct Chart {
      const PlaceGround& ground;
      meters_t level;

      meters_t depth (plan_position_t point) const {
        const auto p = terrain::wrap (point, ground.period);
        const auto water = ground.water (p);
        if (!(abs (meters_t (water.delta_from_zero ()) - level) <= .05f * u::m))
          return {};
        return meters_t (water - ground.ground (p));
      }

      // Check the whole crossing at survey resolution before committing
      // to it. Keep room to steer on the lake. Only use the width of
      // the boat when slipping out beside the piles.
      bool lane (plan_position_t a,
                 plan_position_t b,
                 meters_t& least,
                 meters_t width = half_lane,
                 meters_t minimum = .30f * u::m) const {
        const auto d = b - a;
        const auto run = length (d);
        if (run < .02f * u::m)
          return false;
        const auto side = spatial::left_of (direction_of (d));
        const int n = int (std::ceil (scalar_value (run / (.5f * u::m))));
        for (int i = 0; i <= n; ++i) {
          const auto mid = a + d * (float (i) / n);
          for (auto off : { meters_t {}, -width, width }) {
            const auto h = depth (mid + along (side, off));
            if (!(h >= minimum))
              return false;
            least = std::min (least, h);
          }
        }
        return true;
      }

      // Try a straight reach first. Around a peninsula use A* on open
      // water, then replace the staircase with long sounded reaches.
      std::vector<plan_position_t> passage (plan_position_t a,
                                            plan_position_t b) const {
        auto clearance = infinity;
        if (lane (a, b, clearance))
          return { a, b };

        // A bounded inshore search, even if an isthmus cuts the two
        // arms apart. Test interiors of edges too, including diagonals.
        constexpr int span = 250;
        constexpr int side = 2 * span + 1;
        constexpr int start = span * side + span;
        const auto point = [&] (int i) {
          return a + plan_displacement ((i % side - span) * step,
                                        (i / side - span) * step);
        };
        struct Cell {
          meters_t run = infinity;
          int prev = -1;
        };
        std::vector<Cell> chart (side * side);
        using Visit = std::tuple<meters_t, meters_t, int>;
        std::priority_queue<Visit, std::vector<Visit>, std::greater<>> queue;
        chart[start].run = {};
        queue.emplace (length (b - a), meters_t {}, start);
        int last = -1;
        while (!queue.empty ()) {
          const auto [estimate, run, i] = queue.top ();
          queue.pop ();
          if (estimate > reach)
            break;
          if (run != chart[i].run)
            continue;
          const auto p = point (i);
          const auto remaining = length (b - p);
          if (remaining <= step * 1.5f &&
              (remaining < .02f * u::m || lane (p, b, clearance))) {
            last = i;
            break;
          }
          if (i % side == 0 || i % side == side - 1 || i / side == 0 ||
              i / side == side - 1)
            continue;
          for (int di : { -side,
                          -1,
                          1,
                          side,
                          -side - 1,
                          -side + 1,
                          side - 1,
                          side + 1 }) {
            const int j = i + di;
            const auto q = point (j);
            const auto travel = run + length (q - p);
            if (travel >= chart[j].run)
              continue;
            bool open = true;
            for (int k : { 4, 2, 1, 3 })
              if (!(depth (p + (q - p) * (.25f * k)) >= .55f * u::m)) {
                open = false;
                break;
              }
            if (!open)
              continue;
            chart[j] = { travel, i };
            queue.emplace (travel + length (b - q), travel, j);
          }
        }
        if (last == -1)
          return {};
        std::vector<plan_position_t> reverse { b };
        for (int i = last; i != start; i = chart[i].prev)
          if (length (point (i) - reverse.back ()) > .02f * u::m)
            reverse.push_back (point (i));
        std::vector<plan_position_t> result { a };
        while (!reverse.empty ()) {
          const auto at = result.back ();
          const auto next = std::ranges::find_if (
            reverse, [&] (auto q) { return lane (at, q, clearance); });
          if (next == reverse.end ())
            return {};
          result.push_back (*next);
          reverse.erase (next, reverse.end ());
        }
        return result;
      }
    };
  }

  std::optional<LakeApproach> lake_approach (position_t berth,
                                             direction_t out,
                                             const PlaceGround& ground,
                                             meters_t run,
                                             meters_t clearance) {
    using namespace pilotage;
    const Chart chart { ground, y_of (berth) };
    const auto turn = plan (spatial::moved (berth, out, lead));
    auto least = infinity;
    for (const int x : { 0, 1, -1 })
      for (const int z : { 1, 0, -1 }) {
        if (!x && !z)
          continue;
        const auto way = direction_of (plan_displacement (x * u::m, z * u::m));
        const auto p = turn + along (way, run);
        if (length (p - plan (berth)) > run - 10.f * u::m &&
            chart.lane (turn, p, least, half_lane, clearance))
          return LakeApproach { p, turn, clearance };
      }
    return std::nullopt;
  }

  std::optional<position_t> freight_berth (const Jetty& pier,
                                           const PlaceGround& ground,
                                           Mooring mooring) {
    // When the bow points in, its shallow forefoot can overhang the
    // bank. On departure the submerged propeller needs more water.
    using namespace pilotage;
    const bool out = mooring == Mooring::departure;
    const SiteFrame site { pier.root, pier.out };
    const auto x = (out ? 1.f : -1.f) * (pier.half_width + .705f * u::m);
    const auto z = pier.length - (out ? 1.98f : .52f) * u::m;
    const auto at = plan (site.world (displacement (x, {}, z)));
    const auto water = ground.water (terrain::wrap (at, ground.period));
    const Chart chart { ground, meters_t (water.delta_from_zero ()) };
    const auto half = mov::Boat::half_beam;
    for (int i = 1; i <= 8; ++i) {
      const auto mid = z - i * .375f * u::m;
      for (const auto dx : { -half, meters_t {}, half }) {
        const auto p = plan (site.world (displacement (x + dx, {}, mid)));
        if (!(chart.depth (p) >= (out ? .30f : .18f) * u::m))
          return std::nullopt;
      }
    }
    auto least = infinity;
    if (!chart.lane (at, at + plan (along (pier.out, lead)), least, half))
      return std::nullopt;
    return terrain::at_elevation (at, water);
  }

  std::optional<LakeRoute> sound_crossing (const Jetty& from,
                                           const Jetty& to,
                                           const PlaceGround& ground) {
    using namespace pilotage;
    const auto a = freight_berth (from, ground, Mooring::departure);
    const auto b = freight_berth (to, ground, Mooring::arrival);
    if (!a || !b || abs (y_of (*a) - y_of (*b)) > .05f * u::m)
      return std::nullopt;
    const auto start = plan (*a);
    const auto end = terrain::nearest_image (plan (*b), start, ground.period);
    if (!(length (end - start) >= 3 * lead && length (end - start) <= reach))
      return std::nullopt;
    const Chart chart { ground, y_of (*a) };
    const auto out = start + plan (along (from.out, lead));
    const auto in = end + plan (along (to.out, lead));
    // A skiff can change its heading easily under power. By the time
    // it loses way beside a pier it must already be pointing along it.
    // Extend the straight approach on broad water, retaining the two
    // close marks for the narrower leads and for backing out.
    const auto stay = std::min (64.f * u::m, length (end - start) / 3) - lead;
    auto least = infinity;
    const auto far_out = out + plan (along (from.out, stay));
    const auto far_in = in + plan (along (to.out, stay));
    std::vector<plan_position_t> line;
    if (stay > lead && chart.lane (out, far_out, least) &&
        chart.lane (far_in, in, least)) {
      line = chart.passage (far_out, far_in);
      if (!line.empty ()) {
        line.insert (line.begin (), out);
        line.push_back (in);
      }
    }
    if (line.empty ())
      line = chart.passage (out, in);
    if (line.empty ())
      return std::nullopt;
    line.insert (line.begin (), start);
    line.push_back (end);
    LakeRoute route { .points = std::move (line),
                      .level = chart.level,
                      .least_depth = infinity };
    const auto& path = route.points;
    for (std::size_t i = 1; i < path.size (); ++i) {
      const auto width =
        i == 1 || i + 1 == path.size () ? mov::Boat::half_beam : half_lane;
      if (!chart.lane (path[i - 1], path[i], route.least_depth, width))
        return std::nullopt;
      route.distance += length (path[i] - path[i - 1]);
    }
    if (route.distance > reach)
      return std::nullopt;
    return route;
  }
}
