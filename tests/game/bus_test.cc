#include <moppe/game/affordances.hh>
#include <moppe/game/alpine_city.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/bus_render.hh>
#include <moppe/game/car_render.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/places.hh>
#include <moppe/game/railway.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/map/surface.hh>

#include <tests/game/road_fixture.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace moppe;
using namespace moppe::game;

namespace {
  // A kilometre square world, level at 10 m and dry, with the loop running
  // once round it along z = 500 eastward from the landing at x = 0, and
  // one road leaving the loop at x = 500 northward to a lake's outlet at
  // z = 900.
  constexpr float bus_test_period = 1000.0f;

  terrain::Road bus_test_loop () {
    terrain::Road loop;
    loop.loop = true;
    for (int i = 0; i <= 250; ++i) {
      loop.points.push_back (
        plan_position (4.0f * static_cast<float> (i), 500.0f));
      loop.heights.push_back (terrain::surface_elevation_point (10.0f * u::m));
    }
    return loop;
  }

  PlaceGround bus_test_country () {
    using terrain::surface_elevation_point;
    return { .ground =
               [] (const plan_position_t&) {
                 return surface_elevation_point (10.0f * u::m);
               },
             .water =
               [] (const plan_position_t&) {
                 return surface_elevation_point (0.0f * u::m);
               },
             .sea = [] (const plan_position_t&) { return false; },
             .current =
               [] (const plan_position_t&) {
                 return terrain::WaterVelocity (
                   Vec3 () * terrain::water_velocity[u::m / u::s]);
               },
             .sea_level = surface_elevation_point (0.0f * u::m),
             .period =
               plan_extent (bus_test_period * u::m, bus_test_period * u::m) };
  }

  terrain::RoadNetwork bus_test_network () {
    using Kind = terrain::RoadPlace::Kind;
    terrain::RoadNetwork network;
    network.places = {
      { .kind = Kind::Trailhead, .at = plan_position (200.0f, 100.0f) },
      { .kind = Kind::Landing, .at = plan_position (0.0f, 500.0f) },
      { .kind = Kind::LakeOutlet, .at = plan_position (500.0f, 900.0f) },
    };
    network.roads.push_back (bus_test_loop ());
    terrain::Road branch;
    for (int i = 0; i <= 100; ++i) {
      branch.points.push_back (plan_position (500.0f, 500.0f + 4.0f * i));
      branch.heights.push_back (
        terrain::surface_elevation_point (10.0f * u::m));
    }
    network.roads.push_back (branch);
    return network;
  }
}

MOPPE_TEST (station_streets_follow_the_dry_terraces_across_the_world_seam) {
  const auto span = bus_test_period * u::m;
  const auto period = plan_extent (span, span);
  const BusLine rail (
    bus_test_loop (), { BusStop {} }, period, BusLine::Service::rail);
  AlpineCity city;
  for (bool flooded : { false, true }) {
    const test::RoadFixture country ([] (float, float) { return 10.f * u::m; },
                                     span,
                                     128,
                                     (flooded ? 12.f : 0.f) * u::m,
                                     100.f * u::m);
    PlacesPlan places;
    city.plan (
      country.ground (), rail, places, terrain::SiteEarthworks (period));
    if (flooded) {
      MOPPE_CHECK (!city.sports_entrance ());
      MOPPE_CHECK (!city.hotel_entrance ());
      MOPPE_CHECK (places.clearings.empty ());
      MOPPE_CHECK (city.colliders ().empty ());
      MOPPE_CHECK (city.footprints ().empty ());
      MOPPE_CHECK (city.earthworks ().empty ());
    } else {
      const auto door = city.arrival ();
      MOPPE_CHECK (door && city.paved (door->pavement));
      MOPPE_CHECK (city.paved (
        door->pavement + plan (along (unit_direction (Vec3 (1, 0, 0)), span))));
      MOPPE_CHECK (!city.paved (plan_position (0.f, 500.f)));
      MOPPE_CHECK (
        !city.paved (door->pavement + plan (along (door->inward, 7.f * u::m))));
      const auto hotel = city.hotel_entrance ();
      MOPPE_CHECK (hotel.has_value ());
      Walker guest;
      guest.spawn (
        at_height (hotel->pavement + plan (along (hotel->inward, 5.f * u::m)),
                   10.f * u::m),
        hotel->inward);
      MOPPE_CHECK (city.room (guest.position ()) == AlpineCity::Room::lobby);
      city.hotel_lift (guest, true);
      MOPPE_CHECK (!city.guest () &&
                   city.hunt () == AlpineCity::Hunt::counting);
      const auto landing = guest.position ();
      const auto duct =
        at_height (plan (landing) + plan (along (hotel->inward, 2.5f * u::m)),
                   y_of (landing));
      MOPPE_CHECK (city.room (duct) == AlpineCity::Room::vent);
      for (int i = 0; i < 25; ++i)
        city.step (1.f * u::s, country.ground (), duct, 12.f * u::h, {}, true);
      MOPPE_CHECK (city.hunt () == AlpineCity::Hunt::hidden);
      city.hotel_lift (guest, false);
      city.hotel_lift (guest, true);
      for (int i = 0; i < 25; ++i)
        city.step (
          1.f * u::s, country.ground (), landing, 12.f * u::h, {}, true);
      MOPPE_CHECK (city.hunt () == AlpineCity::Hunt::found);
      city.hotel_lift (guest, false);
      city.hotel_lift (guest, false);
      MOPPE_CHECK (city.guest () && city.hunt () == AlpineCity::Hunt::idle);
      const auto hall = city.sports_entrance ();
      MOPPE_CHECK (hall && city.paved (hall->pavement));
      const auto centre =
        hall->pavement + plan (along (hall->inward, 7.4f * u::m));
      const auto across =
        unit_direction (cross (direction_value (hall->inward), Vec3 (0, 1, 0)));
      const auto feet = at_height (centre, 10.08f * u::m);
      MOPPE_CHECK (city.room (feet) == AlpineCity::Room::pitch);
      MOPPE_CHECK (
        city.room (at_height (centre + plan (along (across, 14.f * u::m)),
                              y_of (feet))) == AlpineCity::Room::skatepark);
      MOPPE_CHECK (
        !city.kick (at_height (hall->pavement, 10.f * u::m), across));
      MOPPE_CHECK (city.kick (feet, across));
      for (int i = 0; i < 60; ++i)
        city.step (
          1.f * u::s / 60, country.ground (), feet, 12.f * u::h, {}, true);
      MOPPE_CHECK (city.goals () == 1 && city.scored () && city.autumn () &&
                   !city.in_reach (feet));
      city.step (1.5f * u::s, country.ground (), feet, 12.f * u::h, {}, true);
      MOPPE_CHECK (city.goals () == 1 && city.in_reach (feet));
      // Give Alex time to cover the straight shot, then leave the ball
      // unattended. The same shot should now turn into a counterattack.
      for (int i = 0; i < 360; ++i)
        city.step (
          1.f * u::s / 60, country.ground (), feet, 12.f * u::h, {}, true);
      MOPPE_CHECK (city.kick (feet, across));
      const auto sideline = at_height (
        centre + plan (along (hall->inward, 3.f * u::m)), y_of (feet));
      for (int i = 0; i < 360 && !city.scored (); ++i)
        city.step (
          1.f * u::s / 60, country.ground (), sideline, 12.f * u::h, {}, true);
      MOPPE_CHECK (city.goals () == 1 && city.conceded () == 1);
      MOPPE_CHECK (city.scored () && !city.goal_for_player () &&
                   !city.autumn ());
      using platform::Key;
      const auto play = [&] (int frames) {
        for (int i = 0; i < frames; ++i)
          city.step (
            1.f * u::s / 60, country.ground (), feet, 12.f * u::h, {}, true);
      };
      play (90);
      MOPPE_CHECK (!city.partner_key (Key::Left, true));
      MOPPE_CHECK (city.partner_key (Key::Enter, true));
      // Run Alex into the centre, then leave the keyboard alone. The AI
      // would have tackled and scored by now.
      city.partner_key (Key::Up, true);
      play (48);
      city.partner_key (Key::Up, false);
      city.partner_key (Key::Left, true);
      play (54);
      city.partner_key (Key::Left, false);
      play (420);
      MOPPE_CHECK (city.paired () && city.in_reach (feet) &&
                   city.conceded () == 1);
      city.partner_key (Key::Enter, true);
      play (10);
      MOPPE_CHECK (!city.autumn () && city.kick (feet, across));
      play (45);
      MOPPE_CHECK (city.goals () == 2 && city.autumn ());
      play (330);
      MOPPE_CHECK (!city.autumn () && city.in_reach (feet));
      // Reverse the roles across four metres. An early request expires;
      // a second one just before the ball gets there should connect.
      city.partner_key (Key::Right, true);
      play (54);
      city.partner_key (Key::Right, false);
      MOPPE_CHECK (city.kick (feet, across));
      city.partner_key (Key::Enter, true);
      play (21);
      MOPPE_CHECK (!city.in_reach (feet) && !city.scored ());
      city.partner_key (Key::Enter, true);
      play (30);
      MOPPE_CHECK (city.goals () == 3 && city.autumn ());
      city.step (1.f * u::s / 60,
                 country.ground (),
                 at_height (hall->pavement, y_of (feet)),
                 12.f * u::h,
                 {},
                 true);
      MOPPE_CHECK (!city.paired () && !city.autumn ());

      // Two independent games. Lose the first kick packet, then keep
      // repeating it: one pass, one finish, one shared celebration.
      AlpineCity away;
      PlacesPlan other_places;
      away.plan (country.ground (),
                 rail,
                 other_places,
                 terrain::SiteEarthworks (period));
      CompanionSnapshot home, visitor;
      home.player = 11;
      visitor.player = 22;
      home.walker.emplace ().position = feet;
      visitor.walker.emplace ().position = sideline;
      const auto exchange = [&] (int frames = 1) {
        const auto host = home.walker->position;
        const auto guest = visitor.walker->position;
        for (int i = 0; i < frames; ++i) {
          home.pitch = city.share_pitch (11, host, { &visitor, 1 });
          visitor.pitch = away.share_pitch (22, guest, { &home, 1 });
          city.step (
            1.f * u::s / 60, country.ground (), host, 12.f * u::h, {}, true);
          away.step (
            1.f * u::s / 60, country.ground (), guest, 12.f * u::h, {}, true);
        }
      };
      exchange ();
      MOPPE_CHECK (city.online () && away.online ());
      MOPPE_CHECK (!away.partner_key (Key::Enter, true));
      // A press too early to reach the ball must not rearm each frame.
      MOPPE_CHECK (away.kick (sideline, across));
      exchange (20);
      MOPPE_CHECK (city.kick (feet, across));
      exchange (40);
      // Cushion the three-metre pass at the receiver's boot, without
      // freezing it out of reach or letting it pass through the player.
      MOPPE_CHECK (abs (home.pitch.z) >= 2.59f * u::m &&
                   abs (home.pitch.z) < 2.62f * u::m);
      MOPPE_CHECK (away.in_reach (sideline) && !away.in_reach (feet));
      MOPPE_CHECK (away.kick (sideline, across));
      away.share_pitch (22, sideline, { &home, 1 });
      exchange ();
      auto packet = encode (visitor);
      const auto heard = decode (packet);
      MOPPE_CHECK (heard && heard->pitch.kicks == 2 &&
                   heard->pitch.partner == 11);
      packet.pop_back ();
      MOPPE_CHECK (!decode (packet));
      exchange (60);
      MOPPE_CHECK (city.goals () == 1 && away.goals () == 1 && city.autumn () &&
                   away.autumn ());
      const auto goal = decode (encode (home));
      MOPPE_CHECK (goal && goal->pitch.goals == 1 &&
                   goal->pitch.leaves > seconds_t {});
      // Reverse the move after kickoff: visitor passes, host finishes.
      exchange (310);
      home.walker->position = sideline;
      visitor.walker->position = feet;
      exchange ();
      MOPPE_CHECK (!away.autumn () && away.kick (feet, across));
      exchange (40);
      MOPPE_CHECK (city.in_reach (sideline) && city.kick (sideline, across));
      exchange (60);
      MOPPE_CHECK (city.goals () == 2 && away.goals () == 2 && away.autumn ());
      // Walking out between network updates must also reset the local game.
      away.step (1.f * u::s / 60,
                 country.ground (),
                 at_height (hall->pavement, y_of (feet)),
                 12.f * u::h,
                 {},
                 true);
      MOPPE_CHECK (!away.online () && !away.goals () && away.in_reach (feet));
      home.pitch.z = 4.f * u::m;
      MOPPE_CHECK (!decode (encode (home)));
      // The outing can change before the interpolated feet clear the pitch.
      visitor.run.emplace ();
      city.share_pitch (11, feet, { &visitor, 1 });
      MOPPE_CHECK (!city.paired () && city.in_reach (feet));

      // Aim 5 mm inside the goal. At 30 and 60 Hz the end of the
      // crossing frame used to put the ball outside the post.
      const auto aim = [&] (meters_t offset) {
        return direction_of (along (across, 5.5f * u::m) +
                             along (hall->inward, offset));
      };
      for (int hz : { 30, 60, 120 }) {
        MOPPE_CHECK (city.kick (feet, aim (.975f * u::m)));
        for (int i = 0; i < hz; ++i)
          city.step (
            1.f * u::s / hz, country.ground (), feet, 12.f * u::h, {}, true);
        MOPPE_CHECK (city.goal_for_player ());
        play (90);
      }
      MOPPE_CHECK (city.kick (feet, aim (.985f * u::m)));
      play (60);
      MOPPE_CHECK (!city.scored () && city.goals () == 3);
    }
  }
}

MOPPE_TEST (express_cruises_through_the_world_seam) {
  const auto period = plan_extent (4000.f * u::m, 4000.f * u::m);
  auto loop = bus_test_loop ();
  for (auto& p : loop.points)
    p = plan_position (4 * x_of (p), z_of (p));
  BusStop a, b;
  a.along = 1000.f * u::m;
  b.along = 3000.f * u::m;
  const BusLine line (loop, { a, b }, period, BusLine::Service::rail);
  // Each leg: 12 s standing, 32 s to cover 640 m, 18 s cruising,
  // then 32 s braking. Halfway through leg two we cross x=4000.
  for (int i : { -1, 0, 1 }) {
    const auto train = line.bus_at (0, play_time (147 + i * .25));
    MOPPE_CHECK (train && train->speed == 40.f * u::m / u::s);
    MOPPE_CHECK (direction_value (train->forward)[0] > .9999f);
    MOPPE_CHECK (abs (terrain::minimum_image_delta (x_of (train->position),
                                                    4000.f * u::m) -
                      i * 10.f * u::m) < .01f * u::m);
  }
}

MOPPE_TEST (track_lighting_measures_cover_from_either_end_and_wraps) {
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  terrain::Road loop = bus_test_loop ();
  loop.tunnels.push_back ({ 5, 55 });
  const BusLine line (loop, {}, period, BusLine::Service::rail);
  MOPPE_CHECK (!line.tunnel_depth (19.f * u::m));
  MOPPE_CHECK (line.tunnel_depth (20.f * u::m) == meters_t {});
  MOPPE_CHECK (line.tunnel_depth (120.f * u::m) == 100.f * u::m);
  MOPPE_CHECK (line.tunnel_depth (1212.f * u::m) == 8.f * u::m);
  MOPPE_CHECK (line.tunnel_depth (-972.f * u::m) == 8.f * u::m);
  MOPPE_CHECK (line.in_tunnel (220.f * u::m));
  MOPPE_CHECK (!line.in_tunnel (221.f * u::m));
}

MOPPE_TEST (express_camera_settles_before_the_arch_and_releases_after_it) {
  const plan_extent_t period = plan_extent (1000.f * u::m, 1000.f * u::m);
  terrain::Road loop = bus_test_loop ();
  const BusLine open (loop, {}, period, BusLine::Service::rail);
  MOPPE_CHECK (open.tunnel_framing (100.f * u::m) == blend_weight_t {});
  // From 20 m to 220 m. The entire approach lies on the previous lap.
  loop.tunnels.push_back ({ 5, 55 });
  const BusLine line (loop, {}, period, BusLine::Service::rail);
  const auto low = [&] (meters_t s) { return line.tunnel_framing (s); };
  MOPPE_CHECK (low (880.f * u::m) == blend_weight_t {});
  MOPPE_CHECK (low (930.f * u::m) == .5f * blend_weight[one]);
  MOPPE_CHECK (low (-70.f * u::m) == low (930.f * u::m));
  for (int i = 980; i <= 1260; ++i)
    MOPPE_CHECK (low (i * u::m) == 1.f * blend_weight[one]);
  MOPPE_CHECK (low (310.f * u::m) == .5f * blend_weight[one]);
  MOPPE_CHECK (low (360.f * u::m) == blend_weight_t {});
}

MOPPE_TEST (train_boarding_requires_a_stopped_train_at_your_platform) {
  const auto period = plan_extent (1000.0f * u::m, 1000.0f * u::m);
  const auto entrance = position (Vec3 (0, 0, 494));
  const auto exit = position (Vec3 (400, 0, 494));
  BusStop a, b;
  a.sign = entrance.point_for (terrain::torus_origin, period);
  b.sign = exit.point_for (terrain::torus_origin, period);
  b.along = 400.0f * u::m;
  const BusLine line (
    bus_test_loop (), { a, b }, period, BusLine::Service::rail);
  MOPPE_CHECK (bus_at_hand (line, entrance, play_time (11.99), period) == 0);
  MOPPE_CHECK (!bus_at_hand (line, exit, play_time (0), period));
  MOPPE_CHECK (!bus_at_hand (line, entrance, play_time (12.1), period));
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  board_bus (session, line, 0, 0);
  session.logic ().m_total_time = play_time (20);
  ride_bus (session, line);
  // Eight seconds out, the coach has covered 40 m. Even on a short
  // frame the window seat must move with it, rather than trailing it.
  session.logic ().m_cam_mode = CAM_HELMET;
  session.follow_camera (surface, 1.f * u::s / 120);
  const auto eye = session.camera ().position ();
  MOPPE_CHECK (abs (x_of (eye) - 40.f * u::m) < .001f * u::m);
  MOPPE_CHECK (abs (y_of (eye) - 12.32f * u::m) < .001f * u::m);
  MOPPE_CHECK (abs (z_of (eye) - 499.16f * u::m) < .001f * u::m);
  const Surroundings around { .world = &world,
                              .surface = &surface,
                              .rail = &line };
  InputFrame press { .toggle_mount = true };
  press_buttons (session, surface, &around, press);
  MOPPE_CHECK (!press.toggle_mount && session.logic ().m_bus_alight);
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_the_train ());
  MOPPE_CHECK (z_of (session.subject_position ()) == 500.0f * u::m);
  // 400 m with symmetric acceleration and braking takes 35.78 s.
  session.logic ().m_total_time = play_time (48);
  ride_bus (session, line);
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());
  MOPPE_CHECK (length (terrain::minimum_image (
                 plan (session.walker ().position ()) - plan (exit), period)) <
               0.01f * u::m);
  PlacesPlan layout;
  layout.period = period;
  Railway {}.plan (line, layout);
  MOPPE_CHECK (cleared (layout, position (Vec3 (-200, 0, 502))));
  MOPPE_CHECK (!cleared (layout, position (Vec3 (-200, 0, 525))));
}

MOPPE_TEST (ferry_boards_on_shore_and_returns_under_the_lift) {
  const auto period = plan_extent (1000.0f * u::m, 1000.0f * u::m);
  const auto shore = position (Vec3 (940, 11, 300));
  const auto island = position (Vec3 (60, 12, 300));
  const auto east = unit_direction (Vec3 (1, 0, 0));
  const auto line = BusLine::crossing (
    position (Vec3 (950, 10, 300)),
    position (Vec3 (1050, 10, 300)),
    { .sign = shore.point_for (terrain::torus_origin, period),
      .forward = east },
    { .sign = island.point_for (terrain::torus_origin, period),
      .forward = -east },
    period,
    play_time (38),
    44.0 * u::s);
  // Twelve seconds alongside, then 32 seconds under way in each direction.
  MOPPE_CHECK (!line.due (0, play_time (9)).here);
  MOPPE_CHECK (line.due (0, play_time (10)).wait == 12.0 * u::s);
  MOPPE_CHECK (bus_at_hand (line, shore, play_time (21.99), period) == 0);
  const auto pier = position (Vec3 (944.75f, 11, 300));
  MOPPE_CHECK (bus_at_hand (line, pier, play_time (11), period) == 0);
  MOPPE_CHECK (!bus_at_hand (
    line, position (Vec3 (944.75f, 11, 305)), play_time (11), period));
  MOPPE_CHECK (!bus_at_hand (line, shore, play_time (22), period));
  MOPPE_CHECK (!bus_at_hand (line, island, play_time (53.99), period));
  MOPPE_CHECK (bus_at_hand (line, island, play_time (54), period) == 0);
  // The passenger waves after the horn on both legs, unless displaced.
  // Sample out of order, as on a seek back to an earlier checkpoint.
  for (const play_time_t departure :
       { play_time (66), play_time (22), play_time (22 + 88 * 10000) }) {
    const auto wave = [&] (duration_t offset, bool aboard = false) {
      return line.ferry_wave (departure + offset, aboard);
    };
    MOPPE_CHECK (wave (3.25 * u::s) == .5f * proportion[one]);
    MOPPE_CHECK (wave (3.25 * u::s, true) == proportion_t {});
    MOPPE_CHECK (wave (-1. * u::s) == proportion_t {});
    MOPPE_CHECK (wave (2. * u::s) == proportion_t {});
    MOPPE_CHECK (wave (4.5 * u::s) == proportion_t {});
    MOPPE_CHECK (wave (2.625 * u::s) == .25f * proportion[one]);
  }
  const auto back = line.bus_at (0, play_time (82));
  MOPPE_CHECK (back && back->next_stop == 0 && back->forward == -east);
  MOPPE_CHECK (abs (x_of (back->position) - 1000.0f * u::m) < 0.01f * u::m);

  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  session.walker ().spawn (shore, east);
  // On the second day the departure at play time 22 falls exactly at
  // 18:00. The hull still calls after hours, but boarding has ended.
  using Service = BusDue::Service;
  const auto pace = (1.0 / 32) * (si::hour / si::second);
  const Surroundings around {
    .world = &world, .surface = &surface, .ferry = &line, .day_pace = pace
  };
  auto& state = session.logic ();
  state.m_total_time = play_time (10);
  state.m_day_hours = clock_time (24 + 17.625);
  const auto last = line.passenger_due (0, state, pace);
  MOPPE_CHECK (last.here && last.service == Service::last);
  MOPPE_CHECK (bus_due_words (last, "Ferry") ==
               "Last ferry here, leaves in 12 s");
  const auto offers = affordances (session, surface, &around);
  MOPPE_CHECK (!offers.empty () &&
               offers.front ().verb == Affordance::Verb::board_ferry);
  state.m_day_hours += .01 * si::hour;
  const auto closed = line.passenger_due (0, state, pace);
  MOPPE_CHECK (closed.here && closed.service == Service::closed);
  MOPPE_CHECK (bus_due_words (closed, "Ferry") == "Boarding opens at 06:00");
  for (const auto& offer : affordances (session, surface, &around))
    MOPPE_CHECK (offer.verb != Affordance::Verb::board_ferry &&
                 offer.verb != Affordance::Verb::wait_ferry);
  perform (session, surface, &around, offers.front ());
  MOPPE_CHECK (state.m_doing == Doing::on_foot ());
  state.m_day_hours = clock_time (48 + 5.999);
  MOPPE_CHECK (line.passenger_due (0, state, pace).service == Service::closed);
  MOPPE_CHECK (line.passenger_due (1, state, pace).service == Service::regular);
  state.m_day_hours = clock_time (48 + 6);
  MOPPE_CHECK (line.passenger_due (0, state, pace).service == Service::regular);
  state.m_total_time = play_time (0);
  wait_for_bus (session.logic (), line, 0);
  MOPPE_CHECK (bus_time (session.logic ()) == play_time (5));
  session.logic ().m_total_time = play_time (6);
  board_bus (session, line, 0);
  session.logic ().m_total_time = play_time (33);
  ride_bus (session, line);
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_the_ferry ());
  // On the bench at the end she is heading for, 3.85 m ahead of her
  // middle, which passes under the lift at 1000 m.
  MOPPE_CHECK (abs (x_of (session.subject_position ()) - 1003.85f * u::m) <
               0.01f * u::m);
  for (bool requested : { true, false, true }) {
    InputFrame press { .toggle_mount = true };
    press_buttons (session, surface, &around, press);
    MOPPE_CHECK (!press.toggle_mount && state.m_bus_alight == requested);
  }
  session.logic ().m_total_time = play_time (49);
  ride_bus (session, line);
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());
  // Off over her gate onto the end of the jetty, its planks a metre
  // over the water, rather than back at the sign on the shore.
  MOPPE_CHECK (abs (x_of (session.subject_position ()) - 1055.2f * u::m) <
               0.01f * u::m);
  MOPPE_CHECK (abs (y_of (session.subject_position ()) - 11.05f * u::m) <
               0.01f * u::m);

  // Alongside the island her pose faces back across the sound, but a
  // rider who stays aboard keeps the bench they sat on, at her east end.
  session.walker ().spawn (shore, east);
  session.logic ().m_total_time = play_time (11);
  board_bus (session, line, 0);
  session.logic ().m_total_time = play_time (60);
  ride_bus (session, line);
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_the_ferry ());
  MOPPE_CHECK (line.bus_at (0, play_time (60))->forward == -east);
  MOPPE_CHECK (abs (x_of (session.subject_position ()) - 1053.85f * u::m) <
               0.01f * u::m);
}

MOPPE_TEST (bus_stops_at_the_landing_and_past_each_branch_on_the_right) {
  const std::vector<std::string> names { "Granbodarna", "Gäddvik", "Laxfors" };
  const BusLine line = plan_bus_line (
    bus_test_network (), names, PlacesPlan {}, bus_test_country (), 7);
  MOPPE_CHECK (std::fabs (line.length ().numerical_value_in (u::m) - 1000.0f) <
               0.01f);
  MOPPE_CHECK (line.stops ().size () == 2);
  // The landing's at its start, and the branch's 30 m past it, named for
  // the outlet the branch leads to (400 m off, so not "vägskäl").
  const BusStop& landing = line.stops ()[0];
  const BusStop& branch = line.stops ()[1];
  MOPPE_CHECK (landing.name == "Gäddvik");
  MOPPE_CHECK (landing.along.numerical_value_in (u::m) < 1.0f);
  MOPPE_CHECK (branch.name == "Laxfors");
  MOPPE_CHECK (std::fabs (branch.along.numerical_value_in (u::m) - 530.0f) <
               1.0f);
  // Eastward along +x, the right is +z: the signs stand south of the
  // road's line, past the tread, the shelters further back.
  for (const BusStop& stop : line.stops ()) {
    const Vec3& sign = terrain::torus_position_value (stop.sign);
    MOPPE_CHECK (sign[2] > 503.5f && sign[2] < 506.0f);
    MOPPE_CHECK (stop.shelter.has_value () &&
                 terrain::torus_position_value (*stop.shelter)[2] >
                   sign[2] + 1.0f);
  }
}

MOPPE_TEST (buses_keep_their_timetable_round_the_loop) {
  // Stops at 0 and 400 m: each run gathers pace at 0.8 m/s² to 12.5 m/s,
  // which takes 15.625 s over 97.66 m, keeps it, and brakes as hard. 400 m
  // takes 400 / 12.5 + 15.625 = 47.625 s and 600 m 63.625 s; with 20 s
  // at the first stop, where the round begins, and 6 s at the other, a
  // round is 137.25 s, so one bus runs.
  BusStop first, second;
  first.name = "A";
  first.along = 0.0f * u::m;
  second.name = "B";
  second.along = 400.0f * u::m;
  const BusLine line (bus_test_loop (), { first, second });
  MOPPE_CHECK (line.buses () == 1);
  MOPPE_CHECK (std::fabs (seconds_value (line.round_trip ()) - 137.25f) <
               0.01f);

  // As play begins it stands at the first stop, in the right-hand lane.
  const BusPose start = line.where (play_time (0.0)).front ();
  MOPPE_CHECK (start.at_stop == std::optional<std::size_t> (0));
  MOPPE_CHECK (std::fabs (position_value (start.position)[2] - 500.9f) < 0.01f);
  MOPPE_CHECK (direction_value (start.forward)[0] > 0.99f);
  // The second stop's board: due once the first stop's 20 s and the run
  // are done.
  const BusDue due = line.due (1, play_time (0.0));
  MOPPE_CHECK (!due.here);
  MOPPE_CHECK (std::fabs (due.wait.numerical_value_in (si::second) - 67.625) <
               0.01);
  GameLogicState waiting {};
  wait_for_bus (waiting, line, 0);
  MOPPE_CHECK (bus_time (waiting) == play_time (0.0));
  wait_for_bus (waiting, line, 1);
  MOPPE_CHECK (line.due (1, bus_time (waiting)).wait == 5.0 * si::second);
  const auto approaching = bus_time (waiting);
  wait_for_bus (waiting, line, 1);
  MOPPE_CHECK (bus_time (waiting) == approaching);
  MOPPE_CHECK (waiting.m_total_time == play_time (0.0));
  // Halfway through the run, at its middle (the run is symmetric).
  const BusPose middle = line.where (play_time (20.0 + 47.625 / 2)).front ();
  MOPPE_CHECK (std::fabs (middle.along.numerical_value_in (u::m) - 200.0f) <
               0.05f);
  MOPPE_CHECK (std::fabs (speed_value (middle.speed) - 12.5f) < 0.01f);
  const BusDue there = line.due (1, play_time (70.0));
  MOPPE_CHECK (there.here);
  MOPPE_CHECK (std::fabs (there.wait.numerical_value_in (si::second) -
                          (67.625 + 6.0 - 70.0)) < 0.01);

  // Never faster than its pace nor jumping, across the stops and the
  // loop's seam, over two rounds; and the board counts down as it goes.
  float along = 0.0f;
  double was_due = due.wait.numerical_value_in (si::second);
  for (int k = 1; k <= 3025; ++k) {
    const double t = 0.1 * k;
    const BusPose pose = line.where (play_time (t)).front ();
    const float now = pose.along.numerical_value_in (u::m);
    float moved = now - along;
    if (moved < -500.0f)
      moved += 1000.0f;
    MOPPE_CHECK (moved >= -1e-3f && moved <= 1.25f + 1e-3f);
    MOPPE_CHECK (speed_value (pose.speed) <= 12.5f + 1e-3f);
    along = now;
    const BusDue board = line.due (1, play_time (t));
    if (!board.here) {
      const double wait = board.wait.numerical_value_in (si::second);
      MOPPE_CHECK (std::fabs (was_due - wait - 0.1) < 1e-3 || wait > was_due);
      was_due = wait;
    }
  }
}

MOPPE_TEST (a_rider_boards_at_a_stop_and_gets_off_at_the_next_asked_for) {
  // The loop of the timetable test (stops at 0 and 400 m) on level
  // ground: the session's own ground stands nowhere near the bus's, and
  // nothing here steps the walker.
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (64, 0, 64))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (64, 60, 64));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  GameLogicState& logic = session.logic ();
  BusStop first, second;
  first.name = "A";
  first.along = 0.0f * u::m;
  second.name = "B";
  second.along = 400.0f * u::m;
  const BusLine line (bus_test_loop (), { first, second });

  // Standing at the first stop as play begins, a bus's door is at hand
  // only from beside it.
  const BusPose standing = line.where (play_time (0.0)).front ();
  const Vec3 door = position_value (bus_door (standing));
  const plan_extent_t period =
    plan_extent (bus_test_period * u::m, bus_test_period * u::m);
  MOPPE_CHECK (bus_at_hand (line,
                            position (door + Vec3 (0, 0, 2.0f)),
                            play_time (0.0),
                            period) == std::optional<std::size_t> (0));
  MOPPE_CHECK (!bus_at_hand (
    line, position (door + Vec3 (0, 0, 9.0f)), play_time (0.0), period));
  // Nor once it has left the stop.
  MOPPE_CHECK (!bus_at_hand (line, position (door), play_time (30.0), period));

  const PlacesPlan places { .period = period };
  const Surroundings around {
    .world = &world, .surface = &surface, .places = &places, .bus = &line
  };
  session.walker ().spawn (position (door), standing.forward);
  const auto offers = affordances (session, surface, &around);
  const auto board =
    std::ranges::find (offers, Affordance::Verb::board_bus, &Affordance::verb);
  MOPPE_CHECK (board != offers.end ());
  // Acting on the old offer cannot catch a moving bus or reach its door
  // after walking away. The same offer still works beside the stopped bus.
  logic.m_total_time = play_time (30);
  perform (session, surface, &around, *board);
  MOPPE_CHECK (logic.m_doing == Doing::on_foot ());
  logic.m_total_time = play_time (0);
  session.walker ().spawn (position (door + Vec3 (0, 0, 9)), standing.forward);
  perform (session, surface, &around, *board);
  MOPPE_CHECK (logic.m_doing == Doing::on_foot ());
  session.walker ().spawn (position (door), standing.forward);
  perform (session, surface, &around, *board);
  MOPPE_CHECK (logic.m_doing == Doing::on_the_bus ());
  // Under way, the seat goes with it; asking to get off waits for the
  // next stop.
  logic.m_total_time = play_time (40.0);
  ride_bus (session, line);
  const BusPose moving = line.where (play_time (40.0)).front ();
  MOPPE_CHECK (!moving.at_stop && moving.next_stop == 1);
  MOPPE_CHECK (length (position_value (session.subject_position ()) -
                       position_value (bus_seat (moving))) < 1e-3f);
  const auto passenger_offer = [&] {
    const auto here = affordances (session, surface, &around);
    const auto act =
      std::ranges::find (here, Affordance::Verb::leave_bus, &Affordance::verb);
    MOPPE_CHECK (act != here.end ());
    return *act;
  };
  const auto request = passenger_offer ();
  MOPPE_CHECK (request.object == 1 &&
               request.moment == Affordance::Moment::request_stop);
  perform (session, surface, &around, request);
  MOPPE_CHECK (logic.m_doing == Doing::on_the_bus ());
  MOPPE_CHECK (logic.m_bus_alight);
  const auto stay = passenger_offer ();
  MOPPE_CHECK (stay.moment == Affordance::Moment::stay_on);
  MOPPE_CHECK (!stay.same_offer (request));
  const auto pending = session.state ();
  // A duplicate request cannot cancel itself. A fresh Stay on can.
  perform (session, surface, &around, request);
  MOPPE_CHECK (logic.m_bus_alight);
  perform (session, surface, &around, stay);
  MOPPE_CHECK (!logic.m_bus_alight);
  logic.m_total_time = play_time (70);
  ride_bus (session, line);
  const auto here = passenger_offer ();
  MOPPE_CHECK (here.moment == Affordance::Moment::step_down);
  MOPPE_CHECK (!here.same_offer (stay) && !here.same_offer (request));
  perform (session, surface, &around, stay);
  MOPPE_CHECK (logic.m_doing == Doing::on_the_bus ());
  logic.m_total_time = play_time (80);
  ride_bus (session, line);
  MOPPE_CHECK (!passenger_offer ().same_offer (request));
  perform (session, surface, &around, request);
  MOPPE_CHECK (!logic.m_bus_alight);

  session.restore (pending);
  MOPPE_CHECK (passenger_offer ().same_offer (stay));
  logic.m_total_time = play_time (60.0);
  ride_bus (session, line);
  MOPPE_CHECK (logic.m_doing == Doing::on_the_bus ());
  // At the second stop (reached at 67.625 s) they step down by the door
  // (bus_model::door, 2.925 m ahead of the bus's middle and 1.8 m to its
  // right): south of the bus's middle at z = 500.9, on the verge.
  logic.m_total_time = play_time (70.0);
  ride_bus (session, line);
  MOPPE_CHECK (logic.m_doing == Doing::on_foot ());
  MOPPE_CHECK (!logic.m_bus_alight);
  const Vec3 feet = position_value (session.walker ().position ());
  MOPPE_CHECK (std::fabs (feet[0] - 402.925f) < 0.1f);
  MOPPE_CHECK (std::fabs (feet[2] - 502.7f) < 0.1f);
  session.walker ().spawn (position (door), standing.forward);
  perform (session, surface, &around, here);
  MOPPE_CHECK (session.walker ().position () == position (door));
}

MOPPE_TEST (two_players_buses_keep_the_same_time) {
  // Two games, one on for a quarter of an hour and one just begun, each
  // hearing the other's buses' clock a moment late and misjudging by
  // how much (20 ms too little): the one behind catches up, and from
  // then on they keep together without either running the other on.
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (64, 0, 64))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (64, 60, 64));
  world.resolution = 17;
  GameSession sessions[2] { GameSession (world, surface),
                            GameSession (world, surface) };
  const std::uint64_t players[2] = { 41, 17 };
  sessions[0].logic ().m_total_time = play_time (900.0);
  sessions[1].logic ().m_total_time = play_time (3.0);
  constexpr double dt = 1.0 / 60.0, late = 0.1;
  for (int frame = 0; frame < 60 * 60; ++frame) {
    for (int i = 0; i < 2; ++i) {
      CompanionSnapshot theirs;
      theirs.player = players[1 - i];
      theirs.bus_clock =
        bus_time (sessions[1 - i].logic ()) - late * si::second;
      keep_bus_time (
        sessions[i].logic (), theirs, (late + 0.02) * si::second, players[i]);
    }
    for (GameSession& session : sessions)
      session.logic ().m_total_time =
        play_time (seconds_into_play (session.logic ().m_total_time) + dt);
  }
  const double a = seconds_into_play (bus_time (sessions[0].logic ()));
  const double b = seconds_into_play (bus_time (sessions[1].logic ()));
  MOPPE_CHECK (std::fabs (a - b) < 0.1);
  MOPPE_CHECK (std::fabs (a - 960.0) < 0.5);
}

MOPPE_TEST (bus_riding_stays_continuous_across_world_seam) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17,
    17,
    spatial_extent_in_metres (Vec3 (bus_test_period, 0, bus_test_period))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size =
    spatial_extent_in_metres (Vec3 (bus_test_period, 60, bus_test_period));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  GameLogicState& logic = session.logic ();
  BusStop first, second;
  first.name = "A";
  first.along = 0.0f * u::m;
  second.name = "B";
  second.along = 400.0f * u::m;
  const plan_extent_t period =
    plan_extent (bus_test_period * u::m, bus_test_period * u::m);
  const BusLine line (bus_test_loop (), { first, second }, period);

  // Standing by the bus in the next periodic copy: boarding keeps the
  // seat in that copy instead of jumping a world period back.
  const BusPose standing = line.where (play_time (0.0)).front ();
  const position_t door = bus_door (standing);
  const meters_t span = bus_test_period * u::m;
  session.walker ().spawn (
    position (position_value (door) + Vec3 (meters_value (span), 0.0f, 1.5f)),
    unit_direction (Vec3 (0, 0, -1)));
  board_bus (session, line, 0);
  const position_t boarded = session.subject_position ();
  MOPPE_CHECK (abs (position_value (boarded)[0] * u::m -
                    (position_value (door)[0] * u::m + span)) < 5.0f * u::m);

  // Riding all the way round and across the loop's seam: each step
  // moves continuously without jumping by a period.
  const seconds_t end = line.round_trip () + 30.0f * u::s;
  position_t previous = boarded;
  for (seconds_t t = 1.0f * u::s; t <= end; t += 1.0f * u::s) {
    logic.m_total_time = play_time (seconds_value (t));
    ride_bus (session, line);
    const position_t now = session.subject_position ();
    MOPPE_CHECK (length (position_value (now) - position_value (previous)) *
                   u::m <
                 25.0f * u::m);
    previous = now;
  }
}

MOPPE_TEST (parked_fleet_follows_player_across_world_seam) {
  constexpr meters_t period = 256.0f * u::m;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17,
    17,
    spatial_extent_in_metres (
      Vec3 (meters_value (period), 0.0f, meters_value (period)))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (
    Vec3 (meters_value (period), 60.0f, meters_value (period)));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();

  const position_t berth = position (Vec3 (40.0f, 0.0f, 60.0f));
  const direction_t east = unit_direction (Vec3 (1, 0, 0));
  session.boat ().place (berth, east, 0.0f * u::m);
  session.jet_ski ().place (
    position (Vec3 (44.0f, 0.0f, 60.0f)), east, 0.0f * u::m);

  // The player arrives at the same shore one full world period east.
  session.walker ().spawn (
    position (Vec3 (40.0f + meters_value (period), 0.0f, 61.5f)), east);
  MOPPE_CHECK (!session.mount_within_reach ().has_value ());

  advance_game_session (world,
                        surface,
                        session,
                        InputFrame {},
                        (1.0f / 60.0f) * u::s,
                        nullptr,
                        GroundCover {});

  const meters_t boat_x =
    position_value (session.boat ().position ())[0] * u::m;
  const meters_t ski_x =
    position_value (session.jet_ski ().position ())[0] * u::m;
  MOPPE_CHECK (abs (boat_x - (40.0f * u::m + period)) < 1.0f * u::m);
  MOPPE_CHECK (abs (ski_x - (44.0f * u::m + period)) < 1.0f * u::m);
  MOPPE_CHECK (session.mount_within_reach () == Machine::boat);
}

MOPPE_TEST (parked_fleet_wraps_in_stages_without_oscillating) {
  const auto extent = spatial_extent_in_metres (Vec3 (256, 60, 256));
  map::SurfaceGeometry surface (terrain::TerrainDomain (17, 17, extent));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = extent;
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  const auto east = unit_direction (Vec3 (1, 0, 0));
  session.jeep ().place (position (Vec3 (40, 0, 60)), east);
  session.police_car ().place (position (Vec3 (40, 0, 80)), east);
  const auto step = [&] (meters_t distance) {
    session.walker ().spawn (
      at_height (plan_position (40 * u::m + distance, 60 * u::m), 0 * u::m),
      east);
    advance_game_session (world,
                          surface,
                          session,
                          InputFrame {},
                          (1.0f / 60.0f) * u::s,
                          nullptr,
                          GroundCover {});
  };
  const auto crossed = [] (const mov::Car& car) {
    return x_of (plan (car.position ())) > 256 * u::m;
  };
  // Both are at the same longitude. Partway through the wrap band
  // only one has moved. Turning back at halfway must not undo the move.
  step (138 * u::m);
  MOPPE_CHECK (crossed (session.jeep ()));
  MOPPE_CHECK (!crossed (session.police_car ()));
  step (127 * u::m);
  MOPPE_CHECK (crossed (session.jeep ()));
  MOPPE_CHECK (!crossed (session.police_car ()));
  step (145 * u::m);
  MOPPE_CHECK (crossed (session.jeep ()));
  MOPPE_CHECK (crossed (session.police_car ()));
}

MOPPE_TEST (torus_frame_projection_round_trips_across_seams) {
  constexpr meters_t span = 1000.0f * u::m;
  const plan_extent_t period = plan_extent (span, span);

  // An unwrapped world place past the seam wraps onto torus_origin in
  // [0, period), preserving height.
  const position_t world_at = position (Vec3 (1250.0f, 42.0f, -150.0f));
  const terrain::torus_position_t on_torus =
    world_at.point_for (terrain::torus_origin, period);
  const Vec3& wrapped = terrain::torus_position_value (on_torus);
  MOPPE_CHECK (abs (wrapped[0] * u::m - 250.0f * u::m) < 1e-3f * u::m);
  MOPPE_CHECK (abs (wrapped[1] * u::m - 42.0f * u::m) < 1e-3f * u::m);
  MOPPE_CHECK (abs (wrapped[2] * u::m - 850.0f * u::m) < 1e-3f * u::m);

  // Projecting back into world_origin near a camera across the seam
  // places it in that camera's periodic copy.
  const position_t camera = position (Vec3 (1200.0f, 10.0f, -100.0f));
  const position_t near =
    on_torus.point_for (terrain::world_origin, camera, period);
  const Vec3& projected = position_value (near);
  MOPPE_CHECK (abs (projected[0] * u::m - 1250.0f * u::m) < 1e-3f * u::m);
  MOPPE_CHECK (abs (projected[1] * u::m - 42.0f * u::m) < 1e-3f * u::m);
  MOPPE_CHECK (abs (projected[2] * u::m - (-150.0f * u::m)) < 1e-3f * u::m);

  // Plan frames project the same way and compute shortest torus offsets.
  const terrain::torus_plan_position_t plan_torus =
    plan (world_at).point_for (terrain::torus_plan_origin, period);
  const plan_position_t plan_near =
    plan_torus.point_for (terrain::world_plan_origin, plan (camera), period);
  MOPPE_CHECK (length (plan_near - plan (world_at)) < 1e-3f * u::m);
  const plan_displacement_t delta =
    terrain::torus_offset (plan (camera), plan_torus, period);
  MOPPE_CHECK (abs (x_of (delta) - 50.0f * u::m) < 1e-3f * u::m);
  MOPPE_CHECK (abs (z_of (delta) - (-50.0f * u::m)) < 1e-3f * u::m);
}

MOPPE_TEST (bus_riders_keep_indexed_streams_and_seat_history) {
  struct Seats : test::RecordingRenderer {
    std::vector<std::uint64_t> ids;
    std::size_t expanded = 0;
    bool indexed = true;

    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t id) override {
      MOPPE_CHECK (!mesh.runs.empty ());
      MOPPE_CHECK (mesh.vertices.size () < mesh.indices.size ());
      MOPPE_CHECK (id != 0);
      ids.push_back (id);
      return indexed;
    }
    void draw_list (const render::DrawList& dl, std::uint64_t) override {
      expanded += dl.vertices ().size ();
    }
  } r;

  BusStop first, second;
  first.name = "A";
  second.name = "B";
  second.along = 400.f * u::m;
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  const BusLine line (bus_test_loop (), { first, second }, period);
  const auto now = play_time (42.5);
  MOPPE_CHECK (line.buses () > 0);
  const auto camera = line.where (now).front ().position;
  BusView view;
  view.rebuild (r, line, period);
  const BusRider riders[] = { { .seat = 0 }, { .seat = 5 } };
  view.draw (r, line, now, camera, 0xb05000, riders);
  MOPPE_CHECK (r.expanded == 0);
  MOPPE_CHECK (r.ids.size () == line.buses () + 2);
  const auto ids = r.ids;
  for (const auto id : ids)
    MOPPE_CHECK (std::count (ids.begin (), ids.end (), id) == 1);

  r.ids.clear ();
  view.draw (r, line, now, camera, 0xb05000, std::span (riders).last (1));
  MOPPE_CHECK (r.ids.size () + 1 == ids.size ());
  MOPPE_CHECK (r.ids[0] == ids[0]);
  MOPPE_CHECK (r.ids[1] == ids[2]);
  MOPPE_CHECK (r.expanded == 0);

  r.indexed = false;
  view.draw (r, line, now, camera, 0xb05000, {});
  MOPPE_CHECK (r.expanded > 0);
}

MOPPE_TEST (bus_at_matches_where_and_headless_bus_rider_omits_head) {
  BusStop first, second;
  first.name = "A";
  first.along = 0.0f * u::m;
  second.name = "B";
  second.along = 400.0f * u::m;
  const BusLine line (bus_test_loop (), { first, second });
  const play_time_t now = play_time (42.5);
  const std::vector<BusPose> all = line.where (now);
  MOPPE_CHECK (all.size () == line.buses ());
  for (std::size_t k = 0; k < all.size (); ++k) {
    const std::optional<BusPose> one = line.bus_at (k, now);
    MOPPE_CHECK (one.has_value ());
    MOPPE_CHECK (one->along == all[k].along);
    MOPPE_CHECK (one->position == all[k].position);
    MOPPE_CHECK (one->speed == all[k].speed);
  }
  MOPPE_CHECK (!line.bus_at (line.buses (), now).has_value ());

  CarModel model {};
  model.steering_ratio = 1.0f * scale_factor[one];
  model.steering_column = displacement (Vec3 (0, 1, 0));
  model.seat_passenger = displacement (Vec3 (0.5f, 0.8f, 1.0f));
  model.footrest_left = displacement (Vec3 (0.62f, 0.3f, 1.45f));
  model.footrest_right = displacement (Vec3 (0.38f, 0.3f, 1.45f));
  model.knee_ahead = 0.5f * scale_factor[one];
  model.knee_out = 0.15f * scale_factor[one];
  const CarPose pose { .position = position (Vec3 (0, 0, 0)),
                       .forward = unit_direction (Vec3 (0, 0, 1)),
                       .up = unit_direction (Vec3 (0, 1, 0)) };
  render::DrawList full_dl, headless_dl;
  seat_car_passenger (
    full_dl, pose, model, Outfit::blue_jacket, nullptr, false);
  seat_car_passenger (
    headless_dl, pose, model, Outfit::blue_jacket, nullptr, true);
  MOPPE_CHECK (!headless_dl.empty ());
  MOPPE_CHECK (headless_dl.vertices ().size () < full_dl.vertices ().size ());

  // Stops beyond loop length wrap cleanly and NaN along returns finite origin.
  BusStop wrapped;
  wrapped.name = "Past";
  wrapped.along = 1400.0f * u::m;
  const BusLine wrapped_line (bus_test_loop (), { first, wrapped });
  MOPPE_CHECK (std::isfinite (seconds_value (wrapped_line.round_trip ())));
  MOPPE_CHECK (wrapped_line.round_trip () > seconds_t::zero ());
  const position_t nan_pt =
    wrapped_line.point (std::numeric_limits<float>::quiet_NaN () * u::m);
  MOPPE_CHECK (std::isfinite (position_value (nan_pt)[0]));

  // Infinite loop geometry yields an empty line, and NaN stops are dropped.
  terrain::Road inf_loop = bus_test_loop ();
  inf_loop.points[1] =
    plan_position (std::numeric_limits<float>::infinity () * u::m, 0.0f * u::m);
  const BusLine bad_line (inf_loop, { first });
  MOPPE_CHECK (bad_line.empty ());

  BusStop nan_stop;
  nan_stop.name = "Bad";
  nan_stop.along = std::numeric_limits<float>::quiet_NaN () * u::m;
  const BusLine filtered_line (bus_test_loop (), { first, nan_stop, second });
  MOPPE_CHECK (!filtered_line.empty ());
  MOPPE_CHECK (filtered_line.stops ().size () == 2);
}

MOPPE_TEST (bus_line_stitches_route_graph_highway_cycle_and_shelter_lanterns) {
  terrain::RoadNetwork net;
  const auto make_edge = [] (plan_position_t a, plan_position_t b) {
    terrain::Road r;
    r.kind = terrain::Road::Kind::Road;
    r.tier = terrain::WayTier::Highway;
    r.loop = false;
    constexpr int steps = 20;
    for (int i = 0; i <= steps; ++i) {
      const auto f = static_cast<float> (i) / static_cast<float> (steps);
      r.points.push_back (a + (b - a) * f);
      r.heights.push_back (terrain::surface_elevation_point (50.0f * u::m));
    }
    return r;
  };
  const plan_position_t p0 = plan_position (200.0f * u::m, 200.0f * u::m);
  const plan_position_t p1 = plan_position (1400.0f * u::m, 200.0f * u::m);
  const plan_position_t p2 = plan_position (1400.0f * u::m, 1400.0f * u::m);
  const plan_position_t p3 = plan_position (200.0f * u::m, 1400.0f * u::m);
  net.roads.push_back (make_edge (p0, p1));
  net.roads.push_back (make_edge (p1, p2));
  net.roads.push_back (make_edge (p2, p3));
  // A short, reversed link is the only way back to the first junction.
  const auto corner = p0 + plan_displacement (0.0f * u::m, 30.0f * u::m);
  net.roads.push_back (make_edge (p3, corner));
  net.roads.push_back (make_edge (p0, corner));
  net.places.push_back (
    { .kind = terrain::RoadPlace::Kind::Trailhead, .at = p0 });
  net.places.push_back (
    { .kind = terrain::RoadPlace::Kind::Landing, .at = p2 });
  const std::vector<std::string> names { "Eksund", "Tallhagen" };
  const PlaceGround ground {
    .ground =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (50.0f * u::m);
      },
    .water =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (10.0f * u::m);
      },
    .sea = [] (plan_position_t) { return false; },
    .current =
      [] (plan_position_t) {
        return Vec3 () * terrain::water_velocity[u::m / u::s];
      },
    .period = plan_extent (4000.0f * u::m, 4000.0f * u::m),
  };
  PlacesPlan places;
  places.period = ground.period;
  const BusLine line = plan_bus_line (net, names, places, ground, 77u);
  MOPPE_CHECK (!line.empty ());
  MOPPE_CHECK (abs (line.length () - 4800.0f * u::m) < 0.1f * u::m);
  MOPPE_CHECK (line.stops ().size () >= 2);

  test::RecordingRenderer renderer;
  BusView view;
  view.rebuild (renderer, line, ground.period);
  MOPPE_CHECK (!view.shelter_lanterns ().empty ());
  mov::TrunkField field;
  field.set_trunks ({}, ground.period);
  field.append_boxes (bus_stop_colliders (line));
  for (const auto& stop : line.stops ()) {
    if (!stop.shelter)
      continue;
    const auto foot = position (terrain::torus_position_value (*stop.shelter));
    field.focus (foot);
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const auto road = unit_direction (
      cross (direction_value (up), direction_value (stop.forward)));
    const auto hits = [&] (meters_t height, displacement_t ray) {
      return field.cast_mover (
               foot + as_move (along (up, height)), {}, {}, .04f * u::m, ray) <
             1.f * proportion[one];
    };
    // Through the open front and side light, but not the apron, back or roof.
    MOPPE_CHECK (!hits (1.4f * u::m, along (road, 1.f * u::m)));
    MOPPE_CHECK (!hits (1.4f * u::m, along (stop.forward, 2.f * u::m)));
    MOPPE_CHECK (hits (.6f * u::m, along (stop.forward, 2.f * u::m)));
    MOPPE_CHECK (hits (1.4f * u::m, along (road, -1.f * u::m)));
    MOPPE_CHECK (hits (1.4f * u::m, along (up, 1.2f * u::m)));
  }
  view.draw_glows (renderer,
                   position (Vec3 (200.0f, 52.0f, 210.0f)),
                   0.18f * proportion[one],
                   12.0f * u::s);
}
