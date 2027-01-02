#include <moppe/game/convivial_places.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_arcade_render.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/market_driver.hh>
#include <moppe/game/market_routes.hh>
#include <moppe/game/weather_roofs.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <vector>

namespace test_market {
  using namespace moppe;
  using namespace moppe::game::market;
  using Kind = terrain::PlaceKind;
  using Tier = terrain::WayTier;
  using Node = std::uint32_t;

  struct Island {
    terrain::RouteGraph graph;
    std::vector<Participant> present;

    Island () {
      graph.period = plan_extent (16000.f * u::m, 16000.f * u::m);
    }

    Node place (Kind kind, int x, int z = 200, int carry = 0) {
      const auto i = Node (graph.nodes.size ());
      const auto at = plan_position (x * u::m, z * u::m);
      graph.nodes.push_back ({ .at = at, .place = i });
      graph.places.push_back ({ .kind = kind, .at = at, .node = i });
      present.push_back ({ i, carry * u::s });
      return i;
    }

    void join (Node a, Node b, Tier tier = Tier::CountryRoad) {
      const auto from = graph.nodes[a].at;
      const auto to =
        terrain::nearest_image (graph.nodes[b].at, from, graph.period);
      graph.ways.push_back ({ .from = a,
                              .to = b,
                              .tier = tier,
                              .length = length (to - from),
                              .points = { from, to } });
    }

    Day run () const {
      return game::market::exchange (graph, present);
    }
  };
}

MOPPE_TEST (market_changes_hands_only_where_it_saves_a_walk) {
  using namespace test_market;
  Island coast;
  auto wharf = coast.place (Kind::Harbor, 15950, 200, 80);
  auto post = coast.place (Kind::Crossroads, 50);
  auto mill = coast.place (Kind::Village, 2600, 200, 15);
  auto fire = coast.place (Kind::Campsite, 2600, 245);
  auto garden = coast.place (Kind::Garden, 2600, 80);
  coast.join (wharf, post, Tier::Trail);
  coast.join (mill, post);
  coast.join (mill, fire, Tier::FaintPath);
  coast.join (mill, garden, Tier::Trail);
  const auto day = coast.run ();
  MOPPE_CHECK (day.deliveries.size () == 5 && !day.unserved);
  MOPPE_CHECK (day.transfers.size () == 6);
  MOPPE_CHECK (day == coast.run ());
  std::ranges::reverse (coast.present);
  MOPPE_CHECK (day == coast.run ());
  const auto find = [&] (Goods g, Node to) -> const Delivery& {
    const auto it =
      std::ranges::find_if (day.deliveries, [=] (const Delivery& d) {
        return d.goods == g && d.destination == to;
      });
    MOPPE_CHECK (it != day.deliveries.end ());
    return *it;
  };
  const auto& crate = find (Goods::herring, fire);
  MOPPE_CHECK (crate.legs.size () == 3);
  MOPPE_CHECK (crate.legs[0].start == 80.f * u::s);
  MOPPE_CHECK (crate.legs[0].by == Carrier::foot);
  MOPPE_CHECK (crate.legs[1].by == Carrier::van);
  MOPPE_CHECK (crate.legs[1].from == post && crate.legs[1].to == mill);
  MOPPE_CHECK (crate.legs[2].by == Carrier::foot);
  MOPPE_CHECK (crate.legs[1].start == crate.legs[0].finish + 150.f * u::s);
  MOPPE_CHECK (crate.legs[2].start == crate.legs[1].finish + 90.f * u::s);
  MOPPE_CHECK (crate.time == crate.legs.back ().finish);
  const auto& basket = find (Goods::greens, mill);
  MOPPE_CHECK (basket.legs.size () == 1);
  MOPPE_CHECK (basket.time == basket.legs.back ().finish + 15.f * u::s);
  for (const auto& t : day.transfers) {
    MOPPE_CHECK (t.node == post || t.node == mill);
    MOPPE_CHECK (t.delivery < day.deliveries.size ());
    MOPPE_CHECK (t.start < t.finish);
  }
  coast.graph.ways[1].tier = Tier::Trail;
  const auto on_foot = coast.run ();
  MOPPE_CHECK (on_foot.transfers.empty () && !on_foot.unserved);
  coast.graph.ways[1].abandoned = 2.f * age[astronomy::Julian_year];
  const auto cut = coast.run ();
  MOPPE_CHECK (cut.deliveries.size () == 2 && cut.unserved == 3);
  MOPPE_CHECK (std::ranges::all_of (cut.deliveries, [=] (const Delivery& d) {
    return d.origin == garden && d.destination != wharf;
  }));
}

MOPPE_TEST (market_a_missing_road_end_or_kitchen_cannot_trade) {
  using namespace test_market;
  Island coast;
  auto shed = coast.place (Kind::Harbor, 1800);
  auto town = coast.place (Kind::Village, 2800);
  coast.join (shed, town);
  MOPPE_CHECK (coast.run ().deliveries.size () == 1);
  coast.graph.ways[0].points.back () = plan_position (2797, 200);
  MOPPE_CHECK (coast.run ().deliveries.empty ());
  coast.graph.ways[0].points.back () = coast.graph.nodes[town].at;
  coast.graph.places[town].abandoned = 1.f * age[astronomy::Julian_year];
  MOPPE_CHECK (coast.run ().deliveries.empty ());
  coast.present.pop_back ();
  MOPPE_CHECK (coast.run ().unserved == 1);
}

MOPPE_TEST (market_a_second_plot_feeds_the_neighbours) {
  using namespace test_market;
  Island coast;
  auto a = coast.place (Kind::Garden, 1800);
  auto b = coast.place (Kind::Garden, 2300);
  for (int i = 0; i < 12; ++i) {
    auto fire = coast.place (Kind::Campsite, 1900, 200 + i * 18);
    coast.join (a, fire, Tier::Trail);
    coast.join (b, fire, Tier::Trail);
  }
  const auto count = [&] (const Day& day, Node n) {
    return std::ranges::count (day.deliveries, n, &Delivery::origin);
  };
  const auto both = coast.run ();
  MOPPE_CHECK (count (both, a) == 6 && count (both, b) == 6);
  MOPPE_CHECK (both.unserved == 12 && both.transfers.empty ());
  coast.present.erase (coast.present.begin () + 1);
  const auto one = coast.run ();
  MOPPE_CHECK (count (one, a) == 10 && one.unserved == 14);
  coast.present[0].approach = 4290.f * u::s;
  MOPPE_CHECK (coast.run ().deliveries.empty ());
}

MOPPE_TEST (market_reads_built_gardens_and_kept_houses) {
  using namespace test_market;
  using namespace moppe::game;
  Island coast;
  auto source = coast.place (Kind::Garden, 8);
  auto to = coast.place (Kind::Village, 15900);
  coast.join (source, to);
  MarketDay day;
  PlacesPlan places;
  ConvivialPlacesPlan wayside;
  Farm homestead;
  homestead.buildings.push_back (
    { .kind = Building::Kind::house,
      .at = at_height (plan_position (15903, 200), 1.f * u::m) });
  places.farms.push_back (homestead);
  day.dispatch (places, wayside, coast.graph);
  MOPPE_CHECK (day.traffic.deliveries.empty ());
  MOPPE_CHECK (day.traffic.unserved == 2);
  wayside.props.push_back (
    { .kind = ConvivialPropKind::Garden,
      .at = at_height (plan_position (8, 200), 1.f * u::m) });
  day.dispatch (places, wayside, coast.graph);
  MOPPE_CHECK (day.traffic.deliveries.size () == 1);
  MOPPE_CHECK (day.traffic.deliveries.front ().origin == source);
  MOPPE_CHECK (day.traffic.unserved == 1);
  places.farms.front ().ruined = true;
  day.dispatch (places, wayside, coast.graph);
  MOPPE_CHECK (day.traffic.deliveries.empty () && !day.traffic.unserved);
}

MOPPE_TEST (market_two_suppliers_can_share_one_van_and_wait_for_each_other) {
  using namespace test_market;
  Island coast;
  auto wharf = coast.place (Kind::Harbor, 1000, 800, 132);
  auto garden = coast.place (Kind::Garden, 1000, 740);
  auto town = coast.place (Kind::Village, 5000, 800);
  auto fire = coast.place (Kind::Campsite, 5000, 900);
  coast.join (wharf, town);
  coast.join (wharf, garden, Tier::Trail);
  coast.join (town, fire, Tier::Trail);
  auto day = coast.run ();
  MOPPE_CHECK (day.runs.size () == 1);
  const auto& van = day.runs.front ();
  MOPPE_CHECK (van.from == wharf && van.to == town);
  MOPPE_CHECK (van.cargo.size () == 4);
  MOPPE_CHECK (van.depart == 282.f * u::s);
  for (const auto& f : van.cargo) {
    const auto& d = day.deliveries[f.delivery];
    const auto& l = d.legs[f.first];
    MOPPE_CHECK (l.start == van.depart);
    MOPPE_CHECK (abs (l.finish - van.arrive) < .001f * u::s);
    MOPPE_CHECK (d.goods == Goods::greens ? f.wait > 80.f * u::s
                                          : f.wait == seconds_t {});
    for (const auto& t : day.transfers)
      if (t.delivery == f.delivery) {
        if (t.to == Carrier::van)
          MOPPE_CHECK (t.finish == van.depart);
        else
          MOPPE_CHECK (abs (t.start - van.arrive) < .001f * u::s);
      }
    if (d.destination == fire)
      MOPPE_CHECK (abs (d.legs.back ().start - van.arrive - 90.f * u::s) <
                   .001f * u::s);
  }
  coast.present[0].approach = 250.f * u::s;
  MOPPE_CHECK (coast.run ().runs.size () == 2);
}

MOPPE_TEST (market_demand_calls_for_a_shelter_if_the_ground_can_take_it) {
  using namespace test_market;
  using namespace moppe::game;
  Island coast;
  auto wharf = coast.place (Kind::Harbor, 1000, 4, 132);
  auto garden = coast.place (Kind::Garden, 1000, 15944);
  auto town = coast.place (Kind::Village, 5000, 4);
  coast.join (wharf, town);
  coast.join (wharf, garden, Tier::Trail);
  MarketDay day;
  day.traffic = coast.run ();
  day.names = { "Hamn", "Gård", "By" };
  auto needs = stops (day);
  MOPPE_CHECK (needs.size () == 2);
  const auto here = std::ranges::find (needs, wharf, &Stop::node);
  MOPPE_CHECK (here != needs.end () && here->mixed ());
  const auto level = [] (plan_position_t) {
    return carpentry::Sounding { 53.f * u::m, 53.f * u::m };
  };
  PlaceGround land { .ground =
                       [] (plan_position_t) {
                         return terrain::surface_elevation_point (53.f * u::m);
                       },
                     .water =
                       [] (plan_position_t) {
                         return terrain::surface_elevation_point (50.f * u::m);
                       },
                     .period = coast.graph.period };
  PlacesPlan places;
  auto offer = [&] {
    return raise_hall (*here, day, coast.graph, places, land, level);
  };
  auto h = offer ();
  MOPPE_CHECK (h.has_value ());
  MOPPE_CHECK (h->name == "Hamn" && h->other_end == "By");
  MOPPE_CHECK (h->by_road == 4000.f * u::m);
  MOPPE_CHECK (h->bay.guest && h->bay.bents.size () == 3);
  const auto stool = h->frame.world (*h->bay.guest);
  MOPPE_CHECK (h->covered (stool, land.period));
  const auto home =
    terrain::at_elevation (coast.graph.nodes[wharf].at,
                           terrain::surface_elevation_point (53.f * u::m));
  MOPPE_CHECK (!h->covered (home, land.period));
  MOPPE_CHECK (z_of (terrain::torus_offset (
                 plan (home), plan (stool), land.period)) < -8.f * u::m);
  // The pendant must not also light the bay as the nearest harbor lamp.
  {
    auto market = std::make_shared<MarketDay> (day);
    market->halls.push_back (*h);
    PlacesPlan site;
    site.period = land.period;
    site.market = market;
    test::RecordingRenderer renderer;
    PlacesLandscape landscape;
    landscape.rebuild (renderer, site, land);
    MOPPE_CHECK (landscape.harbor_lanterns ().empty ());
    MOPPE_CHECK (landscape.pendants ().size () == 1);
    MOPPE_CHECK (landscape.pendants ().front () ==
                 h->frame.world (h->bay.pendant ()));
    site.market.reset ();
    landscape.rebuild (renderer, site, land);
    MOPPE_CHECK (landscape.pendants ().empty ());
  }
  // A well has first claim. Go round it, and do not insist on a
  // building if every plausible lot is spoken for or underwater.
  places.clearings.push_back ({ stool, 5.f * u::m });
  const auto moved = offer ();
  MOPPE_CHECK (moved && !moved->covered (stool, land.period));
  places.clearings.push_back ({ home, 50.f * u::m });
  MOPPE_CHECK (!offer ());
  places.clearings.clear ();
  land.water = land.ground;
  MOPPE_CHECK (!offer ());
  coast.present.erase (coast.present.begin () + 1);
  day.traffic = coast.run ();
  MOPPE_CHECK (stops (day).empty ());
}

MOPPE_TEST (market_walk_finds_the_gate_before_turning_for_the_scale) {
  using namespace test_market;
  using namespace moppe::game;
  Island coast;
  auto wharf = coast.place (Kind::Harbor, 2010, 70, 105);
  auto garden = coast.place (Kind::Garden, 2000, 5);
  auto town = coast.place (Kind::Village, 6000, 70);
  coast.join (wharf, town);
  coast.join (garden, wharf, Tier::FaintPath);
  MarketDay day;
  day.traffic = coast.run ();
  day.doors.resize (3);
  const auto at = at_height (coast.graph.nodes[garden].at, 54.f * u::m);
  day.doors[garden] = at;
  ConvivialPlacesPlan built;
  // Look away from the destination. A direct line would go straight
  // through the fence and through the well on the other side.
  built.props.push_back ({ .kind = ConvivialPropKind::Garden,
                           .at = at,
                           .forward = unit_direction (Vec3 (0, 0, -1)) });
  const auto water = at_height (plan_position (2004, 30), 54.f * u::m);
  built.props.push_back ({ .kind = ConvivialPropKind::Fountain, .at = water });
  const auto level = [] (plan_position_t) {
    return carpentry::Sounding { 54.f * u::m, 54.f * u::m };
  };
  PlaceGround land { .ground =
                       [] (plan_position_t) {
                         return terrain::surface_elevation_point (54.f * u::m);
                       },
                     .water =
                       [] (plan_position_t) {
                         return terrain::surface_elevation_point (50.f * u::m);
                       },
                     .period = coast.graph.period };
  PlacesPlan places;
  for (const auto& stop : stops (day))
    if (stop.node == wharf) {
      auto hall = raise_hall (stop, day, coast.graph, places, land, level);
      MOPPE_CHECK (hall.has_value ());
      day.halls.push_back (std::move (*hall));
    }
  const auto jobs = errands (day, coast.graph, built, places, land);
  MOPPE_CHECK (jobs.size () == 1);
  const auto& job = jobs[0];
  const auto& line = job.walk.points;
  MOPPE_CHECK (line.size () >= 5 && job.goods == Goods::greens);
  MOPPE_CHECK (job.stations.size () == line.size () &&
               job.stations.back () == job.walk.distance);
  MOPPE_CHECK (job.leave < job.arrive && job.arrive < job.depart);
  MOPPE_CHECK (x_of (line[1]) == x_of (at) &&
               z_of (line[1]) < z_of (at) - 4.f * u::m);
  MOPPE_CHECK (length (terrain::torus_offset (
                 line.back (), plan (job.shelf), land.period)) < .61f * u::m);
  for (std::size_t k = 1; k < line.size (); ++k) {
    const auto d = line[k] - line[k - 1];
    const int n =
      std::max (1, int (std::ceil (meters_value (length (d)) / .09f)));
    for (int i = 0; i <= n; ++i) {
      const auto q = line[k - 1] + d * i / n;
      if (k > 1)
        MOPPE_CHECK (std::max (abs (x_of (q) - x_of (at)),
                               abs (z_of (q) - z_of (at))) > 4.0f * u::m);
      MOPPE_CHECK (length (q - plan (water)) > 1.97f * u::m);
    }
  }
  land.water = [] (plan_position_t p) {
    const auto z = z_of (p);
    return terrain::surface_elevation_point (
      (z > 20.f * u::m && z < 24.f * u::m ? 55.f : 50.f) * u::m);
  };
  MOPPE_CHECK (errands (day, coast.graph, built, places, land).empty ());
}

MOPPE_TEST (market_people_can_miss_each_other_but_never_their_own_box) {
  using namespace test_market;
  using namespace moppe::game;
  constexpr auto m = u::m;
  constexpr auto s = u::s;
  MarketDay day;
  auto& h = day.halls.emplace_back ();
  h.frame = { at_height (plan_position (4, 120), 1.f * m),
              unit_direction (Vec3 (0, 0, 1)) };
  const auto contact = [] (plan_position_t) { return 1.f * u::m; };
  const auto face = h.frame.across ();
  const auto period = plan_extent (1600.f * m, 1600.f * m);
  // Come from the next copy of the map with two separate loads.
  for (int i = 0; i < 2; ++i) {
    auto& e = day.errands.emplace_back ();
    e.goods = i ? Goods::herring : Goods::greens;
    e.slot = i;
    e.shelf =
      h.frame.world (displacement (1.68f * m, .85f * m, (-4.f - i) * m));
    e.facing = face;
    const auto here = plan_position (1605.125f, 116.f - i);
    e.walk.points = { here - plan_displacement (30.f * m, {}), here };
    e.walk.distance = 30.f * m;
    e.stations = { {}, e.walk.distance };
    e.leave = (4.f + i * 34.f) * s;
    e.arrive = e.leave + 26.f * s;
    e.depart = 215.f * s;
  }
  auto at = [&] (int i, seconds_t t) {
    return visit (day, day.errands[i], t, period, contact);
  };
  mov::TrunkField field;
  field.set_trunks ({}, period);
  Obstacles cargo;
  const auto blocked = [&] (double time, const SiteFrame& box) {
    cargo.sync (field, 73, day, period, contact, play_time (time));
    field.focus (box.at);
    const auto start =
      box.world (displacement ({}, crate_height / 2, -.5f * m));
    return field.cast_mover (
             start, {}, {}, .03f * m, along (box.forward, .7f * m)) <
           1.f * proportion[one];
  };
  const auto source = *at (0, {}).box;
  const SiteFrame counter { day.errands[0].shelf, face };
  MOPPE_CHECK (blocked (0, source));
  const auto revision = field.box_revision ();
  MOPPE_CHECK (!blocked (1, counter) && field.box_revision () == revision);
  MOPPE_CHECK (!blocked (13, source) && !blocked (13, counter));
  MOPPE_CHECK (blocked (32, counter));
  MOPPE_CHECK (!blocked (215, counter));
  MOPPE_CHECK (blocked (4500, source) && !blocked (4500, counter));
  auto hands = at (0, 13.f * s);
  MOPPE_CHECK (hands.support == Support::hands && hands.walker.lift);
  MOPPE_CHECK (hands.box && hands.walker.stride_speed > 1.f * m / s);
  MOPPE_CHECK (!at (0, {}).walker.lift);
  MOPPE_CHECK (at (1, 32.f * s).support == Support::source);
  MOPPE_CHECK (at (0, 32.f * s).support == Support::table);
  const auto after = at (0, 60.f * s);
  MOPPE_CHECK (after.box && !after.walker.lift);
  MOPPE_CHECK (length (terrain::torus_offset (plan (day.errands[0].shelf),
                                              plan (after.box->at),
                                              period)) < .002f * m);
  MOPPE_CHECK (at (0, 69.f * s).greeting && at (1, 69.f * s).greeting);
  MOPPE_CHECK (at (0, 215.f * s).support == Support::freight);
  MOPPE_CHECK (!at (0, 215.f * s).box);
  MOPPE_CHECK (phase (play_time (4500. * 100000. + 12.75)) == 12.75f * s);
  // Returning through the half-turn must not switch the short arc,
  // and a step away from the table must advance the feet as well.
  for (int i : { 0, 1 }) {
    auto prev = at (i, {});
    for (int k = 1; k < 1200; ++k) {
      auto v = at (i, k * .1f * s);
      const auto step =
        length (plan (prev.walker.position) - plan (v.walker.position));
      MOPPE_CHECK (step < .155f * m);
      if (step > .03f * m)
        MOPPE_CHECK (v.walker.stride_phase != prev.walker.stride_phase);
      MOPPE_CHECK (dot (direction_value (prev.walker.heading),
                        direction_value (v.walker.heading)) > .86f);
      prev = v;
    }
  }
  day.errands.pop_back ();
  MOPPE_CHECK (!at (0, 69.f * s).greeting);
  MOPPE_CHECK (length (plan (at (0, 69.f * s).walker.position) -
                       day.errands[0].walk.points[0]) < .01f * m);
}

MOPPE_TEST (market_one_driver_can_follow_both_boxes_over_the_seam) {
  using namespace test_market;
  using namespace moppe::game;
  constexpr auto m = u::m;
  constexpr auto s = u::s;
  Island coast;
  auto wharf = coast.place (Kind::Harbor, 15300, 4, 132);
  auto garden = coast.place (Kind::Garden, 15300, 15944);
  auto town = coast.place (Kind::Village, 2600, 4);
  coast.join (wharf, town);
  coast.join (wharf, garden, Tier::Trail);
  MarketDay day;
  day.traffic = coast.run ();
  day.names = { "Hamn", "Gård", "By" };
  day.doors.resize (3);
  day.doors[town] = at_height (plan_position (2600, 29), 53.f * m);
  const auto contact = [] (plan_position_t) { return 53.f * u::m; };
  const auto level = [&] (plan_position_t p) {
    return carpentry::Sounding { contact (p), contact (p) };
  };
  PlaceGround land { .ground =
                       [] (plan_position_t) {
                         return terrain::surface_elevation_point (53.f * u::m);
                       },
                     .water =
                       [] (plan_position_t) {
                         return terrain::surface_elevation_point (50.f * u::m);
                       },
                     .period = coast.graph.period };
  ConvivialPlacesPlan built;
  PlacesPlan places;
  for (const auto& stop : stops (day)) {
    auto h = raise_hall (stop, day, coast.graph, places, land, level);
    MOPPE_CHECK (h.has_value ());
    day.halls.push_back (std::move (*h));
  }
  MOPPE_CHECK (day.halls.size () == 2 && day.halls[0].stop.node == wharf);
  const auto& run = day.traffic.runs.at (day.halls[0].stop.run);
  MOPPE_CHECK (run.cargo.size () == 2);
  for (auto& k : run.cargo) {
    const auto& d = day.traffic.deliveries[k.delivery];
    auto& e = day.errands.emplace_back ();
    e.goods = d.goods;
    e.delivery = k.delivery;
    e.slot = d.goods == Goods::greens ? 0 : 1;
    e.arrive = run.depart - 150.f * s;
    e.depart = run.depart;
    e.shelf = shelf (day.halls[0], e.slot);
  }
  const auto arrange = [&] {
    return freight (
      day, coast.graph, built, places, land, [&] (plan_position_t) {
        return level;
      });
  };
  // No safe lay-by at high water, and no pickup for late arrivals.
  auto saved = land.water;
  land.water = land.ground;
  MOPPE_CHECK (arrange ().empty ());
  land.water = saved;
  day.errands[0].arrive += 145.f * s;
  MOPPE_CHECK (arrange ().empty ());
  day.errands[0].arrive -= 145.f * s;
  day.hauls = arrange ();
  MOPPE_CHECK (day.hauls.size () == 1);
  const auto& job = day.hauls[0];
  const auto at = [&] (seconds_t t) {
    return service (day, job, t, land.period, contact);
  };
  for (const auto& h : day.halls) {
    MOPPE_CHECK (!stock_shelf (day, h, 0) && !stock_shelf (day, h, 1));
  }
  MOPPE_CHECK (job.load.out > day.errands[0].arrive + 20.f * s);
  MOPPE_CHECK (job.load.back < run.depart && job.unload.out > run.arrive);
  const auto middle = at ((run.depart + run.arrive) / 2);
  MOPPE_CHECK (!middle.walking);
  MOPPE_CHECK (middle.box[0].by == Custody::truck &&
               middle.box[1].by == Custody::truck);
  MOPPE_CHECK (length (plan (middle.box[0].frame.at) -
                       plan (middle.box[1].frame.at)) > .57f * m);
  mov::TrunkField field;
  field.set_trunks ({}, land.period);
  Obstacles cargo;
  const auto received = [&] (seconds_t time) {
    cargo.sync (
      field, 73, day, land.period, contact, play_time (seconds_value (time)));
    const auto& hall = day.halls[job.unload.hall];
    const auto nearby = field.gather_boxes (hall.frame.at, 15.f * m);
    return std::ranges::count_if (nearby, [&] (const mov::SolidBox& box) {
      return extent_value (box.half_extents)[1] * m == crate_height / 2;
    });
  };
  MOPPE_CHECK (received ((run.depart + run.arrive) / 2) == 0);
  MOPPE_CHECK (received (job.unload.release (0)) == 1);
  MOPPE_CHECK (received (job.unload.release (1)) == 2);
  MOPPE_CHECK (received (job.unload.out) == 0);
  for (const auto* stop : { &job.load, &job.unload }) {
    MOPPE_CHECK (stop->legs.size () == 5);
    for (const auto& leg : stop->legs) {
      MOPPE_CHECK (leg.stations.back () == leg.walk.distance);
      MOPPE_CHECK (leg.finish > leg.start);
    }
    const auto middle = at ((stop->legs[1].start + stop->legs[1].finish) / 2);
    MOPPE_CHECK (middle.walking && middle.walking->lift);
    MOPPE_CHECK (middle.box[day.errands[0].slot].by == Custody::driver);
    auto previous = at (stop->out);
    for (auto time = stop->out + .05f * s; time < stop->back;
         time += .05f * s) {
      const auto now = at (time);
      MOPPE_CHECK (now.walking && previous.walking);
      MOPPE_CHECK (
        length (terrain::torus_offset (plan (previous.walking->position),
                                       plan (now.walking->position),
                                       land.period)) < .1f * m);
      int hands = 0;
      for (const auto& e : day.errands) {
        const auto& box = now.box[e.slot];
        const auto& prev = previous.box[e.slot];
        hands += box.by == Custody::driver;
        MOPPE_CHECK (handed_over (day, e, time) ==
                     (box.by != Custody::supplier));
        const auto p = prev.by == Custody::supplier ? e.shelf : prev.frame.at;
        if (box.by != Custody::supplier) {
          const auto q = terrain::nearest_image (box.frame.at, p, land.period);
          MOPPE_CHECK (length (plan (p) - plan (q)) < .19f * m);
          MOPPE_CHECK (abs (y_of (p) - y_of (q)) < .27f * m);
        }
      }
      MOPPE_CHECK (hands <= 1);
      previous = now;
    }
  }
  const auto after = at (run.arrive + 90.f * s);
  for (const auto& e : day.errands) {
    const auto& b = after.box[e.slot];
    MOPPE_CHECK (b.by == Custody::receiver);
    MOPPE_CHECK (b.frame.at == shelf (day.halls[1], e.slot));
  }
}

namespace test_market {
  using namespace moppe::game;

  struct Shelter {
    Island coast;
    MarketDay day;
    ConvivialPlacesPlan built;
    PlacesPlan places;
    PlaceGround land;
    Node town {}, fire {};
    Shelter () {
      const auto wharf = coast.place (Kind::Harbor, 15300, 4, 132);
      const auto patch = coast.place (Kind::Garden, 15300, 15944);
      town = coast.place (Kind::Village, 2600, 4);
      fire = coast.place (Kind::Campsite, 2600, 15400);
      coast.join (wharf, town);
      coast.join (wharf, patch, Tier::Trail);
      // The trail crosses the other seam and is stored in reverse.
      coast.join (fire, town, Tier::Trail);
      day.traffic = coast.run ();
      day.names = { "Hamn", "Gård", "By", "Tallskogen" };
      day.doors.resize (4);
      day.doors[town] = at_height (plan_position (2600, 29), 53.f * u::m);
      day.doors[fire] = at_height (coast.graph.nodes[fire].at, 53.f * u::m);
      built.props.push_back (
        { .kind = ConvivialPropKind::Campsite, .at = *day.doors[fire] });
      land.ground = [] (plan_position_t) {
        return terrain::surface_elevation_point (53.f * u::m);
      };
      land.water = [] (plan_position_t) {
        return terrain::surface_elevation_point (50.f * u::m);
      };
      land.period = coast.graph.period;
      for (const auto& stop : stops (day)) {
        auto hall = raise_hall (
          stop, day, coast.graph, places, land, [] (plan_position_t) {
            return carpentry::Sounding { 53.f * u::m, 53.f * u::m };
          });
        MOPPE_CHECK (hall.has_value ());
        day.halls.push_back (std::move (*hall));
      }
    }
    auto serve () const {
      return provisions (day, coast.graph, built, places, land);
    }
  };
}

MOPPE_TEST (market_two_supplies_once_across_the_last_pass) {
  using namespace test_market;
  constexpr auto m = u::m;
  Shelter home;
  const auto rounds = home.serve ();
  MOPPE_CHECK (rounds.size () == 1 && rounds[0].second);
  const auto& trip = rounds[0];
  const auto& day = home.day;
  const auto& first = day.traffic.deliveries[trip.delivery];
  const auto& second = day.traffic.deliveries[*trip.second];
  MOPPE_CHECK (first.destination == home.fire &&
               second.destination == home.fire &&
               first.origin != second.origin);
  MOPPE_CHECK (trip.at_table > first.legs.back ().start &&
               trip.at_table > second.legs.back ().start);
  MOPPE_CHECK (trip.leave_fire > seconds_t {} && trip.home > trip.leave_table &&
               trip.home < round_time);
  MOPPE_CHECK (trip.walk.distance > 565.f * m &&
               trip.walk.distance < 665.f * m);
  MOPPE_CHECK (trip.stations.size () == trip.walk.points.size () &&
               trip.stations.back () == trip.walk.distance);
  const auto end = terrain::torus_offset (
    plan (trip.fire.at), trip.walk.points.back (), home.coast.graph.period);
  MOPPE_CHECK (length (end) > 1.65f * m && length (end) < 1.95f * m);
  // An old route on the map is not evidence that feet still get through.
  const auto lake = home.land.water;
  home.land.water = [=] (plan_position_t at) {
    return abs (z_of (at) - 15750.f * m) < 7.f * m
             ? terrain::surface_elevation_point (54.f * m)
             : lake (at);
  };
  MOPPE_CHECK (home.serve ().empty ());
  home.land.water = lake;
  home.coast.graph.ways.back ().abandoned = 1.f * age[astronomy::Julian_year];
  MOPPE_CHECK (home.serve ().empty ());
  home.coast.graph.ways.back ().abandoned = {};
  home.built.props.clear ();
  MOPPE_CHECK (home.serve ().empty ());
}

MOPPE_TEST (market_keeper_travels_both_ways_even_when_nobody_watches) {
  using namespace test_market;
  constexpr auto m = u::m;
  constexpr auto s = u::s;
  Shelter home;
  const auto rounds = home.serve ();
  const auto& p = rounds.at (0);
  const auto period = home.land.period;
  const auto ground = [] (plan_position_t) { return 53.f * u::m; };
  const auto at = [&] (seconds_t t, const Hospitality& help = {}) {
    return keeper (p, help, play_time (seconds_value (t)), period, ground);
  };
  const auto away = [&] (position_t a, plan_position_t b) {
    return length (terrain::torus_offset (plan (a), b, period));
  };
  const auto homebody = at ({});
  MOPPE_CHECK (homebody.sitting == 1.f * proportion[one]);
  MOPPE_CHECK (!homebody.parcel && !homebody.laid && !homebody.guest);
  mov::TrunkField field;
  field.set_trunks ({}, period);
  home.day.suppers = rounds;
  Obstacles stands;
  stands.sync (field, 73, home.day, period, ground, game::play_time (0));
  field.focus (homebody.stool.at);
  for (const auto& top : { homebody.stool, homebody.tray }) {
    const auto start = top.world (displacement ({}, .2f * m, {}));
    const auto down = displacement ({}, -.6f * m, {});
    MOPPE_CHECK (field.cast_mover (start, {}, {}, .03f * m, down) <
                 .4f * proportion[one]);
    const auto outside = top.world (displacement (.5f * m, .2f * m, {}));
    MOPPE_CHECK (field.cast_mover (outside, {}, {}, .03f * m, down) ==
                 1.f * proportion[one]);
  }
  MOPPE_CHECK (at (p.at_table).at_counter);
  MOPPE_CHECK (at (p.at_table).parcel->at == p.table.at);
  MOPPE_CHECK (away (at (p.at_table).walker.position, p.walk.points.front ()) <
               .01f * m);
  auto steps = at (p.leave_table);
  MOPPE_CHECK (steps.walker.lift && steps.parcel && !steps.at_counter);
  for (auto t = p.leave_table + .21f * s; t <= p.home; t += .21f * s) {
    auto next = at (t);
    MOPPE_CHECK (next.parcel && next.walker.lift);
    MOPPE_CHECK (away (next.walker.position, plan (steps.walker.position)) <
                 .31f * m);
    MOPPE_CHECK (away (next.parcel->at, plan (next.walker.position)) <
                 .41f * m);
    steps = next;
  }
  const auto supper = at (p.home + 9.f * s);
  MOPPE_CHECK (supper.laid && !supper.parcel && !supper.guest);
  MOPPE_CHECK (supper.sitting == 1.f * proportion[one]);
  MOPPE_CHECK (away (supper.walker.position, p.walk.points.back ()) < .01f * m);

  // The new return path must start where the keeper actually was.
  Hospitality help;
  const auto met =
    std::max (p.ready + 2.f * s, (p.leave_fire + p.at_table) / 2);
  MOPPE_CHECK (met + 4.f * s < p.at_table);
  const auto straight = at (met).walker;
  WalkerPose visitor;
  visitor.position =
    spatial::moved (straight.position, straight.heading, 1.57f * m);
  visitor.heading = -straight.heading;
  const auto when = play_time (seconds_value (met));
  help.carrying = { p.delivery, play_time (seconds_value (p.ready)) };
  const auto before = keeper (p, help, when, period, ground, visitor.position);
  MOPPE_CHECK (!before.parcel && before.can_meet);
  MOPPE_CHECK (away (before.walker.position, plan (straight.position)) >
               .64f * m);
  const auto parcel = hold_portion (visitor, p, when, *help.carrying, period);
  help.give (when, parcel);
  const auto after = at (met + .04f * s, help);
  MOPPE_CHECK (after.saved > 0.f * m && !after.can_meet && after.home < p.home);
  MOPPE_CHECK (away (after.walker.position, plan (before.walker.position)) <
               .09f * m);
  const auto together = at (after.home + 10.f * s, help);
  MOPPE_CHECK (together.guest && together.helped && together.laid);
  MOPPE_CHECK (away (together.walker.position, p.walk.points.back ()) <
               .01f * m);
  home.day.suppers = rounds;
  const auto fire = [&] (seconds_t t, position_t near) {
    return cooking_fire (
      &home.day, help, play_time (seconds_value (t)), period, near, ground);
  };
  MOPPE_CHECK (!fire (met, p.fire.at));
  MOPPE_CHECK (fire (after.home + 45.f * s, p.fire.at).has_value ());
  MOPPE_CHECK (!fire (after.home + 45.f * s, p.table.at));
  MOPPE_CHECK (!fire (after.home + 321.f * s, p.fire.at));
  const auto next = at (round_time + p.at_table, help);
  MOPPE_CHECK (next.guest && !next.helped && next.at_counter);
  MOPPE_CHECK (next.home == p.home && next.saved == meters_t {});
}

MOPPE_TEST (market_arcade_grows_on_shared_steps_only) {
  using namespace test_market;
  using namespace moppe::game;
  constexpr auto m = u::m;
  PlaceGround land;
  land.period = plan_extent (1000.f * m, 1000.f * m);
  land.water = [] (plan_position_t) {
    return terrain::surface_elevation_point (50.f * u::m);
  };
  MarketDay day;
  auto& hall = day.halls.emplace_back ();
  hall.frame.at = at_height (plan_position (500, 989), 51.f * m);
  auto seam = [&] (meters_t x, meters_t z) {
    return terrain::wrap (plan_position (x, z), land.period);
  };
  day.errands.push_back ({ .goods = Goods::greens,
                           .walk = { .points = { seam (498 * m, 1037 * m),
                                                 seam (500 * m, 1004 * m),
                                                 seam (500 * m, 986 * m) } } });
  const auto levels = [&] (plan_position_t p) {
    const auto h = 51.f * m + (x_of (p) - 500.f * m) * .065f;
    return carpentry::Sounding { h, h };
  };
  PlacesPlan places;
  ConvivialPlacesPlan built;
  const auto offer = [&] {
    return arcade_for (0, day, built, places, land, levels);
  };
  MOPPE_CHECK (!offer ());
  day.errands.push_back ({ .goods = Goods::herring,
                           .walk = { .points = { seam (474 * m, 993 * m),
                                                 seam (533 * m, 993 * m) } } });
  MOPPE_CHECK (!offer ());
  // One visitor starts at the other side of a map seam.
  day.errands[1].walk.points = { seam (500.5f * m, 985 * m),
                                 seam (500.5f * m, 1004 * m),
                                 seam (499.f * m, 1040 * m) };
  hall.stop.transfers.resize (7);
  const auto a = offer ();
  MOPPE_CHECK (a && a->length > 24.f * m && a->bents.size () == 12);
  MOPPE_CHECK (a->first == Arcade::Way::garden &&
               a->second == Arcade::Way::fish);
  hall.arcade = a;
  bool across = false;
  for (std::size_t k = 1; k < a->bents.size (); ++k) {
    const auto& b = a->bents[k];
    const auto point = [&] (meters_t x, meters_t y) {
      return at_height (
        terrain::wrap (b.frame.ground ().world (x, -1.14f * m), land.period),
        y);
    };
    const auto head = point ({}, 52.75f * m);
    const auto mark =
      a->waypost (point (b.half_span * .7f, 51.f * m), land.period);
    MOPPE_CHECK (mark.has_value ());
    MOPPE_CHECK (length (terrain::torus_offset (plan (mark->at),
                                                plan (b.foot (1)),
                                                land.period)) < 2.7f * m);
    MOPPE_CHECK (
      !a->waypost (point (b.half_span + 1.7f * m, 51.f * m), land.period));
    MOPPE_CHECK (!a->waypost (point ({}, 46.f * m), land.period));
    across |= z_of (head) < 100.f * m;
    MOPPE_CHECK (hall.covered (head, land.period));
    MOPPE_CHECK (
      !a->covered (point (b.half_span + 1.f * m, 51.f * m), land.period));
    MOPPE_CHECK (!a->covered (point ({}, 56.f * m), land.period));
    for (int i = 0; i < 2; ++i)
      MOPPE_CHECK (abs (y_of (b.foot (i)) -
                        levels (plan (b.foot (i))).surface) < .002f * m);
  }
  MOPPE_CHECK (across);
  places.period = land.period;
  places.market = std::make_shared<MarketDay> (day);
  for (const auto& b : a->bents) {
    // At a joint across the seam the overhang still covers the
    // observer. The other side of the street sees open sky.
    const auto eye =
      at_height (terrain::wrap (plan (b.frame.at), land.period), 52.56f * m);
    const auto roofs = weather_roofs (places, eye);
    const auto& r = roofs.front ();
    MOPPE_CHECK (r.half_width > 1.8f * m && r.half_length > 1.2f * m);
    MOPPE_CHECK (y_of (r.ridge) > 1.3f * m && r.fall > .85f * m);
    MOPPE_CHECK (abs (dot (r.ridge, r.across)) < r.half_width);
    // The survey can reorder the spans or cross a map seam. Neither
    // should move a joint in the paving by even a millimetre.
    const auto& start = a->bents.front ().frame;
    MOPPE_CHECK (r.paving.has_value ());
    for (const auto& span : roofs) {
      if (span.half_width == meters_t {}) {
        MOPPE_CHECK (!span.paving);
        continue;
      }
      MOPPE_CHECK (span.paving.has_value ());
      const auto origin = plan (eye) + span.paving->origin;
      MOPPE_CHECK (length (terrain::torus_offset (
                     plan (start.at), origin, land.period)) < .001f * m);
      MOPPE_CHECK (
        dot (span.paving->across, start.across ()).numerical_value_in (one) >
        .99999f);
    }
    MOPPE_CHECK (roofs.back ().half_width == meters_t {});
  }
  MOPPE_CHECK (weather_roofs (places, position (Vec3 (201, 52, 200)))
                 .front ()
                 .half_width == meters_t {});
  // The cut seat follows each surveyed foot, including on the
  // crossfall. The straight post starts where the top of the stone ends.
  render::DrawList street;
  std::vector<render::GroundContact> contacts;
  std::vector<mov::SolidBox> shapes;
  std::vector<position_t> bulbs;
  draw_arcade (street, *a, {}, contacts, shapes, bulbs);
  MOPPE_CHECK (contacts.size () == 2 * a->bents.size ());
  MOPPE_CHECK (shapes.size () == 2 * contacts.size ());
  MOPPE_CHECK (!street.vertices ().empty ());
  for (const auto& v : street.vertices ()) {
    MOPPE_CHECK (std::isfinite (v.px + v.py + v.pz + v.u + v.v));
    MOPPE_CHECK (std::abs (v.nx * v.nx + v.ny * v.ny + v.nz * v.nz - 1.f) <
                 .001f);
  }
  for (std::size_t k = 0; k < contacts.size (); ++k) {
    const auto foot = a->bents[k / 2].foot (int (k % 2));
    const auto& base = shapes[2 * k];
    const auto& post = shapes[2 * k + 1];
    const auto height =
      y_of (base.center) + extent_value (base.half_extents)[1] * m;
    MOPPE_CHECK (contacts[k].kind == render::GroundContact::Kind::stone);
    MOPPE_CHECK (length (plan (contacts[k].at - foot)) < .001f * m &&
                 abs (y_of (contacts[k].at - foot)) < .001f * m);
    MOPPE_CHECK (abs (y_of (post.center) -
                      extent_value (post.half_extents)[1] * m - height) <
                 .001f * m);
    const auto origin = a->bents.front ().frame.at;
    const auto limit = contacts[k].radius;
    const auto seat = [&] (const auto& v) {
      const auto p = origin + quantity_cast<isq::position_vector> (
                                displacement (Vec3 (v.px, v.py, v.pz)));
      return v.ny > .999f && abs (y_of (p) - height) < .001f * m &&
             length (plan (p - foot)) < limit;
    };
    MOPPE_CHECK (std::ranges::count_if (street.vertices (), seat) >= 3);
  }
  // A fork can keep the earlier bays. It cannot carry an arcade
  // on down a single, private branch.
  day.errands[1].walk.points.back () = seam (532.f * m, 1012 * m);
  const auto fork = offer ();
  MOPPE_CHECK (fork && fork->length < 22.f * m);
  land.water = [] (plan_position_t) {
    return terrain::surface_elevation_point (52.f * u::m);
  };
  MOPPE_CHECK (!offer ());
}
