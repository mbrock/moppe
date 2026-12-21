#include <moppe/game/market_walk.hh>

#include <moppe/game/convivial_places.hh>
#include <moppe/game/footfall.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_motion.hh>
#include <moppe/game/trail_bridges.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <queue>
#include <tuple>

namespace moppe::game::market {
  position_t shelf (const Hall& h, std::size_t slot) {
    const auto& b = h.bay;
    return h.frame.world (displacement (b.bench.x - b.side () * .177f * u::m,
                                        b.bench.top,
                                        b.bench_z - int (slot) * .692f * u::m));
  }

  namespace lanes {
    using Point = plan_position_t;
    using Frame = spatial::PlanFrame;
    using Line = std::vector<Point>;
    using Kind = ConvivialPropKind;
    constexpr auto m = u::m;
    constexpr auto step = .75f * m;
    constexpr auto limit = 320.f * m;
    constexpr auto blocked = 10000.f * m;

    void push (Line& points, Point p, plan_extent_t period) {
      if (!points.empty ()) {
        p = terrain::nearest_image (p, points.back (), period);
        if (length (p - points.back ()) < .012f * m)
          return;
      }
      points.push_back (p);
    }

    struct Box {
      Frame frame;
      meters_t x, z;
      meters_t clearance (Point p) const {
        const auto v = frame.local (p);
        // A box expanded by the person's elbows, then by the box
        // in their hands as they round a corner.
        return std::max (abs (x_of (v)) - x, abs (z_of (v)) - z);
      }
    };

    // The survey near a public table is quite different from the one
    // used to find a road. A fence, a post and even a wet boot matter.
    struct Court {
      const PlaceGround& land;
      const Line& old;
      std::vector<Box> claims;
      const TrailBridges* crossings = nullptr;

      void protect (const ConvivialPlacesPlan&,
                    const PlacesPlan&,
                    const MarketDay&,
                    const SiteFrame* destination = nullptr);

      struct Cell {
        meters_t level {};
        scale_factor_t effort {};
      };

      Cell read (Point at) const {
        meters_t gap = 2.f * m;
        for (const auto& c : claims) {
          gap = std::min (gap, c.clearance (at));
          if (gap < .47f * m)
            return {};
        }
        const auto q = terrain::wrap (at, land.period);
        auto h = land.ground (q);
        terrain::RoadSurface::DeckClearance overhead;
        const auto road =
          land.roads ? land.roads->nearest (q, crossings ? &overhead : nullptr)
                     : terrain::RoadSample {};
        // A crossing of strokes on a map is not necessarily a
        // junction. Keep clear of the parapet and find the abutment
        // if the tread here belongs to a different road above us.
        if (crossings && overhead.beyond < .64f * m &&
            (road.tier < terrain::WayTier::Trail ||
             (road.tier == terrain::WayTier::Count &&
              road.kind == terrain::Road::Kind::Road)))
          return {};
        if (road.benched && abs (road.across) < road.half_width)
          h = road.bench_height;
        else if (crossings && road.found && !road.bridge &&
                 road.kind == terrain::Road::Kind::Road)
          h = land.roads->section (road, h);
        if (crossings)
          if (auto deck = crossings->floor (q))
            h = std::max (h, *deck);
        if (!road.bridge && h < land.water (q) + .04f * m)
          return {};
        // Walkers reuse a worn course. They may leave it to go
        // through a gate or skirt a fence. Keep off the carriageway.
        meters_t away = 5.f * m;
        for (std::size_t i = 1; i < old.size (); ++i) {
          const auto a = old[i - 1];
          const auto d = old[i] - a;
          const auto len = length (d);
          if (len <= meters_t {})
            continue;
          const auto axis = direction_of (d);
          const auto t =
            std::clamp (meters_t (dot (at - a, axis)), meters_t {}, len);
          away = std::min (away, length (at - (a + along (axis, t))));
        }
        const bool verge =
          road.found && abs (road.across) < road.half_width + .25f * m;
        const bool trucks = verge && road.kind == terrain::Road::Kind::Road;
        if (verge && !trucks)
          away = meters_t {};
        const auto cost =
          1.f + .11f * meters_value (away) +
          .71f * meters_value (std::max (1.1f * m - gap, meters_t {})) +
          (trucks ? 1.65f : 0.f);
        return { meters_t (h.delta_from_zero ()), cost * scale_factor[one] };
      }
    };

    void Court::protect (const ConvivialPlacesPlan& built,
                         const PlacesPlan& places,
                         const MarketDay& day,
                         const SiteFrame* destination) {
      auto a = old.front ();
      const auto radius = length (old.back () - a) + 48.f * m;
      const auto claim = [&] (Frame f, meters_t x, meters_t z) {
        f.at = terrain::nearest_image (f.at, a, land.period);
        if (length (f.at - a) < radius + x + z)
          claims.push_back ({ f, x, z });
      };
      for (const auto& p : built.props) {
        const auto f = SiteFrame { p.at, p.forward }.ground ();
        const auto s = p.scale.numerical_value_in (one);
        if (p.kind == Kind::Campsite && destination &&
            p.at == destination->at) {
          // Walk to the side of the fire. Protect the ring, the seat,
          // and the sleeping deck with its stack of split birch.
          claim (f, .71f * m * s, .71f * m * s);
          claim ({ f.world ({}, 1.75f * m * s), f.across },
                 1.04f * m * s,
                 .26f * m * s);
          claim ({ f.world ({}, -2.54f * m * s), f.across },
                 2.45f * m * s,
                 1.22f * m * s);
          continue;
        }
        const auto r = p.kind == Kind::Garden      ? 3.74f * m
                       : p.kind == Kind::Fountain  ? 1.66f * m
                       : p.kind == Kind::ViewBench ? 1.36f * m
                       : p.kind == Kind::Trailhead ? 1.45f * m
                       : p.kind == Kind::Campsite  ? 3.7f * m
                                                   : .66f * m;
        claim (f, r * s, r * s);
      }
      for (const auto& farm : places.farms)
        for (const auto& b : farm.buildings) {
          const auto d = footing_half_size (b.kind);
          claim (SiteFrame { b.at, b.forward }.ground (), x_of (d), z_of (d));
        }
      for (const auto& port : day.ports)
        claim ({ port.walk.post, plan_unit_direction ({ 1, 0 }) },
               .19f * m,
               .19f * m);
      for (const auto& h : day.halls) {
        const auto& b = h.bay;
        const auto f = h.frame.ground ();
        auto box = [&] (meters_t x, meters_t z, meters_t w, meters_t d) {
          claim ({ f.world (x, z), f.across }, w, d);
        };
        // One weather wall behind worktop and return boxes. The
        // other wall is open between posts, except for the bench.
        const auto s = b.side ();
        const auto middle = (b.front + b.back ()) / 2;
        box (s * 2.53f * m,
             middle,
             .16f * m,
             (b.front - b.back ()) / 2 + .24f * m);
        box (s * 1.95f * m, b.front - b.module, .53f * m, b.module);
        if (b.guest)
          box (-s * 2.19f * m, b.bench_z, .35f * m, 1.17f * m);
        for (const auto& post : b.bents)
          box (-s * 2.5f * m, post.station, .23f * m, .23f * m);
      }
    }

    // A little cost field aligned with the loaded walk. Both end
    // points are real points on the lattice. Bound the detour and
    // refuse unwalkable inclines, including on the string-pulled line.
    struct Net {
      struct Node {
        Court::Cell cell;
        meters_t cost = blocked;
        int previous = -1;
        bool read = false;
      };
      const Court& court;
      Frame line;
      int count {};
      meters_t pitch {};
      static constexpr int verge = 28;
      static constexpr int width = verge * 2 + 1;
      std::vector<Node> nodes;
      meters_t spacing = step;

      Point point (int i) const {
        return line.world ((i % width - verge) * spacing,
                           (i / width - verge) * pitch);
      }
      Court::Cell read (int i) {
        auto& n = nodes[i];
        if (!n.read) {
          n.cell = court.read (point (i));
          n.read = true;
        }
        return n.cell;
      }

      static meters_t price (Court::Cell a, Court::Cell b, meters_t length) {
        const auto rise = abs (a.level - b.level);
        if (a.effort == scale_factor_t {} || b.effort == scale_factor_t {} ||
            rise > .315f * length + .014f * m)
          return blocked;
        return length * (.5f * (a.effort + b.effort)).numerical_value_in (one) +
               1.7f * rise;
      }
      meters_t segment (int i, int j) {
        const auto a = point (i);
        const auto d = point (j) - a;
        const auto len = length (d);
        const int n = std::max (1, int (std::ceil (meters_value (len) / .38f)));
        auto prev = read (i);
        meters_t cost {};
        for (int k = 1; k <= n; ++k) {
          const auto c = k == n ? read (j) : court.read (a + d * k / n);
          cost += price (prev, c, len / n);
          if (cost >= blocked)
            break;
          prev = c;
        }
        return cost;
      }

      Line trace (Point start, Point end, bool check_edges = false) {
        const auto dist = length (end - start);
        if (dist < .26f * m || dist > limit)
          return {};
        line = { start, spatial::left_of (direction_of (end - start)) };
        count = int (std::ceil (meters_value (dist) / meters_value (spacing)));
        pitch = dist / count;
        const int height = 2 * verge + 1 + count;
        nodes.resize (height * width);
        const int first = verge * width + verge;
        const int last = first + count * width;
        using Item = std::tuple<meters_t, meters_t, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
        nodes[first].cost = {};
        queue.push ({ dist, {}, first });
        while (!queue.empty ()) {
          const auto [_, cost, at] = queue.top ();
          queue.pop ();
          if (cost != nodes[at].cost)
            continue;
          if (at == last)
            break;
          const auto a = read (at);
          for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
              if ((!i && !j) || at % width + i < 0 || at % width + i >= width)
                continue;
              const int k = at + j * width + i;
              if (k < 0 || k >= int (nodes.size ()))
                continue;
              const auto d = length (point (k) - point (at));
              auto next = cost + price (a, read (k), d);
              if (next >= nodes[k].cost)
                continue;
              if (i && j &&
                  (read (at + i).effort == scale_factor_t {} ||
                   read (at + j * width).effort == scale_factor_t {}))
                continue;
              if (check_edges) {
                next = cost + segment (at, k);
                if (next >= nodes[k].cost)
                  continue;
              }
              nodes[k].cost = next;
              nodes[k].previous = at;
              queue.push ({ next + length (point (k) - end), next, k });
            }
        }
        if (nodes[last].previous < 0)
          return {};
        std::vector<int> route;
        for (int k = last; k >= 0; k = nodes[k].previous)
          route.push_back (k);
        std::ranges::reverse (route);
        Line path { start };
        for (int i = 0; i < int (route.size ()) - 1;) {
          // A shallow bend can be cut. A hard corner around a
          // fountain or a change of ground must survive.
          int k = std::min (int (route.size ()) - 1, i + 25);
          for (; k > i; --k) {
            const auto leg = segment (route[i], route[k]);
            const auto paid = nodes[route[k]].cost - nodes[route[i]].cost;
            if (leg < blocked && (leg <= 1.035f * paid || k == i + 1))
              break;
          }
          if (k == i)
            return {};
          path.push_back (point (route[k]));
          i = k;
        }
        path.back () = end;
        return path;
      }
    };

    std::optional<Errand> carry (const MarketDay& day,
                                 const terrain::RouteGraph& graph,
                                 const ConvivialPlacesPlan& built,
                                 const PlacesPlan& places,
                                 const PlaceGround& land,
                                 std::size_t hall,
                                 const Freight& item,
                                 std::size_t slot) {
      const auto& d = day.traffic.deliveries[item.delivery];
      if (d.origin >= day.doors.size () || !day.doors[d.origin])
        return {};
      const auto& h = day.halls[hall];
      const auto period = land.period;
      const auto origin = *day.doors[d.origin];
      const auto q = h.frame.ground ();
      const auto& b = h.bay;
      const auto edge = shelf (h, slot);
      const auto work = plan (edge);
      const auto across = b.side () > 0 ? q.across : -q.across;
      const auto end = work - along (across, .809f * m);
      if (length (terrain::torus_offset (plan (origin), end, period)) >
          limit + 260.f * m)
        return {};
      Errand e { .hall = hall,
                 .delivery = item.delivery,
                 .goods = d.goods,
                 .slot = slot,
                 .shelf = edge,
                 .facing =
                   b.side () > 0 ? h.frame.across () : -h.frame.across () };
      auto& path = e.walk.points;
      Line old;

      if (d.goods == Goods::herring) {
        const auto port =
          std::ranges::find (day.ports, d.origin, &Harbor::place);
        if (port == day.ports.end () || port->walk.points.size () < 2)
          return {};
        const auto& j = port->jetty;
        const auto& shore = port->walk.points;
        // These boots are on planks. The local terrain survey starts
        // inland, beyond the fitted last step and the shoreline.
        push (path, plan (origin), period);
        push (path, plan (j.root), period);
        e.deck_length = length (path.back () - path.front ());
        e.deck_height = y_of (j.root);
        // Keep the walk up from the boat, opening the last stretch
        // to the pull of the trading place rather than the road end.
        auto remaining = port->walk.distance;
        for (auto k = shore.size () - 1; k > 0; --k) {
          const auto a = shore[k];
          const auto z = shore[k - 1];
          const auto len = length (z - a);
          if (len <= meters_t {})
            continue;
          if (old.empty ()) {
            const auto follow = std::min (
              len,
              std::max (remaining - 36.f * m,
                        k == shore.size () - 1 ? 5.f * m : meters_t {}));
            push (path, a + along (direction_of (z - a), follow), period);
            if (follow < len || k == 1)
              old.push_back (path.back ());
          }
          if (!old.empty ())
            push (old, z, period);
          remaining -= len;
        }
      } else {
        const auto p = std::ranges::find_if (built.props, [&] (const auto& g) {
          return g.kind == Kind::Garden && g.at == origin;
        });
        if (p == built.props.end ())
          return {};
        const auto gate = SiteFrame { p->at, p->forward }.ground ();
        const auto size = p->scale.numerical_value_in (one);
        // Come out from between the beds, then turn past the post.
        push (path, gate.world ({}, 2.22f * m * size), period);
        push (path, gate.world ({}, (3.74f * size + 1.23f) * m), period);
        old.push_back (path.back ());
      }
      if (old.empty ())
        return {};
      e.fork = path.size () - 1;
      // Follow the allocated foot legs. Never cut across an intervening
      // ride, or let the last few metres grow into a second road search.
      for (std::size_t k = 0; k < item.first; ++k) {
        const auto& l = d.legs[k];
        if (l.by != Carrier::foot)
          return {};
        const auto& way = graph.ways[l.way];
        for (std::size_t j = 0; j < way.points.size (); ++j) {
          const auto p =
            way.points[way.from == l.from ? j : way.points.size () - 1 - j];
          push (old, p, period);
          if (length (old.back () - old.front ()) > limit)
            return {};
        }
      }
      push (old, graph.nodes[h.stop.node].at, period);
      push (old, end, period);
      Court court { land, old, {} };
      court.protect (built, places, day);
      Net net { court, {}, 0, {}, {} };
      auto link = net.trace (old.front (), old.back ());
      if (link.empty ())
        return {};
      for (auto p : link)
        push (path, p, period);
      push (path, work - along (across, .556f * m), period);
      e.stations.push_back ({});
      for (std::size_t k = 1; k < path.size (); ++k) {
        e.walk.distance += length (path[k] - path[k - 1]);
        e.stations.push_back (e.walk.distance);
      }
      const auto& r = day.traffic.runs[h.stop.run];
      std::optional<seconds_t> appointment;
      for (const auto& t : day.traffic.transfers)
        if (t.to == Carrier::van && t.node == h.stop.node &&
            t.delivery == item.delivery)
          appointment = t.start;
      if (!appointment)
        return {};
      const auto when = *appointment;
      const auto duration = e.walk.distance / (1.17f * m / u::s);
      e.leave = std::max (3.f * u::s, when - duration);
      e.arrive =
        std::max (when, e.leave + e.walk.distance / (1.33f * m / u::s));
      e.depart = r.depart;
      if (e.arrive + 22.f * u::s > e.depart)
        return {};
      return e;
    }
  }

  namespace lanes {
    // Split off the two yards. Preserve the walking route that led to
    // this order, including any bends crossing the edge of the map.
    Line public_way (const Delivery& d,
                     const terrain::RouteGraph& graph,
                     std::uint32_t node) {
      auto first = d.legs.size ();
      while (first && d.legs[first - 1].by == Carrier::foot)
        --first;
      Line line;
      for (auto k = first; k < d.legs.size (); ++k) {
        const auto& leg = d.legs[k];
        if (leg.from != node || leg.way >= graph.ways.size ())
          return {};
        const auto& w = graph.ways[leg.way];
        if (w.points.size () < 2 || w.tier < terrain::WayTier::Trail ||
            w.abandoned > age_t {} ||
            !((w.from == node && w.to == leg.to) ||
              (w.to == node && w.from == leg.to)))
          return {};
        for (std::size_t j = 0; j < w.points.size (); ++j) {
          const auto p =
            w.points[w.from == node ? j : w.points.size () - j - 1];
          if (!j && !line.empty () &&
              length (terrain::torus_offset (line.back (), p, graph.period)) >
                4.f * m)
            return {};
          push (line, p, graph.period);
        }
        node = leg.to;
      }
      return line;
    }

    bool trim (Line& path, meters_t amount) {
      for (std::size_t i = 1; i < path.size (); ++i) {
        const auto a = path[i - 1];
        const auto leg = path[i] - a;
        const auto len = length (leg);
        if (len <= amount + .04f * m) {
          amount = std::max (meters_t {}, amount - len);
          continue;
        }
        path[i - 1] = a + along (direction_of (leg), amount);
        path.erase (path.begin (), path.begin () + (i - 1));
        return true;
      }
      return false;
    }

    // Test the whole walk. A trail may have been flooded or crossed
    // by a later road. Let a walker leave it just around the obstacle.
    bool passable (const Court& court, Point a, Point b) {
      auto prev = court.read (a);
      const auto step = b - a;
      const auto len = length (step);
      const int n = std::max (1, int (std::ceil (meters_value (len) / .55f)));
      for (int j = 1; j <= n; ++j) {
        const auto cell = court.read (a + step * j / n);
        if (Net::price (prev, cell, len / n) >= blocked)
          return false;
        prev = cell;
      }
      return true;
    }

    bool
    skirt (const Court& court, Line& path, std::vector<SiteTrail>& detours) {
      Line kept { path.front () };
      for (std::size_t i = 1; i < path.size ();) {
        if (passable (court, path[i - 1], path[i])) {
          kept.push_back (path[i++]);
          continue;
        }
        std::size_t j = i;
        while (j + 1 < path.size () && !passable (court, path[j], path[j + 1]))
          ++j;
        // Begin a bend before reaching the foot of the bank. Leave
        // the adjacent good segments available as approaches.
        if (i > 1 && kept.size () >= 2 &&
            kept[kept.size () - 2] == path[i - 2]) {
          kept.pop_back ();
          --i;
        }
        if (j + 1 < path.size ())
          ++j;
        Line hint (path.begin () + (i - 1), path.begin () + (j + 1));
        if (length (hint.back () - hint.front ()) > 96.f * m)
          return false;
        Court around { court.land, hint, court.claims, court.crossings };
        Net net { around, {}, 0, {}, {} };
        auto route = net.trace (hint.front (), hint.back (), true);
        if (route.empty ())
          return false;
        meters_t paid {};
        for (std::size_t k = 1; k < route.size (); ++k) {
          paid += length (route[k] - route[k - 1]);
          kept.push_back (route[k]);
        }
        detours.push_back ({ std::move (route), paid });
        i = j + 1;
      }
      path = std::move (kept);
      return true;
    }
  }

  bool reach_shelter (Provisions& bag,
                      const MarketDay& day,
                      const terrain::RouteGraph& graph,
                      const ConvivialPlacesPlan& built,
                      const PlacesPlan& places,
                      const PlaceGround& land) {
    using namespace lanes;
    const auto& h = day.halls[bag.hall];
    const auto& d = day.traffic.deliveries[bag.delivery];
    const auto period = land.period;
    auto trunk = public_way (d, graph, h.stop.node);
    if (!trim (trunk, 28.f * m))
      return false;
    std::ranges::reverse (trunk);
    if (!trim (trunk, 16.f * m))
      return false;
    std::ranges::reverse (trunk);
    const auto shelf = plan (bag.table.at);
    const auto across = bag.table.ground ().forward ();
    const Point start = shelf - along (across, .809f * m);
    const auto frame = bag.fire.ground ();
    const auto offset = frame.local_offset (
      terrain::torus_offset (frame.at, trunk.back (), period));
    const auto side = x_of (offset) < meters_t {} ? -1 : 1;
    const auto end = frame.world (side * 1.77f * m, .04f * m);

    Line link { trunk.front (), trunk.back () };
    Court course { land, link, {}, places.footbridges.get () };
    course.protect (built, places, day);
    if (!skirt (course, trunk, bag.detours))
      return false;

    const auto connect = [&] (Point a, Point b, bool home) {
      Line original { a, terrain::nearest_image (b, a, period) };
      Court court { land, original, {}, places.footbridges.get () };
      court.protect (built, places, day, home ? &bag.fire : nullptr);
      if (!home)
        for (const auto& job : day.hauls)
          for (const auto* stop : { &job.load, &job.unload })
            if (stop->hall == bag.hall) {
              auto car = stop->parking.frame;
              car.at = terrain::nearest_image (car.at, a, period);
              court.claims.push_back ({ car, 1.01f * m, 2.53f * m });
            }
      Net net { court, {}, 0, {}, {} };
      return net.trace (a, original.back ());
    };
    const auto leave = connect (start, trunk.front (), false);
    const auto enter = connect (trunk.back (), end, true);
    if (leave.empty () || enter.empty ())
      return false;
    auto& path = bag.walk.points;
    push (path, shelf - along (across, .557f * m), period);
    for (const auto* piece :
         std::array<const Line*, 3> { &leave, &trunk, &enter })
      for (const auto at : *piece)
        push (path, at, period);
    bag.stations.push_back ({});
    for (std::size_t k = 1; k < path.size (); ++k) {
      bag.walk.distance += length (path[k] - path[k - 1]);
      bag.stations.push_back (bag.walk.distance);
    }
    return true;
  }

  SiteTrail yard_walk (const MarketDay& day,
                       const ConvivialPlacesPlan& built,
                       const PlacesPlan& places,
                       const PlaceGround& land,
                       spatial::PlanFrame truck,
                       plan_position_t from,
                       plan_position_t to) {
    using namespace lanes;
    Line link { from, terrain::nearest_image (to, from, land.period) };
    truck.at = terrain::nearest_image (truck.at, from, land.period);
    Court court { land, link, {} };
    court.protect (built, places, day);
    for (int i = -1; i <= 1; ++i)
      for (int j = -3; j <= 3; ++j) {
        const auto p = truck.world (i * 1.03f * m, j * .825f * m);
        for (const auto& c : court.claims)
          if (c.clearance (p) < .38f * m)
            return {};
      }
    court.claims.push_back ({ truck, 1.01f * m, 2.53f * m });
    Net net { court, {}, 0, {}, {} };
    auto path = net.trace (link.front (), link.back ());
    // A door can open right beside the first post. A coarse
    // diagonal would cut through it even when a short sidestep fits.
    if (path.empty () && length (link.back () - link.front ()) < 8.f * m) {
      Net fine { court, {}, 0, {}, {}, .18f * m };
      path = fine.trace (link.front (), link.back (), true);
    }
    if (path.size () < 2)
      return {};
    SiteTrail trail;
    trail.points = std::move (path);
    for (std::size_t k = 1; k < trail.points.size (); ++k)
      trail.distance += length (trail.points[k] - trail.points[k - 1]);
    return trail;
  }

  std::vector<Errand> errands (const MarketDay& day,
                               const terrain::RouteGraph& graph,
                               const ConvivialPlacesPlan& built,
                               const PlacesPlan& places,
                               const PlaceGround& land) {
    std::vector<Errand> out;
    if (!land.ground || !land.water)
      return out;
    for (std::size_t i = 0; i < day.halls.size (); ++i) {
      const auto& stop = day.halls[i].stop;
      const auto& run = day.traffic.runs[stop.run];
      if (run.from != stop.node)
        continue;
      for (const auto& item : run.cargo) {
        const auto& d = day.traffic.deliveries[item.delivery];
        const std::size_t slot = d.goods == Goods::greens ? 0 : 1;
        if (std::ranges::any_of (out, [&] (const auto& e) {
              return (e.hall == i && e.slot == slot) ||
                     day.traffic.deliveries[e.delivery].origin == d.origin;
            }))
          continue;
        if (auto e =
              lanes::carry (day, graph, built, places, land, i, item, slot))
          out.push_back (std::move (*e));
      }
    }
    return out;
  }
}

namespace moppe::game::market {
  bool find_lane (Neighbours& n,
                  const MarketDay& day,
                  const ConvivialPlacesPlan& built,
                  const PlacesPlan& places,
                  const PlaceGround& land,
                  std::span<const plan_position_t> footsteps) {
    using namespace lanes;
    const auto period = land.period;
    const auto a = n.gate.ground ();
    const auto b = n.door.ground ();
    const auto start = a.world ({}, 1.37f * m);
    const auto end =
      terrain::nearest_image (b.world ({}, 1.37f * m), start, period);
    Line old { start };
    for (auto v : footsteps)
      push (old, v, period);
    push (old, end, period);
    Court court { land, old, {}, places.footbridges.get () };
    court.protect (built, places, day);
    for (auto f : { a, b }) {
      // The basket peg and the first stride must be beside the
      // threshold, clear of an outbuilding, a post or a through road.
      for (auto q : { f.at,
                      f.world (Neighbours::hook_side, {}),
                      f.world ({}, .7f * m) }) {
        q = terrain::nearest_image (q, start, period);
        if (court.read (q).effort == scale_factor_t {})
          return false;
        if (land.roads) {
          const auto r = land.roads->nearest (terrain::wrap (q, period));
          if (r.found && r.kind == terrain::Road::Kind::Road &&
              abs (r.across) < r.half_width + .7f * m)
            return false;
        }
      }
      auto q = f.world (Neighbours::hook_side, {});
      court.claims.push_back (
        { { terrain::nearest_image (q, start, period), f.across },
          .105f * m,
          .105f * m });
    }
    Net net { court, {}, 0, {}, {} };
    auto link = net.trace (start, end);
    if (link.empty ()) {
      Net fine { court, {}, 0, {}, {} };
      link = fine.trace (start, end, true);
    }
    if (link.empty ())
      return false;
    SiteTrail walk;
    push (walk.points, a.at, period);
    for (auto p : link)
      push (walk.points, p, period);
    push (walk.points, b.at, period);
    n.walk = std::move (walk);
    return arrange (n, land);
  }
}

namespace moppe::game::market {
  namespace lanes {
    std::optional<SiteFrame> at_pause (const Neighbours& n,
                                       const MarketDay& day,
                                       const ConvivialPlacesPlan& built,
                                       const PlacesPlan& places,
                                       const PlaceGround& land,
                                       const GroundLevel& fine) {
      if (!n.pause)
        return {};
      const company::Track line { n.walk, n.stations, {} };
      const auto meeting = line.point (n.meeting);
      if (length (meeting - *n.pause) > 8.f * m)
        return {};
      Court ground { land, n.walk.points, {}, places.footbridges.get () };
      ground.protect (built, places, day);
      const SiteFrame road { at_height (meeting, {}),
                             line.tangent (n.meeting) };
      auto best = blocked;
      std::optional<SiteFrame> seat;
      // Try both sides. Retain the quietest level place within
      // speaking distance and face the two visitors on their feet.
      for (int side : { 1, -1 })
        for (auto across : { 3.17f, 4.1f, 2.64f, 5.f, 5.94f })
          for (auto along : { 0.f, .61f, -.61f, 1.06f, -1.06f, 2.f, -2.f }) {
            const auto q = road.ground ().world (side * across * m, along * m);
            const Frame at { q, spatial::left_of (direction_of (meeting - q)) };
            const auto centre = ground.read (q);
            if (centre.effort == scale_factor_t {})
              continue;
            const auto level = fine ? fine (q) : centre.level;
            meters_t uneven {};
            const auto fit = [&] {
              // Splayed legs can reach down a bank. A small footboard
              // carries both soles out over it. The long direction,
              // across a seated person's shoulders, still wants level
              // ground. Check the grain of the slope separately.
              // Test both corners of the foremost board before
              // choosing the place. A single high leg can change
              // which way the entire seat ought to face.
              if (fine)
                for (int end : { -1, 0, 1 }) {
                  const auto tip = at.world (end * .74f * m, .72f * m);
                  const auto rise = fine (tip) - level;
                  if (rise < -.263f * m || rise > .081f * m)
                    return false;
                }
              for (auto z : { -.44f, .35f, .72f, .97f }) {
                const auto row = ground.read (at.world ({}, z * m)).level;
                for (auto x : { 0.f, -1.06f, 1.06f }) {
                  const auto point = at.world (x * m, z * m);
                  const auto test = ground.read (point);
                  if (test.effort == scale_factor_t {})
                    return false;
                  if (land.roads) {
                    const auto r =
                      land.roads->nearest (terrain::wrap (point, land.period));
                    if (r.found && abs (r.across) < r.half_width + .8f * m)
                      return false;
                  }
                  const auto fall = centre.level - test.level;
                  uneven = std::max (uneven, abs (fall));
                  if (abs (test.level - row) > .153f * m ||
                      fall < (z < 0.f ? -.189f : -.107f) * m ||
                      fall > (z < .8f ? .236f : .322f) * m)
                    return false;
                }
              }
              for (auto d = -7.f * m; d <= 7.f * m; d += .26f * m)
                if (length (q - line.at (n.meeting + d)) < 2.35f * m)
                  return false;
              return true;
            };
            if (!fit ())
              continue;
            auto cost = length (q - *n.pause) + 12.f * uneven +
                        .22f * abs (length (meeting - q) - 3.5f * m);
            if (cost < best) {
              best = cost;
              seat = SiteFrame::at_height (
                { terrain::wrap (q, land.period), at.across }, level);
            }
          }
      return seat;
    }
  }

  bool share_roof (Neighbours& n,
                   const MarketDay& day,
                   const ConvivialPlacesPlan& built,
                   const PlacesPlan& places,
                   const PlaceGround& land,
                   const GroundLevel& fine) {
    using namespace lanes;
    // Keep knee room for the guest and shelter for both hands as
    // they pass the baskets. Many seats have room for just the guest.
    constexpr auto row = SeatRoof::row;
    if (!n.bench || !n.worn || !n.roof || !fine ||
        n.roof->front < row + .431f * m || !n.roof->through.points.empty ())
      return false;
    const auto period = land.period;
    const company::Track walk { n.walk, n.stations, {} };
    const auto mid = walk.at (n.meeting);
    auto seat = n.bench->ground ();
    seat.at = terrain::nearest_image (seat.at, mid, period);
    const auto h = [&] (Point p) { return fine (terrain::wrap (p, period)); };
    if (abs (h (seat.world (-Neighbours::reach, row)) -
             h (seat.world (Neighbours::reach, row))) > .106f * m)
      return false;
    Court court { land, n.walk.points, {}, places.footbridges.get () };
    court.protect (built, places, day);
    court.claims.push_back (
      { seat, 1.06f * m, Neighbours::tread + Neighbours::half_depth });

    // Ease away from the through path, straighten for the last
    // stride, then rejoin it. Survey both approaches before asking
    // either neighbour to change their habit.
    const auto side = x_of (seat.local (walk.at (n.meeting + 1.f * m))) >
                          x_of (seat.local (walk.at (n.meeting - 1.f * m)))
                        ? 1
                        : -1;
    for (int steps : { 12, 16, 20 }) {
      constexpr auto pitch = .5f * m;
      const auto span = steps * pitch;
      const auto begin = n.meeting - span;
      const auto end = n.meeting + span;
      if (begin < 3.f * m || end > n.walk.distance - 3.f * m)
        continue;
      auto trial = n;
      auto& path = trial.walk.points;
      path.clear ();
      auto& through = trial.roof->through;
      push (through.points, walk.at (begin), period);
      for (std::size_t k = 0; k < n.stations.size (); ++k)
        if (n.stations[k] < begin)
          push (path, n.walk.points[k], period);
        else if (n.stations[k] < end)
          push (through.points, n.walk.points[k], period);
      push (through.points, walk.at (end), period);
      through.distance = end - begin;
      bool clear = true;
      for (int i = -steps; i <= steps; ++i) {
        const auto d = i * pitch;
        const auto a = walk.at (n.meeting + d);
        const auto b = seat.world (side * d, row);
        const auto at = a + (b - a) * company::ease (span, 1.21f * m, abs (d));
        if (i > -steps) {
          const auto prev = path.back ();
          const auto gap = length (at - prev);
          if (gap < .2f * m || !passable (court, prev, at) ||
              abs (h (at) - h (prev)) > .315f * gap + .014f * m) {
            clear = false;
            break;
          }
        }
        push (path, at, period);
      }
      if (!clear)
        continue;
      const auto centre = path.size () - 1 - steps;
      meters_t station {};
      for (std::size_t i = 1; i <= centre; ++i)
        station += length (path[i] - path[i - 1]);
      for (std::size_t k = 0; k < n.stations.size (); ++k)
        if (n.stations[k] > end)
          push (path, n.walk.points[k], period);
      if (!arrange (trial, land, station) || trial.join > n.join + 5.f * u::s ||
          !course (path).follows (course (n.walk.points)))
        continue;
      n = std::move (trial);
      return true;
    }
    return false;
  }

  bool follow (Neighbours& n,
               const Crossing& hint,
               const MarketDay& day,
               const ConvivialPlacesPlan& built,
               const PlacesPlan& places,
               const PlaceGround& land,
               const GroundLevel& fine) {
    if (hint.line.size () != Crossing::intervals + 1)
      return false;
    Neighbours trial = n;
    trial.bench.reset ();
    trial.roof.reset ();
    trial.pause = hint.pause;
    if (!find_lane (trial, day, built, places, land, hint.line) ||
        trial.walk.distance > 1.24f * n.walk.distance + 4.f * u::m ||
        trial.join > 1.25f * n.join + 6.f * u::s ||
        !course (trial.walk.points).follows (hint))
      return false;
    trial.worn = true;
    trial.bench = lanes::at_pause (trial, day, built, places, land, fine);
    n = std::move (trial);
    return true;
  }
}
