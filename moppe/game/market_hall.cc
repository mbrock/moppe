#include <moppe/game/market_hall.hh>

#include <moppe/game/market.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <map>
#include <tuple>

namespace moppe::game::market {
  namespace courts {
    constexpr auto m = u::m;
    using Frame = spatial::PlanFrame;
    using Node = std::uint32_t;
    using Index = std::size_t;

    // Prefer a departure we can watch being made up from several
    // different origins. Otherwise take the fullest service.
    auto interest (const Day& day, Index index, Node at) {
      const auto& r = day.runs[index];
      bool fish = false, greens = false;
      seconds_t delay {};
      for (const auto& c : r.cargo) {
        const auto g = day.deliveries[c.delivery].goods;
        (g == Goods::herring ? fish : greens) = true;
        delay = std::max (delay, c.wait);
      }
      return std::tuple {
        fish && greens, r.from == at, r.cargo.size (), delay, -r.depart
      };
    }
  }

  std::vector<Stop> stops (const MarketDay& day) {
    using namespace courts;
    const auto& ledger = day.traffic;
    std::map<Node, Stop> counts;
    for (Index i = 0; i < ledger.transfers.size (); ++i) {
      const auto& t = ledger.transfers[i];
      auto& tally = counts[t.node];
      tally.node = t.node;
      tally.transfers.push_back (i);
      const auto g = ledger.deliveries[t.delivery].goods;
      ++(g == Goods::herring ? tally.fish : tally.greens);
    }
    std::vector<Stop> found;
    for (auto& [n, tally] : counts) {
      // A single package can wait on the verge. Ask for a public
      // place where different trades meet, or a busy quay.
      if (!tally.mixed () && tally.transfers.size () < 3)
        continue;
      std::optional<Index> choice;
      for (Index i = 0; i < ledger.runs.size (); ++i) {
        const auto& r = ledger.runs[i];
        if ((r.from == n || r.to == n) &&
            (!choice ||
             interest (ledger, i, n) > interest (ledger, *choice, n)))
          choice = i;
      }
      if (!choice)
        continue;
      tally.run = *choice;
      found.push_back (std::move (tally));
    }
    std::ranges::sort (found, {}, [] (const Stop& s) {
      return std::tuple { -int (s.transfers.size ()), !s.mixed (), s.node };
    });
    return found;
  }

  bool Hall::covered (position_t at, plan_extent_t period) const {
    if (arcade && arcade->covered (at, period))
      return true;
    const auto p = frame.local (at, period);
    return abs (x_of (p)) < bay.span / 2 + bay.overhang &&
           z_of (p) > bay.back () - bay.overhang &&
           z_of (p) < bay.front + bay.apron && y_of (p) >= meters_t {} &&
           y_of (p) < bay.tie;
  }

  position_t Hall::table () const {
    return frame.world (displacement (bay.bench.x, bay.bench.top, bay.bench_z));
  }

  namespace courts {
    // At a transfer look a little way back down each feeder walk.
    // These are the directions from which the people will appear.
    struct Square {
      plan_position_t road;
      std::vector<plan_position_t> approaches;
      std::string name;
    };

    Square square (const Stop& stop,
                   const MarketDay& day,
                   const terrain::RouteGraph& graph) {
      const auto n = stop.node;
      const auto& node = graph.nodes[n];
      Square s { node.at, {}, std::string (day.name (node.place)) };
      const auto near = [&] (plan_position_t p) {
        return terrain::nearest_image (p, s.road, graph.period);
      };
      const auto enter = [&] (std::span<const plan_position_t> line,
                              bool reverse) {
        if (line.empty ())
          return;
        auto at = s.road;
        auto left = 32.f * m;
        for (Index j = 0; j < line.size (); ++j) {
          const auto q = near (line[reverse ? line.size () - j - 1 : j]);
          const auto len = length (q - at);
          if (left < len) {
            at = at + along (direction_of (q - at), left);
            break;
          }
          left -= len;
          at = q;
        }
        if (length (at - s.road) >= 4.f * m)
          s.approaches.push_back (at);
      };
      for (auto k : stop.transfers) {
        const auto& t = day.traffic.transfers[k];
        const auto& d = day.traffic.deliveries[t.delivery];
        const bool loading = t.to == Carrier::van;
        const auto here = loading ? d.origin : d.destination;
        if (graph.places[here].node == n) {
          s.name = day.name (here);
          if (auto h = std::ranges::find (day.ports, here, &Harbor::place);
              h != day.ports.end ())
            enter (h->walk.points, false);
          else if (here < day.doors.size () && day.doors[here])
            enter (std::array { plan (*day.doors[here]) }, false);
          continue;
        }
        for (const auto& leg : d.legs)
          if (leg.by == Carrier::foot &&
              (loading ? leg.to == n : leg.from == n)) {
            const auto& way = graph.ways[leg.way];
            enter (way.points, way.to == n);
            break;
          }
      }
      return s;
    }

    struct Claim {
      plan_position_t p;
      meters_t radius;
    };
    struct Plot {
      Frame frame;
      meters_t score;
      meters_t arrival;
    };

    std::vector<Plot> plots (const Square& s,
                             const PlacesPlan& places,
                             const PlaceGround& land,
                             int bays) {
      std::vector<Claim> claims;
      const auto reserve = [&] (position_t p, meters_t radius) {
        const auto d = terrain::torus_offset (s.road, plan (p), land.period);
        if (length (d) < 48.f * m + radius)
          claims.push_back ({ s.road + d, radius });
      };
      for (const auto& c : places.clearings)
        if (c.radius > 1.65f * m)
          reserve (c.centre, c.radius);
      for (const auto& f : places.farms)
        for (const auto& b : f.buildings)
          reserve (b.at, length (plan_value (footing_half_size (b.kind))) * m);
      if (places.market)
        for (const auto& h : places.market->ports)
          reserve (at_height (h.walk.post, {}), .68f * m);

      std::vector<plan_direction_t> axes;
      plan_displacement_t sum {};
      for (auto p : s.approaches) {
        const auto d = p - s.road;
        sum += d;
        const auto axis = direction_of (d);
        if (std::ranges::find (axes, axis) == axes.end ())
          axes.push_back (axis);
      }
      if (length (sum) > 1.f * m)
        axes.push_back (direction_of (sum));
      for (int i = 0; i < 16; ++i) {
        const auto f = spatial::bearing (22.5f * i * u::deg);
        axes.push_back (plan_unit_direction (plan (direction_value (f))));
      }

      std::vector<Plot> offer;
      constexpr auto half = carpentry::WorkBay::span / 2;
      const auto depth = bays * carpentry::WorkBay::module / 2;
      for (auto axis : axes)
        for (auto run : { 13.f, 16.f, 20.f, 24.f, 29.f }) {
          const auto centre = s.road + along (axis, run * m);
          Frame lot { centre, spatial::left_of (-axis) };
          const auto intrudes = [&] (const Claim& c) {
            const auto v = lot.local (c.p);
            const auto x = std::max (abs (x_of (v)) - half, meters_t {});
            const auto z = std::max (abs (z_of (v)) - depth, meters_t {});
            return hypot (x, z) < c.radius + .64f * m;
          };
          if (std::ranges::any_of (claims, intrudes))
            continue;

          // The middle stays open to the passing path. No post, table
          // or seat may sit on the path, or be struck on a turning road.
          bool possible = true;
          for (int i = -bays; possible && i <= bays; ++i)
            for (int j = -4; j <= 4; ++j) {
              const auto x = j * (half / 4);
              const auto q =
                terrain::wrap (lot.world (x, i * (depth / bays)), land.period);
              if (land.ground (q) < land.water (q) + .22f * m) {
                possible = false;
                break;
              }
              if (!land.roads)
                continue;
              const auto r = land.roads->nearest (q);
              if (!r.found)
                continue;
              const bool road = r.kind == terrain::Road::Kind::Road || r.bridge;
              const auto margin = road ? r.shoulder + 1.25f * m : .18f * m;
              if ((road || abs (x) > 1.2f * m) &&
                  abs (r.across) < r.half_width + margin) {
                possible = false;
                break;
              }
            }
          if (!possible)
            continue;
          // Minimise the loaded detour through this room. Count the
          // approach once per consignment so a busy arm pulls harder.
          auto score = run * 1.10f * m;
          meters_t off {};
          for (auto p : s.approaches) {
            score += length (centre - p) / int (s.approaches.size ());
            off += x_of (lot.local (p));
          }
          lot.at = lot.world ({}, depth - carpentry::WorkBay::front);
          offer.push_back ({ lot, score, off });
        }
      std::stable_sort (
        offer.begin (), offer.end (), [] (const Plot& a, const Plot& b) {
          return a.score < b.score;
        });
      return offer;
    }
  }

  std::optional<Hall> raise_hall (const Stop& stop,
                                  const MarketDay& day,
                                  const terrain::RouteGraph& graph,
                                  const PlacesPlan& places,
                                  const PlaceGround& land,
                                  const Levels& level) {
    using namespace courts;
    if (!land.ground || !land.water || !level ||
        stop.node >= graph.nodes.size ())
      return std::nullopt;
    const auto& run = day.traffic.runs[stop.run];
    const auto there = run.from == stop.node ? run.to : run.from;
    const auto& cargo = run.cargo.front ();
    meters_t by_road {};
    const auto& d = day.traffic.deliveries[cargo.delivery];
    for (std::size_t k = cargo.first; k < cargo.end; ++k)
      by_road += graph.ways[d.legs[k].way].length;
    const auto other_end = std::string (day.name (graph.nodes[there].place));
    const auto s = square (stop, day, graph);
    if (s.approaches.empty ())
      return std::nullopt;
    // Buy the third bay if enough parcels pass through. The level
    // test can still give us two bays on a short or sloping ledge.
    const int bays = stop.transfers.size () >= 4 ? 3 : 2;
    const auto options = plots (s, places, land, bays);
    std::optional<Hall> best;
    auto price = 10000.f * m;
    for (const auto& o : options) {
      if (o.score >= price)
        break;
      const auto& lot = o.frame;
      const auto datum =
        level (terrain::wrap (lot.at, land.period)).floor - 1.8f * m;
      const auto soil = [&] (meters_t z, meters_t x) {
        const auto p = terrain::wrap (lot.world (x, z), land.period);
        const auto h = level (p);
        const auto wet = meters_t (land.water (p).delta_from_zero ());
        if (std::min (h.surface, h.floor) <= wet + .12f * m)
          return carpentry::Sounding {};
        return carpentry::Sounding { h.surface - datum, h.floor - datum };
      };
      auto bay = carpentry::fit_work_bay (soil, o.arrival, bays);
      if (!bay)
        continue;
      const auto cost = o.score + (bay->guest ? 0.f : 10.f) * m +
                        (bays + 1 - int (bay->bents.size ())) * 2.5f * m;
      if (cost < price) {
        price = cost;
        best = Hall { stop,
                      s.name,
                      other_end,
                      "Market at " + s.name,
                      by_road,
                      SiteFrame::at_height (lot, datum),
                      std::move (*bay) };
      }
    }
    return best;
  }
}
