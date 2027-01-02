#include <moppe/game/demo_pilot.hh>
#include <moppe/game/staging_lane.hh>
#include <moppe/terrain/roads.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <limits>

namespace moppe::game {
  MOPPE_TEST (demo_jeep_steers_clear_in_vehicle_lengths) {
    test::RoadFixture yard ([] (float, float) { return 10.f * u::m; },
                            256.f * u::m,
                            128,
                            meters_t {},
                            14.f * u::m);
    GameSession session (yard.params, yard.generated.surface ());
    session.set_mode (Doing::driving (Machine::jeep));
    DemoPilot pilot;
    Parking parking;
    const auto ground = yard.ground ();
    const auto start = position (Vec3 (80, 10, 80));
    for (auto size :
         { AvatarSize::Tiny, AvatarSize::Normal, AvatarSize::Colossal }) {
      auto& avatar = session.logic ().m_customization.avatar;
      avatar.size = size;
      session.apply_avatar_scale ();
      session.jeep ().place (start, unit_direction (Vec3 (1, 0, 0)));
      const auto factor = avatar.scale ().numerical_value_in (one);
      const auto steer = [&] (float side) {
        yard.trunks.set_trunks ({}, ground.period ());
        const mov::SolidBox post[] = {
          { .center = position (Vec3 (80 + 4 * factor, 10, 80 + side * factor)),
            .half_extents = spatial_extent_in_metres (Vec3 (.04f, 2, .04f)) }
        };
        yard.trunks.append_boxes (post);
        yard.trunks.focus (start);
        return pilot.steer ({}, session, parking, ground, {}, .016f * u::s)
          .turn;
      };
      MOPPE_CHECK (abs (steer (1.f)) == 1.f * control_signal[one]);
      MOPPE_CHECK (steer (-1.f) == -steer (1.f));
      MOPPE_CHECK (steer (3.f) == control_signal_t {});
    }
  }

  MOPPE_TEST (demo_options_belong_to_one_game_and_keep_the_selected_road) {
    DemoPilot a (DemoOptions::parse ("jeep", "auto", false));
    DemoPilot b (DemoOptions::parse ("wheelie", "82.5", true));
    MOPPE_CHECK (a.options ().pilot () && b.options ().pilot ());
    MOPPE_CHECK (a.options ().automatic_road && !a.options ().road_mark);
    MOPPE_CHECK (!a.options ().remote && b.options ().remote);
    MOPPE_CHECK (!b.options ().automatic_road);
    MOPPE_CHECK (b.options ().road_mark == 82.5f * u::m);
    MOPPE_CHECK (a.options ().name == "jeep");
    for (auto run : { "fire_truck", "fire_hose", "pogo_hose" }) {
      MOPPE_CHECK (DemoOptions::parse (run, nullptr, false).automatic_road);
      MOPPE_CHECK (!DemoOptions::parse (run, "off", false).automatic_road);
      MOPPE_CHECK (DemoOptions::parse (run, "12", false).road_mark ==
                   12.f * u::m);
    }
    MOPPE_CHECK (DemoOptions::parse ("downhill", nullptr, false).pilot ());
    MOPPE_CHECK (DemoOptions::parse ("rally", nullptr, false).pilot ());
    MOPPE_CHECK (!DemoOptions::parse ("rally-start", nullptr, false).pilot ());
    for (auto scene :
         { "", "train", "farewell", "ferry", "crane-start", "downhill-start" })
      MOPPE_CHECK (!DemoOptions::parse (scene, nullptr, false).pilot ());
    for (auto road : { "", " ", "12m", "nan", "inf", "runabout" }) {
      auto options = DemoOptions::parse ("1", road, false);
      MOPPE_CHECK (!options.automatic_road && !options.road_mark);
    }
    MOPPE_CHECK (DemoOptions::parse ("1", "0", false).road_mark == meters_t {});
    const auto shot = DemoOptions::parse ("1", "63400,35500,-80", false);
    MOPPE_CHECK (shot.start && !shot.automatic_road && !shot.road_mark);
    MOPPE_CHECK (shot.start->at == plan_position (63400.f, 35500.f));
    MOPPE_CHECK (shot.start->heading == -80.f * u::deg);
    for (auto bad : { "1,,2", "1,2,", "1,2,nan", "1,2,3x" })
      MOPPE_CHECK (!DemoOptions::parse ("1", bad, false).start);
  }

  MOPPE_TEST (walk_and_drive_staging_choose_continuous_tread_across_the_seam) {
    using u::m;
    const auto period = plan_extent (1024.f * m, 1024.f * m);
    const auto spawn = plan_position (0, 0);
    const auto line = [] (meters_t z, grade_t slope = {}) {
      terrain::Road road;
      for (int i = -12; i <= 12; ++i) {
        const auto offset = 10.f * i * u::m;
        road.points.push_back (plan_position (1024.f * u::m + offset, z));
        road.heights.push_back (terrain::surface_elevation_point (
          30.f * u::m + offset * slope.numerical_value_in (one)));
      }
      return road;
    };
    terrain::RoadNetwork network;
    const auto choose = [&] (LaneRequest request = {}) {
      const terrain::RoadSurface roads (network, period);
      return staging_lane (network, roads, period, spawn, request);
    };
    MOPPE_CHECK (!choose ());
    network.roads.push_back (line (72.f * m));
    network.roads.back ().kind = terrain::Road::Kind::Footpath;
    MOPPE_CHECK (!choose ());
    network.roads.push_back (line (170.f * m, .17f * grade[one]));
    MOPPE_CHECK (!choose ());
    network.roads.push_back (line (210.f * m));
    const auto walk = choose ();
    MOPPE_CHECK (walk.has_value ());
    MOPPE_CHECK_NEAR (meters_value (x_of (walk->start)), -15.f, .01f);
    MOPPE_CHECK_NEAR (meters_value (z_of (walk->end)), 210.f, .01f);
    const LaneRequest drive { 192.f * m, 1.4f * m };
    const auto run = choose (drive);
    MOPPE_CHECK (run.has_value ());
    MOPPE_CHECK_NEAR (meters_value (x_of (run->start)), -96.f, .01f);
    MOPPE_CHECK_NEAR (meters_value (x_of (run->end)), 96.f, .01f);
    MOPPE_CHECK (!choose ({ 40.f * m, 12.f * m }));
    MOPPE_CHECK (!choose ({ std::numeric_limits<float>::infinity () * m }));
    network.roads.back ().bridges.push_back ({ .first = 9, .last = 14 });
    MOPPE_CHECK (!choose (drive));
    MOPPE_CHECK (choose ().has_value ());
  }
}
