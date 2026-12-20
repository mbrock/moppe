#include <moppe/game/boatyard.hh>
#include <moppe/game/lake_route.hh>
#include <moppe/game/shore_plan.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>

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

MOPPE_TEST (lake_route_sails_the_short_way_across_a_seam) {
  using namespace test_waterway;
  const auto left = jetty (1900, 1000, 1);
  const auto right = jetty (100, 1000, -1);
  const auto chart = lake ();
  const auto path = sound_crossing (left, right, chart);
  MOPPE_CHECK (path && path->points.size () == 4);
  MOPPE_CHECK (path->distance > 175.f * u::m && path->distance < 176.f * u::m);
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
  MOPPE_CHECK (route && route->points.size () > 4);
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
