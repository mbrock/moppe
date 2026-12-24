#include <moppe/game/chase_camera.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/roads.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>

namespace {
  using namespace moppe;

  // Level ground ten metres up, two hundred metres across.
  map::SurfaceGeometry level_ground () {
    map::SurfaceGeometry surface =
      map::SurfaceGeometry (terrain::TerrainDomain (
        17, 17, spatial_extent_in_metres (Vec3 (200, 0, 200))));
    std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                       terrain::surface_elevation_point (10.0f * u::m));
    map::rebuild_geometry (surface);
    return surface;
  }
}

MOPPE_TEST (survey_camera_matches_the_game_through_a_turn_and_low_glance) {
  const auto surface = level_ground ();
  const mov::WalkingGround survey ([] (plan_position_t) { return 10.f * u::m; },
                                   {});
  game::ChaseCamera world (15.f * u::deg, 5.f * u::m);
  auto garden = world;
  const auto dt = seconds (1.f / 60.f);
  for (int i = 0; i < 180; ++i) {
    const auto t = std::min (i, 90) * u::deg;
    const direction_t forward = unit_direction (Vec3 (sin (t), 0, cos (t)));
    for (auto* camera : { &world, &garden }) {
      camera->aim ({}, (i >= 60 && i < 100 ? -.6f : 0.f) * u::rad);
      camera->update (
        position (Vec3 (100 - 12 * cos (t), 11, 100 + 12 * sin (t))),
        forward,
        velocity (i < 90 ? direction_value (forward) * 12.57f : Vec3 ()),
        dt);
    }
    world.limit (surface, dt);
    garden.limit (survey, dt);
    MOPPE_CHECK ((world.position () - garden.position ()).magnitude () <
                 .001f * u::m);
    MOPPE_CHECK (y_of (garden.position ()) >= 10.49f * u::m);
    if (i == 45)
      MOPPE_CHECK (direction_value (garden.forward ())[0] < sin (t) - .1f);
  }
}

// At 79 km a float steps by 7.8 mm. Give both cameras exactly the same
// pivot steps, but much smaller orbit and spring steps between them.
MOPPE_TEST (chase_camera_tracks_small_motion_far_from_origin) {
  const auto surface = level_ground ();
  game::ChaseCamera near (12 * u::deg, 3.8f * u::m);
  game::ChaseCamera far (12 * u::deg, 3.8f * u::m);
  const seconds_t dt = seconds (1.f / 120.f);
  const displacement_t shift = displacement (Vec3 (79000, 0, 79000));
  for (int i = 0; i < 240; ++i) {
    const position_t pivot = position (Vec3 (100 + (i / 4) / 128.f, 12, 100));
    const auto step = [&] (game::ChaseCamera& camera, position_t point) {
      camera.aim (i * 0.0003f * u::rad, i * 0.0001f * u::rad);
      camera.update (point,
                     unit_direction (Vec3 (0, 0, 1)),
                     velocity (Vec3 (120.f / 512.f, 0, 0)),
                     dt);
      camera.limit (surface, dt);
    };
    step (near, pivot);
    step (far, pivot + quantity_cast<isq::position_vector> (shift));
    if (i == 120) {
      const auto checkpoint = far.state ();
      far.restore (near.state ());
      far.restore (checkpoint);
    }
    MOPPE_CHECK (length (direction_value (near.forward ()) -
                         direction_value (far.forward ())) < 1e-6f);
    const position_t expected =
      near.position () + quantity_cast<isq::position_vector> (shift);
    MOPPE_CHECK ((expected - far.position ()).magnitude () < 0.01f * u::m);
    for (int axis = 0; axis < 3; ++axis)
      MOPPE_CHECK_NEAR (far.view_matrix ().at (axis, 2),
                        -direction_value (near.forward ())[axis],
                        1e-6f);
  }
}

MOPPE_TEST (a_long_lens_keeps_submillimetre_steps_through_projection) {
  game::ChaseCamera camera (12 * u::deg, 3.8f * u::m);
  const auto origin = position (Vec3 (76200, 12, 73120));
  const auto target = displacement (Vec3 (.051f, 1.29f, .061f));
  const auto from = displacement (Vec3 (.48f, .094f, 1.63f));
  for (int i = 0; i < 48; ++i) {
    const auto step = displacement (i * .00025f * u::m, {}, {});
    camera.place_about (origin, target + from + step, target + step);
    render::FrameParams frame {};
    frame.view = camera.view_matrix ();
    frame.camera_pos = camera.position ();
    frame.eye_residual = camera.view_remainder ();
    const auto p =
      quantity_cast<isq::displacement> (origin - frame.camera_pos) + target;
    const auto seen =
      frame.relative_view ().transform_point (displacement_value (p));
    const auto wanted =
      frame.view.transform_vector (-displacement_value (from + step));
    MOPPE_CHECK (length (seen - wanted) < .000001f);
  }
}

// Looking aside at speed, the camera stands beside the machine, not
// dragged round behind it by the speed.
MOPPE_TEST (chase_camera_looks_aside_at_speed) {
  const map::SurfaceGeometry surface = level_ground ();
  game::ChaseCamera camera (18 * u::deg, 6.5f * u::m);
  const seconds_t dt = seconds (1.0f / 60.0f);
  const Vec3 heading (0, 0, 1);
  const Vec3 moving = heading * 25.0f;
  Vec3 subject (100, 11, 10);
  camera.aim (1.5707963f * u::rad, 0.0f * u::rad);
  for (int step = 0; step < 240; ++step) {
    subject += moving * (1.0f / 60.0f);
    camera.update (
      position (subject), unit_direction (heading), velocity (moving), dt);
    camera.limit (surface, dt);
  }
  const Vec3 offset = position_value (camera.position ()) - subject;
  const float along = dot (offset, heading);
  const float across = std::abs (static_cast<float> (offset[0]));
  MOPPE_CHECK (across > 5.0f);
  MOPPE_CHECK (std::abs (along) < 0.15f * across);
}

// Looking up from beside a walker, the camera comes down below their
// shoulders and in over the ground, and looks up past them, but never
// into the ground.
MOPPE_TEST (chase_camera_looks_up_from_low_without_entering_the_ground) {
  const map::SurfaceGeometry surface = level_ground ();
  game::ChaseCamera camera (10 * u::deg, 3.8f * u::m);
  camera.frame (10 * u::deg, 3.8f * u::m, 0.9f * u::m);
  const seconds_t dt = seconds (1.0f / 60.0f);
  const Vec3 pivot (100, 11.35f, 100);
  camera.aim (0.0f * u::rad, (-0.75f - 0.17453f) * u::rad);
  for (int step = 0; step < 180; ++step) {
    camera.update (position (pivot),
                   unit_direction (Vec3 (0, 0, 1)),
                   velocity (Vec3 ()),
                   dt);
    camera.limit (surface, dt);
  }
  const Vec3 eye = position_value (camera.position ());
  MOPPE_CHECK (eye[1] >= 10.45f);
  MOPPE_CHECK (eye[1] < pivot[1] - 0.3f);
  MOPPE_CHECK (length (eye - pivot) < 3.0f);
  MOPPE_CHECK (direction_value (camera.forward ())[1] > 0.4f);
}

MOPPE_TEST (a_low_orbit_clears_the_track_and_can_still_pass_under_a_bridge) {
  const auto surface = level_ground ();
  terrain::RoadNetwork network;
  auto& road = network.roads.emplace_back ();
  road.tier = terrain::WayTier::ForestTrack;
  road.points = { plan_position (100.f, 50.f),
                  plan_position (100.f, 75.f),
                  plan_position (100.f, 125.f),
                  plan_position (100.f, 150.f) };
  road.heights.assign (4, terrain::surface_elevation_point (15.f * u::m));
  const auto period = plan_extent (200.f * u::m, 200.f * u::m);
  for (const bool bridge : { false, true }) {
    if (bridge)
      road.bridges.push_back ({ .first = 1, .last = 2 });
    const terrain::RoadSurface roads (network, period);
    mov::attach_roads (surface, &roads);
    const auto at = plan_position (100.f, 100.f);
    if (bridge)
      MOPPE_CHECK (mov::terrain_floor (surface, at, 11.f * u::m) < 11.f * u::m);
    game::ChaseCamera camera (10 * u::deg, 4.f * u::m);
    camera.frame (10 * u::deg, 4.f * u::m, .9f * u::m);
    camera.aim (0.f * u::rad, -.92f * u::rad);
    const auto dt = seconds (1.f / 60.f);
    for (int i = 0; i < 120; ++i) {
      camera.update (at_height (at, 16.35f * u::m),
                     unit_direction (Vec3 (0, 0, 1)),
                     velocity (Vec3 ()),
                     dt);
      camera.limit (surface, dt);
    }
    const auto eye = camera.position ();
    const auto bed = mov::mesh_contact (surface, plan (eye));
    mov::attach_roads (surface, nullptr);
    MOPPE_CHECK (y_of (eye) >= bed.height + .45f * u::m);
    MOPPE_CHECK (y_of (eye) < 16.1f * u::m);
  }
}

MOPPE_TEST (chase_camera_guards_nan_turn_aim_update_and_limit) {
  const map::SurfaceGeometry surface = level_ground ();
  game::ChaseCamera camera (18 * u::deg, 6.5f * u::m);
  const seconds_t dt = seconds (1.0f / 60.0f);
  const radians_t nan_rad = std::numeric_limits<float>::quiet_NaN () * u::rad;
  const seconds_t nan_s = seconds (std::numeric_limits<float>::quiet_NaN ());

  camera.update (position (Vec3 (100, 11, 100)),
                 unit_direction (Vec3 (0, 0, 1)),
                 velocity (Vec3 ()),
                 dt);
  camera.turn (nan_rad, nan_rad);
  camera.aim (nan_rad, nan_rad);
  camera.update (
    position (Vec3 (std::numeric_limits<float>::quiet_NaN (), 11, 100)),
    unit_direction (Vec3 (0, 0, 1)),
    velocity (Vec3 ()),
    dt);
  camera.update (position (Vec3 (100, 11, 100)),
                 unit_direction (Vec3 (0, 0, 1)),
                 velocity (Vec3 ()),
                 nan_s);
  camera.limit (surface, nan_s);

  const position_t pos = camera.position ();
  MOPPE_CHECK (std::isfinite (position_value (pos)[0]) &&
               std::isfinite (position_value (pos)[1]) &&
               std::isfinite (position_value (pos)[2]));
  const direction_t fwd = camera.forward ();
  MOPPE_CHECK (std::isfinite (direction_value (fwd)[0]) &&
               std::isfinite (direction_value (fwd)[1]) &&
               std::isfinite (direction_value (fwd)[2]));
}
