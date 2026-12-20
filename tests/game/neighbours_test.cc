#include <moppe/game/convivial_places.hh>
#include <moppe/game/market.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/hand_over.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>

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
