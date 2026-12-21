#include <moppe/game/affordances.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/lake_route.hh>
#include <moppe/game/pier_ledger.hh>
#include <moppe/game/shore_plan.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/spatial/geometry.hh>

#include <tests/test.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

using namespace moppe;
using namespace moppe::game;

namespace test_waterway {
  Jetty jetty (float x, float z, float sign) {
    return { .root = position (Vec3 (x, 50.32f, z)),
             .out = unit_direction (Vec3 (sign, 0, 0)),
             .length = 12.f * u::m,
             .deck = terrain::surface_elevation_point (50.32f * u::m) };
  }

  PlaceGround lake () {
    return {
      .ground =
        [] (plan_position_t) {
          return terrain::surface_elevation_point (48.f * u::m);
        },
      .water =
        [] (plan_position_t) {
          return terrain::surface_elevation_point (50.f * u::m);
        },
      .period = plan_extent (2000.f * u::m, 2000.f * u::m),
    };
  }
}

MOPPE_TEST (lake_arrival_needs_the_channel_to_open) {
  auto chart = test_waterway::lake ();
  const std::array line { plan_position (900, 1000),
                          plan_position (1100, 1000) };
  const auto outlet = plan_position (1000, 1000);
  MOPPE_CHECK (!lake_opening (line, outlet, chart));
  chart.ground = [] (plan_position_t p) {
    const bool bank =
      x_of (p) < 1000.f * u::m && abs (z_of (p) - 1000.f * u::m) > 9.f * u::m;
    return terrain::surface_elevation_point ((bank ? 52.f : 48.f) * u::m);
  };
  const auto station = lake_opening (line, outlet, chart);
  MOPPE_CHECK (station && *station >= 100.f * u::m && *station < 140.f * u::m);
}

MOPPE_TEST (lake_route_sails_the_short_way_across_a_seam) {
  using namespace test_waterway;
  const auto left = jetty (1900, 1000, 1);
  const auto right = jetty (100, 1000, -1);
  const auto chart = lake ();
  const auto path = sound_crossing (left, right, chart);
  MOPPE_CHECK (path && path->points.size () == 6);
  MOPPE_CHECK (path->distance > 178.f * u::m && path->distance < 179.f * u::m);
  MOPPE_CHECK (path->least_depth == 2.f * u::m);
  MOPPE_CHECK (x_of (path->points.back ()) > 2000.f * u::m);
  const auto back = sound_crossing (right, left, chart);
  MOPPE_CHECK (back && x_of (back->points.back ()) < meters_t {});
  MOPPE_CHECK_NEAR (
    meters_value (path->distance), meters_value (back->distance), .002f);
}

MOPPE_TEST (lake_route_turns_around_an_island_and_checks_the_detour) {
  using namespace test_waterway;
  auto chart = lake ();
  chart.ground = [] (plan_position_t p) {
    const auto r = length (p - plan_position (1000, 1000));
    return terrain::surface_elevation_point (r < 68.f * u::m ? 53.f * u::m
                                                             : 48.f * u::m);
  };
  const auto route =
    sound_crossing (jetty (800, 1000, 1), jetty (1200, 1000, -1), chart);
  MOPPE_CHECK (route && route->points.size () > 6);
  MOPPE_CHECK (route->distance > 390.f * u::m);
  for (std::size_t i = 1; i < route->points.size (); ++i) {
    const auto a = route->points[i - 1];
    const auto v = route->points[i] - a;
    for (int k = 0; k <= 100; ++k)
      MOPPE_CHECK (length (a + v * (k / 100.f) - plan_position (1000, 1000)) >
                   69.f * u::m);
  }
}

MOPPE_TEST (lake_route_cannot_cross_a_spit_or_shoot_a_dam) {
  using namespace test_waterway;
  auto chart = lake ();
  const auto from = jetty (800, 1000, 1);
  const auto to = jetty (1200, 1000, -1);
  chart.ground = [] (plan_position_t p) {
    const bool wet = abs (x_of (p) - 1000.f * u::m) > 10.f * u::m &&
                     length (p - plan_position (1000, 1000)) < 300.f * u::m;
    return terrain::surface_elevation_point (wet ? 48.f * u::m : 50.3f * u::m);
  };
  MOPPE_CHECK (!sound_crossing (from, to, chart));
  chart = lake ();
  chart.water = [] (plan_position_t p) {
    return terrain::surface_elevation_point (
      x_of (p) > 1000.f * u::m ? 51.f * u::m : 50.f * u::m);
  };
  MOPPE_CHECK (!sound_crossing (from, to, chart));
}

namespace test_waterway {
  // 600 m of water, a 5% beach on either side. The loaded walk sets
  // out from a farmhouse 200 m above the western bank.
  PlaceGround inlet () {
    auto g = lake ();
    g.ground = [] (plan_position_t p) {
      return terrain::surface_elevation_point (
        50.f * u::m + .05f * (abs (x_of (p) - 1000.f * u::m) - 300.f * u::m));
    };
    g.forest = [] (plan_position_t p) {
      return (x_of (p) < 490.f * u::m ? .84f : .03f) * map::forest_cover[one];
    };
    return g;
  }
  PlacesPlan steading () {
    PlacesPlan plan;
    plan.farms.push_back (
      { .buildings = { { Building::Kind::house,
                         position (Vec3 (500, 60, 1000)),
                         unit_direction (Vec3 (1, 0, 0)) } } });
    return plan;
  }
}

MOPPE_TEST (river_landing_faces_the_lake_across_a_seam) {
  auto site = test_waterway::lake ();
  site.ground = [] (plan_position_t p) {
    auto x = x_of (p);
    if (x > 1000.f * u::m)
      x -= 2000.f * u::m;
    return terrain::surface_elevation_point (50.f * u::m - .05f * x);
  };
  const auto dry = plan_position (1990, 100);
  const auto wet = plan_position (10, 100);
  const auto level = site.water (wet);
  const auto pier = shore_pier_between (dry, wet, level, site);
  MOPPE_CHECK (pier && x_of (pier->root) > 1996.f * u::m);
  const auto berth = shore_skiff_berth (*pier, site);
  MOPPE_CHECK (berth && lake_approach (*berth, pier->out, site));
  MOPPE_CHECK (!shore_pier_between (dry, wet, level - .2f * u::m, site));
  site.ground = [=] (plan_position_t p) {
    const auto d = terrain::torus_offset (plan (*berth), p, site.period);
    return length (d) < 35.f * u::m ? level - 1.f * u::m : level;
  };
  MOPPE_CHECK (shore_skiff_berth (*pier, site).has_value ());
  MOPPE_CHECK (!lake_approach (*berth, pier->out, site));
  site.ground = [=] (plan_position_t) { return level - .24f * u::m; };
  MOPPE_CHECK (!shore_skiff_berth (*pier, site));
  MOPPE_CHECK (
    shore_skiff_berth (*pier, site, .20f * u::m) &&
    lake_approach (*berth, pier->out, site, 30.f * u::m, .20f * u::m));
}

MOPPE_TEST (boatyard_requires_a_live_house_and_a_way_to_get_wood) {
  using namespace test_waterway;
  const auto landing = jetty (1302, 1000, -1);
  auto plan = steading ();
  auto site = inlet ();
  const auto yard = plan_boatyard (plan, site, landing);
  MOPPE_CHECK (yard && !yard->mill);
  MOPPE_CHECK (yard->path.points.front () == yard->woodlot.points.front ());
  MOPPE_CHECK (x_of (yard->woodlot.points.back ()) < 490.f * u::m);
  MOPPE_CHECK (yard->path.distance > 180.f * u::m);
  MOPPE_CHECK (yard->crossing.distance > 500.f * u::m);
  MOPPE_CHECK (yard->travel_time () > yard->carry);
  plan.farms.front ().kept = false;
  MOPPE_CHECK (!plan_boatyard (plan, site, landing));
  plan.farms.front ().kept = true;
  site.forest = [] (plan_position_t p) {
    // All the wood is on the other side of the water.
    return (x_of (p) > 1300.f * u::m && x_of (p) < 1750.f * u::m ? .8f : .1f) *
           map::forest_cover[one];
  };
  MOPPE_CHECK (!plan_boatyard (plan, site, landing));
  plan.farms.front ().buildings.push_back (
    { Building::Kind::mill, position (Vec3 (500, 60, 1025)) });
  const auto mill = plan_boatyard (plan, site, landing);
  MOPPE_CHECK (mill && mill->mill && mill->woodlot.points.empty ());
  // An unfordable channel separates even that mill from its shore.
  const auto before = site.ground;
  site.ground = [before] (plan_position_t p) {
    if (abs (x_of (p) - 605.f * u::m) < 6.f * u::m)
      return terrain::surface_elevation_point (47.f * u::m);
    return before (p);
  };
  MOPPE_CHECK (!plan_boatyard (plan, site, landing));
}

MOPPE_TEST (boatyard_keeps_the_passing_aisle_dry_across_a_seam) {
  const auto period = test_waterway::lake ().period;
  Boatyard yard { .jetty = test_waterway::jetty (1, 1500, 1) };
  yard.crossing.level = 50.f * u::m;
  yard.workshop = carpentry::fit_work_bay (
    [] (meters_t, meters_t) {
      return carpentry::Sounding { .3f * u::m, .3f * u::m };
    },
    {});
  MOPPE_CHECK (yard.workshop && yard.workshop->guest);
  MOPPE_CHECK (yard.covered (position ({ 1996, 50.30f, 1500 }), period));
  MOPPE_CHECK (
    yard.covered (yard.waterline ().world (*yard.workshop->guest), period));
  MOPPE_CHECK (!yard.covered (position ({ 1996, 56, 1500 }), period));
  MOPPE_CHECK (!yard.covered (position ({ 1996, 50.3f, 1504 }), period));
  MOPPE_CHECK (!yard.covered (yard.jetty.root, period));
  yard.workshop.reset ();
  MOPPE_CHECK (!yard.covered (position ({ 1996, 50.3f, 1500 }), period));
}

MOPPE_TEST (boatyard_board_moves_only_between_reachable_supports) {
  using Place = ShoreRepair::Place;
  using Verb = Affordance::Verb;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     terrain::surface_elevation_point (48.f * u::m));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 80, 256));
  world.resolution = 129;
  GameSession session (world, surface);
  session.start_on_foot ();
  PlacesPlan sites;
  sites.period = plan_extent (256.f * u::m, 256.f * u::m);
  const auto pier = [] (float x, float sign, bool tended) {
    auto j = test_waterway::jetty (x, 120, sign);
    auto fit = carpentry::fit_brygga (j.length,
                                      j.half_width,
                                      (tended ? .9f : .1f) * proportion[one],
                                      [] (meters_t station, meters_t) {
                                        const auto h =
                                          .2f * u::m - station * .18f;
                                        return carpentry::Sounding { h, h };
                                      });
    MOPPE_CHECK (fit.has_value ());
    j.fitted = std::make_shared<const carpentry::Brygga> (*fit);
    return j;
  };
  auto yard = std::make_shared<Boatyard> ();
  yard->crossing.level = 50.f * u::m;
  yard->jetty = pier (243, 1, true);
  yard->workshop = carpentry::fit_work_bay (
    [] (meters_t, meters_t) {
      return carpentry::Sounding { .3f * u::m, .3f * u::m };
    },
    {});
  const auto client = pier (103, -1, false);
  sites.boatyard = yard;
  Surroundings around;
  around.places = &sites;
  around.pier = &client;
  around.surface = &surface;
  around.world = &world;
  const auto act = [&] (Verb verb) {
    Affordances list;
    MOPPE_CHECK (repair::offer (list, session, around));
    const auto a = list.for_button (Button::use);
    MOPPE_CHECK (a && a->verb == verb);
    perform (session, surface, &around, *a);
    repair::step (session, around, 1.f * u::s);
  };
  auto& state = session.logic ().m_shore_repair;
  MOPPE_CHECK (!state.prepare (*yard, yard->jetty));
  MOPPE_CHECK (state.prepare (*yard, client));
  MOPPE_CHECK (!state.prepare (*yard, client));
  MOPPE_CHECK (state.place == Place::bench && !state.resting ());
  const auto workshop = yard->waterline ();
  const auto table = workshop.world (
    displacement (.95f * u::m, .3f * u::m, carpentry::WorkBay::bench_z));
  session.walker ().spawn (table, workshop.across ());
  act (Verb::lift_plank);
  act (Verb::return_plank);
  act (Verb::lift_plank);
  const auto at_end = [&] (const Jetty& j) {
    const auto tip = spatial::moved (j.root, j.out, j.length - .94f * u::m);
    session.walker ().spawn (tip, j.out);
    repair::step (session, around, 1.f * u::s);
  };
  const auto moor = [&] (const Jetty& j) {
    const SiteFrame site { j.root, j.out };
    const bool out = &j == &yard->jetty;
    const auto p = freight_berth (
      j, test_waterway::lake (), out ? Mooring::departure : Mooring::arrival);
    MOPPE_CHECK (p.has_value ());
    session.boat ().place (*p, out ? j.out : -j.out, yard->crossing.level);
    const auto step = repair::landing (session.boat (), around);
    MOPPE_CHECK (step.has_value ());
    session.walker ().spawn (*step, out ? site.across () : -site.across ());
    const auto reach = plan (repair::cargo (session.boat ())) - plan (*step);
    MOPPE_CHECK (length (reach) < .7f * u::m);
  };
  at_end (yard->jetty);
  perform (session, surface, &around, { .verb = Verb::load_plank });
  MOPPE_CHECK (state.place == Place::carried && !state.resting ());
  moor (yard->jetty);
  act (Verb::load_plank);
  MOPPE_CHECK (state.place == Place::aboard && !state.resting ());
  // An old click on the boat cannot carry the plank across the water.
  at_end (client);
  perform (session, surface, &around, { .verb = Verb::unload_plank });
  MOPPE_CHECK (state.place == Place::aboard && !state.resting ());
  moor (client);
  act (Verb::unload_plank);
  MOPPE_CHECK (state.place == Place::carried && !state.resting ());
  at_end (client);
  act (Verb::mend_pier);
  MOPPE_CHECK (state.resting () && state.resting ()->fastened);
  MOPPE_CHECK (!state.prepare (*yard, client));
}

MOPPE_TEST (freight_berth_allows_the_bow_but_keeps_the_propeller_clear) {
  using namespace test_waterway;
  const auto pier = jetty (1000, 1000, 1);
  auto chart = lake ();
  const auto edge = [&] (meters_t height) {
    chart.ground = [height] (plan_position_t p) {
      return terrain::surface_elevation_point (
        x_of (p) < 1009.f * u::m ? height : 48.f * u::m);
    };
  };
  edge (49.78f * u::m);
  MOPPE_CHECK (!freight_berth (pier, chart, Mooring::departure));
  MOPPE_CHECK (freight_berth (pier, chart, Mooring::arrival).has_value ());
  edge (49.91f * u::m);
  MOPPE_CHECK (!freight_berth (pier, chart, Mooring::arrival));
}

MOPPE_TEST (pier_ledger_remembers_only_a_settled_board_on_the_same_deck) {
  namespace fs = std::filesystem;
  using Place = ShoreRepair::Place;
  auto pier = test_waterway::jetty (132, 118, 1);
  auto fit = carpentry::fit_brygga (pier.length,
                                    pier.half_width,
                                    .1f * proportion[one],
                                    [] (meters_t station, meters_t) {
                                      const auto h =
                                        .2f * u::m - station * .18f;
                                      return carpentry::Sounding { h, h };
                                    });
  MOPPE_CHECK (fit.has_value () && fit->missing_end ());
  pier.fitted = std::make_shared<const carpentry::Brygga> (*fit);
  auto job = PierLedger { 123, 4096, test_waterway::lake ().period, pier };
  const auto token = std::chrono::steady_clock::now ().time_since_epoch ();
  const auto path = fs::temp_directory_path () /
                    ("moppe-repair-" + std::to_string (token.count ()));
  ShoreRepair work;
  MOPPE_CHECK (work.deliver (pier));
  MOPPE_CHECK (!job.record (path, work));
  work.place = Place::fastened;
  work.station = fit->length - fit->pitch () / 2;
  work.age = ShoreRepair::touch / 2;
  MOPPE_CHECK (!job.record (path, work));
  MOPPE_CHECK (!fs::exists (path));
  work.age = ShoreRepair::touch;
  MOPPE_CHECK (job.record (path, work));
  MOPPE_CHECK (job.record (path, work));
  auto it = fs::directory_iterator (path);
  MOPPE_CHECK (it != fs::end (it));
  const auto file = it->path ();
  MOPPE_CHECK (++it == fs::end (it));

  ShoreRepair visitor;
  visitor.place = Place::bench;
  auto west = job;
  west.seed++;
  MOPPE_CHECK (!west.recall (path, visitor));
  west.seed--;
  west.resolution /= 2;
  MOPPE_CHECK (!west.recall (path, visitor));
  const auto root = pier.root;
  pier.root = spatial::moved (root, pier.out, 1.f * u::m);
  MOPPE_CHECK (!job.recall (path, visitor));
  pier.root = root;
  MOPPE_CHECK (job.recall (path, visitor));
  MOPPE_CHECK (visitor.resting () == work.resting ());
  MOPPE_CHECK (!visitor.deliver (pier));
  fs::resize_file (file, 8);
  visitor = {};
  MOPPE_CHECK (!job.recall (path, visitor));
  MOPPE_CHECK (!job.record (path, work));
  MOPPE_CHECK (fs::file_size (file) == 8);
  MOPPE_CHECK (visitor.place == Place::absent);
  fs::remove (file);
  fs::remove (path);
}
