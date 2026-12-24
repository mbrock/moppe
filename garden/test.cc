#include "christmas.hh"
#include "layouts.hh"
#include "levels.hh"
#include "orchard.hh"
#include "person.hh"
#include "planting.hh"
#include "plot.hh"
#include "print.hh"
#include "print_site.hh"
#include "projects.hh"
#include "soil.hh"
#include "structures.hh"
#include "test_project.hh"
#include "turf.hh"
#include "view.hh"
#include "wheel.hh"
#include "yard.hh"

#include <moppe/environment.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/lawn.hh>
#include <moppe/shared/point_tap.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>

namespace moppe::garden {
  namespace {
    using u::m;
    Survey fixture () {
      Survey s;
      s.source.kalna = true;
      s.source.grids = { "plot" };
      s.latitude = 56.95f * u::deg;
      s.longitude = 24.1f * u::deg;
      s.parcel = Parcel ({ plan_position (-10, -20),
                           plan_position (10, -20),
                           plan_position (10, 20),
                           plan_position (-10, 20) },
                         plan_position (0, 20));
      s.ground.push_back ({ plan_position (-128, -128),
                            1.f * m,
                            257,
                            257,
                            std::vector<float> (257 * 257) });
      load_fittings (s);
      return s;
    }

    MOPPE_TEST (the_toast_requires_a_lounge_and_can_be_replayed) {
      ScratchLayouts files;
      Survey site;
      site.directory = files.directory;
      const auto frame =
        spatial::PlanFrame::rotated (plan_position (7, 9), 90.f * u::deg);
      site.interior.floor = Platform { { frame, 10.f * m, 8.f * m }, 2.f * m };
      MOPPE_CHECK (!Christmas::load (site));
      std::ofstream (files.directory / "jul.txt") << "6 0";
      MOPPE_CHECK (!Christmas::load (site));
      std::ofstream (files.directory / "jul.txt") << "-1 0";
      auto scene = Christmas::load (site);
      MOPPE_CHECK (scene && !scene->playing && !scene->toasted);
      MOPPE_CHECK (!scene->outings);
      MOPPE_CHECK (plan (scene->lounge.at) == plan_position (7, 8));
      scene->advance (14.f * u::s);
      scene->start ();
      scene->advance (Christmas::clink);
      MOPPE_CHECK (scene->playing && !scene->toasted);
      scene->advance (Christmas::end - Christmas::clink);
      MOPPE_CHECK (!scene->playing && scene->toasted);
      scene->start ();
      MOPPE_CHECK (scene->playing && scene->time == seconds_t {});
      scene->finish ();
      MOPPE_CHECK (!scene->playing);
    }

    MOPPE_TEST (parking_places_use_survey_axes_not_the_lounge_frame) {
      ScratchLayouts files;
      auto site = fixture ();
      site.directory = files.directory;
      const auto frame =
        spatial::PlanFrame::rotated (plan_position (7, 9), 90.f * u::deg);
      site.interior.floor = Platform { { frame, 10.f * m, 8.f * m }, 2.f * m };
      std::ofstream (files.directory / "jul.txt") << "-1 0";
      std::ofstream (files.directory / "rides.txt")
        << "4 7 90\n8 6 180\n-35 28 15\n";
      const auto scene = Christmas::load (site);
      MOPPE_CHECK (scene && scene->outings);
      MOPPE_CHECK (scene->rides[int (Ride::car)].at == plan_position (4, 7));
      MOPPE_CHECK (scene->rides[int (Ride::bike)].heading == 180.f * u::deg);
      MOPPE_CHECK (scene->rides[int (Ride::horse)].at ==
                   plan_position (-35, 28));
    }

    MOPPE_TEST (marcel_sits_up_then_takes_alternating_steps_to_the_shelf) {
      Christmas scene;
      scene.start ();
      const auto nap = scene.sofa_pose ({});
      MOPPE_CHECK (y_of (nap.head) < 1.f * m);
      MOPPE_CHECK (y_of (nap.ankle[0]) > .4f * m);
      scene.advance (.88f * u::s);
      const auto seated = scene.sofa_pose (scene.time);
      MOPPE_CHECK (y_of (seated.head) > 1.1f * m);
      MOPPE_CHECK (y_of (seated.pelvis) < .75f * m);
      bool swung[2] {};
      for (int i = 0; i < 180; ++i) {
        scene.advance ((1.f / 60) * u::s);
        if (scene.time < 1.8f * u::s || scene.time > 3.5f * u::s)
          continue;
        const auto body = scene.sofa_pose (scene.time);
        for (int side : { 0, 1 })
          if (y_of (body.ankle[side]) > .14f * m &&
              y_of (body.ankle[1 - side]) < .11f * m)
            swung[side] = true;
      }
      MOPPE_CHECK (swung[0] && swung[1]);
      scene.advance (.4f * u::s);
      for (const auto& ankle : scene.sofa_pose (scene.time).ankle)
        MOPPE_CHECK (y_of (ankle) < .11f * m);
    }

    MOPPE_TEST (garden_wheel_returns_to_the_chosen_bed_on_a_short_page) {
      GardenWheel beds;
      for (int i = 0; i < 8; ++i) {
        GardenWheel bed;
        bed.add (Icon::sprout, "Sow", Action::sow, 2).bed =
          plan_position (i, 3);
        beds.branch (Icon::sprout, std::to_string (i), std::move (bed));
      }
      MOPPE_CHECK (beds.question ().size () == 8);
      MOPPE_CHECK (beds.question ()[6].label == "More");
      beds.open (6);
      beds.open (1);
      MOPPE_CHECK (beds.question ()[0].bed == plan_position (7, 3));
      beds.back ();
      MOPPE_CHECK (beds.focus () == 1);
      MOPPE_CHECK (beds.question ()[beds.focus ()].label == "7");
      MOPPE_CHECK (beds.question ()[2].label == "First page");
      beds.open (2);
      MOPPE_CHECK (beds.question ()[beds.focus ()].label == "0");
      beds.back ();
      MOPPE_CHECK (beds.question ().empty ());
    }

    MOPPE_TEST (garden_rejects_an_undefined_location_before_placement) {
      auto s = fixture ();
      auto bed = Proposal::make (Kind::bed, plan_position (0, 0));
      MOPPE_CHECK (bed.fits (s));
      bed.at = plan_position (std::numeric_limits<float>::quiet_NaN (), 0);
      MOPPE_CHECK (!bed.fits (s));
      bed.at = plan_position (0, std::numeric_limits<float>::infinity ());
      MOPPE_CHECK (!bed.fits (s));
    }

    MOPPE_TEST (garden_gate_is_one_opening_even_across_a_split_edge) {
      auto s = fixture ();
      auto corners = s.parcel.corners ();
      // The measured pivot is 80 cm behind a subdivision in the fence.
      corners.emplace (corners.begin (), plan_position (-10, 0));
      for (bool reverse : { false, true }) {
        if (reverse)
          std::ranges::reverse (corners);
        s.parcel = Parcel (corners, plan_position (-10.8f, .4f));
        meters_t span {};
        for (auto edge : s.parcel.boundary ())
          span += length (edge.b - edge.a);
        MOPPE_CHECK_NEAR (meters_value (span), 120.f - 3.04f, .0001f);
        MOPPE_CHECK (s.parcel.area () == 800 * u::m2);
        MOPPE_CHECK (s.clear (plan_position (-10, -.7f), .4f * m));
        MOPPE_CHECK (!s.clear (plan_position (-10, -1), .4f * m));
        MOPPE_CHECK (!s.clear (plan_position (-10, 1.8f), .4f * m));
        Access paths;
        paths.layout (s, {});
        MOPPE_CHECK (paths.measure (s.parcel.gate ()));
        MOPPE_CHECK (paths.to (plan_position (5, 5)).has_value ());
      }
    }

    Arrival finish (Gardener& g) {
      auto budget = 30 * 24;
      Arrival result;
      while (g.busy () && budget-- && !result.placed && !result.blocked)
        result = g.advance ((1.f / 24) * u::s, {});
      MOPPE_CHECK (!g.busy ());
      return result;
    }

    Survey walking_site () {
      auto s = fixture ();
      s.source.kalna = false;
      s.walls.clear ();
      s.fittings.clear ();
      s.platforms.clear ();
      s.yard = {};
      return s;
    }

    std::array<game::SiteFrame, 3> parking (const Survey& site) {
      return { game::SiteFrame { site.on_ground (plan_position (0, 8)) },
               game::SiteFrame { site.on_ground (plan_position (5, 8)),
                                 unit_direction (Vec3 (1, 0, 0)) },
               game::SiteFrame { site.on_ground (plan_position (-5, 8)) } };
    }

    MOPPE_TEST (gardener_walks_around_parked_rides_to_their_far_sides) {
      auto site = walking_site ();
      auto rides = parking (site);
      Gardener g (site);
      g.load (plan_position (0, 4), {}, {});
      g.parked (rides);
      g.proposals ({});
      for (auto ride : { Ride::car, Ride::bike, Ride::horse }) {
        const auto frame = rides[int (ride)].ground ();
        const auto side = ride == Ride::car ? 1.52f * m : 1.f * m;
        MOPPE_CHECK (!g.walk (frame.at));
        MOPPE_CHECK (!g.step_off (frame.world ({}, 1.f * m), {}));
        MOPPE_CHECK (g.step_off (frame.world (-side, {}), {}));
        const auto target = frame.world (side, {});
        MOPPE_CHECK (g.walk (target));
        MOPPE_CHECK (g.route ().empty ()); // No straight shortcut.
        MOPPE_CHECK (!finish (g).blocked);
        MOPPE_CHECK (length (plan (g.feet ()) - target) < .27f * m);
        g.parked (rides, ride);
        for (const auto& other : rides)
          if (plan (other.at) != frame.at)
            MOPPE_CHECK (!g.walk (plan (other.at)));
        MOPPE_CHECK (g.walk (frame.at));
        MOPPE_CHECK (g.route ().size () == 1);
        g.cancel ();
        g.parked (rides);
        MOPPE_CHECK (!g.step_off (frame.at, {}));
      }

      const auto old = rides[0].ground ();
      rides[0].at = site.on_ground (plan_position (0, 14));
      g.parked (rides);
      MOPPE_CHECK (!g.walk (plan (rides[0].at)));
      MOPPE_CHECK (g.step_off (old.world (-2.f * m, {}), {}));
      MOPPE_CHECK (g.walk (old.at));
      MOPPE_CHECK (g.route ().size () == 1);
      MOPPE_CHECK (!finish (g).blocked);
      g.load (plan (rides[0].at), {}, {});
      MOPPE_CHECK (plan (g.feet ()) == plan (rides[0].at));
    }

    MOPPE_TEST (garden_second_tap_hurries_along_the_original_route) {
      auto plot = walking_site ();
      using u::pt;
      using u::s;
      game::PointTap first { 1.f * s, 9.f * pt, 5.f * pt };
      game::PointTap next { 1.25f * s, 19.f * pt, 5.f * pt };
      MOPPE_CHECK (!game::PointTap {}.repeated (first, false));
      MOPPE_CHECK (first.repeated (next, false));
      next.x += 10.f * pt;
      MOPPE_CHECK (!first.repeated (next, false));
      MOPPE_CHECK (first.repeated (next, true));
      next.time += .2f * s;
      MOPPE_CHECK (!first.repeated (next, true));
      Gardener g (plot);
      auto start = plan_position (0, 10);
      auto travel = [&] (bool run) {
        g.load (start, {}, {});
        MOPPE_CHECK (!g.hurry ());
        MOPPE_CHECK (g.walk (plan_position (0, -6)));
        const auto dest = g.goal ();
        if (run)
          MOPPE_CHECK (g.hurry ());
        for (int i = 0; i < 12; ++i)
          g.advance (.1f * u::s, {});
        MOPPE_CHECK (dest == g.goal ());
        return length (plan (g.feet ()) - start);
      };
      auto walk = travel (false);
      MOPPE_CHECK (walk > 1.f * m);
      MOPPE_CHECK (travel (true) > walk * 1.4f);
    }

    MOPPE_TEST (garden_door_and_stair_keep_the_two_floors_separate) {
      auto site = walking_site ();
      auto& home = site.interior;
      home.floor =
        Platform { { spatial::PlanFrame::rotated (plan_position (0, -3), {}),
                     8.f * m,
                     6.f * m },
                   {} };
      site.platforms.push_back (*home.floor);
      home.loft = Platform { home.floor->area, 2.9f * m };
      home.doors.push_back (
        { { plan_position (-.55f, 0), plan_position (.55f, 0) },
          {},
          2.08f * m,
          -1.62f * u::rad,
          1,
          "Hall" });
      home.stairs =
        Stairs { plan_position (0, -2),
                 plan_position (1, -2),
                 { { plan_position (-1, -4), plan_position (1, -4) },
                   2.f * m,
                   {},
                   2.9f * m } };
      auto eye = at_height (plan_position (0, 4), 1.5f * m);
      auto ray = unit_direction (Vec3 (0, 0, -1));
      Gardener g (site);
      g.load (plan (eye), {}, {});
      g.parked (parking (site));
      MOPPE_CHECK (!g.indoors ());
      MOPPE_CHECK (g.door_hit (eye, ray) == 0);
      MOPPE_CHECK (g.enter (0, true));
      MOPPE_CHECK (!finish (g).blocked);
      MOPPE_CHECK (g.indoors () && g.cutaway () && g.doors ()[0].open);
      MOPPE_CHECK (!g.door_hit (eye, ray));
      MOPPE_CHECK (g.stairs ());
      for (int i = 0; i < 50 && !g.climbing (); ++i)
        g.advance (.1f * u::s, {});
      MOPPE_CHECK (g.climbing ());
      g.advance (.15f * u::s, {});
      g.cancel ();
      MOPPE_CHECK (!g.walk (plan (eye)));
      for (int i = 0; i < 20; ++i)
        g.advance (.1f * u::s, {});
      // A click in flight cannot leave a walker in midair.
      MOPPE_CHECK (g.climbing () && y_of (g.feet ()) > 1.f * m &&
                   y_of (g.feet ()) < 1.8f * m);
      MOPPE_CHECK (!finish (g).blocked && g.upstairs ());
      MOPPE_CHECK (!g.enter (0, true));
      MOPPE_CHECK (!g.walk (plan (eye)));
      MOPPE_CHECK (abs (y_of (g.feet ()) - home.loft->top) < .1f * m);
      MOPPE_CHECK (g.stairs ());
      MOPPE_CHECK (!finish (g).blocked && !g.upstairs ());
      MOPPE_CHECK (g.enter (0, true));
      MOPPE_CHECK (!finish (g).blocked && !g.indoors ());
      MOPPE_CHECK (g.enter (0, false));
      MOPPE_CHECK (!finish (g).blocked && !g.doors ()[0].open);
      MOPPE_CHECK (g.door_hit (eye, ray) == 0);
      MOPPE_CHECK (!g.walk (plan_position (0, 8)));
    }

    MOPPE_TEST (garden_drag_sizes_runs_and_oriented_footprints) {
      auto s = fixture ();
      auto from = plan_position (-4.02f, -3.1f);
      auto to = plan_position (-.93f, 1.07f);
      auto path = Proposal::make (Kind::path, from);
      auto run = path.stretched (from, to, true);
      MOPPE_CHECK (run.width == 5 * m && run.depth == path.depth);
      MOPPE_CHECK (length (run.point (-.5f, 0) - plan_position (-4, -3)) <
                   .001f * m);
      MOPPE_CHECK (length (run.point (.5f, 0) - plan_position (-1, 1)) <
                   .001f * m);
      auto bed = Proposal::make (Kind::bed, from);
      bed.angle = 90 * u::deg;
      bed.crop = Crop::tomatoes;
      bed.label = "West";
      auto patch = bed.stretched (from, to, true);
      MOPPE_CHECK_NEAR (meters_value (patch.width), 4, .0001f);
      MOPPE_CHECK_NEAR (meters_value (patch.depth), 3, .0001f);
      MOPPE_CHECK (patch.at == plan_position (-2.5f, -1));
      MOPPE_CHECK (patch.angle == bed.angle && patch.crop == bed.crop &&
                   patch.label == bed.label);
      Plan design { { patch } };
      MOPPE_CHECK (!design.conflict (s, patch).empty ());
      MOPPE_CHECK (design.conflict (s, patch, 0).empty ());
      MOPPE_CHECK (!design.accepts (s, bed.stretched (to, to, true)));
      auto moved = patch.placed (plan_position (5.88f, 8.19f), true);
      MOPPE_CHECK (moved.at == plan_position (6, 8.25f));
      MOPPE_CHECK (design.accepts (s, moved));
      MOPPE_CHECK (design.items[0].at == patch.at);
      auto tree = Proposal::make (Kind::fruit, from);
      auto shifted = tree.stretched (from, to, false);
      MOPPE_CHECK (shifted.at == to && shifted.width == tree.width);
    }

    MOPPE_TEST (garden_handles_keep_the_opposite_anchor_and_item_details) {
      auto house = Proposal::make (Kind::house, plan_position (5, 4));
      house.angle = 32.f * u::deg;
      house.label = "North";
      auto press = plan_position (10, 4);
      auto move = plan_position (12, 6);
      auto a = house.outline ().corners ();
      for (int i = 0; i < 4; ++i) {
        auto resized =
          dragged (house, Grip (int (Grip::corner0) + i), press, move, false);
        auto b = resized.outline ().corners ();
        MOPPE_CHECK (length ((b[i] - a[i]) - (move - press)) < .0001f * m);
        MOPPE_CHECK (length (b[(i + 2) % 4] - a[(i + 2) % 4]) < .0001f * m);
        MOPPE_CHECK (resized.angle == house.angle &&
                     resized.rise == house.rise);
        MOPPE_CHECK (resized.label == house.label);
      }
      auto end = plan_position (5, 9);
      auto turned = dragged (house, Grip::rotate, press, end, false);
      MOPPE_CHECK (turned.angle == 122.f * u::deg && turned.at == house.at);
      auto snapped = dragged (house, Grip::rotate, press, end, true);
      MOPPE_CHECK (snapped.angle == 120.f * u::deg);
      auto run = Proposal::make (Kind::fence, plan_position (3.17f, 4.65f));
      auto longer = dragged (run, Grip::start, press, end, true);
      auto intended = run.placed (run.point (-.5f, 0) + (end - press), true).at;
      MOPPE_CHECK (length (longer.point (-.5f, 0) - intended) < .001f * m);
      MOPPE_CHECK (length (longer.point (.5f, 0) - run.point (.5f, 0)) <
                   .001f * m);
      MOPPE_CHECK (longer.depth == run.depth);
      auto apple = Proposal::make (Kind::fruit, house.at);
      auto grown =
        dragged (apple, Grip::spread, press, plan_position (12, 4), false);
      MOPPE_CHECK (grown.at == house.at && grown.width == 8 * m &&
                   grown.depth == 8 * m);
    }

    MOPPE_TEST (garden_routes_around_hedges_and_to_bed_edges) {
      auto s = fixture ();
      auto a = plan_position (0, 5), b = plan_position (0, -5);
      auto strip = Proposal::make (Kind::clover, plan_position (0, 0));
      strip.width = 12.f * m;
      strip.depth = 1.f * m;
      Access paths;
      paths.layout (s, { { strip } });
      MOPPE_CHECK (paths.measure (a));
      auto direct = paths.to (b);
      MOPPE_CHECK (direct && direct->distance == 10.f * m);
      MOPPE_CHECK (direct->line.size () == 2 && direct->climb == meters_t {});
      strip.kind = Kind::hedge;
      paths.layout (s, { { strip } });
      MOPPE_CHECK (!paths.start () && !paths.to (b));
      MOPPE_CHECK (paths.measure (a));
      auto around = paths.to (b), edge = paths.to (strip.at, &strip);
      MOPPE_CHECK (around && around->distance > 16.f * m);
      MOPPE_CHECK (edge && edge->edge && edge->distance < 4.5f * m);
      MOPPE_CHECK (!strip.contains (edge->line.back ()));
      // Only a bed's far side is open. The walk must end beyond it.
      auto bed = Proposal::make (Kind::bed, plan_position (0, 0));
      bed.width = 3.f * m;
      bed.depth = 1.f * m;
      s.walls = { { plan_position (-2.5f, 1.1f), plan_position (2.5f, 1.1f) },
                  { plan_position (-2.f, -1.6f), plan_position (-2.f, 1.1f) },
                  { plan_position (2.f, -1.6f), plan_position (2.f, 1.1f) } };
      paths.layout (s, { { bed } });
      MOPPE_CHECK (paths.measure (a));
      auto rear = paths.to (bed.at, &bed);
      MOPPE_CHECK (rear && z_of (rear->line.back ()) < -.8f * m);
      MOPPE_CHECK (rear->distance > 8.f * m);
    }

    MOPPE_TEST (garden_routes_respect_enclosures_and_gain) {
      auto s = fixture ();
      auto a = plan_position (0, 5), b = plan_position (0, -5);
      s.walls.push_back ({ plan_position (-10, 0), plan_position (10, 0) });
      Access paths;
      paths.layout (s, {});
      MOPPE_CHECK (paths.measure (a) && !paths.to (b));
      MOPPE_CHECK (paths.measure (b) && !paths.to (a));
      MOPPE_CHECK (!paths.measure (plan_position (12, 0)) && !paths.start ());
      s.walls.clear ();
      auto& grid = s.ground.front ();
      for (int j = 0; j < grid.height; ++j)
        for (int i = 0; i < grid.width; ++i)
          grid.samples[j * grid.width + i] = .15f * j;
      paths.layout (s, {});
      MOPPE_CHECK (paths.measure (b));
      auto up = paths.to (a);
      MOPPE_CHECK (up && abs (up->climb - 1.5f * m) < .001f * m);
      MOPPE_CHECK (up->distance > 10.f * m && up->distance < 10.15f * m);
      MOPPE_CHECK (paths.measure (a));
      auto down = paths.to (b);
      MOPPE_CHECK (down && down->climb == meters_t {});
    }

    MOPPE_TEST (garden_routes_between_real_access_points) {
      auto path = environment ("MOPPE_GARDEN_TEST_SITE");
      if (!path)
        return;
      auto s = Survey::load (path);
      Shade world;
      world.surroundings (s);
      yard (s, world, nullptr);
      Access paths;
      paths.layout (s, {});
      for (auto from : { Station::gate,
                         Station::store,
                         Station::tap_c,
                         Station::tap_a,
                         Station::tap_b }) {
        MOPPE_CHECK (paths.measure (Start { from }.point (s, s.yard.water)));
        auto trip = paths.to (s.parcel.gate ());
        MOPPE_CHECK (trip && trip->distance < 95.f * m);
        std::cerr << name (from, s.yard.water.service) << " to gate "
                  << meters_value (trip->distance) << " m\n";
      }
    }

    MOPPE_TEST (garden_walks_into_tunnel_and_avoids_hot_metal) {
      auto path = environment ("MOPPE_GARDEN_TEST_SITE");
      if (!path)
        return;
      auto s = Survey::load (path);
      if (!s.places.contains ("terrace"))
        return;
      Shade world;
      yard (s, world, nullptr);
      world.index ();
      const auto grill = plan_position (8.67f, -23.49f);
      const auto table = plan_position (2.31f, -26.69f);
      const auto inside = plan_position (7.12f, -29.04f);
      auto down = unit_direction (Vec3 (0, -1, 0));
      for (auto p : { grill, table }) {
        MOPPE_CHECK (!s.clear (p, .39f * m));
        auto h = world.pick (s.on_ground (p, 1.f * m), down);
        MOPPE_CHECK (h.kind == Block::structure && h.distance < .6f * m);
      }
      MOPPE_CHECK (s.clear (inside, .36f * m));
      Gardener g (s);
      g.load (plan_position (3.3f, -28.82f), {}, {});
      MOPPE_CHECK (g.walk (inside));
      MOPPE_CHECK (!finish (g).blocked);
      MOPPE_CHECK (length (plan (g.feet ()) - inside) < .22f * m);
      MOPPE_CHECK (g.walk (plan_position (3.43f, -27.31f)));
      MOPPE_CHECK (!finish (g).blocked);
    }

    MOPPE_TEST (garden_tank_is_on_the_casting_not_the_tap_table) {
      auto path = environment ("MOPPE_GARDEN_TEST_SITE");
      if (!path)
        return;
      auto s = Survey::load (path);
      if (!s.places.contains ("slabs"))
        return;
      Shade world;
      yard (s, world, nullptr);
      world.index ();
      const auto down = unit_direction (Vec3 (0, -1, 0));
      auto above = [&] (plan_position_t p) {
        const auto h = world.pick (s.on_ground (p, 2.8f * m), down);
        MOPPE_CHECK (h.kind == Block::structure);
        return meters_value (2.8f * m - h.distance);
      };
      // The old IBC over the left side of the table would intercept
      // this ray a metre above the boards. Aim beside the filling hole.
      MOPPE_CHECK_NEAR (above (plan_position (-7.55f, -16.78f)), .864f, .03f);
      MOPPE_CHECK_NEAR (above (plan_position (-7.52f, -18.29f)), 2.06f, .17f);
      MOPPE_CHECK (s.yard.water.installed ());
    }

    MOPPE_TEST (garden_print_geometry_needs_no_new_collision_or_shade_data) {
      auto site = fixture ();
      Shade world;
      const auto prepared = yard (site, world, nullptr);
      MOPPE_CHECK (!prepared.empty () && world.beds ().size () == 4);
      MOPPE_CHECK (!site.walls.empty () && site.yard.water.installed ());
      const auto recovered = yard_meshes (site);
      MOPPE_CHECK (prepared.size () == recovered.size ());
      for (std::size_t i = 0; i < recovered.size (); ++i) {
        const auto& a = prepared[i];
        const auto& b = recovered[i];
        MOPPE_CHECK (a.roof == b.roof && a.leaf == b.leaf);
        MOPPE_CHECK (a.mesh.indices == b.mesh.indices);
        MOPPE_CHECK (a.mesh.vertices.size () == b.mesh.vertices.size ());
        for (std::size_t j = 0; j < a.mesh.vertices.size (); ++j) {
          const auto& x = a.mesh.vertices[j];
          const auto& y = b.mesh.vertices[j];
          MOPPE_CHECK (x.px == y.px && x.py == y.py && x.pz == y.pz);
        }
      }
    }

    MOPPE_TEST (garden_hammock_blocks_the_walk_and_the_sky) {
      auto s = fixture ();
      Shade world;
      yard (s, world, nullptr);
      world.index ();
      const auto centre = plan_position (4.084f, 4.65f);
      auto bed = Proposal::make (Kind::bed, centre);
      MOPPE_CHECK (!bed.on_clear_ground (s));
      auto cover = Proposal::make (Kind::clover, centre);
      MOPPE_CHECK (cover.on_clear_ground (s));
      cover.height = .6f * m;
      MOPPE_CHECK (!cover.on_clear_ground (s));
      const auto sky = unit_direction (Vec3 (0, 1, 0));
      auto hit = world.first (s.on_ground (centre), sky, {});
      MOPPE_CHECK (hit.kind == Block::structure && hit.distance < .4f * m);
      Access paths;
      paths.layout (s, {});
      MOPPE_CHECK (paths.measure (plan_position (1.1f, 4.65f)));
      auto trip = paths.to (plan_position (7.2f, 4.65f));
      MOPPE_CHECK (trip && trip->distance > 8.f * m);
    }

    MOPPE_TEST (garden_water_from_street_through_the_store) {
      namespace hose = game::irrigation;
      using Act = hose::Action;
      const auto* path = environment ("MOPPE_GARDEN_TEST_SITE");
      auto s = path ? Survey::load (path) : fixture ();
      if (!path) {
        s.parcel = Parcel ({ plan_position (-10, -34),
                             plan_position (18, -34),
                             plan_position (18, 33),
                             plan_position (-10, 33) },
                           plan_position (0, 33));
      }
      Shade world, proposed;
      if (path)
        world.surroundings (s);
      yard (s, world, nullptr);
      world.index ();
      Gardener g (s);
      g.load (plan_position (1.1f, 13.2f), {}, {});
      constexpr auto dt = (1.f / 30) * u::s;
      auto advance = [&] (hose::Input aim = {}) {
        const auto result = g.advance (dt, {});
        g.flow (dt, aim, world, proposed);
        return !result.blocked;
      };
      auto visit = [&] (std::optional<Act> act = {}, unsigned tap = 0) {
        for (auto t : g.tasks ()) {
          if (act ? (t.door || t.target.control != hose::Control { *act, tap })
                  : !t.door)
            continue;
          auto ok = g.use (t.id ());
          int frame = 0;
          while (ok && g.busy () && frame++ < 36 * 30)
            ok = advance ();
          if (path || !ok || g.busy ())
            std::cerr << t.label (g.supply ().service) << "  " << frame << "  "
                      << meters_value (x_of (g.feet ())) << " "
                      << meters_value (z_of (g.feet ())) << " to "
                      << meters_value (x_of (t.target.stand)) << " "
                      << meters_value (z_of (t.target.stand)) << "\n";
          return ok && !g.busy ();
        }
        return false;
      };
      MOPPE_CHECK (!visit (Act::take_coil));
      MOPPE_CHECK (!visit (Act::supply_on));
      MOPPE_CHECK (visit (Act::raise_lid));
      MOPPE_CHECK (visit (Act::supply_on) && g.water ().supply_open);
      MOPPE_CHECK (visit (Act::lower_lid));
      MOPPE_CHECK (visit ());
      MOPPE_CHECK (visit (Act::take_coil) && g.water ().carrying ());
      MOPPE_CHECK (visit ());
      MOPPE_CHECK (visit (Act::connect) && g.water ().armed ());
      MOPPE_CHECK (!g.walk (plan_position (0, -32)));
      MOPPE_CHECK (visit (Act::tap_on));
      const auto* bed = world.bed_at (plan (s.yard.beds.at));
      MOPPE_CHECK (bed);
      for (int i = 0; i < 105; ++i)
        MOPPE_CHECK (advance ({ .aim = bed->soil, .spray = i < 90 }));
      const auto& log = g.watering ();
      if (path)
        std::cerr << "Landed " << scalar_value (log.landed / Watering::litre)
                  << ", bed " << scalar_value (log.on (*bed) / Watering::litre)
                  << "\n";
      MOPPE_CHECK (log.in_beds <= log.landed);
      MOPPE_CHECK (log.on (*bed) > .25f * Watering::litre);
      MOPPE_CHECK (visit (Act::tap_off));
      MOPPE_CHECK (visit (Act::disconnect));
      MOPPE_CHECK (visit (Act::connect, 1));
      MOPPE_CHECK (visit (Act::tap_on, 1) && g.water ().armed ());
      MOPPE_CHECK (visit (Act::put_down) && !g.water ().carrying ());
      MOPPE_CHECK (visit (Act::tap_on, 2));
      for (int i = 0; i < 30 * 9; ++i)
        MOPPE_CHECK (advance ());
      MOPPE_CHECK (visit (Act::tap_off, 2));
      MOPPE_CHECK (visit (Act::wash) && g.water ().washed);
      MOPPE_CHECK (visit (Act::drain));
      MOPPE_CHECK (visit (Act::pick_up) && g.water ().armed ());
      MOPPE_CHECK (visit (Act::tap_off, 1));
      MOPPE_CHECK (visit (Act::disconnect, 1));
      MOPPE_CHECK (visit ());
      MOPPE_CHECK (visit (Act::stow));
      MOPPE_CHECK (visit ());
      MOPPE_CHECK (visit (Act::raise_lid));
      MOPPE_CHECK (visit (Act::supply_off));
      MOPPE_CHECK (visit (Act::lower_lid) && !g.water ().supply_open);
    }

    MOPPE_TEST (garden_routes_around_measured_wall) {
      auto s = fixture ();
      s.walls.push_back ({ plan_position (-2, 0), plan_position (2, 0) });
      Gardener g (s);
      g.load (plan_position (0, 4), {}, {});
      MOPPE_CHECK (!g.walk (plan_position (0, 0)));
      MOPPE_CHECK (g.walk (plan_position (0, -4)));
      bool passed = false;
      for (int i = 0; i < 500 && g.busy (); ++i) {
        auto result = g.advance ((1.f / 30) * u::s, {});
        MOPPE_CHECK (!result.blocked);
        if (abs (z_of (g.feet ())) < .18f * m) {
          MOPPE_CHECK (abs (x_of (g.feet ())) >= 2.26f * m);
          passed = true;
        }
      }
      MOPPE_CHECK (passed && !g.busy ());
      MOPPE_CHECK (length (plan (g.feet ()) - plan_position (0, -4)) < .2f * m);
    }

    MOPPE_TEST (garden_tries_another_bed_edge_when_the_nearest_is_enclosed) {
      auto s = walking_site ();
      auto bed = Proposal::make (Kind::bed, plan_position (0, 0));
      bed.width = 3.f * m;
      bed.depth = 2.f * m;
      bed.angle = {};
      // The closest standing spot is free, but inside a fenced pocket.
      auto a = plan_position (-.8f, 1);
      auto b = plan_position (.8f, 1);
      auto c = plan_position (.8f, 2.2f);
      auto d = plan_position (-.8f, 2.2f);
      s.walls = { { a, b }, { b, c }, { c, d }, { d, a } };
      Gardener g (s);
      g.load (plan_position (0, 5), {}, Plan { { bed } });
      MOPPE_CHECK (g.approach (bed));
      MOPPE_CHECK (g.goal () && abs (x_of (*g.goal ())) < .1f * m &&
                   z_of (*g.goal ()) > 1.f * m);
      MOPPE_CHECK (!finish (g).blocked);
      MOPPE_CHECK (abs (x_of (g.feet ())) > 1.f * m);
      MOPPE_CHECK (length (plan (g.feet ()) - bed.at) < 2.8f * m);
      MOPPE_CHECK (!bed.contains (plan (g.feet ())));
    }

    MOPPE_TEST (garden_stops_at_side_before_sowing_once) {
      auto s = fixture ();
      Gardener g (s);
      g.load (plan_position (3, 5), {}, {});
      auto bed = Proposal::make (Kind::bed, plan_position (1, 0));
      MOPPE_CHECK (g.place (bed));
      auto result = finish (g);
      MOPPE_CHECK (result.placed && result.placed->at == bed.at);
      MOPPE_CHECK (!bed.contains (plan (g.feet ())));
      MOPPE_CHECK (length (bed.at - plan (g.feet ())) < 2.1f * m);
      MOPPE_CHECK (g.pose ().pick_age < game::WalkerPose::pick_time);
      for (int i = 0; i < 60; ++i)
        MOPPE_CHECK (!g.advance ((1.f / 60) * u::s, {}).placed);
      g.proposals (Plan { { bed } });
      MOPPE_CHECK (!g.walk (bed.at));
      MOPPE_CHECK (!g.place (bed));
      g.proposals ({});
      MOPPE_CHECK (g.walk (bed.at));
      MOPPE_CHECK (!finish (g).blocked);
    }

    MOPPE_TEST (garden_cancel_or_block_does_not_plant) {
      auto s = fixture ();
      s.walls = { { plan_position (-10, 0), plan_position (10, 0) } };
      Gardener g (s);
      g.load (plan_position (0, 4), {}, {});
      MOPPE_CHECK (
        g.place (Proposal::make (Kind::fruit, plan_position (1, 11))));
      g.cancel ();
      MOPPE_CHECK (!g.busy ());
      MOPPE_CHECK (!g.advance (.1f * u::s, {}).placed);
      MOPPE_CHECK (
        g.place (Proposal::make (Kind::fruit, plan_position (1, -3))));
      auto result = finish (g);
      MOPPE_CHECK (result.blocked && !result.placed);
      MOPPE_CHECK (z_of (g.feet ()) > 0.f * m);
      MOPPE_CHECK (
        !g.place (Proposal::make (Kind::fruit, plan_position (9, 0))));
    }

    MOPPE_TEST (garden_plan_fits_the_parcel_above_the_time_bar) {
      auto s = fixture ();
      View view;
      view.go (s, Mode::plan);
      for (auto v : s.parcel.corners ()) {
        auto point = view.frame (s, 1140, 704).screen (s.on_ground (v));
        MOPPE_CHECK (point && point->z () > 82 && point->z () < 585);
        MOPPE_CHECK (point->x () > 255 && point->x () < 880);
      }
    }

    MOPPE_TEST (garden_panning_and_walking_agree_after_turning) {
      auto s = PlotForm {}.preview ();
      const auto centre = s.parcel.bounds ().centre ();
      for (int angle : { 0, 35, 90, 173, 270 }) {
        for (int right : { 0, 1 }) {
          View view;
          view.go (s, Mode::orbit);
          view.target = centre;
          view.heading = float (angle) * u::deg;
          view.look (display_points (25), display_points (-5));
          const auto old = view.frame (s, 1140, 704);
          view.pan (s, right * m, (1 - right) * m);
          auto point =
            old.screen (s.on_ground (view.target, view.orbit_height));
          MOPPE_CHECK (point &&
                       (right ? point->x () > 570 : point->z () < 352));
          Gardener g (s);
          g.load (centre, view.heading, {});
          // A right turn takes a few strides. Compare the direction of
          // travel after the walker has finished turning.
          auto walk = [&] {
            for (int i = 0; i < 18; ++i)
              g.advance ((1.f / 30) * u::s,
                         { .heading = view.heading,
                           .right = right,
                           .forward = 1 - right });
          };
          walk ();
          const auto from = plan (g.feet ());
          walk ();
          const auto step = plan (g.feet ()) - from;
          const auto pan = view.target - centre;
          MOPPE_CHECK (length (step) > .5f * m);
          MOPPE_CHECK (dot (step, pan) > .999f * length (step) * m);
        }
      }
    }

    MOPPE_TEST (local_plot_fits_between_controls_in_both_orientations) {
      for (auto width : { "5", "200" })
        for (auto depth : { "4", "180" }) {
          auto s = PlotForm { .width = width,
                              .depth = depth,
                              .slope_x = "25",
                              .slope_z = "-20" }
                     .preview ();
          for (auto mode : { Mode::plan, Mode::orbit }) {
            View v;
            v.go (s, mode);
            for (auto [w, h] : { std::pair { 640, 360 },
                                 { 1280, 800 },
                                 { 680, 1100 },
                                 { 2730, 1200 } }) {
              v.fit (s, w, h);
              auto f = v.frame (s, w, h);
              const auto scale =
                panel_scale (f.width, f.height).numerical_value_in (one);
              for (auto p : s.parcel.corners ()) {
                auto q = f.screen (s.on_ground (p));
                MOPPE_CHECK (
                  q && q->x () >= 275 * scale && q->x () <= w - 275 * scale &&
                  q->z () >= 95 * scale && q->z () <= h - 138 * scale);
                auto picked = s.pick (
                  f.eye,
                  f.ray (display_points (q->x ()), display_points (q->z ())));
                MOPPE_CHECK (picked && length (plan (*picked) - p) < .003f * m);
              }
            }
            v.zoom (.75f * scale_factor[one]);
            const auto saved = v.distance;
            v.fit (s, 680, 1100);
            MOPPE_CHECK (v.distance == saved);
          }
        }
    }

    MOPPE_TEST (garden_orbit_can_inspect_a_window_or_lower_shelf) {
      auto s = fixture ();
      View v;
      v.go (s, Mode::orbit);
      v.distance = 2.f * m;
      const auto initial = v.frame (s, 900, 600);
      v.lift (1.84f * m);
      const auto raised = v.frame (s, 900, 600);
      MOPPE_CHECK (plan (initial.eye) == plan (raised.eye));
      MOPPE_CHECK_NEAR (meters_value (y_of (raised.focus)), 2.29f, .001f);
      v.lift (-5.f * m);
      MOPPE_CHECK (v.orbit_height == 0.f * m);
      v.go (s, Mode::walk);
      v.lift (2.f * m);
      MOPPE_CHECK_NEAR (
        meters_value (y_of (v.frame (s, 900, 600).eye)), 1.62f, .001f);
    }

    MOPPE_TEST (garden_eye_and_plan_agree_on_ground) {
      auto s = fixture ();
      for (auto mode : { Mode::garden, Mode::walk, Mode::plan, Mode::orbit }) {
        View view;
        view.go (s, mode);
        auto frame = view.frame (s, 1200, 800);
        auto p = s.on_ground (plan_position (1, 5));
        auto screen = frame.screen (p);
        MOPPE_CHECK (screen.has_value ());
        auto q = s.pick (frame.eye,
                         frame.ray (display_points (screen->x ()),
                                    display_points (screen->z ())));
        MOPPE_CHECK (q.has_value ());
        MOPPE_CHECK (length (plan (*q) - plan (p)) < .005f * m);
      }
    }

    MOPPE_TEST (garden_sun_uses_local_clock_and_obstructions) {
      auto s = fixture ();
      const auto date = date_from ("2026-06-21");
      auto sun = sky_at (s, date, (13.f + 25.f / 60) * si::hour).sun;
      MOPPE_CHECK_NEAR (altitude (sun).numerical_value_in (u::deg), 56.5, .2);
      MOPPE_CHECK_NEAR (azimuth (s, sun).numerical_value_in (u::deg), 180, 1);
      const auto at = s.on_ground (plan_position (0, 0), sensor_height);
      Shade world;
      world.triangle ({ Vec3 (-20, 0, 2), Vec3 (20, 0, 2), Vec3 (0, 20, 2) },
                      Block::building);
      world.index ();
      MOPPE_CHECK (world.first (at, sun, {}).kind == Block::building);
      MOPPE_CHECK (world.lit (at, sun, { .buildings = false }));
      const auto day = SunDay (s, date);
      MOPPE_CHECK (day.at (world, at, {}) < day.daylight ());
      MOPPE_CHECK (day.at (world, at, { .buildings = false }) ==
                   day.daylight ());
      MOPPE_CHECK (!world.lit (at, sky_at (s, date, 1.f * si::hour).sun, {}));
      MOPPE_CHECK (day.daylight () >
                   SunDay (s, date_from ("2026-12-21")).daylight ());
    }

    MOPPE_TEST (garden_year_compares_actual_building_effect) {
      auto s = fixture ();
      auto date = date_from ("2026-06-21");
      auto point = plan_position (0, 0);
      Shade world, empty, proposed;
      const auto wall = [] (float z) {
        return std::array { Vec3 (-20, 0, z),
                            Vec3 (20, 0, z),
                            Vec3 (0, 20, z) };
      };
      world.triangle (wall (2), Block::building);
      world.index ();
      const auto visible = study_light (s, world, empty, point, date, {});
      MOPPE_CHECK (visible.with_city == visible.today.direct ());
      MOPPE_CHECK (visible.with_city < visible.without_city);
      MOPPE_CHECK (visible.today.sky == visible.months[5].sky);
      MOPPE_CHECK (visible.months[5].sky[53] == Block::building);
      MOPPE_CHECK (visible.months[5].sky[0] == Block::night);
      const auto hidden =
        study_light (s, world, empty, point, date, { .buildings = false });
      MOPPE_CHECK (hidden.today.direct () == visible.without_city);
      MOPPE_CHECK (hidden.with_city == visible.with_city);
      MOPPE_CHECK (hidden.months[5].direct () > hidden.months[11].direct ());
      // The hedge is in front of the same building. Removing the latter
      // then makes no difference to the light that reaches the ground.
      proposed.triangle (wall (1), Block::proposal);
      proposed.index ();
      auto blocked = study_light (s, world, proposed, point, date, {});
      MOPPE_CHECK (blocked.today.sky[53] == Block::proposal);
      MOPPE_CHECK (blocked.with_city == blocked.without_city);
      auto diff = study_light (s, world, proposed, point, date, {}, &empty);
      auto reverse = study_light (s, world, empty, point, date, {}, &proposed);
      MOPPE_CHECK (diff.change->today ==
                   blocked.today.direct () - visible.today.direct ());
      MOPPE_CHECK (reverse.change->today == -diff.change->today);
      for (int i = 0; i < 12; ++i)
        MOPPE_CHECK (diff.change->months[i] == -reverse.change->months[i]);
      auto existing =
        study_light (s, world, proposed, point, date, { .proposed = false });
      MOPPE_CHECK (existing.today.sky == visible.today.sky);
    }

    MOPPE_TEST (garden_year_applies_each_months_leaf_cover) {
      auto s = fixture ();
      auto point = plan_position (.62f, 0);
      auto tree = Plan {
        { Proposal::make (Kind::fruit, plan_position (0, 0)) }
      }.shadows (s);
      auto date = date_from ("2024-02-29");
      Shade world;
      auto light = study_light (s, world, tree, point, date, {});
      for (unsigned m = 1; m <= 12; ++m) {
        const auto day = study_date (date, m);
        auto actual = SunDay (s, day);
        MOPPE_CHECK (
          light.months[m - 1].direct () ==
          actual.at (
            world, light.sensor, { .foliage = m >= 5 && m <= 10 }, &tree));
      }
      MOPPE_CHECK (study_date (date, 12) == date_from ("2024-12-21"));
      MOPPE_CHECK (light.today.direct () ==
                   SunDay (s, date).at (world, light.sensor, {}, &tree));
      MOPPE_CHECK (!light.bed);
    }

    MOPPE_TEST (garden_sun_reports_a_range_across_a_bed) {
      auto s = fixture ();
      auto at = plan_position (0, 0);
      auto bed = Proposal::make (Kind::bed, at);
      bed.angle = 12.f * u::deg;
      auto proposed = Plan { { bed } }.shadows (s);
      Shade world;
      world.triangle ({ Vec3 (-2, 0, 1), Vec3 (0, 0, 1), Vec3 (-1, 8, 1) },
                      Block::structure);
      world.index ();
      auto date = date_from ("2026-09-10");
      auto a = study_light (s, world, proposed, at, date, {});
      MOPPE_CHECK (y_of (a.sensor) == bed.height + sensor_height);
      MOPPE_CHECK (a.bed.has_value ());
      MOPPE_CHECK (a.bed->least < a.bed->most);
      MOPPE_CHECK (a.bed->least <= a.today.direct ());
      MOPPE_CHECK (a.today.direct () <= a.bed->most);
      auto old =
        study_light (s, world, proposed, at, date, { .proposed = false });
      MOPPE_CHECK (!old.bed);
      MOPPE_CHECK (y_of (old.sensor) == sensor_height);
    }

    MOPPE_TEST (garden_measures_light_above_raised_soil) {
      auto s = fixture ();
      auto at = plan_position (0, 0);
      auto bed = Proposal::make (Kind::bed, at);
      bed.angle = 12.f * u::deg;
      auto proposed = Plan { { bed } }.shadows (s);
      Shade world;
      auto p = sensor_at (s, world, at, {}, &proposed);
      MOPPE_CHECK (y_of (p) == bed.height + sensor_height);
      const auto day = SunDay (s, date_from ("2026-06-21"));
      MOPPE_CHECK (day.at (world, p, {}, &proposed) == day.daylight ());
      auto ground = sensor_at (s, world, at, { .proposed = false }, &proposed);
      MOPPE_CHECK (y_of (ground) == sensor_height);
      MOPPE_CHECK (day.at (world, ground, {}, &proposed) < day.daylight ());
      auto tree = Plan { { Proposal::make (Kind::fruit, at) } }.shadows (s);
      auto query = s.on_ground (plan_position (.62f, 0), sensor_height);
      auto vertical = unit_direction (Vec3 (0, 1, 0));
      MOPPE_CHECK (!tree.lit (query, vertical, {}));
      MOPPE_CHECK (tree.lit (query, vertical, { .foliage = false }));
    }

    MOPPE_TEST (garden_new_box_and_light_study_share_one_level_surface) {
      auto s = fixture ();
      auto& grid = s.ground.front ();
      for (int j = 0; j < grid.height; ++j)
        for (int i = 0; i < grid.width; ++i)
          grid.samples[j * grid.width + i] = .13f * (i - 128);
      auto bed = Proposal::make (Kind::bed, plan_position (0, 0));
      bed.angle = 12.f * u::deg;
      const auto fill = soil_fill (s, bed);
      MOPPE_CHECK (fill.shallowest < .2f * m && fill.deepest > .45f * m);
      MOPPE_CHECK_NEAR (
        scalar_value (fill.volume / (bed.soil_area () * bed.height)),
        1.f,
        .0001f);
      auto low = bed;
      low.height = .1f * m;
      MOPPE_CHECK (soil_fill (s, low).shallowest < meters_t {});
      low.existing = true;
      MOPPE_CHECK (soil_fill (s, low).volume == cubic_meters_t {});
      auto design = Plan { { bed } }.shadows (s);
      Shade world;
      world.index ();
      auto down = unit_direction (Vec3 (0, -1, 0));
      for (float x : { -.4f, .4f }) {
        const auto at = bed.point (x, .1f);
        const auto p = sensor_at (s, world, at, {}, &design);
        const auto hit = design.pick (p, down);
        MOPPE_CHECK_NEAR (
          meters_value (hit.distance - sensor_height), 0.f, .001f);
        const auto light =
          study_light (s, world, design, at, date_from ("2026-06-21"), {});
        MOPPE_CHECK (light.sensor == p);
        MOPPE_CHECK (y_of (light.sensor) == bed.height + sensor_height);
      }
      render::DrawList dl;
      draw_soil (dl, s, bed);
      MOPPE_CHECK (!dl.empty ());
      for (const auto& v : dl.vertices ())
        MOPPE_CHECK (v.py >= .32f && v.py < .35f);
    }

    MOPPE_TEST (garden_winter_keeps_spruce_shade_but_allows_picking) {
      auto s = fixture ();
      const auto at = s.on_ground (plan_position (0, 0));
      Shade world;
      world.tree (
        { at, 8.f * u::m, 2.f * u::m, 2.f * u::m, .1f * u::m, "spruce" });
      world.index ();
      auto q = s.on_ground (plan_position (.85f, 0), sensor_height);
      auto ray = unit_direction (Vec3 (0, 1, 0));
      Visibility winter { .foliage = false };
      MOPPE_CHECK (world.first (q, ray, winter).kind == Block::leaves);
      MOPPE_CHECK (world.pick (q, ray, winter).kind == Block::clear);
    }

    MOPPE_TEST (garden_keeps_saved_layouts_within_a_concave_parcel) {
      auto s = fixture ();
      s.parcel = Parcel ({ plan_position (0, 0),
                           plan_position (10, 0),
                           plan_position (10, 10),
                           plan_position (7, 10),
                           plan_position (7, 5),
                           plan_position (6.8f, 5),
                           plan_position (6.8f, 10),
                           plan_position (0, 10) },
                         plan_position (1, 0));
      s.parcel.validate ();
      auto bed = Proposal::make (Kind::bed, plan_position (6, 5));
      for (auto p : bed.outline ().corners ())
        MOPPE_CHECK (s.parcel.contains (p));
      MOPPE_CHECK (!bed.fits (s));
      bed.at = plan_position (6, 4);
      MOPPE_CHECK (bed.fits (s));
      bed.angle = 90.f * u::deg;
      bed.at = plan_position (6.3f, 5);
      MOPPE_CHECK (!bed.fits (s));
    }

    MOPPE_TEST (garden_checks_whole_rotated_footprint) {
      auto s = fixture ();
      auto p = Proposal::make (Kind::bed, plan_position (0, 0));
      p.angle = 45.f * u::deg;
      Plan plan;
      MOPPE_CHECK (plan.accepts (s, p));
      s.walls.push_back ({ p.point (.44f, .84f), p.point (.44f, -.7f) });
      MOPPE_CHECK (!plan.accepts (s, p));
      s.walls.clear ();
      auto tree = Proposal::make (Kind::fruit, p.point (-.45f, .47f));
      s.trees.push_back (*tree.tree (s));
      MOPPE_CHECK (!plan.accepts (s, p));
      s.trees.clear ();
      plan.items.push_back (p);
      MOPPE_CHECK (!plan.accepts (s, tree));
      tree.at = p.point (0.f, 1.1f);
      MOPPE_CHECK (plan.accepts (s, tree));
      MOPPE_CHECK (plan.accepts (s, p, 0));
      auto neighbour = p;
      neighbour.angle = 90.f * u::deg;
      neighbour.at = p.point (.64f, -.5f);
      MOPPE_CHECK (!plan.accepts (s, neighbour));
    }

    MOPPE_TEST (garden_tends_only_the_reached_crop_without_editing_the_plan) {
      auto s = fixture ();
      auto p = Proposal::make (Kind::bed, plan_position (0, 0));
      p.crop = Crop::sisters;
      auto other = p;
      other.at = plan_position (-4, 3);
      Plan plan { { p, other } };
      Gardener g (s);
      g.load (plan_position (1, 4), {}, plan);
      MOPPE_CHECK (g.tend (p, Care::water));
      g.cancel ();
      MOPPE_CHECK (g.planting (p.at)->care () == Care::water);
      MOPPE_CHECK (g.tend (p, Care::water));
      auto result = finish (g);
      MOPPE_CHECK (result.tended == Care::water && !result.placed);
      MOPPE_CHECK (!g.tend (p, Care::harvest));
      plan.items[0].mulch = { Covering::straw, .05f * m };
      g.plantings (plan);
      for (int i = 0; i < 800; ++i)
        g.advance (.1f * u::s, {});
      MOPPE_CHECK (g.planting (other.at)->care () == Care::water);
      MOPPE_CHECK (g.tend (plan.items[0], Care::harvest));
      MOPPE_CHECK (finish (g).tended == Care::harvest);
      MOPPE_CHECK (!g.tend (plan.items[0], Care::harvest));
      MOPPE_CHECK_NEAR (
        scalar_value (g.planting (p.at)->moisture / Watering::litre),
        .07f,
        .0001f);
      plan.items[0].crop = Crop::greens;
      g.plantings (plan);
      MOPPE_CHECK (g.planting (p.at)->moisture == cubic_meters_t {});
      MOPPE_CHECK (!g.tend (p, Care::water));
    }

    MOPPE_TEST (garden_sow_the_same_bed_without_adding_a_second_box) {
      auto s = fixture ();
      auto p = Proposal::make (Kind::bed, plan_position (0, 0));
      Plan plan { { p } };
      p.crop = Crop::tomatoes;
      auto scene = plan.shadows (s);
      auto below = unit_direction (Vec3 (0, -1, 0));
      auto eye = s.on_ground (p.at, 2 * m);
      MOPPE_CHECK (scene.first (eye, below, {}).kind == Block::night);
      const auto hit = scene.pick (eye, below);
      MOPPE_CHECK (hit.kind == Block::proposal);
      MOPPE_CHECK_NEAR (meters_value (hit.distance), 1.68f, .0001f);
      Gardener g (s);
      g.load (plan_position (1, 4), {}, plan);
      MOPPE_CHECK (g.place (p, true));
      const auto result = finish (g);
      MOPPE_CHECK (result.sowing && result.placed);
      MOPPE_CHECK (plan.sow (*result.placed) == 0);
      MOPPE_CHECK (plan.items.size () == 1);
      MOPPE_CHECK (plan.items[0].crop == Crop::tomatoes);
      const Bed fixed { s.on_ground (plan_position (-4, 3), .5f * m),
                        1.2f * m,
                        .8f * m,
                        23.f * u::deg };
      auto bed = Proposal::measured (s, fixed);
      MOPPE_CHECK (!plan.accepts (s, bed));
      bed.crop = Crop::greens;
      MOPPE_CHECK (plan.sow (bed) == 1);
      MOPPE_CHECK (plan.items[1].existing);
      bed.crop = Crop::berries;
      MOPPE_CHECK (plan.sow (bed) == 1);
      bed.crop = Crop::soil;
      MOPPE_CHECK (!plan.sow (bed) && plan.items.size () == 1);
    }

    MOPPE_TEST (garden_hedge_turns_with_its_footprint) {
      const auto s = fixture ();
      auto p = Proposal::make (Kind::hedge, plan_position (0, 0));
      p.angle = 90.f * u::deg;
      render::DrawList dl;
      draw_planting (dl, s, p, nullptr);
      float reach = 0;
      for (const auto& v : dl.vertices ()) {
        MOPPE_CHECK (std::isfinite (v.px + v.py + v.pz + v.nx + v.ny + v.nz));
        MOPPE_CHECK (std::abs (v.px) <= .63f && v.py < 1.92f);
        reach = std::max (reach, std::abs (v.pz));
      }
      MOPPE_CHECK (reach > 1.95f && reach < 2.24f);
    }

    MOPPE_TEST (garden_blossom_and_fruit_stay_at_the_leaves) {
      auto s = fixture ();
      render::DrawList leaves;
      leaves.begin (render::Prim::Triangles);
      leaves.vertex (Vec3 (3.4f, 3.1f, 2.f));
      leaves.vertex (Vec3 (3.5f, 3.2f, 2.f));
      leaves.vertex (Vec3 (3.6f, 3.3f, 2.f));
      leaves.end ();
      auto p = Proposal::make (Kind::fruit, plan_position (2, 1));
      auto t = *p.tree (s);
      for (auto kind : { "plum", "fruit", "berry", "maple", "spruce" }) {
        t.kind = kind;
        const auto bare = t.kind == "maple" || t.kind == "spruce";
        render::DrawList bloom, fruit;
        draw_orchard (bloom, fruit, t, leaves);
        for (auto* mesh : { &bloom, &fruit }) {
          MOPPE_CHECK (mesh->empty () == bare);
          for (const auto& v : mesh->vertices ()) {
            MOPPE_CHECK (std::abs (v.px - 3.5f) < .16f &&
                         std::abs (v.py - 3.2f) < .16f &&
                         std::abs (v.pz - 2.f) < .16f);
            MOPPE_CHECK (std::isfinite (v.nx + v.ny + v.nz));
          }
        }
      }
      t.kind = "maple";
      s.trees.push_back (t);
      render::DrawList litter;
      fallen_leaves (litter, s);
      MOPPE_CHECK (!litter.empty ());
      for (const auto& v : litter.vertices ())
        MOPPE_CHECK (v.py > .001f && v.py < .025f);
    }

    MOPPE_TEST (garden_crop_calendar_keeps_the_bed_and_changes_the_plants) {
      auto s = fixture ();
      auto p = Proposal::make (Kind::bed, plan_position (0, 0));
      p.crop = Crop::tomatoes;
      render::DrawList bed;
      draw_planting (bed, s, p, nullptr);
      MOPPE_CHECK (!bed.empty ());
      MOPPE_CHECK (crop_stage (p.crop, 5) == Stage::seedling);
      MOPPE_CHECK (crop_stage (p.crop, 6) == Stage::flowering);
      MOPPE_CHECK (crop_stage (p.crop, 8) == Stage::ripe);
      MOPPE_CHECK (crop_stage (p.crop, 10) == Stage::resting);
      MOPPE_CHECK (crop_stage (Crop::berries, 5) == Stage::flowering);
      MOPPE_CHECK (crop_stage (Crop::berries, 8) == Stage::foliage);
      MOPPE_CHECK (crop_stage (Crop::carrots, 5) == Stage::seedling);
      for (auto crop : crops) {
        p.crop = crop;
        for (auto month : { 1u, 4u, 5u, 6u, 7u, 9u, 12u }) {
          render::DrawList plants;
          auto stage = crop_stage (crop, month);
          if (month == 1 || month == 12 || crop == Crop::soil)
            MOPPE_CHECK (stage == Stage::resting);
          draw_crops (plants, s, p, stage);
          MOPPE_CHECK (plants.empty () == (stage == Stage::resting));
          for (const auto& v : plants.vertices ())
            MOPPE_CHECK (
              std::isfinite (v.px + v.py + v.pz + v.nx + v.ny + v.nz));
        }
      }
    }

    MOPPE_TEST (garden_crop_mesh_is_finite_and_uses_the_bed_height) {
      const auto s = fixture ();
      const auto at = plan_position (1, 4);
      auto p = Proposal::measured (
        s, { s.on_ground (at, .6f * m), 1.2f * m, .8f * m, 0.f * u::deg });
      for (auto crop : crops) {
        p.crop = crop;
        render::DrawList dl;
        draw_crops (dl, s, p, crop_stage (crop, 7));
        MOPPE_CHECK (dl.vertices ().empty () == (crop == Crop::soil));
        for (const auto& v : dl.vertices ()) {
          MOPPE_CHECK (std::isfinite (v.px + v.py + v.pz + v.nx + v.ny + v.nz));
          // Maize tassels reach about 1.95 m above this raised bed.
          auto ceiling = crop == Crop::sisters ? 2.58f : 1.90f;
          MOPPE_CHECK (v.py > .55f && v.py < ceiling);
          MOPPE_CHECK (std::abs (v.px - 1.f) < .84f);
          MOPPE_CHECK (std::abs (v.pz - 4.f) < .71f);
        }
        if (crop == Crop::sisters)
          MOPPE_CHECK (std::ranges::any_of (
            dl.vertices (), [] (auto v) { return v.py > 2.40f; }));
      }
    }

    MOPPE_TEST (garden_plant_layers_and_ground_cover) {
      auto s = fixture ();
      const auto at = plan_position (0, 0);
      auto clover = Proposal::make (Kind::clover, at);
      auto strip = Proposal::make (Kind::meadow, plan_position (-4, 0));
      strip.angle = 34.f * u::deg;
      Plan design;
      MOPPE_CHECK (design.accepts (s, clover));
      design.items.push_back (clover);
      MOPPE_CHECK (design.accepts (s, strip));
      design.items.push_back (strip);
      MOPPE_CHECK (design.accepts (s, Proposal::make (Kind::fruit, at)));
      MOPPE_CHECK (!design.accepts (s, Proposal::make (Kind::bed, at)));
      MOPPE_CHECK (!design.accepts (s, Proposal::make (Kind::path, at)));
      MOPPE_CHECK (!design.accepts (s, clover));
      Gardener g (s);
      g.load (plan_position (0, 5), {}, design);
      MOPPE_CHECK (g.walk (at));
      MOPPE_CHECK (!finish (g).blocked);
      MOPPE_CHECK (length (plan (g.feet ()) - at) < .15f * m);
      auto proposed = design.shadows (s);
      MOPPE_CHECK (
        proposed.first (s.on_ground (at), unit_direction (Vec3 (0, 1, 0)), {})
          .kind == Block::clear);
      for (const auto& p : design.items) {
        using game::lawn::Mix;
        render::DrawList leaves, heads;
        game::lawn::sow (leaves,
                         heads,
                         { p.kind == Kind::clover ? Mix::clover : Mix::meadow,
                           p.at,
                           p.width,
                           p.depth,
                           p.height,
                           p.angle },
                         [&] (auto q) { return s.level (q); });
        for (auto list : { &leaves, &heads }) {
          MOPPE_CHECK (!list->empty ());
          MOPPE_CHECK (list->vertices ().size () < 350000u);
          for (auto& v : list->vertices ()) {
            MOPPE_CHECK (
              std::isfinite (v.px + v.py + v.pz + v.nx + v.ny + v.nz));
            MOPPE_CHECK (v.py > -.04f && v.py < .84f);
          }
        }
      }
    }

    MOPPE_TEST (garden_projects_preview_and_reopen_independent_properties) {
      ScratchLayouts root;
      auto library = root.directory / "Gardens";
      MOPPE_CHECK (projects (library).empty ());
      PlotForm draft;
      draft.name = "Līvas dārzs";
      draft.width = "4,5";
      draft.depth = "200";
      draft.slope_z = "1.5";
      draft.latitude = "-41.31";
      draft.longitude = "174.77";
      draft.clock = "+12";
      draft.north = "-17";
      for (auto side : { PlotForm::Side::south,
                         PlotForm::Side::west,
                         PlotForm::Side::north,
                         PlotForm::Side::east }) {
        draft.gate = side;
        auto s = draft.preview ();
        MOPPE_CHECK (s.parcel.bounds ().width () == 4.5f * m);
        MOPPE_CHECK (s.parcel.bounds ().depth () == 200 * m);
        MOPPE_CHECK (!s.rear);
        MOPPE_CHECK (s.clear (s.spawn (), .4f * m));
        MOPPE_CHECK (s.parcel.contains (s.spawn ()));
        MOPPE_CHECK (length (s.parcel.gate () - s.spawn ()) >= 1.f * m);
        MOPPE_CHECK (s.clock.fixed_offset == 12.f * si::hour);
        MOPPE_CHECK (s.convergence == -17.f * u::deg);
        MOPPE_CHECK_NEAR (
          meters_value (s.level (plan_position (1, 200))), 3.f, .0001f);
      }
      MOPPE_CHECK (!fs::exists (library));
      auto garden = draft.create (library);
      auto reopened = Survey::load (garden.directory);
      MOPPE_CHECK (reopened.name == draft.name);
      MOPPE_CHECK (reopened.plot_id == garden.plot_id);
      MOPPE_CHECK (reopened.parcel.gate () == plan_position (4.5f, 100));
      MOPPE_CHECK (reopened.parcel.corners () ==
                   draft.preview ().parcel.corners ());
      draft.name = "Another house";
      auto other = draft.create (library);
      MOPPE_CHECK (other.plot_id != garden.plot_id);
      std::ofstream (library / "readme") << "Not a property";
      fs::create_directories (library / "Original" / "site");
      std::ofstream (library / "Original" / "site" / "survey.txt")
        << "MOPPE_GARDEN 1";
      const auto list = projects (library);
      MOPPE_CHECK (list.size () == 3);
      MOPPE_CHECK (list[0].folder () == draft.name);
      MOPPE_CHECK (!list[0].measured && list[2].measured);
      MOPPE_CHECK (list[1].site == garden.directory);
    }

    MOPPE_TEST (garden_projects_reject_bad_inputs_before_creating_a_folder) {
      ScratchLayouts root;
      auto library = root.directory / "Gardens";
      auto rejects = [&] (const PlotForm& draft) {
        try {
          draft.create (library);
          return false;
        } catch (const std::exception&) {
          return true;
        }
      };
      for (auto name : { "", "..", "../site", "x/y", "a\nb", "bad." })
        MOPPE_CHECK (rejects (PlotForm { .name = name }));
      for (auto width : { "nan", "hello", "20 m", "3.9", "201", "20\n5" })
        MOPPE_CHECK (rejects (PlotForm { .width = width }));
      MOPPE_CHECK (rejects (PlotForm { .latitude = "90.1" }));
      MOPPE_CHECK (rejects (PlotForm { .clock = "Paris" }));
      MOPPE_CHECK (rejects (PlotForm { .north = "-181" }));
      MOPPE_CHECK (rejects (PlotForm { .slope_x = "26" }));
      MOPPE_CHECK (!fs::exists (library));
      auto s = PlotForm {}.create (library);
      MOPPE_CHECK (rejects (PlotForm { .width = "57" }));
      auto after = Survey::load (s.directory);
      MOPPE_CHECK (after.plot_id == s.plot_id &&
                   after.parcel.corners () == s.parcel.corners ());
      fs::create_directory (library / "Unrelated");
      MOPPE_CHECK (rejects (PlotForm { .name = "Unrelated" }));
      MOPPE_CHECK (fs::is_empty (library / "Unrelated"));
    }

    // Deliberately far from the survey origin and wider than the old
    // fixed plan. A local site should never fall back to city geometry.
    constexpr auto small_plot = R"(MOPPE_PLOT 1
id west-field
name West field
location 46 -72 -5
north 7
slope 2 -1
corner 205 180
corner 270 180
corner 270 210
corner 205 210
gate 212 210
start 212 206
)";

    MOPPE_TEST (local_plot_turf_caches_only_nearby_ground) {
      auto s =
        PlotForm { .width = "200", .depth = "200", .slope_x = "8" }.preview ();
      const auto span = game::lawn::tile_size;
      const auto mid = plan_position (1.5f * span, 1.5f * span);
      auto mesh = plot_land (s, nullptr);
      MOPPE_CHECK (mesh.vertices.size () == s.ground.back ().samples.size ());
      MOPPE_CHECK (mesh.indices.size () == 6 * 180 * 180);
      for (auto v : mesh.vertices)
        MOPPE_CHECK (std::abs (v.py - .08f * v.px) < .001f);
      test::RecordingRenderer r;
      Turf lawn;
      Plan plan;
      lawn.prepare (r, s, &plan, mid);
      auto& baked = r.baked_vertex_counts;
      MOPPE_CHECK (lawn.patches ().size () == 9 && baked.size () == 18);
      auto initial = lawn.patches ().at ({ 1, 1 }).leaves;
      const auto n = baked[8]; // Leaves in the middle tile.
      MOPPE_CHECK (n > 10000 && n < 30000);
      baked.clear ();
      lawn.prepare (r, s, &plan, mid + plan_displacement (1.f * m, {}));
      MOPPE_CHECK (baked.empty ());
      // An entire tile under paving is bare. Hide the plan and all
      // the original tufts and flowers return with the same vertex count.
      auto patio = Proposal::make (Kind::patio, mid);
      patio.width = patio.depth = game::lawn::tile_size;
      plan.items.push_back (patio);
      lawn.changed ();
      lawn.prepare (r, s, &plan, mid);
      MOPPE_CHECK (!lawn.patches ().at ({ 1, 1 }).leaves);
      MOPPE_CHECK (baked.size () < 18);
      lawn.prepare (r, s, nullptr, mid);
      auto restored = lawn.patches ().at ({ 1, 1 }).leaves;
      MOPPE_CHECK (restored && restored != initial);
      MOPPE_CHECK (std::ranges::count (baked, n) > 0);
      baked.clear ();
      lawn.prepare (r, s, nullptr, mid + plan_displacement (span, {}));
      MOPPE_CHECK (lawn.patches ().size () == 9 && baked.size () == 6);
      MOPPE_CHECK (lawn.patches ().at ({ 1, 1 }).leaves == restored);
      plan.items.front ().width = plan.items.front ().depth = 1.f * m;
      baked.clear ();
      lawn.prepare (r, s, &plan, mid);
      MOPPE_CHECK (baked.size () == 8);
      baked.clear ();
      plan.items.front ().label = "Sundial";
      lawn.changed ();
      lawn.prepare (r, s, &plan, mid);
      MOPPE_CHECK (baked.empty ());

      // Change season without moving the camera. A mown lawn under snow
      // has no dry stalks; thawing restores both leaves and flowers.
      lawn.prepare (r, s, &plan, mid, true);
      const auto& winter = lawn.patches ().at ({ 1, 1 });
      MOPPE_CHECK (!winter.leaves && !winter.flowers);
      lawn.prepare (r, s, &plan, mid, false);
      const auto& summer = lawn.patches ().at ({ 1, 1 });
      MOPPE_CHECK (summer.leaves && summer.flowers);
    }

    MOPPE_TEST (local_plot_pick_from_beyond_the_ground) {
      auto s = PlotForm { .width = "200",
                          .depth = "200",
                          .slope_x = "25",
                          .slope_z = "25" }
                 .preview ();
      const auto target = s.on_ground (plan_position (100, 100));
      // A low camera beneath the height of the uphill target.
      auto eye = at_height (plan_position (-200, 100), -20.f * m);
      const auto ray = direction_of (target - eye);
      const auto hit = s.pick (eye, ray);
      MOPPE_CHECK (hit.has_value ());
      MOPPE_CHECK (length (plan (*hit) - plan (target)) < .002f * m);
      MOPPE_CHECK (!s.pick (eye, -ray));
      MOPPE_CHECK (!s.pick (eye, unit_direction (Vec3 (0, -1, 0))));
      MOPPE_CHECK (!s.pick (target, s.ground.front ().plane_normal ()));
    }

    MOPPE_TEST (local_plot_optional_rails_match_walking_shade_and_print) {
      ScratchLayouts root;
      for (bool fenced : { true, false }) {
        PlotForm draft;
        draft.name = fenced ? "Fenced" : "Open";
        draft.fenced = fenced;
        draft.opening = "2,5";
        auto created = draft.create (root.directory);
        auto s = Survey::load (created.directory);
        MOPPE_CHECK (s.has_structures () == fenced);
        MOPPE_CHECK (s.parcel.boundary ().empty () != fenced);
        MOPPE_CHECK (s.clear (plan_position (12.8f, 32), .4f * m));
        MOPPE_CHECK (s.clear (plan_position (13.f, 32), .4f * m) != fenced);
        if (fenced) {
          MOPPE_CHECK (s.parcel.fence ().opening == 2.5f * m);
          MOPPE_CHECK (fixed_structures (s).indices.size () ==
                       s.fixed_surfaces ().size () * 3);
        }
        Shade shade;
        shade.surroundings (s);
        shade.index ();
        const auto across = unit_direction (normalized (Vec3 (0, .003f, 1)));
        for (auto x : { 2.f, 12.f }) {
          auto start = plan_position (x, 31.f);
          auto ray = shade.first (s.on_ground (start, .34f * m), across, {});
          const bool blocked = fenced && x < 10.f;
          MOPPE_CHECK ((ray.kind == Block::building) == blocked);
          Gardener g (s);
          g.load (start, 180.f * u::deg, {});
          for (int i = 0; i < 60; ++i)
            g.advance ((1.f / 30) * u::s,
                       { .heading = 180.f * u::deg, .forward = 1 });
          MOPPE_CHECK ((z_of (plan (g.feet ())) < 32.f * m) == blocked);
        }
      }
      PlotForm narrow;
      narrow.width = "4";
      narrow.opening = "5";
      bool invalid = false;
      try {
        narrow.preview ();
      } catch (const std::invalid_argument&) {
        invalid = true;
      }
      MOPPE_CHECK (invalid);
      narrow.gate = PlotForm::Side::west;
      MOPPE_CHECK (narrow.preview ().parcel.fence ().opening == 5 * m);
    }

    MOPPE_TEST (local_plot_walk_out_of_the_gate_stops_before_the_last_sample) {
      auto s = PlotForm { .slope_x = "20" }.preview ();
      Gardener g (s);
      g.load (s.spawn (), 180.f * u::deg, {});
      for (int i = 0; i < 30 * 30; ++i)
        g.advance ((1.f / 30) * u::s,
                   { .heading = 180.f * u::deg, .forward = 1, .run = true });
      const auto& grid = s.ground.back ();
      const auto end = grid.point (grid.width - 1, grid.height - 1);
      const auto gap = z_of (end) - z_of (plan (g.feet ()));
      MOPPE_CHECK (gap > 1.f * m && gap < 2.f * m);
      MOPPE_CHECK (!g.walk (end));
    }

    MOPPE_TEST (local_plot_is_shared_by_walking_placement_and_light) {
      ScratchLayouts root;
      std::ofstream (root.directory / "plot.txt")
        << small_plot << "building 226 196 8 6 3 2 32 Red cottage\n"
        << "building 239 186 4 3 2 0 -12 Shed\n"
        << "tree 214 192 7 3 2 .17 birch\n";
      auto s = Survey::load (root.directory);
      MOPPE_CHECK (s.name == "West field" && s.plot_id == "west-field");
      MOPPE_CHECK (s.clock.fixed_offset == -5.f * si::hour);
      MOPPE_CHECK (s.parcel.bounds ().width () == 65.f * m);
      MOPPE_CHECK (s.fittings.size () == 2 && s.walls.size () == 8);
      MOPPE_CHECK (s.trees.size () == 1 && s.marks.size () == 2);
      MOPPE_CHECK_NEAR (meters_value (s.level (s.spawn ())), 2.18f, .0001f);
      Shade world;
      MOPPE_CHECK (yard (s, world, nullptr).empty ());
      world.surroundings (s);
      world.index ();
      MOPPE_CHECK (world.beds ().empty () && !s.yard.water.installed ());
      const auto house = plan_position (226, 196);
      const auto up = unit_direction (Vec3 (0, 1, 0));
      auto sensor = s.on_ground (house, .5f * m);
      MOPPE_CHECK (world.first (sensor, up, {}).kind == Block::building);
      MOPPE_CHECK (world.lit (sensor, up, { .buildings = false }));
      const auto day = date_from ("2026-06-21");
      auto sun = sample_day (s, world, day, {}, 1.f * m);
      MOPPE_CHECK (sun.cells.size () == 65 * 30);
      auto bed = Proposal::make (Kind::bed, house);
      MOPPE_CHECK (!bed.on_clear_ground (s));
      bed.at = plan_position (214, 192);
      MOPPE_CHECK (!bed.on_clear_ground (s));
      bed.at = plan_position (220, 202);
      MOPPE_CHECK (bed.on_clear_ground (s));
      Access paths;
      paths.layout (s, {});
      MOPPE_CHECK (paths.measure (s.parcel.gate ()));
      MOPPE_CHECK (paths.to (bed.at) && !paths.to (house));
      Gardener g (s);
      g.load (s.spawn (), {}, {});
      MOPPE_CHECK (!g.walk (house));
      MOPPE_CHECK (g.walk (bed.at) && !finish (g).blocked);
      MOPPE_CHECK (length (plan (g.feet ()) - bed.at) < .15f * m);
      const auto barrel =
        Proposal::make (Kind::barrel, plan_position (239, 191));
      auto c = catchment (s, barrel, {});
      MOPPE_CHECK (c.roof == "Shed" && c.area == 12 * u::m2);
      auto other = catchment (s, barrel, { .half = true, .source = 0 });
      MOPPE_CHECK (other.roof == "Red cottage" && other.area == 24 * u::m2);
      MOPPE_CHECK (other.run > c.run);
      for (auto mode : { Mode::garden, Mode::walk, Mode::orbit, Mode::plan }) {
        View view;
        view.go (s, mode);
        MOPPE_CHECK (s.parcel.contains (view.target));
        auto frame = view.frame (s, 1280, 800);
        auto ahead = moved (
          frame.eye, along (frame.ray (640.f * u::pt, 400.f * u::pt), 3 * m));
        auto pixel = frame.screen (ahead);
        MOPPE_CHECK (pixel.has_value ());
        MOPPE_CHECK_NEAR (pixel->x (), 640.f, .05f);
        MOPPE_CHECK_NEAR (pixel->z (), 400.f, .05f);
      }
    }

    MOPPE_TEST (garden_measurements_use_drafts_and_typed_dimensions) {
      auto house = Proposal::make (Kind::house, plan_position (10, 4));
      MOPPE_CHECK (dimensions (house, false).size () == 5);
      MOPPE_CHECK (dimensions (house, true).front () == Field::east);
      auto set = [] (Proposal& p, Field field, std::string_view text) {
        ItemEdit draft { field, value_of (p, field, false) };
        draft.type (text);
        return draft.apply (p).empty ();
      };
      MOPPE_CHECK (set (house, Field::width, "8,25"));
      MOPPE_CHECK (set (house, Field::depth, "5.2"));
      MOPPE_CHECK (set (house, Field::turn, "-12.75"));
      MOPPE_CHECK (set (house, Field::rise, "0"));
      MOPPE_CHECK (set (house, Field::east, "17.75"));
      MOPPE_CHECK (set (house, Field::south, "-3.25"));
      MOPPE_CHECK (house.at == plan_position (17.75f, -3.25f));
      MOPPE_CHECK (house.width == 8.25f * m && house.depth == 5.2f * m);
      MOPPE_CHECK (house.rise == meters_t {});
      MOPPE_CHECK (house.angle == -12.75f * u::deg);
      const auto original = house;
      for (auto bad : { "", ".1m", "1.0,2", "nan", "1e90", "inf", "4 2" }) {
        MOPPE_CHECK (!set (house, Field::width, bad));
        MOPPE_CHECK (house == original);
      }
      MOPPE_CHECK (!set (house, Field::rise, "-0.5"));
      MOPPE_CHECK (!set (house, Field::turn, "400"));
      MOPPE_CHECK (house == original);
      ItemEdit label { Field::label, "Old name" };
      label.type ("Māja Ā");
      label.backspace ();
      label.type ("B");
      MOPPE_CHECK (label.apply (house).empty () && house.label == "Māja B");
      auto tree = Proposal::make (Kind::spruce, house.at);
      MOPPE_CHECK (set (tree, Field::width, "6.25"));
      MOPPE_CHECK (tree.width == tree.depth && tree.width == 6.25f * m);
      nudge (tree, Field::width, 1);
      MOPPE_CHECK (tree.width == tree.depth);
      auto butt = Proposal::make (Kind::barrel, house.at);
      MOPPE_CHECK (!set (butt, Field::outlet, "1.3"));
      MOPPE_CHECK (set (butt, Field::outlet, ".8"));
      MOPPE_CHECK (!set (butt, Field::height, ".7"));
      MOPPE_CHECK (butt.tap_height () == .8f * m);
      auto bed = Proposal::make (Kind::bed, house.at);
      bed.existing = true;
      MOPPE_CHECK (dimensions (bed, false).empty ());
    }

    MOPPE_TEST (local_plot_structures_shape_the_land_light_and_water) {
      ScratchLayouts root;
      std::ofstream (root.directory / "plot.txt") << small_plot;
      const auto s = Survey::load (root.directory);
      auto house = Proposal::make (Kind::house, plan_position (226, 195));
      house.label = "Māja";
      house.angle = 34.f * u::deg;
      house.rise = 2.45f * m;
      const auto b = house.building (s);
      for (auto corner : house.outline ().corners ()) {
        MOPPE_CHECK (b.bottom < s.level (corner));
        MOPPE_CHECK (y_of (b.frame.at) >= s.level (corner) - .001f * m);
      }
      Plan layout { { house } };
      auto shed = Proposal::make (Kind::shed, plan_position (250, 190));
      shed.rise = {};
      MOPPE_CHECK (layout.accepts (s, shed));
      layout.items.push_back (shed);
      auto barrel = Proposal::make (Kind::barrel, plan_position (250, 192));
      MOPPE_CHECK (layout.accepts (s, barrel));
      MOPPE_CHECK (!layout.accepts (s, Proposal::make (Kind::bed, house.at)));
      const auto near = catchment (s, barrel, {}, layout);
      MOPPE_CHECK (near.roof == "Shed");
      MOPPE_CHECK_NEAR (meters_value (near.run), .8f, .001f);
      const auto one_side =
        catchment (s, barrel, { .half = true, .source = 0 }, layout);
      MOPPE_CHECK (one_side.roof == house.label);
      MOPPE_CHECK (one_side.area == 27 * u::m2);
      MOPPE_CHECK (one_side.run > near.run);
      MOPPE_CHECK (roof_count (s, layout) == 2);
      const auto path = root.directory / "design.garden";
      layout.save (s, path);
      auto loaded = Plan::read (s, path);
      MOPPE_CHECK (loaded.items.at (0).label == house.label);
      MOPPE_CHECK (loaded.items.at (0).rise == house.rise);
      MOPPE_CHECK (loaded.items.at (1).kind == Kind::shed);
      MOPPE_CHECK (loaded.items.at (1).rise == meters_t {});
      const auto shade = loaded.shadows (s);
      const auto up = unit_direction (Vec3 (0, 1, 0));
      // Start above the ceiling, halfway down one pitched face.
      const auto under = at_height (house.point (.1f, .25f),
                                    y_of (b.frame.at) + b.eaves + .02f * m);
      auto hit = shade.first (under, up, {});
      MOPPE_CHECK (hit.kind == Block::proposal && hit.item == 0);
      MOPPE_CHECK (shade.lit (under, up, { .except = 0 }));
      MOPPE_CHECK (!shade.lit (under, up, { .except = 1 }));
      MOPPE_CHECK_NEAR (meters_value (hit.distance + y_of (under)),
                        meters_value (y_of (b.frame.at) + b.eaves + b.rise / 2),
                        .002f);
      MOPPE_CHECK (shade.lit (under, up, { .proposed = false }));
      Access paths;
      paths.layout (s, loaded);
      MOPPE_CHECK (paths.measure (s.parcel.gate ()));
      MOPPE_CHECK (!paths.to (house.at));
      MOPPE_CHECK (paths.to (house.at, &house).has_value ());
      house.rise = -1.f * m;
      MOPPE_CHECK (!house.fits (s));
      barrel.rise = 1.f * m;
      MOPPE_CHECK (!barrel.fits (s));
    }

    MOPPE_TEST (local_plot_catalog_and_project_files_agree) {
      ScratchLayouts root;
      std::ofstream (root.directory / "plot.txt") << small_plot;
      auto site = Survey::load (root.directory);
      const auto path = root.directory / "sample.garden";
      const auto at = plan_position (220, 196);
      for (const auto& entry : catalog) {
        auto p = Proposal::make (entry.kind, at);
        MOPPE_CHECK (p.on_clear_ground (site));
        Plan { { p } }.save (site, path);
        auto loaded = Plan::read (site, path);
        const auto& item = loaded.items.at (0);
        MOPPE_CHECK (item.at == p.at && item.kind == p.kind);
        MOPPE_CHECK (item.rise == p.rise && item.height == p.height);
        MOPPE_CHECK (item.width == p.width && item.depth == p.depth);
        if (p.structure ()) {
          MOPPE_CHECK (!structure_triangles (site, p).empty ());
          auto shade = loaded.shadows (site);
          // Cross the middle seat plank, avoiding the gaps either side.
          auto sample = p.fixture ()
                          ? p.point (.302f, 0.f)
                          : p.point (.17f, p.kind == Kind::bench ? .1f : 0.f);
          MOPPE_CHECK (!shade.lit (site.on_ground (sample, .12f * m),
                                   unit_direction (Vec3 (0, 1, 0)),
                                   {}));
        }
      }
      const auto seat = Proposal::make (Kind::bench, at);
      const auto patio = Proposal::make (Kind::patio, at);
      Plan p { { seat } };
      MOPPE_CHECK (p.accepts (site, patio));
      p.items.push_back (patio);
      MOPPE_CHECK (p.find (at) == 0);
      MOPPE_CHECK (!p.accepts (site, seat));
      auto spruce = Proposal::make (Kind::spruce, at);
      MOPPE_CHECK (spruce.tree (site)->evergreen ());
      Plan trees { { spruce } };
      MOPPE_CHECK (trees.find (spruce.point (.35f, 0)) == 0);
      // A detached survey uses no local ID, even in a version 6 file.
      site.plot_id.clear ();
      p.save (site, path);
      MOPPE_CHECK (Plan::read (site, path).items.at (1).kind == Kind::patio);
      std::ofstream (path) << "GARDEN_PLAN 4\n0 0\n"
                           << "9 220 196 6 4 3 0 0 0 0 0 0 \"\"\n";
      bool rejected = false;
      try {
        Plan::read (site, path);
      } catch (const std::runtime_error&) {
        rejected = true;
      }
      MOPPE_CHECK (rejected);
    }

    MOPPE_TEST (local_plot_separates_layouts_with_identical_origins) {
      ScratchLayouts root;
      std::ofstream (root.directory / "plot.txt") << small_plot;
      const auto s = Survey::load (root.directory);
      Shade world;
      world.surroundings (s);
      world.index ();
      auto p = Proposal::make (Kind::barrel, plan_position (220, 200));
      const auto c = catchment (s, p, {});
      MOPPE_CHECK (c.roof.empty () && c.incoming == cubic_meters_t {});
      MOPPE_CHECK (c.capacity > cubic_meters_t {});
      p.label = "North barrel";
      auto file = root.directory / "design.garden";
      Plan { { p } }.save (s, file);
      auto renamed = s;
      renamed.name = "New name";
      MOPPE_CHECK (Plan::read (renamed, file).items.at (0).label == p.label);
      for (auto id : { "another-field", "" }) {
        auto wrong = s;
        wrong.plot_id = id;
        bool rejected = false;
        try {
          Plan::read (wrong, file);
        } catch (const std::runtime_error&) {
          rejected = true;
        }
        MOPPE_CHECK (rejected);
      }
    }

    MOPPE_TEST (local_plot_rejects_bad_geometry_and_ambiguous_properties) {
      ScratchLayouts root;
      auto path = root.directory / "plot.txt";
      auto rejects = [&] (std::string text) {
        std::ofstream (path) << text;
        try {
          Survey::load (root.directory);
        } catch (const std::runtime_error&) {
          return true;
        }
        return false;
      };
      for (auto row : { "location 0 0 0",
                        "bogus",
                        "corner 205 180",
                        "corner 240 175",
                        "tree 212 206 4 1 1 .12 oak",
                        "building 210 206 5 5 3 1 0 Home",
                        "tree 220 202 7 1 -2 .1 spruce",
                        "tree 999 999 7 1 2 .1 spruce",
                        "mark 220 181",
                        "north 0" })
        MOPPE_CHECK (rejects (std::string (small_plot) + row));
      MOPPE_CHECK (rejects ("MOPPE_PLOT 1\nid test"));
      std::ofstream (root.directory / "survey.txt") << "MOPPE_GARDEN 1";
      MOPPE_CHECK (rejects (small_plot));
    }

    MOPPE_TEST (garden_barrel_balance_accounts_for_the_tap_and_overflow) {
      auto s = fixture ();
      auto p = Proposal::make (Kind::barrel, plan_position (0, 4));
      auto litres = [] (cubic_meters_t v) {
        return scalar_value (v / Watering::litre);
      };
      RainTrial rain;
      const auto a = catchment (s, p, rain);
      MOPPE_CHECK_NEAR (litres (a.capacity), 305.613f, .02f);
      MOPPE_CHECK_NEAR (litres (a.incoming), 118.16f, .02f);
      MOPPE_CHECK_NEAR (litres (a.drawable), 50.60f, .02f);
      MOPPE_CHECK (a.overflow == cubic_meters_t {});
      rain.half = true;
      auto half = catchment (s, p, rain);
      MOPPE_CHECK (half.incoming * 2 == a.incoming);
      MOPPE_CHECK (half.drawable == cubic_meters_t {});
      p.outlet = .06f * m;
      auto low = catchment (s, p, rain);
      MOPPE_CHECK (low.incoming == half.incoming &&
                   low.drawable > half.drawable);
      rain.half = false;
      rain.rain = .04f * m;
      auto storm = catchment (s, p, rain);
      MOPPE_CHECK (storm.overflow > 160.f * Watering::litre);
      MOPPE_CHECK (storm.retained == storm.capacity);
      MOPPE_CHECK (storm.incoming == storm.overflow + storm.retained);
      MOPPE_CHECK_NEAR (meters_value (storm.waterline), .95f, .0001f);
      p.height = 3.f * m;
      MOPPE_CHECK (catchment (s, p, rain).fall < meters_t {});
    }

    MOPPE_TEST (garden_adjustable_tap_round_trips_alongside_mulch) {
      auto s = fixture ();
      ScratchLayouts root;
      auto file = root.directory / "Rain.garden";
      auto p = Proposal::make (Kind::barrel, plan_position (1, 4));
      auto b = Proposal::make (Kind::bed, plan_position (0, -2));
      Plan layout { { p, b } };
      layout.save (s, file);
      auto old = Plan::read (s, file);
      MOPPE_CHECK_NEAR (
        meters_value (old.items[0].tap_height ()), .21f, .00001f);
      layout.items[0].outlet = .06f * m;
      layout.items[1].mulch = { Covering::straw, .05f * m };
      layout.save (s, file);
      auto saved = Plan::read (s, file);
      MOPPE_CHECK (saved.items[1].mulch == layout.items[1].mulch);
      MOPPE_CHECK (saved.items[0].tap_height () == .06f * m);
      MOPPE_CHECK (saved.items[0].fits (s));
      saved.items[0].outlet = 1.f * m;
      MOPPE_CHECK (!saved.items[0].fits (s));
      b.outlet = .14f * m;
      MOPPE_CHECK (!b.fits (s));
    }

    MOPPE_TEST (garden_rain_counts_each_bed_once) {
      const auto* path = environment ("MOPPE_GARDEN_TEST_SITE");
      auto s = path ? Survey::load (path) : fixture ();
      Shade world;
      yard (s, world, nullptr);
      world.index ();
      const auto all = watering_area (s, world, {});
      MOPPE_CHECK (all.count == 4 && all.soil > 3.f * u::m2);
      Plan mixed;
      auto plant = Proposal::measured (s, world.beds ().front ());
      plant.crop = Crop::berries;
      mixed.items.push_back (plant);
      mixed.items.push_back (
        Proposal::make (Kind::barrel, plan_position (-4, -2)));
      MOPPE_CHECK (watering_area (s, world, mixed).soil == all.soil);
      auto extra = Proposal::make (Kind::bed, plan_position (8, 4));
      mixed.items.push_back (extra);
      const auto more = watering_area (s, world, mixed);
      MOPPE_CHECK (more.count == 5 &&
                   more.soil == all.soil + extra.soil_area ());
      const auto first = watering_area (s, world, mixed, 1);
      MOPPE_CHECK (first.chosen && first.chosen->crop == Crop::berries);
      const auto last = watering_area (s, world, mixed, 5);
      MOPPE_CHECK (last.chosen && last.chosen->at == extra.at);
      MOPPE_CHECK (!watering_area (s, world, mixed, 6).chosen);
    }

    MOPPE_TEST (garden_gravity_checks_water_against_soil_and_outlet) {
      auto s = fixture ();
      const auto p = Proposal::make (Kind::barrel, plan_position (0, 0));
      const auto c = catchment (s, p, {});
      auto bed = Proposal::make (Kind::bed, plan_position (3, 4));
      auto study = gravity_limit (s, p, c, bed);
      MOPPE_CHECK (study.run == 5.f * m);
      MOPPE_CHECK (study.limit > cubic_meters_t {} && study.limit < c.drawable);
      MOPPE_CHECK_NEAR (scalar_value (study.limit / Watering::litre),
                        1000.f * meters_value (c.waterline - bed.height) *
                          scalar_value (c.base / u::m2),
                        .0002f);
      bed.height = .1f * m;
      MOPPE_CHECK (gravity_limit (s, p, c, bed).limit == c.drawable);
      bed.height = .5f * m;
      MOPPE_CHECK (gravity_limit (s, p, c, bed).limit == cubic_meters_t {});
      bed.height = c.waterline;
      MOPPE_CHECK (gravity_limit (s, p, c, bed).limit == cubic_meters_t {});
    }

    MOPPE_TEST (garden_grid_reports_northing_and_preserves_survey_precision) {
      auto s = fixture ();
      s.convergence = 35.f * u::deg;
      auto at = plan_position (1.125f, 3.25f);
      auto local = s.coordinates (at);
      MOPPE_CHECK (local.east == 1.125 * m);
      MOPPE_CHECK (local.north == -3.25 * m);
      s.east = 500000.001 * m;
      s.north = 315000.002 * m;
      auto measured = s.coordinates (at);
      MOPPE_CHECK_NEAR (
        measured.east.numerical_value_in (m), 500001.126, 1.e-7);
      MOPPE_CHECK_NEAR (
        measured.north.numerical_value_in (m), 314996.752, 1.e-7);
    }

    MOPPE_TEST (garden_section_finds_a_crest_between_both_ends) {
      auto s = fixture ();
      s.datum = 11.f * m;
      s.ground = { { plan_position (0, 0), 1.f * m, 2, 2, { 0, 1, 1, 0 } } };
      auto a = plan_position (0, 0), b = plan_position (1, 1);
      const auto profile = section (s, a, b);
      MOPPE_CHECK (profile.points.size () == 3);
      MOPPE_CHECK (profile.points[1].at == plan_position (.5f, .5f));
      MOPPE_CHECK (profile.rise == meters_t {});
      MOPPE_CHECK (profile.low == 11.f * m);
      MOPPE_CHECK (profile.high == 12.f * m);
      MOPPE_CHECK_NEAR (meters_value (profile.run), std::sqrt (2.f), .00001f);
      MOPPE_CHECK_NEAR (
        meters_value (profile.surface), std::sqrt (6.f), .00001f);
      auto zero = section (s, a, a);
      MOPPE_CHECK (zero.points.size () == 1 && zero.slope == grade_t {});
      auto uphill = section (s, a, plan_position (.5f, 0));
      MOPPE_CHECK (uphill.slope == 1.f * grade[one]);
      MOPPE_CHECK (uphill.rise == .5f * m);
      ScratchLayouts root;
      auto csv = profile.save (s, root.directory);
      MOPPE_CHECK (csv != profile.save (s, root.directory));
      std::ifstream in (csv);
      std::string row;
      for (int i = 0; i < 3; ++i)
        std::getline (in, row);
      MOPPE_CHECK (row == "0.70711,12.00000,0.50000,-0.50000");
    }

    MOPPE_TEST (garden_contours_match_the_ground_mesh_and_datum) {
      auto s = fixture ();
      MOPPE_CHECK (contours (s).empty ());
      s.datum = 1.125f * m;
      s.ground = { { plan_position (0, 0), 1.f * m, 2, 2, { 0, 1, 0, 1 } } };
      auto lines = contours (s);
      MOPPE_CHECK (lines.size () == 8);
      for (const auto& c : lines) {
        MOPPE_CHECK (x_of (c.a) == x_of (c.b));
        MOPPE_CHECK (c.elevation == s.level (c.a) + s.datum);
        MOPPE_CHECK (c.elevation == s.level (c.b) + s.datum);
        MOPPE_CHECK (c.major ==
                     (c.elevation == 1.5f * m || c.elevation == 2.f * m));
      }
    }

    MOPPE_TEST (garden_measured_ground_section_and_contours) {
      const auto* path = environment ("MOPPE_GARDEN_TEST_SITE");
      if (!path)
        return;
      const auto s = Survey::load (path);
      auto a = plan_position (0, -30), b = plan_position (0, 30);
      auto p = section (s, a, b);
      auto q = section (s, b, a);
      MOPPE_CHECK (p.points.size () == 241 && q.points.size () == 241);
      MOPPE_CHECK (p.run == 60.f * m && p.rise < -1.f * m);
      MOPPE_CHECK (p.low == q.low && p.high == q.high && q.rise == -p.rise);
      MOPPE_CHECK_NEAR (
        meters_value (p.surface), meters_value (q.surface), .0002f);
      for (std::size_t n = 0; n < p.points.size (); ++n) {
        MOPPE_CHECK (p.points[n].offset >
                     (n ? p.points[n - 1].offset : -1.f * m));
        MOPPE_CHECK_NEAR (meters_value (p.points[n].elevation),
                          meters_value (q.points[240 - n].elevation),
                          .0001f);
      }
      const auto lines = contours (s);
      MOPPE_CHECK (lines.size () > 1000);
      for (const auto& l : lines) {
        for (auto v : { l.a, l.b, l.a + (l.b - l.a) * .5f }) {
          MOPPE_CHECK (s.parcel.contains (v));
          MOPPE_CHECK_NEAR (meters_value (l.elevation),
                            meters_value (s.level (v) + s.datum),
                            .0002f);
        }
      }
    }

    MOPPE_TEST (garden_paper_frame_respects_grid_north_and_scale) {
      auto s = fixture ();
      const sheets::Plot frame (s);
      auto p = frame.at (plan_position (0, 0));
      auto north = frame.at (plan_position (0, -10));
      auto east = frame.at (plan_position (10, 0));
      MOPPE_CHECK_NEAR (north.x, p.x, .001f);
      MOPPE_CHECK_NEAR (p.y - north.y, 50.f, .001f);
      MOPPE_CHECK_NEAR (east.x - p.x, 50.f, .001f);
      MOPPE_CHECK_NEAR (east.y, p.y, .001f);
      auto corners = s.parcel.corners ();
      corners.push_back (plan_position (100, 100));
      s.parcel = Parcel (corners, s.parcel.gate ());
      const sheets::Plot wider (s);
      MOPPE_CHECK (wider.denominator == 750);
      MOPPE_CHECK_NEAR (wider.at (plan_position (75, 0)).x -
                          wider.at (plan_position (0, 0)).x,
                        100.f,
                        .001f);
      corners.push_back (plan_position (300, 300));
      s.parcel = Parcel (corners, s.parcel.gate ());
      bool rejected = false;
      try {
        sheets::Plot oversized (s);
      } catch (const std::exception&) {
        rejected = true;
      }
      MOPPE_CHECK (rejected);
    }

    MOPPE_TEST (garden_change_map_matches_each_layout_and_the_year_panel) {
      auto s = fixture ();
      const auto date = date_from ("2026-06-21");
      const auto corner = plan_position (1.25f, -.75f);
      auto bed = Proposal::make (Kind::bed, corner);
      auto tree = Proposal::make (Kind::fruit, plan_position (.25f, 1.25f));
      Shade world;
      world.index ();
      auto a = Plan { { bed } }.shadows (s);
      auto b = Plan { { tree } }.shadows (s);
      auto from_a = sample_day (s, world, date, {}, .5f * m, &b, {}, &a);
      auto from_b = sample_day (s, world, date, {}, .5f * m, &a, {}, &b);
      auto first = sample_day (s, world, date, {}, .5f * m, &a);
      auto second = sample_day (s, world, date, {}, .5f * m, &b);
      // The page can pause anywhere, including in the nine samples of a
      // raised bed. Its last batch can extend past the end of the grid.
      SunSampler small (s, world, date, {}, .5f * m, &a, &b);
      for (std::size_t i = 0; i < small.size (); i += 7)
        small.sample (i, i + 7);
      const auto batched = std::move (small).finish ();
      MOPPE_CHECK (batched.cells.size () == from_b.cells.size ());
      MOPPE_CHECK (batched.area.six_hours == from_b.area.six_hours);
      MOPPE_CHECK (batched.area.gained == from_b.area.gained);
      MOPPE_CHECK (batched.area.lost == from_b.area.lost);
      MOPPE_CHECK (!batched.beds.empty ());
      for (std::size_t i = 0; i < batched.cells.size (); ++i) {
        MOPPE_CHECK (batched.cells[i].sun == from_b.cells[i].sun);
        MOPPE_CHECK (batched.cells[i].change == from_b.cells[i].change);
      }
      for (int i = 0; i < 9; ++i)
        MOPPE_CHECK (batched.beds[0].readings[i].sun ==
                     from_b.beds[0].readings[i].sun);
      MOPPE_CHECK (from_a.comparing && !first.comparing);
      MOPPE_CHECK (from_a.cells.size () == 3200);
      MOPPE_CHECK (from_a.area.lost > square_meters_t {});
      MOPPE_CHECK (from_a.area.lost == from_b.area.gained);
      MOPPE_CHECK (from_a.area.gained == from_b.area.lost);
      MOPPE_CHECK (from_a.area.six_hours == second.area.six_hours);
      MOPPE_CHECK (from_a.beds.empty () && from_b.beds.size () == 1);
      auto& samples = from_b.beds.front ().readings;
      auto range = study_light (s, world, a, corner, date, {}, &b);
      MOPPE_CHECK (range.bed.has_value ());
      MOPPE_CHECK (samples[4].change == range.change->today);
      for (const auto& sample : samples)
        MOPPE_CHECK (sample.sun >= range.bed->least &&
                     sample.sun <= range.bed->most);
      bool checked = false;
      for (std::size_t i = 0; i < first.cells.size (); ++i) {
        const auto& c = from_a.cells[i];
        MOPPE_CHECK (c.sun == second.cells[i].sun);
        MOPPE_CHECK (c.change == c.sun - first.cells[i].sun);
        MOPPE_CHECK (c.change == -from_b.cells[i].change);
        if (plan (c.point) == corner) {
          const auto light = study_light (s, world, b, corner, date, {}, &a);
          MOPPE_CHECK (light.change && light.change->today == c.change);
          MOPPE_CHECK_NEAR (
            meters_value (c.previous_soil - bed.height), 0.f, .001f);
          checked = true;
        }
      }
      MOPPE_CHECK (checked);
      std::stop_source stop;
      stop.request_stop ();
      auto partial =
        sample_day (s, world, date, {}, .5f * m, &a, stop.get_token (), &b);
      MOPPE_CHECK (partial.cells.empty () && partial.beds.empty ());
      ScratchLayouts files;
      auto path = from_a.save (s, files.directory, "Crown, 4 m", "A \"bed\"");
      auto reverse = from_b.save (s, files.directory, "Bed", "Crown");
      MOPPE_CHECK (path != reverse);
      std::ifstream in (path);
      std::string header, row;
      std::getline (in, header);
      std::getline (in, row);
      MOPPE_CHECK (header.ends_with ("reference_direct_sun_h,change_h"));
      MOPPE_CHECK (row.contains ("\"Crown, 4 m\",\"A \"\"bed\"\"\""));
    }

    MOPPE_TEST (garden_surveyed_soil_sits_on_the_actual_top_faces) {
      auto path = environment ("MOPPE_GARDEN_TEST_SITE");
      auto s = path ? Survey::load (path) : fixture ();
      if (!path) {
        // The two boxes by the tunnel share an exported pivot, but on
        // the slope their ground levels differ by almost 30 cm.
        auto& grid = s.ground.front ();
        for (int j = 0; j < grid.height; ++j)
          for (int i = 0; i < grid.width; ++i)
            grid.samples[j * grid.width + i] = (.1f * (128 - j));
      }
      Shade world;
      yard (s, world, nullptr);
      world.index ();
      MOPPE_CHECK (world.beds ().size () == 4);
      auto boxes = bed_solids (s);
      int i = 0;
      auto below = unit_direction (Vec3 (0, -1, 0));
      for (const auto& b : world.beds ()) {
        auto p = Proposal::measured (s, b);
        const auto& box = boxes[i++];
        const auto half = extent_value (box.half_extents)[1] * m;
        const auto floor = s.level (p.at);
        MOPPE_CHECK (plan (box.center) == p.at);
        MOPPE_CHECK_NEAR (
          meters_value (y_of (box.center) - half - floor), 0.f, .001f);
        MOPPE_CHECK_NEAR (meters_value (y_of (b.soil) - floor),
                          meters_value (1.68f * half),
                          .001f);
        MOPPE_CHECK (!s.clear (p.point (0.f, .49f), .04f * m));
        for (auto v : { -.23f, .09f, .26f }) {
          auto soil = at_height (p.point (v, .2f), y_of (b.soil));
          auto hit =
            world.pick (moved (soil, displacement ({}, .18f * m, {})), below);
          MOPPE_CHECK (hit.kind == Block::structure);
          MOPPE_CHECK_NEAR (meters_value (hit.distance), .18f, .001f);
        }
      }
    }

    MOPPE_TEST (garden_reload_keeps_a_crop_at_the_corrected_elevation) {
      auto s = fixture ();
      s.parcel = Parcel ({ plan_position (-10, -40),
                           plan_position (20, -40),
                           plan_position (20, 40),
                           plan_position (-10, 40) },
                         s.parcel.gate ());
      Shade world;
      yard (s, world, nullptr);
      auto bed = Proposal::measured (s, world.beds ().back ());
      bed.crop = Crop::greens;
      bed.mulch = { Covering::leaves, .02f * m };
      bed.label = "Behind the tunnel";
      Plan earlier { { bed } };
      earlier.items.front ().height += .3f * m;
      ScratchLayouts files;
      auto path = files.directory / "earlier.garden";
      earlier.save (s, path);
      auto now = Plan::read (s, path).items.at (0);
      MOPPE_CHECK (now.at == bed.at && now.height == bed.height);
      MOPPE_CHECK (now.label == bed.label && now.crop == bed.crop &&
                   now.mulch == bed.mulch);
    }

    MOPPE_TEST (garden_soil_cover_survives_sowing_saving_and_undo) {
      auto s = fixture ();
      Bed surveyed { s.on_ground (plan_position (-2, 9), .55f * m),
                     1.242f * m,
                     .843f * m,
                     27.56f * u::deg };
      auto p = Proposal::measured (s, surveyed);
      p.mulch = { Covering::straw, .05f * m };
      Plan layout;
      MOPPE_CHECK (layout.sow (p) == 0);
      const auto litre = Watering::litre;
      MOPPE_CHECK_NEAR (
        scalar_value (layout.required (Covering::straw) / litre),
        45.72645f,
        .001f);
      p.crop = Crop::tomatoes;
      MOPPE_CHECK (layout.sow (p) == 0);
      auto extra = Proposal::make (Kind::bed, plan_position (4, 7));
      extra.mulch = { Covering::leaves, .08f * m };
      extra.label = "Leaves and \"mulch\"";
      layout.items.push_back (extra);
      MOPPE_CHECK_NEAR (
        scalar_value (layout.required (Covering::leaves) / litre),
        2.316f * 1.116f * 80.f,
        .001f);
      ScratchLayouts files;
      auto path = files.directory / "winter.garden";
      layout.save (s, path);
      auto again = Plan::read (s, path);
      MOPPE_CHECK (again.items.size () == 2);
      MOPPE_CHECK (again.items[0].existing && again.items[0].mulch == p.mulch);
      MOPPE_CHECK (again.items[0].crop == Crop::tomatoes);
      MOPPE_CHECK (again.items[1].mulch == extra.mulch &&
                   again.items[1].label == extra.label);
      History history;
      history.remember (again);
      p.crop = Crop::soil;
      MOPPE_CHECK (again.sow (p) == 0 && again.items.size () == 2);
      p.mulch = {};
      MOPPE_CHECK (!again.sow (p) && again.items.size () == 1);
      MOPPE_CHECK (history.undo (again));
      MOPPE_CHECK (again.items[0].mulch.material == Covering::straw);
      MOPPE_CHECK (again.items[0].crop == Crop::tomatoes);
      p.mulch = { Covering::leaves, -.02f * m };
      MOPPE_CHECK (!p.fits (s));
      for (auto line : { "0 0 0 1 1 .3 0 0 0 3 .02",
                         "0 0 0 1 1 .3 0 0 0 0 .05",
                         "0 0 0 1 1 .3 0 0 0 2 .3",
                         "2 0 0 1 1 .3 0 0 0 2 .05" }) {
        std::ofstream (path) << "GARDEN_PLAN 3\n0 0\n" << line << " \"\"\n";
        bool failed = false;
        try {
          Plan::read (s, path);
        } catch (const std::exception&) {
          failed = true;
        }
        MOPPE_CHECK (failed);
      }
    }

    MOPPE_TEST (garden_soil_follows_each_box_and_water_darkens_it) {
      auto s = fixture ();
      auto p = Proposal::make (Kind::bed, plan_position (0, 0));
      p.angle = 90.f * u::deg;
      for (auto material : coverings) {
        p.mulch =
          material == Covering::none ? Mulch {} : Mulch { material, .05f * m };
        for (auto existing : { false, true }) {
          p.existing = existing;
          render::DrawList dl;
          draw_soil (dl, s, p);
          MOPPE_CHECK (!dl.empty ());
          for (const auto& v : dl.vertices ()) {
            MOPPE_CHECK (std::abs (v.px) <=
                         meters_value (p.soil_depth ()) / 2.f + .001f);
            MOPPE_CHECK (std::abs (v.pz) <=
                         meters_value (p.soil_width ()) / 2.f + .001f);
            MOPPE_CHECK (v.py >= .32f && v.py < .40f);
            MOPPE_CHECK (std::isfinite (v.nx + v.ny + v.nz));
          }
        }
      }
      Bed b { s.on_ground (p.at, p.height), p.width, p.depth, p.angle };
      MOPPE_CHECK (wet_soil (b, {}) == DisplayColor (1.f, 1.f, 1.f));
      const auto a = wet_soil (b, Watering::litre);
      MOPPE_CHECK (a.red < 1.f && a.red > .66f);
      MOPPE_CHECK (wet_soil (b, 5 * Watering::litre).red < a.red);
    }

    MOPPE_TEST (garden_print_from_saved_layout_preserves_previous_sheets) {
      const auto* path = environment ("MOPPE_GARDEN_TEST_SITE");
      auto s = path ? Survey::load (path) : fixture ();
      Shade world;
      if (path)
        world.surroundings (s);
      yard (s, world, nullptr);
      world.index ();
      const auto walls = s.walls.size ();
      ScratchLayouts test;
      Layouts files (test.directory / "design.garden");
      Plan layout;
      for (int i = 0; i < 13; ++i) {
        auto item =
          Proposal::make (i == 0 ? Kind::bed : Kind::clover,
                          plan_position (1.f + (i % 3) * 3, (i / 3) * 3));
        if (i == 0)
          item.mulch = { Covering::leaves, .05f * m };
        item.label = "Māliņi " + std::to_string (i);
        layout.items.push_back (item);
      }
      files.create (s, layout, "Jūnijs");
      const auto saved = Plan::read (s, files.active ());
      const auto dir = files.print_folder ();
      fs::create_directories (dir);
      auto old = dir / "Jūnijs - 2026-06-21 - A3.pdf";
      std::ofstream (old) << "previous";
      auto pair = print_design (s,
                                world,
                                saved,
                                date_from ("2026-06-21"),
                                {},
                                files.title (),
                                dir,
                                fs::path (MOPPE_TEST_SOURCE_DIR) / "fonts");
      MOPPE_CHECK (pair.a3 != old && fs::file_size (old) == 8);
      MOPPE_CHECK (pair.a4.filename () == "Jūnijs - 2026-06-21 (2) - A4.pdf");
      MOPPE_CHECK (s.walls.size () == walls);
      for (auto file : { pair.a3, pair.a4 }) {
        std::ifstream in (file, std::ios::binary);
        std::string bytes { std::istreambuf_iterator<char> (in), {} };
        MOPPE_CHECK (bytes.starts_with ("%PDF-1."));
        MOPPE_CHECK (bytes.ends_with ("%%EOF\n"));
        MOPPE_CHECK (bytes.find ("/Count 5 /Kids") != std::string::npos);
        MOPPE_CHECK (bytes.find ("/ToUnicode") != std::string::npos);
        MOPPE_CHECK (bytes.find ("/PrintScaling /None") != std::string::npos);
        auto matrix = file == pair.a3 ? "q 2.83464" : "q 1.88976";
        MOPPE_CHECK (bytes.find (matrix) != std::string::npos);
        auto offset =
          std::stoull (bytes.substr (bytes.rfind ("startxref\n") + 10));
        MOPPE_CHECK (bytes.substr (offset, 4) == "xref");
      }
    }

    MOPPE_TEST (garden_pinning_the_ruler_adds_one_printed_profile) {
      auto s = fixture ();
      Shade world;
      yard (s, world, nullptr);
      world.index ();
      ScratchLayouts dir;
      Inspect i;
      i.start = plan_position (0, -16);
      i.at = plan_position (0, 16);
      i.station = .25f * proportion[one];
      MOPPE_CHECK (!i.measurement () && !i.section_point ());
      i.pinned = true;
      MOPPE_CHECK (i.section_point () == plan_position (0, -8));
      const auto fonts = fs::path (MOPPE_TEST_SOURCE_DIR) / "fonts";
      auto print = [&] (std::optional<Transect> line) {
        auto result = print_design (s,
                                    world,
                                    {},
                                    date_from ("2026-06-21"),
                                    {},
                                    "Profile",
                                    dir.directory,
                                    fonts,
                                    {},
                                    line);
        for (auto file : { result.a3, result.a4 }) {
          std::ifstream in (file, std::ios::binary);
          std::string bytes { std::istreambuf_iterator<char> (in), {} };
          MOPPE_CHECK (
            bytes.find (line ? "/Count 5 /Kids" : "/Count 4 /Kids") !=
            std::string::npos);
        }
      };
      print ({});
      print (i.measurement ());
    }

    MOPPE_TEST (garden_layouts_resume_copy_swap_and_keep_histories) {
      auto s = fixture ();
      ScratchLayouts test;
      const auto home = test.directory / "design.garden";
      Layouts files (home, true);
      auto current = files.start (s);
      MOPPE_CHECK (current.items.empty () && files.list (s).size () == 1);
      current.items.push_back (
        Proposal::make (Kind::bed, plan_position (-1, 6)));
      files.save (s, current);
      files.create (s, current, "Māliņi");
      MOPPE_CHECK (files.title () == "Māliņi");
      MOPPE_CHECK (files.previous () == home);
      files.history ().remember (current);
      current.items[0].crop = Crop::tomatoes;
      files.save (s, current);
      Layouts restored (home, true);
      auto restarted = restored.start (s);
      MOPPE_CHECK (restarted.items.at (0).crop == Crop::tomatoes);
      MOPPE_CHECK (restored.active () == files.active ());
      Layouts script (home);
      MOPPE_CHECK (script.start (s).items.at (0).crop == Crop::soil);
      auto blank = files.swap (s);
      MOPPE_CHECK (blank.items.at (0).crop == Crop::soil);
      MOPPE_CHECK (!files.history ().undo (blank));
      auto again = files.swap (s);
      MOPPE_CHECK (again.items.at (0).crop == Crop::tomatoes);
      MOPPE_CHECK (files.history ().undo (again));
      MOPPE_CHECK (again.items.at (0).crop == Crop::soil);
      fs::remove (files.active ());
      Layouts after_removal (home, true);
      MOPPE_CHECK (after_removal.start (s).items.at (0).crop == Crop::soil);
      MOPPE_CHECK (after_removal.active () == home);
    }

    MOPPE_TEST (garden_restart_keeps_both_layouts_in_comparison_order) {
      auto s = fixture ();
      ScratchLayouts test;
      const auto home = test.directory / "design.garden";
      Plan lawn { { Proposal::make (Kind::clover, plan_position (1, 2)) } };
      Plan box { { Proposal::make (Kind::bed, plan_position (-1, 6)) } };
      Layouts first (home, true);
      first.start (s);
      first.create (s, lawn, "Āboliņš");
      first.create (s, box, "Dobe");
      Layouts second (home, true);
      MOPPE_CHECK (second.start (s).items.at (0).kind == Kind::bed);
      MOPPE_CHECK (second.comparison (s).value ().items.at (0).kind ==
                   Kind::clover);
      MOPPE_CHECK (second.other_title () == "Āboliņš");
      MOPPE_CHECK (second.swap (s).items.at (0).kind == Kind::clover);
      Layouts third (home, true);
      MOPPE_CHECK (third.start (s).items.at (0).kind == Kind::clover);
      MOPPE_CHECK (third.comparison (s).value ().items.at (0).kind ==
                   Kind::bed);
      third.open (s, third.list (s).at (0));
      Layouts last (home, true);
      MOPPE_CHECK (last.start (s).items.empty ());
      MOPPE_CHECK (last.active () == home && !fs::exists (home));
      MOPPE_CHECK (last.swap (s).items.at (0).kind == Kind::clover);
      MOPPE_CHECK (last.comparison (s).value ().items.empty ());
    }

    MOPPE_TEST (garden_comparison_keeps_legacy_and_lost_files_distinct) {
      auto s = fixture ();
      ScratchLayouts test;
      const auto home = test.directory / "design.garden";
      auto config = test.directory / "last-layout.txt";
      Layouts files (home, true);
      files.create (s, {}, "A");
      auto other = files.active ();
      files.create (s, {}, "B");
      std::ofstream (config) << "B\n";
      Layouts legacy (home, true);
      legacy.start (s);
      MOPPE_CHECK (legacy.active () == files.active ());
      MOPPE_CHECK (legacy.previous () == home);
      MOPPE_CHECK (legacy.comparison (s).has_value ());
      auto check = [&] (const char* ref) {
        std::ofstream (config) << "B\n" << ref << '\n';
        Layouts restarted (home, true);
        restarted.start (s);
        MOPPE_CHECK (restarted.active () == files.active ());
        MOPPE_CHECK (!restarted.comparison (s));
        MOPPE_CHECK (restarted.previous ().empty ());
      };
      fs::remove (other);
      check ("A");
      std::ofstream (other) << "Invalid";
      check ("A");
      check ("B");
      check ("../elsewhere");
    }

    MOPPE_TEST (garden_example_designs_are_independent_and_non_destructive) {
      auto s = fixture ();
      ScratchLayouts test;
      const auto home = test.directory / "design.garden";
      const auto example = test.directory / "Examples" / "Bee lawn.garden";
      Plan flowers { { Proposal::make (Kind::clover, plan_position (1, 2)) } };
      flowers.save (s, example);
      Layouts files (home);
      files.start (s);
      auto examples = files.list (s);
      MOPPE_CHECK (examples.size () == 2 && examples[1].example);
      auto copy = files.open (s, examples[1]);
      MOPPE_CHECK (files.title () == "Bee lawn" && files.active () != example);
      MOPPE_CHECK (copy.items.at (0).kind == Kind::clover);
      files.save (s, {});
      auto first = files.active ();
      MOPPE_CHECK (Plan::read (s, first).items.empty ());
      auto next = files.open (s, examples[1]);
      MOPPE_CHECK (files.title () == "Bee lawn 2");
      MOPPE_CHECK (next.items.at (0).kind == Kind::clover);
      MOPPE_CHECK (Plan::read (s, example).items.size () == 1);
      MOPPE_CHECK (!fs::exists (home));
      for (auto bad : { "",
                        "Bee lawn",
                        "../garden",
                        ".hidden",
                        "a/b",
                        "A\\B",
                        "My garden",
                        "two\nlines",
                        "ends." }) {
        bool rejected = false;
        auto old = files.active ();
        try {
          files.create (s, flowers, bad);
        } catch (const std::exception&) {
          rejected = true;
        }
        MOPPE_CHECK (rejected && files.active () == old);
      }
      MOPPE_CHECK (Plan::read (s, first).items.empty ());
      MOPPE_CHECK (!fs::exists (test.directory / "garden.garden"));
    }

    MOPPE_TEST (garden_layout_switch_protects_unsaved_edits) {
      auto s = fixture ();
      ScratchLayouts test;
      Layouts files (test.directory / "design.garden");
      auto original = files.list (s).front ();
      files.create (s, {}, "Garden");
      auto old = files.active ();
      auto invalid = Proposal::make (Kind::bed, plan_position (100, 100));
      bool rejected = false;
      try {
        files.save (s, Plan { { invalid } });
      } catch (const std::exception&) {
        rejected = true;
      }
      MOPPE_CHECK (rejected && files.unsaved ());
      bool stayed = false;
      try {
        files.open (s, original);
      } catch (const std::exception&) {
        stayed = files.active () == old;
      }
      MOPPE_CHECK (stayed && Plan::read (s, old).items.empty ());
      files.create (s, {}, "Recovered");
      MOPPE_CHECK (!files.unsaved ());
      std::ofstream (old) << "wrong header\n";
      auto list = files.list (s);
      MOPPE_CHECK (!list.at (1).preview);
      bool failed = false;
      try {
        files.swap (s);
      } catch (const std::exception&) {
        failed = true;
      }
      MOPPE_CHECK (failed && files.title () == "Recovered");
    }

    MOPPE_TEST (garden_history_positions_and_names) {
      auto s = fixture ();
      auto p = Proposal::make (Kind::bed, plan_position (-1, 6));
      p.label = "Māliņi \"A\"";
      p.angle = 90.f * u::deg;
      p.crop = Crop::tomatoes;
      MOPPE_CHECK (p.contains (p.point (.48f, -.47f)));
      MOPPE_CHECK (!p.contains (p.point (0.f, .61f)));
      MOPPE_CHECK (p.fits (s));
      History history;
      Plan design;
      history.remember (design);
      design.items.push_back (p);
      MOPPE_CHECK (history.undo (design) && design.items.empty ());
      MOPPE_CHECK (history.redo (design) && design.items.size () == 1);
      auto stamp =
        std::chrono::steady_clock::now ().time_since_epoch ().count ();
      const auto path =
        fs::temp_directory_path () / ("test-garden-" + std::to_string (stamp));
      design.save (s, path);
      auto restored = Plan::read (s, path);
      MOPPE_CHECK (restored.items.at (0).crop == Crop::tomatoes);
      design.items.push_back (
        Proposal::make (Kind::clover, plan_position (3, 1)));
      design.items.push_back (
        Proposal::make (Kind::meadow, plan_position (-3, -4)));
      design.save (s, path);
      auto layers = Plan::read (s, path);
      MOPPE_CHECK (layers.items[1].kind == Kind::clover &&
                   layers.items[2].kind == Kind::meadow);
      design.items.resize (1);
      std::ofstream (path) << "GARDEN_PLAN 1\n0 0\n"
                           << "0 -1 6 2.4 1.2 .32 90 \"Old bed\"\n";
      auto old = Plan::read (s, path);
      MOPPE_CHECK (old.items.at (0).crop == Crop::soil);
      MOPPE_CHECK (old.items[0].label == "Old bed");
      fs::remove (path);
      MOPPE_CHECK (restored.items.size () == 1);
      MOPPE_CHECK (restored.items[0].label == p.label);
      MOPPE_CHECK (restored.items[0].at == p.at);
      MOPPE_CHECK (restored.items[0].angle == p.angle);
    }
  }
}
