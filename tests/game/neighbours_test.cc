#include <moppe/game/convivial_places.hh>
#include <moppe/game/guest_book.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_call.hh>
#include <moppe/game/market_motion.hh>
#include <moppe/game/weather_roofs.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/hand_over.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <tests/test.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace test_garden_lane {
  using namespace moppe;
  using namespace moppe::game;
  using namespace moppe::game::market;
  constexpr auto m = u::m;
  constexpr auto s = u::s;

  struct Street {
    terrain::RouteGraph graph;
    MarketDay day;
    ConvivialPlacesPlan built;
    PlacesPlan places;
    PlaceGround land;
    Street () {
      land.period = graph.period = plan_extent (1000.f * m, 1000.f * m);
      const auto at = plan_position (84, 940);
      graph.places.push_back ({ .kind = terrain::PlaceKind::Garden, .at = at });
      built.props.push_back (
        { .kind = ConvivialPropKind::Garden, .at = at_height (at, 50.f * m) });
      day.names = { "Lunden" };
      places.farms.emplace_back ().buildings.push_back (
        { Building::Kind::house,
          position (Vec3 (83.1f, 50, 50)),
          unit_direction (Vec3 (0, 0, -1)) });
      land.ground = [] (plan_position_t) {
        return terrain::surface_elevation_point (50.f * m);
      };
      land.water = [] (plan_position_t) {
        return terrain::surface_elevation_point (42.f * m);
      };
      day.dispatch (places, built, graph);
    }

    std::vector<Neighbours> walks () const {
      return neighbours (day, built, places, land);
    }
  };

  auto surface (plan_position_t) {
    return 50.f * m;
  }
}

MOPPE_TEST (market_flower_beds_beyond_the_end_of_the_bus_route) {
  using namespace test_garden_lane;
  Street a;
  MOPPE_CHECK (a.graph.nodes.empty () && a.day.doors.front ());
  MOPPE_CHECK (a.day.traffic.deliveries.empty ());
  auto pairs = a.walks ();
  MOPPE_CHECK (pairs.size () == 1);
  a.day.neighbours = pairs;
  MOPPE_CHECK (a.day.has_visitors ());
  auto& n = pairs.front ();
  // The garden is across the map seam. Neither walker takes the
  // long way round or stands waiting for the whole outward trip.
  MOPPE_CHECK_NEAR (meters_value (n.walk.distance), 100.9f, .05f);
  MOPPE_CHECK (z_of (n.walk.points.back ()) > 1000.f * m);
  MOPPE_CHECK (n.meeting > n.walk.distance / 2);
  MOPPE_CHECK (abs (n.outward[0] - n.outward[1]) < 1.f * s);

  // The garden has the climb on this run. Both the meeting and the
  // cost of coming home must move.
  const auto previous = n.meeting;
  a.land.ground = [] (plan_position_t p) {
    auto z = z_of (p);
    if (z < 500.f * m)
      z += 1000.f * m;
    return terrain::surface_elevation_point (50.f * m +
                                             .067f * (z - 940.f * m));
  };
  MOPPE_CHECK (arrange (n, a.land));
  MOPPE_CHECK (n.meeting + 4.f * m < previous);
  MOPPE_CHECK (n.back[1] > n.back[0]);
}

MOPPE_TEST (market_a_vacant_kitchen_or_a_van_order_precludes_a_gift) {
  using namespace test_garden_lane;
  Street a;
  auto& home = a.places.farms.front ();
  home.kept = false;
  MOPPE_CHECK (a.walks ().empty ());
  home.kept = true;
  home.ruined = true;
  MOPPE_CHECK (a.walks ().empty ());
  home.ruined = false;
  a.day.traffic.deliveries.push_back ({ .origin = 0 });
  MOPPE_CHECK (a.walks ().empty ());
  a.day.traffic.deliveries.clear ();
  a.places.farms.push_back (home);
  MOPPE_CHECK (a.walks ().size () == 1);
  a.land.water = [] (plan_position_t p) {
    const bool ford = z_of (p) > 20.f * m && z_of (p) < 24.f * m;
    return terrain::surface_elevation_point ((ford ? 51.f : 42.f) * m);
  };
  MOPPE_CHECK (a.walks ().empty ());
}

MOPPE_TEST (market_baskets_change_hands_and_end_at_opposite_doors) {
  using namespace test_garden_lane;
  Street a;
  const auto walks = a.walks ();
  MOPPE_CHECK (!walks.empty ());
  const auto& n = walks.front ();
  const auto last = n.separate + std::max (n.back[0], n.back[1]) + 4.f * s;
  const auto start = exchange (n, {}, surface);
  const auto finish = exchange (n, last, surface);
  const auto apart = [] (position_t a, position_t b) {
    return (a - b).magnitude ();
  };
  for (int i = 0; i < 2; ++i) {
    MOPPE_CHECK (start.baskets[i].gift == finish.baskets[i].gift);
    MOPPE_CHECK (apart (start.baskets[i].handle.at,
                        finish.baskets[1 - i].handle.at) < .001f * m);
  }

  auto prev = start;
  int both[2] {};
  meters_t error {};
  for (int frame = 1; frame <= int (seconds_value (last) * 30); ++frame) {
    const auto now = frame * s / 30.f;
    const auto e = exchange (n, now, surface);
    for (int i = 0; i < 2; ++i) {
      const auto& person = e.people[i];
      const auto& other = e.people[1 - i];
      // The ink belongs to the goods, even on the way home with
      // someone else. The carrier is at ground level in the drawing.
      const auto& load = e.baskets[now < n.join ? i : 1 - i];
      const auto arrow = passing_basket (n, load.gift, now);
      MOPPE_CHECK (arrow.has_value () ==
                   (person.walker.stride_speed > speed_t {}));
      if (arrow) {
        MOPPE_CHECK (plan (arrow->at) == plan (person.walker.position));
        MOPPE_CHECK (arrow->forward == person.walker.heading);
        MOPPE_CHECK (length (plan (arrow->at) - plan (load.handle.at)) <
                     .94f * m);
      }
      MOPPE_CHECK (apart (person.walker.position, other.walker.position) >
                   .96f * m);
      MOPPE_CHECK (apart (e.baskets[i].handle.at, prev.baskets[i].handle.at) <
                   .139f * m);
      const auto held = 1.f * blend_weight[one];
      if (person.grasp[1] == held && other.grasp[0] == held)
        ++both[i];
      const auto local = local_walker (person.walker, person.walker.position);
      auto k = pose_avatar (local, now);
      for (int h = 0; h < 2; ++h) {
        if (person.grasp[h] < held)
          continue;
        take_handle (k, h, person.grip[h], person.grasp[h]);
        const auto target = spatial::moved (position (Vec3 ()), person.grip[h]);
        error = std::max (error, apart (hand_grip (k, h), target));
      }
    }
    prev = e;
  }
  MOPPE_CHECK (both[0] > 9 && both[1] > 9);
  MOPPE_CHECK_NEAR (meters_value (error), 0.f, .019f);
}

namespace test_garden_lane {
  Crossing walk_by (
    Street& a, Footfall& steps, bool reverse, meters_t aside, bool pause) {
    const auto& n = a.day.neighbours.front ();
    auto start = n.walk.points.front ();
    auto end = n.walk.points.back ();
    if (reverse)
      std::swap (start, end);
    const auto step = (end - start) / 400;
    for (int i = 0; i <= 400; ++i) {
      auto q = start + step * i;
      const auto arc = std::max (0.f, 1.f - std::abs (i - 200) / 172.f);
      q =
        q + plan (displacement (aside * arc * arc * (3.f - 2.f * arc), {}, {}));
      q = terrain::wrap (q, a.land.period);
      if (pause && i == 200)
        for (int j = 0; j < 42; ++j)
          steps.step (a.day, a.land.period, q, true, .1f * s);
      if (auto mark = steps.step (a.day, a.land.period, q, true, .1f * s))
        return *mark;
    }
    return {};
  }
}

MOPPE_TEST (
  market_repeated_walks_divert_both_baskets_and_a_pause_finds_a_seat) {
  using namespace test_garden_lane;
  Street a;
  a.day.neighbours = a.walks ();
  Footfall steps;
  using enum Traces::Change;
  Traces ink;
  const auto out = walk_by (a, steps, false, 8.f * m, true);
  const auto back = walk_by (a, steps, true, 7.7f * m, false);
  MOPPE_CHECK (out.pause && !back.pause && out.follows (back));
  MOPPE_CHECK (ink.add (out) == first && ink.worn.line.empty ());
  MOPPE_CHECK (ink.add (back) == confirmed && ink.worn.pause);
  MOPPE_CHECK (ink.add (out) == none);
  auto& n = a.day.neighbours.front ();
  const auto span = n.walk.distance;
  MOPPE_CHECK (follow (n, ink.worn, a.day, a.built, a.places, a.land));
  MOPPE_CHECK (n.worn && n.bench && n.walk.distance > span + .52f * m);
  const company::Track walk { n.walk, n.stations, {} };
  const auto meeting = walk.at (n.meeting);
  MOPPE_CHECK (length (meeting - *out.pause) < 3.1f * m);
  const auto offset =
    terrain::torus_offset (plan (n.bench->at), meeting, a.land.period);
  MOPPE_CHECK (length (offset) > 2.3f * m && length (offset) < 5.5f * m);
  const auto call = next_call (a.day, n.bench->at, a.land.period, {});
  MOPPE_CHECK (call && call->kind == Call::Kind::neighbours && !call->hall &&
               !call->next_round);
  MOPPE_CHECK_NEAR (
    seconds_value (call->wait), seconds_value (n.join) - 7.f, .01f);
  a.places.period = a.land.period;
  a.places.market = std::make_shared<MarketDay> (a.day);
  const auto seat = n.bench->ground ();
  for (auto across : { -.18f, .18f })
    for (auto forward : { .343f, .481f }) {
      const auto sole = seat.world (across * m, forward * m);
      MOPPE_CHECK (floor_at (a.places, sole) == a.land.ground (sole));
    }
  MOPPE_CHECK (!floor_at (a.places, seat.world ({}, .81f * m)));
  a.places.market.reset ();
  // A steep bank in the fine surface can rule out every board,
  // even when the path on the coarser walking grid is still good.
  const auto drop = [&] (plan_position_t q) {
    return 50.f * m + x_of (q - meeting) * .85f;
  };
  MOPPE_CHECK (follow (n, ink.worn, a.day, a.built, a.places, a.land, drop));
  MOPPE_CHECK (n.worn && !n.bench);
  MOPPE_CHECK (follow (n, back, a.day, a.built, a.places, a.land));
  MOPPE_CHECK (n.worn && !n.bench);
}

MOPPE_TEST (market_tracks_are_not_shortcuts_through_water_or_fences) {
  using namespace test_garden_lane;
  Street a;
  a.day.neighbours = a.walks ();
  Footfall feet;
  auto& n = a.day.neighbours.front ();
  const auto out = walk_by (a, feet, false, 8.f * m, true);
  const auto back = walk_by (a, feet, true, -7.7f * m, true);
  Traces note;
  MOPPE_CHECK (!out.follows (back));
  MOPPE_CHECK (note.add (out) == Traces::Change::first);
  MOPPE_CHECK (note.add (back) == Traces::Change::first);
  MOPPE_CHECK (note.worn.line.empty ());
  const auto same = n.walk.points;
  a.land.water = [] (plan_position_t q) {
    return terrain::surface_elevation_point (
      (z_of (q) > 30.f * m && z_of (q) < 34.f * m ? 51.f : 49.f) * m);
  };
  MOPPE_CHECK (!follow (n, out, a.day, a.built, a.places, a.land));
  MOPPE_CHECK (n.walk.points == same && !n.worn && !n.bench);
  // A vehicle, a jump across the whole street or swimming must break
  // a walk. An ordinary short step down does not.
  auto step =
    [&] (std::optional<plan_position_t> q, bool grounded, seconds_t t) {
      return feet.step (a.day, a.land.period, q, grounded, t);
    };
  MOPPE_CHECK (!step (same.front (), true, .02f * s) && feet.pair);
  MOPPE_CHECK (!step (same.front (), false, .12f * s) && feet.pair);
  MOPPE_CHECK (!step (same.back (), true, .02f * s) && !feet.pair);
  step (same.back (), true, .02f * s);
  MOPPE_CHECK (!step ({}, false, .02f * s) && !feet.pair);
}

MOPPE_TEST (
  market_a_return_path_survives_reload_but_a_different_gate_does_not) {
  using namespace test_garden_lane;
  namespace fs = std::filesystem;
  Street a;
  a.day.neighbours = a.walks ();
  auto& n = a.day.neighbours.front ();
  const auto unique = std::chrono::steady_clock::now ().time_since_epoch ();
  const auto dir = fs::temp_directory_path () /
                   ("moppe-lane-" + std::to_string (unique.count ()));
  GuestBook book { 58, 1024, a.land.period, "play", dir };
  Footfall feet;
  const auto out = walk_by (a, feet, false, 8.f * m, true);
  const auto back = walk_by (a, feet, true, 7.7f * m, false);
  MOPPE_CHECK (book.pass (n, out) == Traces::Change::first);
  const auto first = book.traces (n);
  MOPPE_CHECK (first.once.follows (out) && first.worn.line.empty ());
  MOPPE_CHECK (book.pass (n, back) == Traces::Change::confirmed);
  const auto result = book.traces (n);
  MOPPE_CHECK (result.worn.follows (back) && result.worn.pause);
  MOPPE_CHECK (book.pass (n, out) == Traces::Change::none);
  const auto gate = n.gate.at;
  n.gate.at = spatial::moved (gate, n.gate.forward, 2.f * m);
  MOPPE_CHECK (book.traces (n).worn.line.empty ());
  n.gate.at = gate;
  book.seed = 13;
  MOPPE_CHECK (book.traces (n).worn.line.empty ());
  book.seed = 58;
  for (const auto& file : fs::directory_iterator (dir)) {
    std::ofstream (file.path (), std::ios::app) << "extra";
    MOPPE_CHECK (book.traces (n).worn.line.empty ());
    MOPPE_CHECK (book.pass (n, out) == Traces::Change::none);
  }
  fs::remove_all (dir);
}

MOPPE_TEST (market_rain_only_matters_at_a_busy_seat) {
  using namespace test_garden_lane;
  namespace fs = std::filesystem;
  Street a;
  a.day.neighbours = a.walks ();
  auto& n = a.day.neighbours.front ();
  const auto period = a.land.period;
  Footfall guest;
  const auto out = walk_by (a, guest, false, 8.f * m, true);
  const auto fine = [] (plan_position_t) { return 50.f * m; };
  MOPPE_CHECK (!shelter (n, period, fine));
  MOPPE_CHECK (follow (n, out, a.day, a.built, a.places, a.land, fine));
  MOPPE_CHECK (n.bench && !n.roof);
  const auto seat = n.bench->world (displacement ({}, .472f * m, {}));
  const auto wet = 1.f * scale_factor[one];
  const auto watch =
    [&] (std::optional<position_t> chair, seconds_t now, scale_factor_t rain) {
      return guest.witness (a.day, period, chair, now, rain, .125f * s);
    };
  for (int i = 0; i < 32; ++i) {
    MOPPE_CHECK (!watch (seat, n.join - 7.f * s, wet));
    MOPPE_CHECK (!watch (seat, n.join, {}));
    MOPPE_CHECK (!watch (n.door.at, n.join, wet));
    MOPPE_CHECK (!watch ({}, n.join, wet));
    MOPPE_CHECK (!watch (seat, n.separate, wet));
  }
  MOPPE_CHECK (!guest.witness (a.day, period, seat, n.join, wet, 48.f * s));
  MOPPE_CHECK (!watch ({}, n.join, wet));
  for (int i = 0; i < 23; ++i)
    MOPPE_CHECK (!watch (seat, n.join + i * .125f * s, wet));
  MOPPE_CHECK (watch (seat, n.join + 2.875f * s, wet) == 0);
  MOPPE_CHECK (!watch (seat, n.join + 3.f * s, wet));

  const auto unique = std::chrono::steady_clock::now ().time_since_epoch ();
  const auto dir = fs::temp_directory_path () /
                   ("moppe-seat-" + std::to_string (unique.count ()));
  GuestBook book { 58, 1024, period, "play", dir };
  MOPPE_CHECK (!book.wet_seat (n) && book.record_rain (n));
  MOPPE_CHECK (book.wet_seat (n) && !book.record_rain (n));
  auto moved = n;
  moved.bench->at = spatial::moved (n.bench->at, n.bench->forward, .818f * m);
  MOPPE_CHECK (!book.wet_seat (moved));
  book.seed = 13;
  MOPPE_CHECK (!book.wet_seat (n));
  book.seed = 58;
  for (const auto& file : fs::directory_iterator (dir))
    std::ofstream (file.path (), std::ios::app) << "extra";
  MOPPE_CHECK (!book.wet_seat (n));
  fs::remove_all (dir);

  MOPPE_CHECK (!n.covered (seat, period));
  MOPPE_CHECK (!shelter (n, period, [] (plan_position_t) { return 51.f * m; }));
  n.roof = shelter (n, period, fine);
  MOPPE_CHECK (n.roof && n.covered (seat, period));
  const auto& roof = *n.roof;
  MOPPE_CHECK (roof.depth () > 1.65f * m && roof.feet[0] == meters_t {});
  const auto at = [&] (meters_t height, meters_t z) {
    return n.bench->world (displacement ({}, height, z));
  };
  MOPPE_CHECK (n.covered (at (1.14f * m, .5f * m), period));
  MOPPE_CHECK (!n.covered (at (3.f * m, {}), period));
  MOPPE_CHECK (!n.covered (at ({}, roof.front + .1f * m), period));
  MOPPE_CHECK (!n.covered (at ({}, roof.rear - .1f * m), period));
  MOPPE_CHECK (!n.covered (at_height (*out.pause, 50.f * m), period));
  a.places.period = period;
  a.places.market = std::make_shared<MarketDay> (a.day);
  const auto spans = weather_roofs (a.places, seat);
  const auto& span = spans.front ();
  MOPPE_CHECK (span.half_width == roof.half_width);
  MOPPE_CHECK (span.half_length == roof.depth () / 2);
  MOPPE_CHECK (span.fall == roof.rise && !span.paving);
  MOPPE_CHECK (abs (y_of (span.ridge) - (roof.height - .472f * m)) < .001f * m);
  guest = {};
  for (int i = 0; i < 36; ++i)
    MOPPE_CHECK (!watch (seat, n.join + i * .125f * s, wet));
}

MOPPE_TEST (market_the_guest_leaves_room_for_both_baskets_and_the_old_path) {
  using namespace test_garden_lane;
  Street a;
  a.day.neighbours = a.walks ();
  auto& n = a.day.neighbours.front ();
  const auto period = a.land.period;
  Footfall guest;
  const auto out = walk_by (a, guest, false, 8.f * m, true);
  MOPPE_CHECK (follow (n, out, a.day, a.built, a.places, a.land, surface));
  MOPPE_CHECK (n.bench.has_value ());
  const auto try_sharing = [&] (const GroundLevel& h) {
    return share_roof (n, a.day, a.built, a.places, a.land, h);
  };
  MOPPE_CHECK (!try_sharing (surface));
  n.roof = shelter (n, period, surface);
  MOPPE_CHECK (n.roof && n.roof->depth () < 2.5f * m);
  const auto old = n;
  const auto seat = *n.bench;
  const auto high = [&] (plan_position_t q) {
    return 50.f * m + x_of (seat.ground ().local_offset (
                        terrain::torus_offset (plan (seat.at), q, period))) *
                        .3f;
  };
  MOPPE_CHECK (!try_sharing (high));
  const auto falling = [&] (plan_position_t q) {
    const auto at = terrain::torus_offset (plan (seat.at), q, period);
    return 50.f * m - z_of (seat.ground ().local_offset (at)) * .34f;
  };
  n.roof = shelter (n, period, falling);
  const auto toe = seat.ground ().world ({}, SeatRoof::row);
  MOPPE_CHECK (n.covered (at_height (toe, falling (toe)), period));
  MOPPE_CHECK (!n.covered (at_height (toe, 48.f * m), period));
  n.roof = old.roof;
  n.roof->front = 1.53f * m;
  MOPPE_CHECK (!try_sharing (surface));
  n.roof = old.roof;
  MOPPE_CHECK (n.walk.points == old.walk.points && n.join == old.join);

  MOPPE_CHECK (try_sharing (surface));
  MOPPE_CHECK (!try_sharing (surface));
  MOPPE_CHECK (n.walk.points.front () == old.walk.points.front ());
  MOPPE_CHECK (n.walk.points.back () == old.walk.points.back ());
  MOPPE_CHECK (n.join != old.join);
  const auto& straight = n.roof->through;
  MOPPE_CHECK (straight.points.size () >= 2 && straight.distance >= 12.f * m);
  for (auto p : { straight.points.front (), straight.points.back () })
    MOPPE_CHECK (std::ranges::find (n.walk.points, p) != n.walk.points.end ());
  const auto offer = next_call (a.day, seat.at, period, {});
  MOPPE_CHECK (offer.has_value ());
  MOPPE_CHECK_NEAR (
    seconds_value (offer->wait), seconds_value (n.join) - 7.f, .01f);
  const auto during = [&] (seconds_t t) {
    return next_call (a.day, seat.at, period, play_time (seconds_value (t)));
  };
  MOPPE_CHECK (!during (offer->wait));
  MOPPE_CHECK (!during (n.join + 1.f * s));
  const auto next = during (n.separate + 4.f * s);
  MOPPE_CHECK (next && next->next_round && next->slot != offer->slot);
  for (int i = 0; i <= 94; ++i) {
    const auto trade = exchange (n, n.join + (i * .1f) * s, surface);
    for (const auto& person : trade.people) {
      const auto at = person.walker.position;
      MOPPE_CHECK (n.covered (at, period));
      const auto q = seat.local (at, period);
      MOPPE_CHECK (z_of (q) >
                   Neighbours::tread + Neighbours::half_depth + .47f * m);
    }
    for (const auto& basket : trade.baskets)
      MOPPE_CHECK (n.covered (basket.handle.at, period));
  }
}

MOPPE_TEST (market_the_atlas_can_find_a_walk_before_you_get_there) {
  using namespace test_garden_lane;
  Street a;
  a.day.neighbours = a.walks ();
  auto& pair = a.day.neighbours.front ();
  a.day.names[0] = "Sörtäppan";
  a.day.names.push_back ("Fageros");
  a.places.farms[pair.farm].place = 1;
  a.day.index_visits (a.places);
  MOPPE_CHECK (a.day.visits.size () == 2);
  MOPPE_CHECK (a.day.visits[0].label == "Flowers from Sörtäppan");
  MOPPE_CHECK (a.day.visits[0].at == pair.gate.at);
  MOPPE_CHECK (a.day.visits[1].label == "Bread from Fageros");
  MOPPE_CHECK (a.day.visits[1].at == pair.door.at);
  a.day.halls.emplace_back ().name = "Viken";
  a.day.traffic.deliveries.emplace_back ().destination = 1;
  auto& p = a.day.suppers.emplace_back ();
  p.table.at = position (Vec3 (28, 17, 26));
  pair.bench = SiteFrame { position (Vec3 (21, 12, 39)) };
  a.day.index_visits (a.places);
  MOPPE_CHECK (a.day.visits.size () == 4);
  MOPPE_CHECK (a.day.visits.front ().at == p.table.at);
  std::vector<MapSheet::Mark> marks;
  for (const auto& visit : a.day.visits)
    marks.push_back (
      { .kind = MapSheet::Mark::Kind::Place, .name = visit.label.c_str () });
  const auto find = [&] (std::string_view word) {
    MapSheet::Search search;
    search.append (word);
    const auto match = search.find (marks);
    return match ? std::string (match->mark.name) : std::string {};
  };
  MOPPE_CHECK (find ("flowers from sortappan") == "Flowers from Sörtäppan");
  MOPPE_CHECK (find ("supper") == "Supper for Fageros from Viken");
  MOPPE_CHECK (find ("bench") == "Bench near Sörtäppan");
  MOPPE_CHECK (find ("arcade").empty ());
}
