#include <moppe/game/lake_route.hh>

#include <moppe/game/shore_plan.hh>
#include <moppe/mov/boat.hh>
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
                 meters_t width = half_lane) const {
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
            if (!(h >= .3f * u::m))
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

  std::optional<LakeRoute> sound_crossing (const Jetty& from,
                                           const Jetty& to,
                                           const PlaceGround& ground) {
    using namespace pilotage;
    const auto a = shore_skiff_berth (from, ground);
    const auto b = shore_skiff_berth (to, ground);
    if (!a || !b || abs (y_of (*a) - y_of (*b)) > .05f * u::m)
      return std::nullopt;
    const auto start = plan (*a);
    const auto end = terrain::nearest_image (plan (*b), start, ground.period);
    if (!(length (end - start) >= 3 * lead && length (end - start) <= reach))
      return std::nullopt;
    const Chart chart { ground, y_of (*a) };
    const auto out = start + plan (along (from.out, lead));
    const auto in = end + plan (along (to.out, lead));
    auto line = chart.passage (out, in);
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
