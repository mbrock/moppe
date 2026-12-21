#include <moppe/game/harbor.hh>
#include <moppe/game/market.hh>
#include <moppe/terrain/torus.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>

using namespace moppe;
using namespace moppe::game;

namespace test_harbor {
  // The town lies across the map seam, 136 m from the sea.
  PlaceGround coast () {
    const auto sea = terrain::surface_elevation_point (50.f * u::m);
    const auto period = plan_extent (1600.f * u::m, 1600.f * u::m);
    return {
      .ground =
        [sea, period] (plan_position_t p) {
          const auto d =
            terrain::torus_offset (plan_position (1560, 750), p, period);
          return sea + (136.f * u::m - x_of (d)) * .054f;
        },
      .water = [sea] (plan_position_t) { return sea; },
      .sea_level = sea,
      .period = period,
    };
  }
  terrain::RoutePlace hub () {
    return { .kind = terrain::PlaceKind::Harbor,
             .at = plan_position (1560, 750),
             .node = 0 };
  }
}

MOPPE_TEST (harbor_goes_from_the_road_to_deep_water_across_a_seam) {
  const auto sea = test_harbor::coast ();
  const auto origin = test_harbor::hub ();
  const auto p = survey_harbor (origin, sea, {});
  MOPPE_CHECK (p.has_value ());
  MOPPE_CHECK (p->depth >= .6f * u::m);
  MOPPE_CHECK (p->walk.points.front () == origin.at);
  MOPPE_CHECK (p->walk.distance > 130.f * u::m &&
               p->walk.distance < 136.f * u::m);
  MOPPE_CHECK (x_of (p->walk.points.back ()) > 1600.f * u::m);
  MOPPE_CHECK (x_of (p->jetty.root) < 96.f * u::m);
  MOPPE_CHECK (p->jetty.length < 20.f * u::m);
  MOPPE_CHECK (p->carry > 125.f * u::s);
}

MOPPE_TEST (harbor_needs_a_dry_carry_and_a_calm_sea) {
  auto sea = test_harbor::coast ();
  auto h = test_harbor::hub ();
  const auto floor = sea.ground;
  sea.ground = [floor] (plan_position_t p) {
    return abs (x_of (p) - 25.f * u::m) < 5.f * u::m
             ? terrain::surface_elevation_point (49.8f * u::m)
             : floor (p);
  };
  MOPPE_CHECK (!survey_harbor (h, sea, {}));
  sea = test_harbor::coast ();
  sea.sea = [] (plan_position_t) { return false; };
  MOPPE_CHECK (!survey_harbor (h, sea, {}));
  sea = test_harbor::coast ();
  h.abandoned = 2.f * age[astronomy::Julian_year];
  MOPPE_CHECK (!survey_harbor (h, sea, {}));
}

MOPPE_TEST (harbor_last_step_moves_without_moving_the_boat) {
  const auto sea = test_harbor::coast ();
  auto h = survey_harbor (test_harbor::hub (), sea, {});
  MOPPE_CHECK (h.has_value ());
  const auto depth = [] (meters_t z, meters_t) {
    const auto y = -.02f * u::m - z * .07f;
    return carpentry::Sounding { y, y };
  };
  const auto prior = *h;
  const auto fit = fit_wharf (*h, depth, sea.period);
  MOPPE_CHECK (fit && fit->step <= .28f * u::m);
  MOPPE_CHECK (h->jetty.length > prior.jetty.length);
  MOPPE_CHECK (h->walk.distance < prior.walk.distance);
  MOPPE_CHECK (h->walk.distance + h->jetty.length ==
               prior.walk.distance + prior.jetty.length);
  const auto tip = [] (const Harbor& h) {
    return h.walk.points.back () + plan (along (h.jetty.out, h.jetty.length));
  };
  MOPPE_CHECK (length (tip (*h) - tip (prior)) < .001f * u::m);
  MOPPE_CHECK (!fit_wharf (
    *h,
    [] (meters_t, meters_t) {
      return carpentry::Sounding { -.1f * u::m, -.1f * u::m };
    },
    sea.period));
}

MOPPE_TEST (harbor_shares_a_trail_across_a_seam_and_leaves_it_at_a_fork) {
  const auto sea = test_harbor::coast ();
  terrain::RouteGraph roads;
  roads.period = sea.period;
  roads.places.push_back (test_harbor::hub ());
  const auto here = roads.places[0].at;
  roads.ways.push_back ({ .from = 4,
                          .to = 0,
                          .tier = terrain::WayTier::Trail,
                          .points = { plan_position (50, 802),
                                      plan_position (33, 755),
                                      plan_position (12, 753),
                                      here } });
  auto h = survey_harbor (roads.places[0], sea, {});
  MOPPE_CHECK (h.has_value ());
  const auto prior = *h;
  follow_existing_path (*h, roads, sea, {});
  MOPPE_CHECK (h->fork == 2);
  MOPPE_CHECK (h->walk.points[2] == plan_position (1633, 755));
  MOPPE_CHECK (!h->tread ().empty ());
  MOPPE_CHECK (h->tread ().front () == h->walk.points[2]);
  MOPPE_CHECK (h->walk.points.back () == prior.walk.points.back ());
  MOPPE_CHECK (h->walk.distance > prior.walk.distance);
  MOPPE_CHECK (h->carry >= prior.carry && h->carry <= prior.carry * 1.12f);
  h = prior;
  roads.ways[0].abandoned = 2.f * age[astronomy::Julian_year];
  follow_existing_path (*h, roads, sea, {});
  MOPPE_CHECK (!h->fork && h->walk.points == prior.walk.points);
}

MOPPE_TEST (harbor_path_leaves_the_existing_trail_cut_alone) {
  using namespace terrain;
  Road r { .kind = Road::Kind::Footpath,
           .points = { plan_position (100, 100), plan_position (100, 200) },
           .tier = WayTier::Trail };
  const auto cut = surface_elevation_point (52.17f * u::m);
  const auto field = cut + .465f * u::m;
  r.heights.assign (r.points.size (), cut);
  r.outslope.resize (r.points.size ());
  RoadNetwork net;
  net.roads = { r };
  const auto period = plan_extent (400.f * u::m, 400.f * u::m);
  RoadSurface road (net, period);
  Harbor port;
  port.walk.points = { plan_position (100, 100),
                       plan_position (100, 150),
                       plan_position (130, 165),
                       plan_position (144, 164) };
  port.fork = 1;
  const auto tread = port.tread ();
  MOPPE_CHECK (tread.size () == 3);
  MOPPE_CHECK (tread.front () == port.walk.points[port.fork]);
  MOPPE_CHECK (tread.back () == port.walk.points.back ());
  auto built = road;
  built.add_footpath (tread);
  // The paint begins precisely at the fork, even though the older
  // bench still carries the walker all the way down its sloping edge.
  MOPPE_CHECK (built.segment_rows ().size () > road.segment_rows ().size ());
  const auto& fork = built.segment_rows ()[road.segment_rows ().size ()];
  MOPPE_CHECK (plan_position (fork[0], fork[1]) == tread.front ());
  for (int i = 0; i <= 160; ++i) {
    const auto x = (100.f + .10f * i) * u::m;
    const auto q = plan_position (x, 150.f * u::m + .05f * i * u::m);
    MOPPE_CHECK (built.ground (q, field) == road.ground (q, field));
  }
}

MOPPE_TEST (site_treads_reach_across_the_verge_of_a_forest_track) {
  using namespace terrain;
  const auto cut = surface_elevation_point (14.f * u::m);
  RoadNetwork net;
  net.roads.push_back (
    { .points = { plan_position (100, 100), plan_position (100, 200) },
      .heights = { cut, cut },
      .tier = WayTier::ForestTrack });
  const RoadSurface road (net, plan_extent (400.f * u::m, 400.f * u::m));
  auto built = road;
  // Even the whole walk to a nearby door can fit inside the old
  // exclusion around a road. Preserve the bend beside the door.
  SiteTrail walk { .points = { plan_position (100, 150),
                               plan_position (104, 151),
                               plan_position (105, 153) } };
  MOPPE_CHECK (walk.tread (2).empty ());
  MOPPE_CHECK (walk.tread (3).empty ());
  built.add_footpath (walk.tread ());
  const auto rows = built.segment_rows ();
  const auto old = road.segment_rows ().size ();
  MOPPE_CHECK (rows.size () == old + 2 * RoadSurface::rows_per_segment);
  for (std::size_t i = 0; i < 2; ++i) {
    const auto& span = rows[old + i * RoadSurface::rows_per_segment];
    MOPPE_CHECK (plan_position (span[0], span[1]) == walk.points[i]);
    MOPPE_CHECK (plan_position (span[2], span[3]) == walk.points[i + 1]);
  }
  const auto field = cut + .5f * u::m;
  for (int i = 0; i <= 60; ++i) {
    const auto q = plan_position (100.f + .10f * i, 151.f);
    MOPPE_CHECK (built.ground (q, field) == road.ground (q, field));
  }
}
