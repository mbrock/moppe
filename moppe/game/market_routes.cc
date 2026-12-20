#include <moppe/game/market_routes.hh>

#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <queue>
#include <tuple>

namespace moppe::game::market {
  namespace {
    using Kind = terrain::PlaceKind;
    using Tier = terrain::WayTier;
    using Node = std::uint32_t;
    using Index = std::size_t;
    constexpr auto morning = 4300.f * u::s;
    constexpr auto load = 150.f * u::s;
    constexpr auto unload = 90.f * u::s;
    constexpr auto packing = 580.f * u::s;
    constexpr int capacity = 10;
    constexpr auto change = std::numeric_limits<Index>::max ();

    struct Step {
      Node to;
      Index way;
      seconds_t walking;
      seconds_t driving;
    };
    using Network = std::vector<std::vector<Step>>;

    Network network (const terrain::RouteGraph& graph) {
      Network result (graph.nodes.size ());
      // Old route graphs can contain a detached end. A straight line
      // between the two nodes is no substitute for the missing road.
      const auto near = [&] (Node n, plan_position_t at) {
        return n < result.size () &&
               length (terrain::torus_offset (
                 graph.nodes[n].at, at, graph.period)) < 2.f * u::m;
      };
      for (Index i = 0; i < graph.ways.size (); ++i) {
        const auto& w = graph.ways[i];
        if (w.abandoned > age_t {} || w.length <= meters_t {} ||
            w.points.size () < 2 || !near (w.from, w.points.front ()) ||
            !near (w.to, w.points.back ()) || w.tier >= Tier::Count)
          continue;
        constexpr auto speed = u::m / u::s;
        constexpr std::array boots { 1.32f * speed,
                                     1.33f * speed,
                                     1.30f * speed,
                                     1.23f * speed,
                                     1.04f * speed };
        constexpr std::array motor { 13.f * speed, 9.f * speed, 4.f * speed };
        const auto k = static_cast<Index> (w.tier);
        const auto hill = abs (w.mean_grade).numerical_value_in (one);
        const seconds_t walk = w.length * (1.f + 3.f * hill) / boots[k];
        const seconds_t ride = k < motor.size ()
                                 ? w.length * (1.f + hill) / motor[k]
                                 : morning + load;
        result[w.from].push_back ({ w.to, i, walk, ride });
        result[w.to].push_back ({ w.from, i, walk, ride });
      }
      return result;
    }

    // One label for each (node, carrier). A road may be worth
    // walking if it is short. Fresh loads pay for both changes.
    Index state (Node n, Carrier carrier) {
      return Index (n) * 2 + (carrier == Carrier::van);
    }
    Node node (Index i) {
      return Node (i / 2);
    }
    Carrier mode (Index i) {
      return i % 2 == 0 ? Carrier::foot : Carrier::van;
    }
    struct Label {
      seconds_t time = morning + load;
      Index previous = change;
      Index way = change;
    };
    using Tree = std::vector<Label>;

    Tree travel (const Network& links, Node start, seconds_t approach) {
      Tree best (links.size () * 2);
      using Entry = std::pair<seconds_t, Index>;
      std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
      const auto offer = [&] (Index to, seconds_t time, Index prev, Index way) {
        if (time <= morning && time < best[to].time) {
          best[to] = { time, prev, way };
          queue.emplace (time, to);
        }
      };
      offer (state (start, Carrier::foot), approach, change, change);
      while (!queue.empty ()) {
        const auto [time, here] = queue.top ();
        queue.pop ();
        if (time > best[here].time)
          continue;
        const auto by = mode (here);
        const bool drive = by == Carrier::van;
        offer (here ^ 1, time + (drive ? unload : load), here, change);
        for (const auto& step : links[node (here)])
          offer (state (step.to, by),
                 time + (drive ? step.driving : step.walking),
                 here,
                 step.way);
      }
      return best;
    }

    struct Origin {
      Index place;
      int orders = 0;
      Tree reached;
    };
    struct Offer {
      Index source;
      seconds_t time;
    };
    struct Request {
      Goods goods;
      Index place;
      std::vector<Offer> choices;
      seconds_t first = morning;
    };

    void send (Day& day,
               const Request& r,
               const Origin& from,
               Node end,
               seconds_t time) {
      const auto index = day.deliveries.size ();
      auto& trip = day.deliveries.emplace_back (
        Delivery { r.goods, from.place, r.place, time, {} });
      const auto first = day.transfers.size ();
      auto at = state (end, Carrier::foot);
      while (from.reached[at].previous != change) {
        const auto& step = from.reached[at];
        const auto prev = step.previous;
        const auto start = from.reached[prev].time;
        if (step.way == change)
          day.transfers.push_back (
            { node (at), index, mode (at), start, step.time });
        else
          trip.legs.push_back (
            { step.way, node (prev), node (at), mode (at), start, step.time });
        at = prev;
      }
      std::reverse (day.transfers.begin () + first, day.transfers.end ());
      std::ranges::reverse (trip.legs);
    }

    // Visit each order's first ride, then each second ride, and so
    // on. An upstream delay thus reaches a transfer before it books
    // the next van. Two routes must agree right up to unloading.
    void share_vans (Day& day) {
      std::vector<std::vector<Freight>> rides;
      for (Index i = 0; i < day.deliveries.size (); ++i) {
        const auto& legs = day.deliveries[i].legs;
        Index count = 0;
        for (Index j = 0; j < legs.size ();) {
          if (legs[j].by != Carrier::van) {
            ++j;
            continue;
          }
          const auto start = j;
          while (j < legs.size () && legs[j].by == Carrier::van)
            ++j;
          if (count == rides.size ())
            rides.emplace_back ();
          rides[count++].push_back ({ i, start, j });
        }
      }
      const auto departure = [&] (const Freight& f) {
        return day.deliveries[f.delivery].legs[f.first].start;
      };
      const auto matches = [&] (const Freight& a, const Freight& b) {
        if (a.end - a.first != b.end - b.first)
          return false;
        for (Index k = 0; k < a.end - a.first; ++k) {
          const auto& x = day.deliveries[a.delivery].legs[a.first + k];
          const auto& y = day.deliveries[b.delivery].legs[b.first + k];
          if (x.way != y.way || x.from != y.from || x.to != y.to)
            return false;
        }
        return true;
      };
      for (auto& queue : rides) {
        std::ranges::sort (queue, {}, [&] (const Freight& f) {
          return std::pair { departure (f), f.delivery };
        });
        const auto begin = day.runs.size ();
        for (const auto& order : queue) {
          const auto time = departure (order);
          const auto fits = [&] (const Run& run) {
            const auto& first = run.cargo.front ();
            if (run.cargo.size () >= 6 ||
                time - departure (first) > 180.f * u::s ||
                !matches (first, order))
              return false;
            return std::ranges::all_of (run.cargo, [&] (const Freight& f) {
              return day.deliveries[f.delivery].time + (time - departure (f)) <=
                     morning;
            });
          };
          const auto spot =
            std::find_if (day.runs.begin () + begin, day.runs.end (), fits);
          if (spot != day.runs.end ())
            spot->cargo.push_back (order);
          else
            day.runs.push_back ({ { order } });
        }
        for (Index i = begin; i < day.runs.size (); ++i) {
          auto& r = day.runs[i];
          r.depart = departure (r.cargo.back ());
          for (auto& f : r.cargo) {
            auto& d = day.deliveries[f.delivery];
            const auto start = departure (f);
            f.wait = r.depart - start;
            if (f.wait == seconds_t {})
              continue;
            d.time += f.wait;
            for (Index j = f.first; j < d.legs.size (); ++j) {
              d.legs[j].start += f.wait;
              d.legs[j].finish += f.wait;
            }
            for (auto& t : day.transfers)
              if (t.delivery == f.delivery && t.finish >= start) {
                if (t.start >= start)
                  t.start += f.wait;
                t.finish += f.wait;
              }
          }
          const auto& first = r.cargo.front ();
          const auto& legs = day.deliveries[first.delivery].legs;
          r.from = legs[first.first].from;
          r.to = legs[first.end - 1].to;
          r.arrive = legs[first.end - 1].finish;
        }
      }
    }
  }

  Day exchange (const terrain::RouteGraph& graph,
                std::span<const Participant> places) {
    Day day;
    const auto links = network (graph);
    std::vector<Origin> suppliers;
    std::vector<Request> orders;
    std::vector<seconds_t> approach (graph.places.size ());
    std::vector<bool> known (graph.places.size ());
    for (const auto& p : places) {
      const auto i = p.place;
      if (i >= graph.places.size () || known[i] || p.approach < seconds_t {})
        continue;
      const auto& h = graph.places[i];
      if (h.abandoned > age_t {} || h.node >= links.size ())
        continue;
      approach[i] = p.approach;
      known[i] = true;
      if (h.kind == Kind::Harbor || h.kind == Kind::Garden)
        suppliers.push_back ({ i, 0, travel (links, h.node, p.approach) });
      if (h.kind == Kind::Village || h.kind == Kind::Campsite) {
        orders.push_back ({ Goods::herring, i, {} });
        orders.push_back ({ Goods::greens, i, {} });
      }
      if (h.kind == Kind::Harbor)
        orders.push_back ({ Goods::greens, i, {} });
    }

    for (auto& r : orders) {
      const auto to = graph.places[r.place].node;
      for (Index i = 0; i < suppliers.size (); ++i) {
        const auto& source = suppliers[i];
        const auto& farm = graph.places[source.place];
        if (farm.node == to ||
            (farm.kind == Kind::Garden) != (r.goods == Goods::greens))
          continue;
        const auto time =
          source.reached[state (to, Carrier::foot)].time + approach[r.place];
        if (time <= morning) {
          r.first = std::min (r.first, time);
          r.choices.push_back ({ i, time });
        }
      }
    }

    // Answer the isolated kitchens first. Each extra order ties up
    // another pair of hands for a sorting and packing round. A second,
    // more distant producer can then win the next order.
    std::ranges::sort (orders, {}, [] (const Request& r) {
      return std::tuple { r.choices.size (), r.first, r.place, r.goods };
    });
    for (const auto& r : orders) {
      const auto cost = [&] (Offer o) {
        const auto& p = suppliers[o.source];
        return std::pair { o.time + p.orders * packing, p.place };
      };
      const Offer* best = nullptr;
      for (const auto& offer : r.choices)
        if (suppliers[offer.source].orders < capacity &&
            (!best || cost (offer) < cost (*best)))
          best = &offer;
      if (!best) {
        ++day.unserved;
        continue;
      }
      auto& origin = suppliers[best->source];
      send (day, r, origin, graph.places[r.place].node, best->time);
      ++origin.orders;
    }
    share_vans (day);
    return day;
  }
}
