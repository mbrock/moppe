#include <moppe/game/directions.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <queue>
#include <unordered_map>

namespace moppe::game {
  namespace {
    void append_water_leg (PostedRoute& path, plan_position_t p) {
      auto& line = path.line.points;
      const auto d = length (p - line.back ());
      if (d < .1f * u::m)
        return;
      if (line.size () == 1)
        path.bearing = direction_of (p - line.front ());
      path.distance += d;
      line.push_back (p);
      path.sections.push_back (
        { .tier = terrain::WayTier::Count, .end = path.distance });
    }
  }

  Directions::Way water_path (std::span<const plan_position_t> points,
                              std::string name,
                              plan_extent_t period) {
    if (points.empty ())
      return {};
    auto path = std::make_shared<PostedRoute> ();
    path->water = true;
    path->name = std::move (name);
    path->place = points.back ();
    path->line.points.push_back (points.front ());
    for (auto p : points.subspan (1))
      append_water_leg (
        *path, terrain::nearest_image (p, path->line.points.back (), period));
    return path->rideable () ? path : nullptr;
  }

  DrivePlan plan_water (const WorldGround& ground,
                        plan_position_t from,
                        plan_position_t pin,
                        std::string name) {
    const auto& grid = ground.surface ().domain ();
    const auto period = ground.period ();
    const auto step = std::max (grid.spacing_x (), grid.spacing_z ());
    const auto site = [&] (std::size_t id) {
      const auto [x, z] = grid.index (id);
      return plan_position (float (x) * grid.spacing_x (),
                            float (z) * grid.spacing_z ());
    };
    const auto nearest = [&] (plan_position_t p) {
      const auto at = terrain::wrap (p, period);
      return terrain::TerrainIndex { std::size_t (std::round (scalar_value (
                                       x_of (at) / grid.spacing_x ()))) %
                                       grid.width (),
                                     std::size_t (std::round (scalar_value (
                                       z_of (at) / grid.spacing_z ()))) %
                                       grid.height () };
    };
    constexpr auto draft = .52f * u::m;
    const auto wet = [&] (plan_position_t at, meters_t depth) {
      return ground.water_depth (at) >= depth && !ground.frozen_water (at);
    };
    const auto clear =
      [&] (plan_position_t a, plan_position_t b, meters_t depth) {
        const auto d = b - a;
        const int n = std::max (
          1, int (std::ceil (scalar_value (length (d) / (3.f * u::m)))));
        for (int i = 1; i < n; ++i)
          if (!wet (a + d * (float (i) / n), depth))
            return false;
        return true;
      };
    // A nearby tap may share the hull's grid cell. Don't double back
    // to its centre before heading for the tap.
    const auto direct = terrain::nearest_image (pin, from, period);
    if (length (direct - from) < 3.f * u::m)
      return { DrivePlan::already_here, {} };
    if (length (direct - from) <= 2.f * step && wet (direct, draft) &&
        clear (from, direct, draft))
      return { DrivePlan::found,
               water_path (
                 std::array { from, direct }, std::move (name), period) };

    // A bank or pier pin ends in the nearest water. Never snap the
    // starting hull across a spit just because another channel is near.
    const auto anchor = [&] (plan_position_t p, bool start) {
      auto best = start ? 1.6f * step : 60.f * u::m;
      const auto radius = int (std::ceil (scalar_value (best / step)));
      const auto centre = nearest (p);
      auto found = grid.size ();
      for (int z = -radius; z <= radius; ++z)
        for (int x = -radius; x <= radius; ++x) {
          const auto id = grid.offset (grid.shifted (centre, x, z));
          const auto q = terrain::nearest_image (site (id), p, period);
          if (length (q - p) < best && wet (q, draft) &&
              (!start || clear (p, q, .16f * u::m))) {
            found = id;
            best = length (q - p);
          }
        }
      return found;
    };
    const auto start = anchor (from, true), end = anchor (pin, false);
    if (start == grid.size () || end == grid.size ())
      return { DrivePlan::no_water, {} };

    // Search from the pin, so an isolated pond costs only that pond.
    // Check diagonal crossings too: wet corners can straddle a dry bar.
    struct Visit {
      meters_t cost;
      std::size_t next;
      bool closed = false;
    };
    std::unordered_map<std::size_t, Visit> visits;
    using Candidate = std::pair<meters_t, std::size_t>;
    std::priority_queue<Candidate, std::vector<Candidate>, std::greater<>> open;
    visits[end] = { {}, end };
    open.emplace (meters_t {}, end);
    constexpr auto search_limit = 250000u;
    while (!open.empty () && visits.size () < search_limit) {
      const auto id = open.top ().second;
      open.pop ();
      auto& v = visits.at (id);
      if (v.closed)
        continue;
      v.closed = true;
      if (id == start)
        break;
      const auto a = site (id);
      for (int z = -1; z <= 1; ++z)
        for (int x = -1; x <= 1; ++x) {
          const auto j = grid.offset (grid.shifted (grid.index (id), x, z));
          const auto b = terrain::nearest_image (site (j), a, period);
          // Prefer the deep thread over cutting across the inside
          // shallows. The latter leaves no room for the hull to swing.
          const auto margin = std::max (
            meters_t {}, 1.15f * u::m - meters_t (ground.water_depth (b)));
          const auto cost =
            v.cost +
            length (b - a) * (1.f + scalar_value (margin / (.45f * u::m)));
          auto it = visits.find (j);
          if (it != visits.end () &&
              (it->second.closed || it->second.cost <= cost))
            continue;
          if (!wet (b, draft) || !clear (a, b, draft))
            continue;
          visits[j] = { cost, id };
          open.emplace (
            cost + 1.12f * length (terrain::torus_offset (b, from, period)), j);
        }
    }
    if (!visits.contains (start) || !visits.at (start).closed)
      return { DrivePlan::no_water, {} };

    // Associate real forks with the surveyed line, not with changes
    // of bearing. A reach can have several incoming branches.
    std::unordered_map<std::size_t, int> incoming;
    const auto& reaches = ground.generated.rivers ().reaches;
    for (const auto& r : reaches) {
      const auto down = r.downstream_reach.value;
      if (down < reaches.size () && !reaches[down].cells.empty ())
        ++incoming[reaches[down].cells.front ().value];
    }
    auto path = std::make_shared<PostedRoute> ();
    path->water = true;
    path->name = std::move (name);
    path->place = pin;
    auto& line = path->line.points;
    line.push_back (from);
    std::vector<std::size_t> junctions;
    for (auto id = start;; id = visits.at (id).next) {
      // Don't steer past an offshore pin and turn back to it from
      // the last sounding. Keep the sounding for a dry landing.
      if (id == end) {
        const auto target = terrain::nearest_image (pin, line.back (), period);
        if (wet (target, draft) && clear (line.back (), target, draft)) {
          append_water_leg (*path, target);
          break;
        }
      }
      append_water_leg (
        *path, terrain::nearest_image (site (id), line.back (), period));
      if (id == end)
        break;
      if (line.size () > 1 && incoming[id] > 1)
        junctions.push_back (line.size () - 1);
    }
    if (path->distance < 3.f * u::m)
      return { DrivePlan::already_here, {} };
    for (auto i : junctions) {
      if (i + 1 == line.size ())
        break;
      const auto a = plan_value (direction_of (line[i] - line[i - 1]));
      const auto b = plan_value (direction_of (line[i + 1] - line[i]));
      using Turn = PostedRoute::Turn;
      const auto turn = dot (a, b) > .91f                     ? Turn::straight
                        : dot (Vec2 (-a.z (), a.x ()), b) > 0 ? Turn::right
                                                              : Turn::left;
      path->junctions.push_back ({ turn, path->sections[i - 1].end, line[i] });
    }
    return { DrivePlan::found, path };
  }
}
