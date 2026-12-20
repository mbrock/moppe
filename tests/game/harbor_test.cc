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
