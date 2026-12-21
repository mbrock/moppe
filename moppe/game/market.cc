#include <moppe/game/market.hh>

#include <moppe/environment.hh>
#include <moppe/game/convivial_places.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace moppe::game {
  const Harbor* MarketDay::harbor (std::string_view name) const {
    for (const auto& place : ports)
      if (name.empty () || name == place.name)
        return &place;
    return nullptr;
  }

  std::string_view MarketDay::name (std::size_t place) const {
    if (place < names.size () && !names[place].empty ())
      return names[place];
    return "Vägskäl";
  }

  bool MarketDay::garden_seat (position_t seat, plan_extent_t period) const {
    return std::ranges::any_of (neighbours, [&] (const auto& pair) {
      return pair.at_seat (seat, period);
    });
  }

  void MarketDay::index_visits (const PlacesPlan& places) {
    visits.clear ();
    for (const auto& h : halls)
      if (h.arcade && !h.arcade->bents.empty ()) {
        const auto& ribs = h.arcade->bents;
        visits.push_back (
          { ribs[ribs.size () / 2].frame.at, "Arcade at " + h.name });
      }
    for (const auto& p : suppers) {
      const auto& order = traffic.deliveries[p.delivery];
      visits.push_back ({ p.table.at,
                          "Supper for " +
                            std::string (name (order.destination)) + " from " +
                            halls[p.hall].name });
    }
    for (const auto& n : neighbours) {
      const auto garden = std::string (name (n.garden));
      visits.push_back ({ n.gate.at, "Flowers from " + garden });
      const auto& farm = places.farms[n.farm];
      const bool named = !farm.homestead && farm.place < names.size () &&
                         !names[farm.place].empty () && farm.place != n.garden;
      visits.push_back (
        { n.door.at,
          named ? "Bread from " + names[farm.place] : "Bread for " + garden });
      if (n.bench)
        visits.push_back (
          { n.bench->at,
            (n.roof ? "Sheltered seat near " : "Bench near ") + garden });
    }
  }

  void MarketDay::dispatch (const PlacesPlan& places,
                            const ConvivialPlacesPlan& built,
                            const terrain::RouteGraph& graph) {
    using Kind = terrain::PlaceKind;
    std::vector<market::Participant> kitchen;
    constexpr auto pace = 1.18f * u::m / u::s;
    doors.assign (graph.places.size (), std::nullopt);
    for (const auto& h : ports) {
      if (h.place >= doors.size ())
        continue;
      doors[h.place] =
        spatial::moved (h.jetty.root, h.jetty.out, h.jetty.length - 1.f * u::m);
      kitchen.push_back ({ h.place, h.carry + h.jetty.length / pace });
    }
    for (std::size_t i = 0; i < graph.places.size (); ++i) {
      const auto& p = graph.places[i];
      if (p.abandoned > age_t {})
        continue;
      // A point on the map cannot eat or harvest. Require a built
      // kitchen or a real garden, and allow for the walk to the road.
      auto range = p.kind == Kind::Village ? 58.f * u::m : 3.f * u::m;
      const auto consider = [&] (position_t at) {
        const auto d =
          length (terrain::torus_offset (p.at, plan (at), graph.period));
        if (d < range) {
          range = d;
          doors[i] = at;
        }
      };
      if (p.kind == Kind::Village) {
        for (const auto& f : places.farms)
          if (f.kept && !f.ruined)
            for (const auto& b : f.buildings)
              if (b.kind == Building::Kind::house)
                consider (b.at);
      } else if (p.kind == Kind::Garden || p.kind == Kind::Campsite) {
        const auto kind = p.kind == Kind::Garden ? ConvivialPropKind::Garden
                                                 : ConvivialPropKind::Campsite;
        for (const auto& prop : built.props)
          if (prop.kind == kind)
            consider (prop.at);
      } else {
        continue;
      }
      // A garden off the road graph can still have a neighbour.
      // Only connected doors can receive orders from farther afield.
      if (doors[i] && p.node < graph.nodes.size ())
        kitchen.push_back ({ i, range / pace });
    }
    traffic = market::exchange (graph, kitchen);
  }

  void MarketDay::report () const {
    const auto* trace = environment ("MOPPE_MARKET_TRACE");
    if (!trace || *trace == '0')
      return;
    std::cerr << "moppe: exchange " << ports.size () << " ports, "
              << traffic.deliveries.size () << " loads, "
              << traffic.transfers.size () << " handoffs, " << traffic.unserved
              << " unfilled orders\n";
    for (const auto& h : halls) {
      if (const auto& lane = h.arcade) {
        std::cerr << "moppe: arcade " << h.name << ", "
                  << lane->name (lane->first) << " and "
                  << lane->name (lane->second) << ", "
                  << lane->bents.size () - 1 << " bays, "
                  << meters_value (lane->length) << " m\n";
        for (const auto& b : lane->bents) {
          const auto f = direction_value (b.frame.forward);
          std::cerr << "moppe: rib " << h.name << ' '
                    << meters_value (x_of (b.frame.at)) << ' '
                    << meters_value (y_of (b.frame.at)) << ' '
                    << meters_value (z_of (b.frame.at)) << ' ' << f[0] << ' '
                    << f[2] << ' ' << meters_value (b.half_span) << ' '
                    << meters_value (b.spring) << '\n';
        }
      }
      const auto& a = h.frame.at;
      const auto f = direction_value (h.frame.forward);
      std::cerr << "moppe: hall " << h.stop.node << ' ' << h.name << " at "
                << meters_value (x_of (a)) << ' ' << meters_value (y_of (a))
                << ' ' << meters_value (z_of (a)) << " facing " << f[0] << ' '
                << f[2] << ", " << h.bay.bents.size () - 1 << " bays, "
                << h.stop.fish << " fish, " << h.stop.greens << " greens, seat "
                << bool (h.bay.guest) << ", side " << h.bay.side () << '\n';
    }
    for (const auto& h : hauls) {
      const auto& run = traffic.runs[h.run];
      std::cerr << "moppe: pickup " << halls[h.load.hall].name << " to "
                << halls[h.unload.hall].name << " with " << h.errands.size ()
                << " boxes, " << seconds_value (h.load.out) << " to "
                << seconds_value (h.load.back) << " s, on road "
                << seconds_value (run.depart) << " to "
                << seconds_value (run.arrive) << " s, back in cab "
                << seconds_value (h.unload.back) << " s\n";
      if (const auto& back = h.homeward)
        std::cerr << "moppe: homeward " << halls[h.unload.hall].name << " to "
                  << halls[h.load.hall].name << ", "
                  << seconds_value (back->depart) << " to "
                  << seconds_value (back->arrive) << " s, turns "
                  << seconds_value (back->leaving.duration ()) << " and "
                  << seconds_value (back->parking.duration ()) << " s\n";
    }
    for (const auto& trip : suppers) {
      const auto& d = traffic.deliveries[trip.delivery];
      std::cerr << "moppe: provisions " << trip.delivery << " from "
                << halls[trip.hall].name << " to " << name (d.destination)
                << ", " << meters_value (trip.walk.distance) << " m, "
                << seconds_value (trip.ready) << " s ready, "
                << seconds_value (trip.leave_fire) << " s out, "
                << seconds_value (trip.at_table) << " to "
                << seconds_value (trip.leave_table) << " s at table, "
                << seconds_value (trip.home) << " s home";
      if (trip.remembered)
        std::cerr << ", remembered";
      if (const auto& c = trip.cupboard)
        std::cerr << ", cupboard " << meters_value (c->station) << " m at "
                  << seconds_value (c->meet) << " s";
      if (trip.errand)
        std::cerr << ", box " << errands[*trip.errand].delivery;
      if (trip.second)
        std::cerr << ", also " << *trip.second << " at "
                  << seconds_value (trip.second_ready) << " s";
      std::cerr << '\n';
    }
    for (const auto& n : neighbours) {
      std::cerr << "moppe: neighbours " << name (n.garden) << " and farm "
                << n.farm << ", " << meters_value (n.walk.distance)
                << " m, meet at " << meters_value (n.meeting) << " m, "
                << seconds_value (n.leave) << " to " << seconds_value (n.join)
                << " s, " << seconds_value (n.separate) << " s to "
                << seconds_value (n.separate + n.back[0]) << " and "
                << seconds_value (n.separate + n.back[1]) << " s"
                << (n.worn ? ", followed" : "") << (n.bench ? ", seat" : "")
                << (n.roof ? ", shelter" : "")
                << (n.roof && !n.roof->through.points.empty ()
                      ? ", all under cover"
                      : "")
                << '\n';
      if (const auto& b = n.bench)
        std::cerr << "moppe: garden seat " << n.garden << " at "
                  << meters_value (x_of (b->at)) << ' '
                  << meters_value (y_of (b->at)) << ' '
                  << meters_value (z_of (b->at)) << '\n';
      std::cerr << "moppe: gate " << n.garden;
      for (auto v : n.walk.points)
        std::cerr << ' ' << meters_value (x_of (v)) << ' '
                  << meters_value (z_of (v));
      std::cerr << '\n';
    }
    for (const auto& e : errands) {
      const auto& h = halls[e.hall];
      std::cerr << "moppe: errand " << h.stop.node << ' ' << e.delivery << ' '
                << name (traffic.deliveries[e.delivery].origin) << " to "
                << h.name << ", " << meters_value (e.walk.distance) << " m, "
                << seconds_value (e.leave) << " to " << seconds_value (e.arrive)
                << " s, away " << seconds_value (e.depart) << " s\n";
      std::cerr << "moppe: track " << e.delivery;
      for (const auto p : e.walk.points)
        std::cerr << ' ' << meters_value (x_of (p)) << ' '
                  << meters_value (z_of (p));
      std::cerr << '\n';
    }
    for (const auto& p : ports) {
      std::cerr << "moppe: footway " << p.place << ' ' << p.fork;
      for (auto v : p.walk.points)
        std::cerr << ' ' << meters_value (x_of (v)) << ' '
                  << meters_value (z_of (v));
      std::cerr << '\n';
    }
    for (std::size_t i = 0; i < traffic.deliveries.size (); ++i) {
      const auto& d = traffic.deliveries[i];
      std::cerr << "moppe: market " << i << ' '
                << (d.goods == market::Goods::herring ? "fish" : "greens")
                << ' ' << d.origin << ' ' << d.destination << ' '
                << seconds_value (d.time) << " s, " << name (d.origin) << " to "
                << name (d.destination) << " by";
      for (const auto& l : d.legs)
        std::cerr << ' ' << (l.by == market::Carrier::foot ? 'w' : 'v')
                  << l.way;
      std::cerr << '\n';
    }
    for (const auto& r : traffic.runs) {
      std::cerr << "moppe: run " << r.from << ' ' << r.to << ' '
                << seconds_value (r.depart) << ' ' << seconds_value (r.arrive)
                << " with";
      for (const auto& f : r.cargo)
        std::cerr << ' ' << f.delivery << '+' << seconds_value (f.wait);
      std::cerr << '\n';
    }
    for (const auto& t : traffic.transfers)
      std::cerr << "moppe: handoff " << t.node << ' ' << t.delivery
                << (t.to == market::Carrier::foot ? " unload " : " load ")
                << seconds_value (t.start) << ' ' << seconds_value (t.finish)
                << '\n';
  }

  void sound_harbors (PlacesPlan& places,
                      const terrain::RouteGraph& graph,
                      const PlaceGround& ground,
                      std::span<const std::string> names) {
    auto market = std::make_shared<MarketDay> ();
    market->names.assign (names.begin (), names.end ());
    std::vector<bool> reached (graph.nodes.size ());
    for (const auto& way : graph.ways) {
      if (way.abandoned > age_t {} || way.points.size () < 2 ||
          way.from >= reached.size () || way.to >= reached.size ())
        continue;
      reached[way.from] = reached[way.to] = true;
    }
    for (std::size_t i = 0; i < graph.places.size (); ++i) {
      const auto& hub = graph.places[i];
      if (hub.kind != terrain::PlaceKind::Harbor ||
          hub.node >= reached.size () || !reached[hub.node])
        continue;
      // Preserve existing docks. The town may already have a waterfront
      // or share a pier with a ferry.
      if (std::ranges::any_of (places.stages, [&] (const Jetty& j) {
            const auto v =
              terrain::torus_offset (hub.at, plan (j.root), graph.period);
            return length (v) < 70.f * u::m;
          }))
        continue;
      auto port = survey_harbor (hub, ground, places);
      if (!port)
        continue;
      port->place = i;
      follow_existing_path (*port, graph, ground, places);
      port->name =
        i < names.size () && !names[i].empty () ? names[i] : "Hamnen";
      const auto clear = [&] (plan_position_t p, meters_t radius) {
        const auto q = terrain::wrap (p, ground.period);
        places.clearings.push_back (
          { terrain::at_elevation (q, ground.ground (q)), radius });
      };
      port->walk.clear_way (places, ground, 1.6f * u::m);
      clear (port->walk.post, 1.22f * u::m);
      const auto& pier = port->jetty;
      for (auto d = -10.f * u::m; d <= pier.length; d += 2.f * u::m)
        clear (plan (spatial::moved (pier.root, pier.out, d)),
               d < meters_t {} ? 4.1f * u::m : 2.f * u::m);
      market->ports.push_back (std::move (*port));
    }
    places.market = std::move (market);
  }
}
