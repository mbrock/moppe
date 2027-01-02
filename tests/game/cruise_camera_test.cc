#include <moppe/game/adventure_camera.hh>
#include <moppe/game/cruise_camera.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/box3d_vec.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

namespace {
  using namespace moppe;

  struct CruiseRun {
    enum Landscape { water, plain, valley, inlet };

    static terrain::RoadNetwork road (Landscape land) {
      terrain::RoadNetwork roads;
      const auto h =
        terrain::surface_elevation_point ((land == water ? 55.f : 80.f) * u::m);
      roads.roads.push_back ({ .points = { plan_position (100.f, 160.f),
                                           plan_position (250.f, 160.f) },
                               .heights = { h, h },
                               .tier = terrain::WayTier::Highway });
      if (land == water)
        roads.roads.front ().bridges = { { .first = 0, .last = 1 } };
      return roads;
    }

    test::RoadFixture world;
    game::RoadRide ride { .half_width = 3.f * u::m, .joined = true };
    game::RoadLead lead { .way = plan_unit_direction (Vec2 (1, 0)),
                          .across = 1.5f * u::m,
                          .end = 72.f * u::m,
                          .cruise = 11.f * u::m / u::s };
    game::CruiseFrame frame { .heading = unit_direction (Vec3 (1, 0, 0)),
                              .speed = 10.f * u::m / u::s,
                              .road = &ride,
                              .lead = &lead,
                              .enabled = true };
    game::CruiseCamera camera;

    explicit CruiseRun (Landscape land)
        : world (
            [land] (float x, float z) {
              if (land == inlet) {
                constexpr auto mouth = 300.f * u::m;
                constexpr auto centre = 160.f * u::m;
                constexpr auto bank = 10.f * u::m;
                return (x * u::m > mouth || abs (z * u::m - centre) < bank
                          ? 48.f
                          : 52.f) *
                       u::m;
              }
              if (land == water)
                return 40.f * u::m;
              return (land == valley && z > 190.f ? 59.f : 80.f) * u::m;
            },
            640.f * u::m,
            64,
            50.f * u::m,
            100.f * u::m,
            road (land)) {
      mov::attach_roads (world.generated.surface (),
                         &world.generated.road_surface ());
      world.trunks.set_trunks ({}, world.ground ().period ());
      frame.at = world.ground ().on_ground (plan_position (160.f, 160.f));
      lead.guide.count = game::RoadGuide::capacity;
      for (std::size_t i = 0; i < lead.guide.count; ++i) {
        const auto distance = game::RoadGuide::stride * float (i);
        lead.guide.at[i] = plan (frame.at) + along (lead.way, distance);
      }
    }

    ~CruiseRun () {
      mov::attach_roads (world.generated.surface (), nullptr);
    }

    game::CruiseView tick (int count = 1) {
      game::CruiseView view;
      for (int i = 0; i < count; ++i)
        view = camera.update (world.ground (), frame, seconds (1.f / 60));
      return view;
    }

    void wall (meters_t z, meters_t span = 45.f * u::m) {
      mov::SolidBox box;
      box.half_extents =
        spatial_extent_in_metres (Vec3 (meters_value (span), 4, .5f));
      box.center = position (Vec3 (160, 57, meters_value (z)));
      world.trunks.append_boxes ({ &box, 1 });
      world.trunks.focus (frame.at);
    }
  };
}

MOPPE_TEST (adventure_camera_reads_the_view_in_the_direction_of_travel) {
  CruiseRun valley (CruiseRun::valley);
  const direction_t south = unit_direction (Vec3 (0, 0, 1));
  const auto ground = valley.world.ground ();
  const position_t feet = valley.frame.at;
  MOPPE_CHECK (game::outlook (ground, feet, south).vista >
               .5f * proportion[one]);

  CruiseRun lake (CruiseRun::water);
  const auto bridge = lake.world.ground ();
  MOPPE_CHECK (game::outlook (bridge, lake.frame.at, south).vista >
               .5f * proportion[one]);
  lake.wall (163.f * u::m);
  const auto blocked = game::outlook (bridge, lake.frame.at, south);
  MOPPE_CHECK (blocked.room < .2f * proportion[one]);
  MOPPE_CHECK (blocked.vista < .2f * proportion[one]);
  MOPPE_CHECK (game::outlook (bridge, lake.frame.at, -south).vista >
               .5f * proportion[one]);
}

MOPPE_TEST (cruise_camera_finds_a_real_view_and_returns_without_a_cut) {
  CruiseRun run (CruiseRun::water);
  const auto initial = run.tick (170);
  MOPPE_CHECK (initial.yaw == radians_t {} && initial.lower == degrees_t {});
  auto last = initial;
  for (int i = 170; i < 584; ++i) {
    const auto next = run.tick ();
    MOPPE_CHECK (abs (last.yaw - next.yaw) < .032f * u::rad);
    MOPPE_CHECK (abs (last.lower - next.lower) < .32f * u::deg);
    if (i == 315) {
      MOPPE_CHECK (abs (next.yaw) > 1.1f * u::rad);
      MOPPE_CHECK (next.lower > 5.f * u::deg);
    }
    last = next;
  }
  MOPPE_CHECK (last.yaw == radians_t {} && last.lower == degrees_t {});
}

MOPPE_TEST (cruise_camera_looks_past_trees_only_when_a_view_is_open) {
  CruiseRun run (CruiseRun::water);
  run.wall (176.f * u::m);
  MOPPE_CHECK (run.tick (320).yaw > 1.1f * u::rad);
  run.wall (144.f * u::m);
  MOPPE_CHECK (run.tick (156).yaw == radians_t {});
  MOPPE_CHECK (run.tick (600).yaw == radians_t {});

  // The bridge ahead is open but the camera would swing into a wall
  // right here, before ever reaching the view.
  CruiseRun narrow (CruiseRun::water);
  narrow.wall (154.f * u::m, 4.f * u::m);
  narrow.wall (166.f * u::m, 4.f * u::m);
  MOPPE_CHECK (narrow.tick (320).yaw == radians_t {});

  CruiseRun plain (CruiseRun::plain);
  MOPPE_CHECK (plain.tick (320).yaw == radians_t {});
  CruiseRun valley (CruiseRun::valley);
  const auto hills = valley.tick (320);
  MOPPE_CHECK (hills.yaw < -.7f * u::rad);
  MOPPE_CHECK (hills.lower > 10.f * u::deg);
}

MOPPE_TEST (cruise_camera_yields_to_orbit_zoom_and_navigation) {
  CruiseRun run (CruiseRun::water);
  MOPPE_CHECK (abs (run.tick (320).yaw) > 1.f * u::rad);
  run.frame.manual = true;
  MOPPE_CHECK (run.tick ().yaw == radians_t {});
  run.frame.manual = false;
  MOPPE_CHECK (run.tick (300).yaw == radians_t {});
  MOPPE_CHECK (abs (run.tick (190).yaw) > 1.f * u::rad);
  run.frame.zoom = 1.25f * scale_factor[one];
  MOPPE_CHECK (run.tick (90).yaw == radians_t {});
  run.frame.busy = true;
  MOPPE_CHECK (run.tick (490).yaw == radians_t {});
  run.frame.busy = false;
  MOPPE_CHECK (abs (run.tick (320).yaw) > 1.f * u::rad);
  run.lead.end = 25.f * u::m;
  MOPPE_CHECK (run.tick (80).yaw == radians_t {});
  run.lead.end = 72.f * u::m;
  run.frame.turn = .52f * control_signal[one];
  MOPPE_CHECK (run.tick (300).yaw == radians_t {});
  run.frame.turn = {};
  run.frame.enabled = false;
  MOPPE_CHECK (run.tick (300).yaw == radians_t {});
}

MOPPE_TEST (cruise_opens_for_the_lake_and_yields_on_the_same_tick) {
  CruiseRun run (CruiseRun::inlet);
  const std::array line { plan_position (60.f, 160.f),
                          plan_position (370.f, 160.f) };
  run.ride.route =
    game::water_path (line, "Lake", run.world.ground ().period ());
  MOPPE_CHECK (run.tick (60).reveal == proportion_t {});
  run.ride.offset = 200.f * u::m;
  MOPPE_CHECK (run.tick (120).reveal > .6f * proportion[one]);
  run.frame.manual = true;
  MOPPE_CHECK (run.tick ().reveal == proportion_t {});
}
