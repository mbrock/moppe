#include <moppe/game/places.hh>
#include <moppe/mov/character.hh>
#include <moppe/shared/riga_walk.hh>

#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

namespace {
  struct RigaWalkTest {
    static constexpr auto mm = .001f * u::m;
    const plan_extent_t period = plan_extent (80000.f * u::m, 80000.f * u::m);
    RigaSites sites;
    FukusimaSite& f = sites.fukusima.emplace ();
    RigaWalkways kit;
    mov::TrunkField field;
    mov::Character hiker;
    const RigaFrame west { position (Vec3 (1.45f, 104.f, 79998.f)),
                           unit_direction (Vec3 (-.97681f, 0, -.21411f)) };
    mov::WalkingGround ground { [] (plan_position_t) { return 104.f * u::m; },
                                {} };

    void start (position_t feet) {
      kit.build (sites,
                 { .ground =
                     [] (plan_position_t) {
                       return terrain::surface_elevation_point (104.f * u::m);
                     },
                   .period = period });
      field.set_trunks ({}, period);
      field.append_boxes (kit.boxes);
      field.focus (feet);
      hiker.spawn (feet);
    }

    void walk (direction_t way, int ticks) {
      const auto wish = velocity (direction_value (way) * 1.8f);
      for (int i = 0; i < ticks; ++i)
        hiker.step (
          (1.f / 120) * u::s, { .wish_velocity = wish }, ground, &field);
    }

    // Click travel takes the same horizontal waypoints as the in-game
    // follower. Vertical movement is entirely the character's own.
    RigaPassage follow (position_t to) {
      auto leg = riga_passage (sites, period, hiker.position (), to);
      MOPPE_CHECK (!leg.approach);
      MOPPE_CHECK (!leg.path.empty ());
      for (auto it = leg.path.rbegin (); it != leg.path.rend (); ++it) {
        const auto target = plan (*it);
        for (int tick = 0; tick < 800; tick += 4) {
          const auto feet = hiker.position ();
          if (length (target - plan (feet)) < .27f * u::m)
            break;
          walk (direction_of (at_height (target, y_of (feet)) - feet), 4);
        }
        MOPPE_CHECK (length (target - plan (hiker.position ())) < .27f * u::m);
      }
      return leg;
    }

    displacement_t feet (const RigaFrame& frame) const {
      return frame.local (hiker.position (), period);
    }
  };
}

MOPPE_TEST (riga_walking_up_and_down_the_treehouse_stairs_at_a_seam) {
  RigaWalkTest t;
  t.f.treehouse = t.west;
  const auto stair = treehouse_frame (t.f);
  using T = RigaWalkTest;
  t.start (stair.world (displacement (6150 * T::mm, {}, 117 * T::mm)));
  t.walk (-stair.across (), 387);
  MOPPE_CHECK (t.hiker.grounded ());
  MOPPE_CHECK (x_of (t.feet (stair)) < 1850 * T::mm);
  MOPPE_CHECK_NEAR (meters_value (y_of (t.feet (stair))), 2.329f, .022f);
  t.walk (stair.across (), 467);
  MOPPE_CHECK (x_of (t.feet (stair)) > 5750 * T::mm);
  MOPPE_CHECK_NEAR (meters_value (y_of (t.feet (stair))), 0.f, .022f);
}

MOPPE_TEST (riga_steam_room_can_be_entered_through_both_doors) {
  RigaWalkTest t;
  t.f.sauna = t.west;
  constexpr auto mm = RigaWalkTest::mm;
  t.start (t.west.world (displacement (5740 * mm, {}, 2100 * mm)));
  t.walk (-t.west.forward, 228);
  const auto lobby = t.feet (t.west);
  MOPPE_CHECK (z_of (lobby) < -900 * mm);
  MOPPE_CHECK_NEAR (meters_value (y_of (lobby)), .173f, .02f);
  t.walk (t.west.across (), 165);
  MOPPE_CHECK (x_of (t.feet (t.west)) > 7950 * mm);
  t.walk (-t.west.forward, 187);
  MOPPE_CHECK (z_of (t.feet (t.west)) < -3220 * mm);
  MOPPE_CHECK (z_of (t.feet (t.west)) > -4930 * mm);
  MOPPE_CHECK (t.hiker.grounded ());
}

MOPPE_TEST (riga_river_stair_and_boardwalk_support_the_player_above_water) {
  RigaWalkTest t;
  constexpr auto mm = RigaWalkTest::mm;
  const auto& f = t.west;
  t.f.steps = f;
  t.f.boardwalk = { f.world (displacement ({}, -1570 * mm, 4860 * mm)),
                    f.forward };
  t.f.pier = { f.world (displacement ({}, -2190 * mm, 13400 * mm)), f.forward };
  t.ground = mov::WalkingGround (
    [&] (plan_position_t p) {
      const auto q = f.local (at_height (p, {}), t.period);
      // Start on dry graded land. The sloping riverbed drops away
      // under the gangway and levels off six metres below the bank.
      return 104.f * u::m -
             std::clamp (.48f * z_of (q), meters_t {}, 6.f * u::m);
    },
    {});
  t.start (f.world (displacement ({}, {}, -910 * mm)));
  MOPPE_CHECK (t.kit.treads.size () > 12);
  t.walk (f.forward, 917);
  MOPPE_CHECK (z_of (t.feet (f)) > 11350 * mm);
  MOPPE_CHECK_NEAR (meters_value (y_of (t.feet (f))), -2.19f, .022f);
  t.walk (-f.forward, 1026);
  MOPPE_CHECK (z_of (t.feet (f)) < -150 * mm);
  MOPPE_CHECK_NEAR (meters_value (y_of (t.feet (f))), 0.f, .022f);
}

MOPPE_TEST (riga_cursor_picks_the_raised_deck_above_the_forest_floor) {
  RigaWalkTest t;
  t.f.treehouse = t.west;
  t.start (t.west.at);
  const auto down = unit_direction (Vec3 (0, -1, 0));
  const auto eye = t.west.world (displacement ({}, 10.f * u::m, {}));
  const auto range = 60.f * u::m;
  const auto hit = t.kit.hit (t.sites, t.period, eye, down, range);
  MOPPE_CHECK (hit.has_value ());
  MOPPE_CHECK_NEAR (meters_value (*hit), 7.671f, .01f);
  MOPPE_CHECK (!t.kit.hit (t.sites, t.period, eye, -down, range));
}

MOPPE_TEST (riga_clicking_upstairs_uses_the_staircase_in_both_directions) {
  RigaWalkTest t;
  t.f.treehouse = t.west;
  const auto stair = treehouse_frame (t.f);
  const auto loft = stair.world (displacement (Vec3 (-.792f, 2.329f, -1.25f)));
  const auto yard = stair.world (displacement (Vec3 (8.5f, 0, 3.25f)));
  const auto approach = riga_passage (t.sites, t.period, yard, loft).approach;
  MOPPE_CHECK (approach.has_value ());
  t.start (*approach);
  MOPPE_CHECK (!t.follow (loft).leaving);
  MOPPE_CHECK_NEAR (meters_value (y_of (t.feet (stair))), 2.329f, .022f);
  MOPPE_CHECK (t.follow (yard).leaving);
  MOPPE_CHECK_NEAR (meters_value (y_of (t.feet (stair))), 0.f, .022f);
  MOPPE_CHECK (x_of (t.feet (stair)) > 6.f * u::m);
}

MOPPE_TEST (riga_clicks_go_through_the_lobby_to_the_bench_and_back) {
  RigaWalkTest t;
  t.f.sauna = t.west;
  const auto yard = t.west.world (displacement (Vec3 (4.f, 0, 5.f)));
  const auto bench = t.west.world (displacement (Vec3 (8.18f, .18f, -3.63f)));
  const auto gate = riga_passage (t.sites, t.period, yard, bench).approach;
  MOPPE_CHECK (gate.has_value ());
  t.start (*gate);
  MOPPE_CHECK (!t.follow (bench).leaving);
  MOPPE_CHECK (z_of (t.feet (t.west)) < -3.2f * u::m);
  MOPPE_CHECK (t.follow (yard).leaving);
  MOPPE_CHECK (z_of (t.feet (t.west)) > 1.f * u::m);
}

MOPPE_TEST (riga_hinged_doors_block_only_the_closed_threshold) {
  constexpr auto mm = RigaWalkTest::mm;
  for (auto door : { yard::store, yard::tunnel, yard::toilet }) {
    RigaWalkTest t;
    t.sites.fukusima.reset ();
    auto& k = t.sites.kalna.emplace ();
    k.plot.at = k.fences.at = position (Vec3 (100, 104, 100));
    (door == yard::store    ? k.container
     : door == yard::toilet ? k.toilet
                            : k.tunnel) = t.west;
    const auto sill = yard::threshold (k, door);
    const auto start = sill.world (displacement ({}, {}, 1640 * mm));
    t.start (start);
    YardPlay garden;
    t.kit.sync (t.field, 47, t.sites, garden, t.period);
    t.walk (-sill.forward, 196);
    MOPPE_CHECK (z_of (t.feet (sill)) > 175 * mm);
    t.hiker.spawn (start);
    auto& leaf = garden.doors[door];
    leaf.open = true;
    leaf.travel = 1.f * proportion[one];
    t.kit.sync (t.field, 47, t.sites, garden, t.period);
    t.walk (-sill.forward, 225);
    const auto inside = t.feet (sill);
    MOPPE_CHECK (z_of (inside) < -282 * mm);
    if (door == yard::tunnel)
      MOPPE_CHECK (z_of (inside) < -1120 * mm);
    if (door == yard::store)
      MOPPE_CHECK (abs (y_of (inside)) < 22 * mm);
    MOPPE_CHECK (t.hiker.grounded ());
    t.walk (sill.forward, 255);
    MOPPE_CHECK (z_of (t.feet (sill)) > 380 * mm);
    leaf = {};
    t.kit.sync (t.field, 47, t.sites, garden, t.period);
    t.walk (-sill.forward, 340);
    MOPPE_CHECK (z_of (t.feet (sill)) > 175 * mm);
  }
}

MOPPE_TEST (riga_clicking_the_slide_routes_up_the_six_treads) {
  RigaWalkTest t;
  t.sites.fukusima.reset ();
  auto& k = t.sites.kalna.emplace ();
  k.plot.at = k.fences.at = position (Vec3 (100, 104, 100));
  k.platforms = k.playhouse = t.west;
  const auto f = yard::platform (k);
  const auto to = f.world (displacement (Vec3 (-1.145f, 1.249f, -1.30f)));
  const auto start = f.world (displacement (Vec3 (-1.37f, 0, 3.14f)));
  const auto route = riga_passage (t.sites, t.period, start, to);
  MOPPE_CHECK (route.approach.has_value ());
  t.start (*route.approach);
  t.follow (to);
  MOPPE_CHECK (t.hiker.grounded ());
  MOPPE_CHECK_NEAR (meters_value (y_of (t.feet (f))), 1.249f, .022f);
}

MOPPE_TEST (riga_clicking_a_red_chair_crosses_the_cap_and_bridge) {
  for (unsigned i : { 3u, 4u }) {
    RigaWalkTest t;
    t.sites.fukusima.reset ();
    auto& k = t.sites.kalna.emplace ();
    k.plot.at = k.fences.at = position (Vec3 (100, 104, 100));
    k.platforms = k.playhouse = t.west;
    const auto f = yard::platform (k);
    const auto seat = yard::seat (k, i);
    const auto to = seat.world (displacement (Vec3 (0, 0, .42f)));
    t.start (f.world (displacement (Vec3 (-1.37f, 0, 2.16f))));
    t.follow (to);
    MOPPE_CHECK (t.hiker.grounded ());
    MOPPE_CHECK (abs (y_of (t.hiker.position ()) - y_of (to)) < .082f * u::m);
  }
}

MOPPE_TEST (riga_low_speed_treads_with_full_scale_map_coordinates) {
  RigaWalkTest t;
  t.sites.fukusima.reset ();
  auto& k = t.sites.kalna.emplace ();
  k.platforms =
    k.playhouse = { position (Vec3 (31901.82f, 104.f, 26346.1f)),
                    unit_direction (Vec3 (-.0020845f, 0, .99999785f)) };
  const auto f = yard::platform (k);
  t.ground = mov::WalkingGround (
    [&] (plan_position_t p) {
      const auto q = f.local (at_height (p, {}), t.period);
      return 104.f * u::m - .081f * z_of (q);
    },
    {});
  t.start (f.world (displacement (Vec3 (-1.37f, -.1846f, 2.28f))));
  t.walk (-f.forward, 298);
  MOPPE_CHECK (t.hiker.grounded ());
  MOPPE_CHECK (z_of (t.feet (f)) < -.81f * u::m);
  MOPPE_CHECK_NEAR (meters_value (y_of (t.feet (f))), 1.249f, .022f);
}
