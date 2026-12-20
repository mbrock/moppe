#include <moppe/game/provisions.hh>

#include <moppe/game/convivial_places.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_company.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <tuple>

namespace moppe::game::market {
  namespace kitchen {
    using Index = std::size_t;
    using Graph = terrain::RouteGraph;
    constexpr auto m = u::m;
    constexpr auto s = u::s;

    struct Parcel {
      Index hall, delivery, destination;
      std::optional<Index> errand;
      seconds_t ready, expected;
    };

    // Find the last change of hands. The first stretch of walking may
    // be at the *other* end of the journey, from a garden to a van.
    std::vector<Parcel> parcels (const MarketDay& day, const Graph& graph) {
      std::vector<Parcel> out;
      for (Index i = 0; i < day.traffic.deliveries.size (); ++i) {
        const auto& d = day.traffic.deliveries[i];
        if (d.destination >= graph.places.size () ||
            graph.places[d.destination].kind != terrain::PlaceKind::Campsite ||
            d.destination >= day.doors.size () || !day.doors[d.destination])
          continue;
        Index k = d.legs.size ();
        while (k && d.legs[k - 1].by == Carrier::foot)
          --k;
        if (!k || k == d.legs.size ())
          continue;
        const auto& leg = d.legs[k];
        const auto hall = std::ranges::find_if (
          day.halls, [&] (const Hall& h) { return h.stop.node == leg.from; });
        if (hall == day.halls.end ())
          continue;
        Parcel p { Index (hall - day.halls.begin ()),
                   i,
                   d.destination,
                   {},
                   leg.start,
                   d.time };
        // One box can hold a village's order and the smaller parcel
        // going on foot. They must share a run, supplier and trade.
        for (const auto& job : day.hauls) {
          if (job.unload.hall != p.hall)
            continue;
          const auto& van = day.traffic.runs[job.run];
          if (!std::ranges::any_of (van.cargo, [&] (const Freight& f) {
                return f.delivery == i && f.end == k;
              }))
            continue;
          for (Index n = 0; n < job.errands.size (); ++n) {
            const auto& e = day.errands[job.errands[n]];
            const auto& source = day.traffic.deliveries[e.delivery];
            if (source.origin == d.origin && e.goods == d.goods) {
              p.errand = job.errands[n];
              p.ready = job.unload.release (n) + .89f * s;
            }
          }
        }
        out.push_back (p);
      }
      return out;
    }

    struct Order {
      Parcel first;
      std::optional<Parcel> second;

      auto rank () const {
        return std::tuple {
          !first.errand, !second, first.expected, first.delivery
        };
      }
    };
  }

  std::vector<Provisions> provisions (const MarketDay& day,
                                      const terrain::RouteGraph& graph,
                                      const ConvivialPlacesPlan& built,
                                      const PlacesPlan& places,
                                      const PlaceGround& land) {
    using namespace kitchen;
    if (!land.ground || !land.water)
      return {};
    const auto goods = parcels (day, graph);
    std::vector<Order> offers;
    for (const auto& p : goods) {
      const auto& item = day.traffic.deliveries[p.delivery];
      if (!p.errand &&
          !stock_shelf (day, day.halls[p.hall], item.goods == Goods::herring))
        continue;
      Order order { p, {} };
      for (const auto& other : goods)
        if (p.hall == other.hall && p.destination == other.destination &&
            item.goods != day.traffic.deliveries[other.delivery].goods)
          order.second = other;
      offers.push_back (order);
    }

    // One keeper per shelter, one extra portion per table. Follow a
    // real box first, then prefer suppers supplied by two neighbours.
    std::ranges::sort (offers, {}, &Order::rank);
    std::vector<Provisions> out;
    for (const auto& [p, other] : offers) {
      if (std::ranges::any_of (out, [&] (const auto& chosen) {
            return p.hall == chosen.hall ||
                   p.destination ==
                     day.traffic.deliveries[chosen.delivery].destination;
          }))
        continue;
      const auto& h = day.halls[p.hall];
      const auto door = *day.doors[p.destination];
      const auto prop = std::ranges::find_if (built.props, [&] (const auto& a) {
        return a.kind == ConvivialPropKind::Campsite && a.at == door;
      });
      if (prop == built.props.end ())
        continue;
      Provisions bag;
      bag.hall = p.hall;
      bag.delivery = p.delivery;
      bag.errand = p.errand;
      bag.ready = p.ready;
      if (other) {
        bag.second = other->delivery;
        bag.second_ready = other->ready;
      }
      const auto slot =
        day.traffic.deliveries[p.delivery].goods == Goods::herring;
      const auto up = unit_direction (Vec3 (0, 1, 0));
      bag.table = { spatial::moved (shelf (h, slot), up, crate_height),
                    h.bay.side () > 0 ? h.frame.across ()
                                      : -h.frame.across () };
      bag.fire = { prop->at, prop->forward };
      if (!reach_shelter (bag, day, graph, built, places, land))
        continue;

      // The keeper lives at the far end of this path and has to walk
      // both ways. A second supply can keep the first one waiting.
      const auto outward = bag.walk.distance / (1.51f * m / s);
      const auto back = bag.walk.distance / (1.30f * m / s);
      bag.leave_table =
        std::max ({ bag.ready + 67.f * s,
                    (other ? other->ready : bag.ready) + 12.f * s,
                    outward + 15.f * s });
      bag.at_table = bag.leave_table - 8.f * s;
      bag.leave_fire = bag.at_table - outward;
      bag.home = bag.leave_table + back;
      if (bag.home + 80.f * s <= round_time)
        out.push_back (std::move (bag));
    }
    return out;
  }
}
