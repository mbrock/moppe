#include <moppe/game/directions.hh>

#include <moppe/game/fingerposts.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <string_view>

namespace moppe::game {
  namespace {
    std::string labelled_distance (meters_t distance) {
      const auto label = fingerpost_distance (distance);
      return label.ends_with (" m") ? label : label + " km";
    }

    int octant (plan_direction_t heading) {
      const auto& d = plan_value (heading);
      const auto eighths =
        std::lround (std::atan2 (d.x (), -d.z ()) * (4 / std::numbers::pi));
      return int ((eighths + 8) % 8);
    }

    std::string distance_words (meters_t distance) {
      return distance < 10.f * u::m ? "a few metres"
                                    : labelled_distance (distance);
    }

    std::string_view tread (const PostedRoute::Section& section) {
      if (section.driveway)
        return "driveway";
      if (section.abandoned)
        return "old way";
      if (section.gap)
        return "unmarked ground";
      if (section.trail)
        return "footpath";
      if (section.tier == terrain::WayTier::ForestTrack)
        return "forest track";
      return section.paved ? "paved road" : "country road";
    }
  }

  void PostedRoute::Bounds::include (plan_position_t p) {
    left = std::min (left, x_of (p));
    right = std::max (right, x_of (p));
    top = std::min (top, z_of (p));
    bottom = std::max (bottom, z_of (p));
  }

  plan_position_t PostedRoute::Bounds::middle () const {
    return plan_position ((left + right) * .5f, (top + bottom) * .5f);
  }

  PostedRoute::Bounds PostedRoute::bounds () const {
    const auto p = line.points.empty () ? place : line.points.front ();
    Bounds box { x_of (p), x_of (p), z_of (p), z_of (p) };
    for (const auto& point : line.points)
      box.include (point);
    return box;
  }

  std::string PostedRoute::length_label () const {
    return labelled_distance (distance);
  }

  std::string PostedRoute::compass () const {
    static constexpr const char* points[] = { "N", "NE", "E", "SE",
                                              "S", "SW", "W", "NW" };
    return points[octant (bearing)];
  }

  std::string PostedRoute::surface () const {
    if (water)
      return "By water";
    if (club_trail)
      return "Motocross trail";
    if (abandoned)
      return "Old way";
    if (trail)
      return "Footpath";
    if (broken)
      return "Unmarked gap";
    if (!sections.empty () &&
        std::ranges::all_of (sections, &Section::driveway))
      return "Driveway";
    for (const auto& section : sections)
      if (!section.driveway && section.tier == terrain::WayTier::ForestTrack)
        return "Forest track";
    for (const auto& section : sections)
      if (!section.driveway && !section.paved)
        return "Country road";
    return "Paved road";
  }

  std::string PostedRoute::description () const {
    static constexpr const char* points[] = { "north", "northeast",
                                              "east",  "southeast",
                                              "south", "southwest",
                                              "west",  "northwest" };
    if (sections.empty ())
      return {};
    if (water)
      return std::string ("Head ") + points[octant (bearing)] + " by water.";
    const auto first = tread (sections.front ());
    std::string out = "Head ";
    out += points[octant (bearing)];
    out += " along the ";
    out += first;
    out += ".";
    if (abandoned)
      return out + " Part of the way has fallen out of use.";
    meters_t along {};
    for (std::size_t i = 0; i < sections.size (); ++i) {
      const auto& section = sections[i];
      if (section.gap)
        return out + " The marked ways break off before they meet.";
      if (tread (section) != first) {
        if (section.trail && !club_trail)
          return out + " Continue on foot after " + distance_words (along) +
                 ".";
        return out + " After " + distance_words (along) + ", take the " +
               std::string (tread (section)) + ".";
      }
      along += length (line.points[i + 1] - line.points[i]);
    }
    return out;
  }

  namespace {
    // Look a few metres into the two actual arms. A short link from
    // one surveyed end to the next cannot give either arm its bearing.
    void note_turn (PostedRoute& route,
                    std::size_t begin,
                    std::size_t in,
                    std::size_t out,
                    std::optional<PostedRoute::Exit> exit_way = {},
                    std::optional<PostedRoute::Exit> back = {}) {
      const auto& p = route.line.points;
      if (in == begin || out + 1 == p.size ())
        return;
      auto a = in - 1, b = out + 1;
      while (a > begin && length (p[in] - p[a]) < 8.f * u::m)
        --a;
      while (b + 1 < p.size () && length (p[b] - p[out]) < 8.f * u::m)
        ++b;
      const auto approach = p[in] - p[a], exit = p[b] - p[out];
      if (length (approach) < .1f * u::m || length (exit) < .1f * u::m)
        return;
      const auto from = plan_value (direction_of (approach));
      const auto to = plan_value (direction_of (exit));
      const auto right = dot (Vec2 (-from.z (), from.x ()), to);
      const bool straight = dot (from, to) > .91f;
      if (straight ? !exit_way : std::abs (right) < .05f)
        return;
      using Turn = PostedRoute::Turn;
      route.junctions.push_back ({ straight      ? Turn::straight
                                   : right > 0.f ? Turn::right
                                                 : Turn::left,
                                   route.sections[in - 1].end,
                                   p[in],
                                   exit_way,
                                   back });
    }

    void trace (PostedRoute& route,
                std::span<const Fingerpost::Leg> legs,
                const terrain::RoadNetwork& roads,
                const std::vector<bool>& paved,
                plan_extent_t period,
                const PostGraph* graph,
                std::optional<PostedRoute::Exit> back = {}) {
      auto& points = route.line.points;
      const auto exit =
        [graph] (std::size_t edge,
                 bool reverse) -> std::optional<PostedRoute::Exit> {
        if (!graph || edge >= graph->edges.size ())
          return {};
        const auto& link = graph->edges[edge];
        return PostedRoute::Exit { edge,
                                   reverse,
                                   reverse ? link.from_b : link.from_a };
      };
      std::size_t begin = 0;
      bool leaving_drive =
        !route.sections.empty () && route.sections.back ().driveway;
      auto along =
        route.sections.empty () ? meters_t {} : route.sections.back ().end;
      std::optional<std::pair<std::size_t, std::uint32_t>> previous;
      for (const auto& leg : legs) {
        const auto& road = roads.roads.at (leg.road);
        for (const auto& bridge : road.bridges) {
          if (bridge.last < leg.first || bridge.first >= leg.past)
            continue;
          const auto id = std::pair { leg.road, bridge.first };
          if (previous != id)
            ++route.bridges;
          previous = id;
        }
        const bool trail = hiking_path (road);
        const bool abandoned = road.abandoned > age_t {};
        route.trail |= trail;
        route.abandoned |= abandoned;
        const auto append = [&] (plan_position_t p, bool joining = false) {
          if (points.empty ()) {
            points.push_back (p);
            return;
          }
          const auto next = terrain::nearest_image (p, points.back (), period);
          const auto step = length (next - points.back ());
          if (step < .035f * u::m)
            return;
          // A sign can span a gap a driver cannot. Record such links
          // for the map without ever treating them as built roads.
          const bool gap = joining && step > 5.f * u::m;
          route.broken |= gap;
          along += step;
          route.sections.push_back (
            { road.tier, trail, abandoned, gap, paved[leg.road], along });
          points.push_back (next);
        };
        const auto in = route.sections.size ();
        append (leg.from, true);
        const auto out = route.sections.size ();
        if (leg.reverse) {
          for (auto j = leg.past; j > leg.first; --j)
            append (road.points.at (j - 1));
        } else {
          for (auto j = leg.first; j < leg.past; ++j)
            append (road.points.at (j));
        }
        append (leg.to);
        if (leaving_drive) {
          if (route.sections.size () > out) {
            note_turn (route, begin, in, out);
            leaving_drive = false;
          }
        } else if (leg.reverse ? leg.fork_at_b : leg.fork_at_a)
          note_turn (route, begin, in, out, exit (leg.edge, leg.reverse), back);
        back = exit (leg.edge, !leg.reverse);
        begin = out;
      }
    }
  }

  std::optional<PostedRoute::Turnoff> PostedRoute::turnoff (
    std::size_t index, plan_position_t pin, plan_extent_t period) const {
    std::optional<Turnoff> best;
    constexpr auto reach = 35.f * u::m;
    for (std::size_t i = 0; i < sections.size (); ++i) {
      const auto a = line.points[i];
      const auto v = terrain::torus_offset (a, pin, period);
      // Skip whole stretches of a long drive by the triangle inequality.
      const auto start = i ? sections[i - 1].end : meters_t {};
      const auto skip = length (v) - reach - 1.f * u::m;
      if (skip > sections[i].end - start) {
        i = std::ranges::upper_bound (sections.begin () + i,
                                      sections.end (),
                                      start + skip,
                                      {},
                                      &Section::end) -
            sections.begin () - 1;
        continue;
      }
      const auto d = line.points[i + 1] - a;
      const auto t =
        std::clamp (scalar_value (dot (v, d) / dot (d, d)), 0.f, 1.f);
      const auto miss = length (v - d * t);
      if (miss <= reach && (!best || miss < best->miss)) {
        const auto way = plan_value (direction_of (d));
        best = Turnoff {
          index,     i,
          a + d * t, sections[i].end - length (d) * (1.f - t),
          miss,      dot (plan_value (v), Vec2 (-way.z (), way.x ())) * u::m
        };
      }
    }
    return best;
  }

  std::string PostedRoute::ride_label () const {
    if (name.empty ())
      return finishes_on_foot () ? "Ride to nearest road" : "Ride here";
    return (finishes_on_foot () ? "Ride near " : "Ride to ") + name;
  }

  std::optional<PostedRoute::TrailEntry>
  PostedRoute::join_trail (plan_position_t here, plan_extent_t period) const {
    if (!walkable ())
      return {};
    // Work in the walker's image even if a bend crosses the seam. Step
    // onto the nearest stretch a few paces ahead, without going back to
    // the sign or cutting a corner over the water.
    const auto& points = line.points;
    const auto shift =
      terrain::nearest_image (points.front (), here, period) - points.front ();
    std::optional<TrailEntry> entry;
    auto left = distance;
    for (std::size_t i = 1; i < points.size (); ++i) {
      const auto a = points[i - 1] + shift;
      const auto leg = points[i] - points[i - 1];
      const auto span = length (leg);
      left -= span;
      if (span < .01f * u::m)
        continue;
      const auto t = std::clamp (
        scalar_value (dot (here - a, leg) / dot (leg, leg)), 0.f, 1.f);
      const auto miss = length (here - (a + leg * t));
      if (entry && entry->miss <= miss)
        continue;
      const auto reach = std::min (span, span * t + 4.f * u::m);
      const auto ahead = a + along (direction_of (leg), reach);
      // Include the walk back onto the trail, then the remaining bends.
      const auto remaining =
        length (here - ahead) + (span - reach) + std::max (meters_t {}, left);
      entry = TrailEntry { shift, ahead, i, miss, remaining };
    }
    return entry;
  }

  std::string PostedRoute::walk_label () const {
    return name.empty () ? "Walk here" : "Walk to " + name;
  }

  std::string PostedRoute::last_stretch () const {
    if (finishes_on_foot ())
      return labelled_distance (walk) + " to the pin on foot";
    return detour ? "By road" : surface ();
  }

  const char* DrivePlan::explanation () const {
    switch (status) {
    case found:
      return "";
    case already_here:
      return "Already nearby";
    case off_network:
      return "Get closer to a road to ride";
    case disconnected:
      return "No road connects these places";
    case no_water:
      return "No clear water route";
    case no_road:
      return "No road near this pin";
    }
    return "";
  }

  namespace {
    // Each end of a proposed journey is projected onto an actual
    // carriageway. The next vertex index splits a Leg without copying
    // vertices, including inside the first or last segment.
    struct Station {
      std::size_t edge = 0, next = 0;
      plan_position_t at {};
      meters_t along {};
      meters_t miss = std::numeric_limits<float>::infinity () * u::m;

      Fingerpost::Leg to_end (const PostGraph::Edge& link, bool to_b) const {
        auto leg = link.leg;
        if (to_b)
          leg.first = next;
        else {
          leg.past = next;
          leg.to = leg.from;
          leg.reverse = true;
        }
        leg.from = at;
        return leg;
      }

      Fingerpost::Leg to (const Station& other, std::size_t road) const {
        return { road,
                 at,
                 other.at,
                 std::min (next, other.next),
                 std::max (next, other.next),
                 along > other.along };
      }
    };

    struct DriveAccess {
      const PostGraph::Driveway* drive;
      Station stop;
    };

    void trace_drive (PostedRoute& route,
                      const PostGraph::Driveway& drive,
                      Station from,
                      Station to,
                      plan_extent_t period) {
      auto& points = route.line.points;
      const auto append = [&] (plan_position_t p) {
        if (!points.empty ()) {
          p = terrain::nearest_image (p, points.back (), period);
          const auto step = length (p - points.back ());
          if (step < .035f * u::m)
            return;
          const auto start =
            route.sections.empty () ? meters_t {} : route.sections.back ().end;
          route.sections.push_back ({ .tier = terrain::WayTier::ForestTrack,
                                      .end = start + step,
                                      .driveway = true });
        }
        points.push_back (p);
      };
      append (from.at);
      if (from.along < to.along) {
        for (auto i = from.next; i < to.next; ++i)
          append (drive.points[i]);
      } else {
        for (auto i = from.next; i > to.next; --i)
          append (drive.points[i - 1]);
      }
      append (to.at);
    }

    Fingerpost::Leg backwards (Fingerpost::Leg leg) {
      std::swap (leg.from, leg.to);
      leg.reverse = !leg.reverse;
      return leg;
    }

    // Work in the road's unwrapped chart. The survey stores snapped
    // endpoints modulo the period. Interior stations stay unwrapped.
    Station closest (const PostGraph& graph,
                     const terrain::RoadNetwork& roads,
                     plan_extent_t period,
                     plan_position_t pin,
                     meters_t radius,
                     const PostGraph::Paths* reachable = nullptr) {
      Station best;
      for (std::size_t i = 0; i < graph.edges.size (); ++i) {
        const auto& link = graph.edges[i];
        if (reachable &&
            !std::isfinite (meters_value (reachable->metres[link.a])))
          continue;
        const auto& leg = link.leg;
        const auto& road = roads.roads[leg.road];
        if (!road_for_driving (road))
          continue;
        // A route may cross a wrap or curl back through the same forest.
        // Even then neither end can be farther from a candidate station
        // than the measured length of the edge. Reject distant roads
        // before touching any of their intermediate survey points.
        const auto limit = std::min (radius, best.miss);
        const auto outside = [&] (plan_position_t end) {
          const auto d = terrain::torus_offset (end, pin, period);
          return std::max (abs (x_of (d)), abs (z_of (d))) >
                 limit + link.length * 1.001f + .5f * u::m;
        };
        if (outside (leg.from) || outside (leg.to))
          continue;
        auto a =
          terrain::nearest_image (leg.from, road.points[leg.first - 1], period);
        auto along = meters_t {};
        for (auto k = leg.first; k <= leg.past; ++k) {
          const auto b = k == leg.past
                           ? terrain::nearest_image (leg.to, a, period)
                           : road.points[k];
          const auto d = b - a;
          const auto len = length (d);
          if (len > .005f * u::m) {
            const auto v = terrain::torus_offset (a, pin, period);
            if (abs (x_of (v)) <= best.miss + len &&
                abs (z_of (v)) <= best.miss + len) {
              const auto t =
                std::clamp (scalar_value (dot (v, d) / dot (d, d)), 0.f, 1.f);
              const auto miss = length (v - d * t);
              if (miss < best.miss)
                best = { i, k, a + d * t, along + len * t, miss };
            }
          }
          a = b;
          along += len;
        }
      }
      return best;
    }

    // Recognize a front door or a point on the private lane. In
    // particular, a rider halfway home need not return to the turnoff.
    std::optional<DriveAccess> access_at (const PostGraph& graph,
                                          const terrain::RoadNetwork& roads,
                                          plan_extent_t period,
                                          plan_position_t at,
                                          bool arriving) {
      std::optional<DriveAccess> best;
      for (const auto& drive : graph.driveways) {
        const auto& line = drive.points;
        if (line.size () < 2)
          continue;
        const bool door = arriving && length (terrain::torus_offset (
                                        drive.marker, at, period)) < 2.f * u::m;
        auto station = meters_t {};
        for (std::size_t i = 1; i < line.size (); ++i) {
          const auto v = line[i] - line[i - 1];
          const auto len = length (v);
          if (len < .01f * u::m)
            continue;
          const auto d = terrain::torus_offset (line[i - 1], at, period);
          const auto t =
            std::clamp (scalar_value (dot (d, v) / dot (v, v)), 0.f, 1.f);
          const auto miss = length (d - v * t);
          const auto along = station + len * t;
          station += len;
          if (door && i + 1 == line.size ())
            return DriveAccess {
              &drive, { 0, i, line.back (), station, length (d - v) }
            };
          // At the mouth the public road owns the through movement.
          if (along < 3.f * u::m || miss > (arriving ? 3.f : 8.f) * u::m ||
              (best && best->stop.miss <= miss))
            continue;
          best =
            DriveAccess { &drive, { 0, i, line[i - 1] + v * t, along, miss } };
        }
      }
      // Passing a slanted entrance puts a rider beside the first
      // few metres of its drive. Keep the through lane in that case.
      if (best && closest (graph, roads, period, at, best->stop.miss).miss <
                    best->stop.miss)
        return {};
      return best;
    }

    std::size_t trace_back (std::vector<Fingerpost::Leg>& legs,
                            const PostGraph& graph,
                            const PostGraph::Paths& paths,
                            const Station& to,
                            bool via_b) {
      const auto& last = graph.edges[to.edge];
      auto node = via_b ? last.b : last.a;
      legs.push_back (backwards (to.to_end (last, via_b)));
      while (paths.previous[node] < graph.edges.size ()) {
        const auto& link = graph.edges[paths.previous[node]];
        legs.push_back (node == link.b ? link.leg : backwards (link.leg));
        node = node == link.a ? link.b : link.a;
      }
      return node;
    }
  }

  std::vector<PostedRoute::Exit> exits (const PostGraph& graph,
                                        const terrain::RoadNetwork& roads,
                                        const PostedRoute::Junction& fork) {
    std::vector<PostedRoute::Exit> choices;
    if (!fork.exit)
      return choices;
    const auto& planned = graph.edges[fork.exit->edge];
    const auto node = fork.exit->reverse ? planned.b : planned.a;
    for (auto i : graph.touching[node]) {
      const auto& edge = graph.edges[i];
      if (!road_for_driving (roads.roads[edge.leg.road]))
        continue;
      for (bool reverse : { false, true }) {
        if ((reverse ? edge.b : edge.a) != node)
          continue;
        PostedRoute::Exit out { i,
                                reverse,
                                reverse ? edge.from_b : edge.from_a };
        if (!fork.back || out != *fork.back)
          choices.push_back (out);
      }
    }
    return choices;
  }

  Directions::Way take_exit (const PostGraph& graph,
                             const terrain::RoadNetwork& roads,
                             plan_extent_t period,
                             const PostedRoute& original,
                             const PostedRoute::Junction& fork,
                             PostedRoute::Exit out,
                             plan_position_t destination,
                             std::string name) {
    // Keep the rider's cursor. Routing from the rider to the new pin
    // directly could send them down the very arm they declined.
    auto route = std::make_shared<PostedRoute> ();
    const auto end = std::ranges::upper_bound (
      original.sections, fork.distance, {}, &PostedRoute::Section::end);
    route->sections.assign (original.sections.begin (), end);
    const auto start = original.line.points.begin ();
    route->line.points.assign (start, start + route->sections.size () + 1);
    for (const auto& j : original.junctions)
      if (j.distance < fork.distance)
        route->junctions.push_back (j);
    route->bearing = original.bearing;
    const auto& edge = graph.edges[out.edge];
    const auto first = out.reverse ? backwards (edge.leg) : edge.leg;
    std::vector<Fingerpost::Leg> legs { first };
    route->place = first.to;
    if (out.place) {
      route->name = std::move (name);
      route->place = destination;
      const std::array start_at { PostGraph::Start {
        out.reverse ? edge.a : edge.b, {} } };
      const auto paths = graph.paths (start_at, &roads);
      const auto to = closest (
        graph,
        roads,
        period,
        destination,
        length (terrain::torus_offset (first.to, destination, period)) +
          1.f * u::m,
        &paths);
      const auto& last = graph.edges[to.edge];
      const auto via_b = paths.metres[last.b] + last.length - to.along <
                         paths.metres[last.a] + to.along;
      trace_back (legs, graph, paths, to, via_b);
      std::reverse (legs.begin () + 1, legs.end ());
      route->walk = to.miss;
    }
    trace (*route,
           legs,
           roads,
           terrain::paved_roads (roads),
           period,
           &graph,
           fork.back);
    route->distance = route->sections.back ().end;
    return route->rideable () ? route : nullptr;
  }

  std::optional<plan_position_t> snap_road (const PostGraph& graph,
                                            const terrain::RoadNetwork& roads,
                                            plan_extent_t period,
                                            plan_position_t at,
                                            meters_t radius) {
    const auto hit = closest (graph, roads, period, at, radius);
    if (!std::isfinite (meters_value (hit.miss)) || !(hit.miss <= radius))
      return {};
    return terrain::nearest_image (hit.at, at, period);
  }

  DrivePlan plan_drive (const PostGraph& graph,
                        const terrain::RoadNetwork& roads,
                        plan_extent_t period,
                        plan_position_t rider,
                        plan_position_t destination,
                        std::string name,
                        bool detour,
                        const PostedRoute* approach) {
    const auto gap =
      length (terrain::torus_offset (rider, destination, period));
    if (gap < 10.f * u::m)
      return { DrivePlan::already_here, {} };
    // Route to the actual turnoff, not the road nearest the gate. A bike
    // already on the circuit can rejoin without returning to the post.
    if (approach && approach->club_trail && approach->walkable ()) {
      const auto& trail = approach->line.points;
      const auto entry = approach->join_trail (rider, period);
      auto ride = std::make_shared<PostedRoute> ();
      auto& line = ride->line.points;
      std::size_t first = 0;
      if (entry && entry->miss < 8.f * u::m) {
        first = entry->next;
        line.push_back (entry->ahead);
      } else if (length (terrain::torus_offset (
                   rider, trail.front (), period)) > 24.f * u::m) {
        auto road =
          plan_drive (graph, roads, period, rider, trail.front (), name);
        if (road.route && road.route->walk < 5.f * u::m)
          *ride = *road.route;
        else
          return { DrivePlan::disconnected, {} };
      }
      ride->name = std::move (name);
      ride->place = destination;
      ride->walk = {};
      ride->trail = ride->club_trail = true;
      const auto turn = ride->sections.size ();
      for (auto p : std::span (trail).subspan (first)) {
        p = terrain::nearest_image (
          p, line.empty () ? rider : line.back (), period);
        if (!line.empty ()) {
          const auto step = length (p - line.back ());
          if (step < .035f * u::m)
            continue;
          ride->distance += step;
          ride->sections.push_back ({ .tier = terrain::WayTier::Trail,
                                      .trail = true,
                                      .end = ride->distance });
        }
        line.push_back (p);
      }
      if (line.size () < 2)
        return { DrivePlan::already_here, {} };
      ride->bearing = direction_of (line[1] - line[0]);
      note_turn (*ride, 0, turn, turn);
      return { DrivePlan::found, std::move (ride) };
    }
    auto route = std::make_shared<PostedRoute> ();
    route->place = destination;
    route->name = std::move (name);
    route->detour = detour;
    const auto departure = access_at (graph, roads, period, rider, false);
    const auto arrival = access_at (graph, roads, period, destination, true);
    if (departure && arrival && departure->drive == arrival->drive) {
      trace_drive (
        *route, *departure->drive, departure->stop, arrival->stop, period);
      route->walk = arrival->stop.miss;
    } else {
      // Project each mouth onto its own road. Never snap to a
      // reachable but unrelated lane across a gap in the network.
      const auto start_at =
        departure ? departure->drive->points.front () : rider;
      const auto end = arrival ? arrival->drive->points.front () : destination;
      const auto access = (departure ? 2.f : 115.f) * u::m;
      const auto from = closest (graph, roads, period, start_at, access);
      if (from.miss > access)
        return { DrivePlan::off_network, {} };
      const auto& first = graph.edges[from.edge];
      const std::array start {
        PostGraph::Start { first.a, from.along },
        PostGraph::Start { first.b,
                           std::max (meters_t {}, first.length - from.along) }
      };
      const auto paths = graph.paths (start, &roads);
      const auto radius = std::clamp (.52f * gap, 35.f * u::m, 1200.f * u::m);
      const auto to = closest (graph, roads, period, end, radius, &paths);
      if (arrival && to.miss > 2.f * u::m)
        return { DrivePlan::disconnected, {} };
      if (to.miss > radius) {
        const auto near =
          closest (graph, roads, period, destination, 30.f * u::m);
        return { near.miss <= 30.f * u::m ? DrivePlan::disconnected
                                          : DrivePlan::no_road,
                 {} };
      }
      const auto& last = graph.edges[to.edge];
      const auto via_a = paths.metres[last.a] + to.along;
      const auto via_b =
        paths.metres[last.b] + std::max (meters_t {}, last.length - to.along);
      std::vector<Fingerpost::Leg> legs;
      // Directly along one stretch, or round the other side of a loop.
      if (from.edge == to.edge &&
          abs (from.along - to.along) <= std::min (via_a, via_b)) {
        legs.push_back (from.to (to, first.leg.road));
      } else {
        const auto node = trace_back (legs, graph, paths, to, via_b < via_a);
        const bool toward_b = first.a == first.b
                                ? start[1].metres < start[0].metres
                                : node == first.b;
        legs.push_back (from.to_end (first, toward_b));
        std::ranges::reverse (legs);
      }

      if (departure)
        trace_drive (*route,
                     *departure->drive,
                     departure->stop,
                     { 0, 1, from.at },
                     period);
      trace (*route, legs, roads, terrain::paved_roads (roads), period, &graph);
      route->walk = to.miss;
      if (arrival) {
        const auto turn = route->sections.size ();
        trace_drive (
          *route, *arrival->drive, { 0, 1, to.at }, arrival->stop, period);
        note_turn (*route, 0, turn, turn);
        route->walk = arrival->stop.miss;
      }
    }
    if (route->broken)
      return { DrivePlan::disconnected, {} };
    const auto& points = route->line.points;
    if (!route->sections.empty ())
      route->distance = route->sections.back ().end;
    if (route->distance < 10.f * u::m)
      return { route->finishes_on_foot () ? DrivePlan::no_road
                                          : DrivePlan::already_here,
               {} };
    const auto delta = points[1] - points[0];
    route->bearing =
      plan_unit_direction (plan_value (delta) / meters_value (length (delta)));
    return { DrivePlan::found, std::move (route) };
  }

  std::shared_ptr<const Directions>
  read_post (const Fingerpost& post,
             const terrain::RoadNetwork& roads,
             std::span<const std::string> names,
             plan_extent_t period,
             bool riding,
             const PostGraph* graph,
             plan_position_t rider) {
    auto book = std::make_shared<Directions> ();
    book->riding = riding;
    if (post.guide) {
      const auto path = post.guide->path ();
      if (riding && graph && path && !post.arms.empty () &&
          post.arms.front ().kind == terrain::Road::Kind::Road) {
        auto trip =
          plan_drive (*graph, roads, period, rider, path->place, path->name);
        if (trip.route) {
          book->ways.push_back (std::move (trip.route));
          return book;
        }
      }
      book->ways = post.guide->ways;
      return book;
    }
    const auto paved = terrain::paved_roads (roads);
    post.boards ([&] (const auto& arm, const auto& board) {
      if (board.place >= names.size () || names[board.place].empty ())
        return;
      auto route = std::make_shared<PostedRoute> ();
      route->name = names[board.place];
      route->distance = board.distance;
      route->place = board.place_at;
      route->bearing = arm.direction;
      trace (*route, board.legs, roads, paved, period, graph);
      if (route->line.points.size () < 2)
        return;
      if (riding && graph && !route->rideable ()) {
        auto drive = plan_drive (
          *graph, roads, period, rider, route->place, route->name, true);
        if (drive.route) {
          book->ways.push_back (std::move (drive.route));
          return;
        }
      }
      book->ways.push_back (std::move (route));
    });
    return book;
  }
}
