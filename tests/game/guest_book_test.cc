#include <moppe/game/affordances.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/guest_book.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/terrain/torus.hh>

#include <tests/test.hh>

#include <chrono>
#include <filesystem>
#include <fstream>

namespace test_verge {
  using namespace moppe;
  using namespace moppe::game;
  using namespace moppe::game::market;
  constexpr auto m = u::m;
  constexpr auto s = u::s;
  namespace fs = std::filesystem;
  const auto period = plan_extent (2000.f * m, 2000.f * m);

  Provisions path () {
    Provisions p;
    p.table.at = position (Vec3 (525, 1, 100.56f));
    p.fire.at = position (Vec3 (526.77f, 0, 1950));
    p.walk.points = { plan_position (525, 100), plan_position (525, -50) };
    p.walk.distance = 150.f * m;
    p.stations = { {}, 150.f * m };
    p.ready = 15.f * s;
    p.leave_fire = 20.f * s;
    p.at_table = 120.f * s;
    p.leave_table = 128.f * s;
    p.home = 244.f * s;
    return p;
  }

  auto level (plan_position_t) {
    return carpentry::Sounding {};
  }

  PlaceGround land (meters_t height = -1.f * m) {
    return { .water =
               [height] (plan_position_t) {
                 return terrain::surface_elevation_point (height);
               },
             .period = period };
  }

  SiteFrame meeting () {
    return { position (Vec3 (525, .92f, 25)) };
  }
}

MOPPE_TEST (
  market_guest_book_is_local_to_this_route_and_never_chases_the_shelf) {
  using namespace test_verge;
  const auto token = std::chrono::steady_clock::now ().time_since_epoch ();
  const auto dir = fs::temp_directory_path () /
                   ("moppe-supper-" + std::to_string (token.count ()));
  GuestBook book { 123, 4096, period, "play", dir };
  auto p = path ();
  Welcome w;
  MOPPE_CHECK (!book.recall (p) && !book.record (p, w) && !fs::exists (dir));
  w.shared = play_time (190);
  MOPPE_CHECK (book.record (p, w));
  auto memory = book.recall (p);
  MOPPE_CHECK (memory && !memory->bend);
  w.meeting = meeting ();
  MOPPE_CHECK (book.record (p, w));
  w.meeting->at = position (Vec3 (525, 1, 37));
  MOPPE_CHECK (book.record (p, w));
  p.delivery = 48;
  memory = book.recall (p);
  MOPPE_CHECK (memory && memory->bend);
  MOPPE_CHECK (length (terrain::torus_offset (
                 *memory->bend, plan (meeting ().at), period)) < .014f * m);
  book.seed = 124;
  MOPPE_CHECK (!book.recall (p));
  book.seed = 123;
  book.profile = "test";
  MOPPE_CHECK (!book.recall (p));
  book.profile = "play";
  p.table.at = position (Vec3 (531, 1, 100));
  MOPPE_CHECK (!book.recall (p));
  p = path ();
  const auto file = fs::directory_iterator (dir)->path ();
  fs::resize_file (file, fs::file_size (file) - 2);
  MOPPE_CHECK (!book.recall (p) && !book.record (p, w));
  fs::remove_all (dir);
}

MOPPE_TEST (market_shelf_needs_a_dry_verge_within_a_few_steps_of_the_meeting) {
  using namespace test_verge;
  const auto p = path ();
  const auto at = plan (meeting ().at);
  const auto shelf = fit_cupboard (p, at, {}, land (), level);
  MOPPE_CHECK (shelf && shelf->station == 68.5f * m);
  MOPPE_CHECK (!fit_cupboard (p, at, {}, land (1.f * m), level));
  MOPPE_CHECK (!fit_cupboard (p, plan_position (531, 25), {}, land (), level));
  MOPPE_CHECK (!fit_cupboard (p, plan_position (525, 99), {}, land (), level));
  PlacesPlan claimed;
  claimed.clearings.push_back ({ meeting ().at, 18.f * m });
  MOPPE_CHECK (!fit_cupboard (p, at, claimed, land (), level));
  const auto bank = [] (plan_position_t q) {
    const auto h = (x_of (q) - 525.f * m) * .26f;
    return carpentry::Sounding { h, h };
  };
  MOPPE_CHECK (!fit_cupboard (p, at, {}, land (), bank));
}

MOPPE_TEST (market_keeper_collects_a_parcel_left_by_an_earlier_walker) {
  using namespace test_verge;
  using Verb = Affordance::Verb;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (2000, 0, 2000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (2000, 60, 2000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  auto& logic = session.logic ();
  auto& help = logic.m_hospitality;
  auto book = std::make_shared<MarketDay> ();
  auto& p = book->suppers.emplace_back (path ());
  p.remembered = true;
  p.cupboard = fit_cupboard (p, plan (meeting ().at), {}, land (), level);
  MOPPE_CHECK (p.cupboard.has_value ());
  const auto& c = *p.cupboard;
  PlacesPlan places;
  places.period = period;
  places.market = book;
  Surroundings here { .world = &world, .surface = &surface, .places = &places };
  const auto use = [&] {
    return affordances (session, surface, &here).for_button (Button::use);
  };
  const auto where = [&] (play_time_t clock) {
    return keeper (
      p, help, clock, period, [] (plan_position_t) { return meters_t {}; });
  };
  MOPPE_CHECK (where (play_time (11)).guest && !where (play_time (11)).shared);
  MOPPE_CHECK (where (play_time (100)).at_counter);
  help.carrying = Portion { 0, play_time (19) };
  session.walker ().spawn (
    c.shelf.world (displacement ({}, -.96f * m, -.59f * m)), c.shelf.forward);
  logic.m_total_time = play_time (54);
  const auto put = use ();
  MOPPE_CHECK (put && put->verb == Verb::store_portion);
  logic.m_total_time = play_time (82);
  perform (session, surface, &here, *put);
  MOPPE_CHECK (help.carrying.has_value ());
  logic.m_total_time = play_time (54);
  perform (session, surface, &here, *put);
  MOPPE_CHECK (!help.carrying && help.book.front ().put_down);
  const auto parked = where (play_time (57));
  MOPPE_CHECK (parked.parcel && !parked.at_counter && !parked.walker.lift);
  MOPPE_CHECK (length (plan (parked.parcel->at) - plan (c.shelf.at)) <
               .001f * m);
  MOPPE_CHECK (length (plan (parked.walker.position) - plan (c.shelf.at)) >
               20.f * m);
  const auto meet = play_time (seconds_value (c.meet));
  const auto stop = where (meet + 1.18 * si::second);
  MOPPE_CHECK (stop.walker.lift && stop.parcel);
  MOPPE_CHECK (length (plan (stop.walker.position) - plan (c.shelf.at)) <
               .61f * m);
  MOPPE_CHECK (abs (stop.saved - 137.f * m) < .015f * m);
  MOPPE_CHECK (stop.home < 146.f * s && stop.home > 137.f * s);
  const auto leaving = where (meet + 12. * si::second);
  MOPPE_CHECK (leaving.parcel && leaving.walker.lift);
  MOPPE_CHECK (length (plan (leaving.parcel->at) - plan (c.shelf.at)) >
               9.f * m);
  MOPPE_CHECK (where (play_time (160)).laid &&
               !where (play_time (160)).at_counter);
  const auto reset = where (play_time (4600));
  MOPPE_CHECK (reset.at_counter && !reset.helped && reset.saved == meters_t {});
}

MOPPE_TEST (market_directions_follow_the_parcel_and_end_at_supper) {
  using namespace test_verge;
  MarketDay day;
  const auto& p = day.suppers.emplace_back (path ());
  Hospitality help;
  const auto here = p.fire.at;
  const auto at = p.table.at;
  const auto show = [&] (position_t q, play_time_t clock) {
    return invitation (&day, help, clock, q, period);
  };
  MOPPE_CHECK (!show (at, play_time (10)) && !show (here, play_time (22)));
  MOPPE_CHECK (show (at, play_time (22)) == &p);
  help.carrying = Portion { 0, play_time (24) };
  MOPPE_CHECK (show (here, play_time (44)) == &p);
  help.give (play_time (72), meeting ());
  MOPPE_CHECK (show (here, play_time (93)) == &p);
  MOPPE_CHECK (!show (here, play_time (4581)));
  help.book.front ().shared = play_time (144);
  MOPPE_CHECK (!show (here, play_time (167)));
  MOPPE_CHECK (show (at, play_time (4523)) == &p);
}

MOPPE_TEST (market_time_on_a_bench_follows_the_next_actual_visitor) {
  using namespace test_verge;
  using Verb = Affordance::Verb;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (2000, 0, 2000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (2000, 60, 2000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  auto& logic = session.logic ();
  auto book = std::make_shared<MarketDay> ();
  auto& h = book->halls.emplace_back ();
  h.frame.at = position (Vec3 (525, 0, 100));
  h.bay.guest = displacement (1.7f * m, .46f * m, -4.25f * m);
  auto& greens = book->errands.emplace_back ();
  greens.arrive = 67.f * s;
  greens.goods = Goods::greens;
  auto& fish = book->errands.emplace_back ();
  fish.arrive = 130.f * s;
  fish.goods = Goods::herring;
  PlacesPlan places;
  places.period = period;
  places.market = book;
  Surroundings here { .world = &world, .surface = &surface, .places = &places };
  auto& camp = logic.m_camp;
  camp.resting = true;
  camp.place_rest.kind = PlaceRest::Kind::bench;
  camp.place_rest.seat = h.frame.world (*h.bay.guest);
  logic.m_total_time = play_time (10);
  const auto use = [&] {
    return affordances (session, surface, &here).for_button (Button::use);
  };
  const auto next = [&] (const Affordance& a) {
    perform (session, surface, &here, a);
  };
  const auto a = use ();
  MOPPE_CHECK (a && a->verb == Verb::wait_at_market);
  here.companion_clock = clock_time (9);
  next (*a);
  MOPPE_CHECK (bus_time (logic) == logic.m_total_time);
  here.companion_clock.reset ();
  next (*a);
  MOPPE_CHECK (bus_time (logic) == play_time (56));
  next (*a);
  MOPPE_CHECK (bus_time (logic) == play_time (56));
  const auto b = use ();
  MOPPE_CHECK (b && b->verb == Verb::wait_at_market && b->object != a->object);
  next (*b);
  MOPPE_CHECK (bus_time (logic) == play_time (119));
  const auto again = use ();
  MOPPE_CHECK (again && again->object != a->object);
  next (*again);
  MOPPE_CHECK (bus_time (logic) == play_time (4556));
  h.bay.guest.reset ();
  MOPPE_CHECK (use ()->verb == Verb::get_up);
}

MOPPE_TEST (market_supper_only_uses_what_reached_the_hearth) {
  using namespace test_verge;
  auto p = path ();
  p.second = 1;
  p.second_ready = 65.f * s;
  Hospitality h;
  const auto serve = [&] (play_time_t clock) {
    return keeper (
      p, h, clock, period, [] (plan_position_t) { return meters_t {}; });
  };
  MOPPE_CHECK (!serve (play_time (38)).packed);
  MOPPE_CHECK (serve (play_time (68)).packed);
  MOPPE_CHECK (serve (play_time (250.5)).meal.mixed);

  // Turning back early leaves the second delivery in town.
  h.carrying = Portion { 0, play_time (38) };
  h.give (play_time (70), meeting ());
  const auto first = serve (play_time (188));
  MOPPE_CHECK (first.laid && !first.meal.mixed && !first.extra);
  h.carrying = Portion { 0, play_time (66) };
  h.give (play_time (70), meeting ());
  const auto both = serve (play_time (188));
  MOPPE_CHECK (both.laid && both.meal.mixed && both.packed);

  // Going all the way, the visitor and the keeper each bring a part.
  h = {};
  h.carrying = Portion { 0, play_time (38) };
  MOPPE_CHECK (serve (play_time (78)).extra.has_value ());
  MOPPE_CHECK (!serve (play_time (262.5)).meal.lifted ());
  h.give (play_time (107), {});
  const auto away = serve (play_time (139));
  MOPPE_CHECK (away.parcel && away.extra && away.walker.lift);
  MOPPE_CHECK (length (plan (away.parcel->at) - plan (away.extra->at)) >
               117.f * m);
  const auto together = serve (play_time (255));
  MOPPE_CHECK (together.laid && together.meal.mixed && !together.extra &&
               !together.parcel);

  // Arrive late. Nobody got to eat from an empty bowl.
  h = {};
  h.carrying = Portion { 0, play_time (68) };
  MOPPE_CHECK (!serve (play_time (262.5)).meal.lifted ());
  h.give (play_time (553), {});
  MOPPE_CHECK (!serve (play_time (555)).laid);
  MOPPE_CHECK (serve (play_time (560)).laid);
  MarketDay day;
  day.suppers.push_back (p);
  const auto fire = cooking_fire (
    &day, h, play_time (560), period, p.fire.at, [] (plan_position_t) {
      return meters_t {};
    });
  MOPPE_CHECK (fire.has_value ());
}

MOPPE_TEST (market_a_complete_early_delivery_can_save_the_entire_walk) {
  using namespace test_verge;
  auto p = path ();
  p.leave_fire += 180.f * s;
  p.at_table += 180.f * s;
  p.leave_table += 180.f * s;
  p.home += 180.f * s;
  Hospitality h;
  h.carrying = Portion { 0, play_time (21) };
  h.give (play_time (106), {});
  const auto where = [&] (play_time_t clock) {
    return keeper (
      p, h, clock, period, [] (plan_position_t) { return meters_t {}; });
  };
  const auto early = where (play_time (114));
  MOPPE_CHECK (early.saved == 2 * p.walk.distance && early.laid);
  const auto still = where (play_time (315));
  MOPPE_CHECK (still.sitting == 1.f * proportion[one]);
  MOPPE_CHECK (plan (still.walker.position) == p.walk.points.back ());
  MOPPE_CHECK (still.walker.stride_speed == speed_t {});
  p.second = 1;
  p.second_ready = 234.f * s;
  const auto waiting = where (play_time (114));
  MOPPE_CHECK (!waiting.laid && waiting.saved == meters_t {});
  h.carrying = Portion { 0, play_time (390) };
  fresh_round (h, play_time (4450));
  MOPPE_CHECK (h.carrying.has_value ());
  fresh_round (h, play_time (4500));
  MOPPE_CHECK (!h.carrying && !h.book.empty ());
}

MOPPE_TEST (market_an_invitation_can_change_supper_before_the_keeper_leaves) {
  using namespace test_verge;
  using Verb = Affordance::Verb;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (2000, 0, 2000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (2000, 60, 2000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  auto& logic = session.logic ();
  auto day = std::make_shared<MarketDay> ();
  auto& p = day->suppers.emplace_back (path ());
  p.leave_fire += 180.f * s;
  p.at_table += 180.f * s;
  p.leave_table += 180.f * s;
  p.home += 180.f * s;
  p.second = 1;
  p.second_ready = 234.f * s;
  PlacesPlan places;
  places.period = period;
  places.market = day;
  Surroundings here { .world = &world, .surface = &surface, .places = &places };
  auto& camp = logic.m_camp;
  camp.resting = true;
  camp.place_rest.kind = PlaceRest::Kind::bench;
  camp.place_rest.seat = position (Vec3 (526.77f, .46f, 1951.75f));
  camp.place_rest.fireside = true;
  auto& help = logic.m_hospitality;
  help.carrying = Portion { 0, play_time (21) };
  help.give (play_time (106), {});
  logic.m_total_time = play_time (114);
  const auto press = [&] (const Affordance& a) {
    perform (session, surface, &here, a);
  };
  const auto buttons = [&] { return affordances (session, surface, &here); };
  const auto wait = buttons ().for_button (Button::use);
  const auto cook = buttons ().for_button (Button::fire);
  MOPPE_CHECK (wait && wait->verb == Verb::wait_at_fire);
  MOPPE_CHECK (cook && cook->verb == Verb::start_supper);
  MOPPE_CHECK (buttons ().prompt ()->verb == Verb::wait_at_fire);
  MOPPE_CHECK (buttons ().for_button (Button::mount)->verb == Verb::get_up);

  // The host will already be on the way if the guest lets time pass.
  press (*wait);
  MOPPE_CHECK (phase (bus_time (logic)) > p.leave_fire);
  press (*cook);
  MOPPE_CHECK (!help.book.front ().started);
  const auto serve = [&] (play_time_t clock) {
    return keeper (
      p, help, clock, period, [] (plan_position_t) { return meters_t {}; });
  };
  MOPPE_CHECK (serve (play_time (435)).meal.mixed);

  // The other choice, from the very same seat and delivery.
  logic.m_bus_lead = {};
  press (*cook);
  press (*wait);
  MOPPE_CHECK (help.book.front ().started == play_time (114));
  MOPPE_CHECK (bus_time (logic) == play_time (114));
  MOPPE_CHECK (!buttons ().for_button (Button::fire));
  MOPPE_CHECK (!serve (play_time (119)).laid);
  logic.m_total_time = play_time (121);
  const auto share = buttons ().for_button (Button::use);
  MOPPE_CHECK (share && share->verb == Verb::share_supper);
  press (*share);
  press (*share);
  MOPPE_CHECK (help.meals == 1);
  const auto later = serve (play_time (265));
  MOPPE_CHECK (later.saved == 2 * p.walk.distance && later.laid);
  MOPPE_CHECK (!later.meal.mixed && !later.extra && later.shared);
  MOPPE_CHECK (!wayfarer (p, help, play_time (265)));
  help.carrying = Portion { 0, play_time (4521) };
  help.give (play_time (4606), {});
  MOPPE_CHECK (!help.book.front ().started && !help.book.front ().shared);
}
