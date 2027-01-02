#include <moppe/game/bus.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/police_car_render.hh>
#include <moppe/game/rally_car_render.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/shared/walker.hh>
#include <moppe/shared/water_column.hh>

#include <tests/game/road_fixture.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <type_traits>

using namespace moppe;

namespace {
  void frame_view_check_vector (const Vec3& actual, const Vec3& expected) {
    MOPPE_CHECK_NEAR (actual[0], expected[0], 1e-6f);
    MOPPE_CHECK_NEAR (actual[1], expected[1], 1e-6f);
    MOPPE_CHECK_NEAR (actual[2], expected[2], 1e-6f);
  }

  void frame_view_check_color (DisplayColor actual, DisplayColor expected) {
    MOPPE_CHECK_NEAR (actual.red, expected.red, 1e-6f);
    MOPPE_CHECK_NEAR (actual.green, expected.green, 1e-6f);
    MOPPE_CHECK_NEAR (actual.blue, expected.blue, 1e-6f);
  }

  bool frame_view_same_matrix (const Mat4& left, const Mat4& right) {
    for (int i = 0; i < 16; ++i)
      if (left.element (i) != right.element (i))
        return false;
    return true;
  }

  struct FrameFixture {
    map::SurfaceGeometry surface =
      map::SurfaceGeometry (terrain::TerrainDomain (
        17, 17, spatial_extent_in_metres (Vec3 (160, 0, 160))));
    game::WorldParams world;
    std::unique_ptr<game::GameSession> session;
    game::GraphicsSettings graphics = game::high_graphics_settings ();

    FrameFixture () {
      std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                         moppe::terrain::surface_elevation_point (
                           (0.25f) * 40.0f * mp_units::si::metre));
      map::rebuild_geometry (surface);
      world.map_size = spatial_extent_in_metres (Vec3 (160, 40, 160));
      world.resolution = static_cast<int> (surface.domain ().width ());
      world.water_level = 4.0f * u::m;
      world.fog_scale = 0.0004f / u::m;
      session = std::make_unique<game::GameSession> (world, surface);
      session->bike ().reset (Vec3 (48, 11.2f, 48));
      session->bike ().set_heading (Vec3 (0, 0, 1));
      session->camera ().place (position (Vec3 (48, 20, 32)),
                                position (Vec3 (48, 12, 48)));
      session->logic ().m_total_time = game::play_time (12.5);
      session->logic ().m_cloudiness = 0.42f * game::cloud_cover[one];
      session->logic ().m_flare = 0.37f * proportion[one];
      session->logic ().m_fog = DisplayColor (0.4f, 0.5f, 0.6f);
      session->logic ().m_fov_k = 0.25f * blend_weight[one];
    }

    game::GameSession& running () {
      return *session;
    }
    const game::GameSession& running () const {
      return *session;
    }
  };

  game::FrameCameraReading camera_reading (const game::GameSession& session,
                                           degrees_t fov = 58.0f * u::deg) {
    return {
      .position = session.camera ().position (),
      .forward = session.camera ().forward (),
      .view = session.camera ().view_matrix (),
      .field_of_view = fov,
    };
  }

  game::FrameViewInput gameplay_input (const FrameFixture& fixture) {
    return {
      .world = fixture.world,
      .surface = fixture.surface,
      .session = fixture.running (),
      .graphics = fixture.graphics,
      .selected_camera = camera_reading (fixture.running ()),
      .scene = game::FrameSceneMode::Gameplay,
      .aspect = (16.0f / 9.0f) * aspect_ratio[one],
    };
  }

  game::FrameView clear_sun_view () {
    game::FrameView view;
    view.camera.position = position (Vec3 (10, 30, 80));
    view.lighting.sun_direction = unit_direction (Vec3 (1, 0, 0));
    return view;
  }

  void check_logic_reading (const game::GameLogicState& actual,
                            const game::GameLogicState& expected) {
    MOPPE_CHECK (actual.m_total_time == expected.m_total_time);
    MOPPE_CHECK_NEAR (seconds_value (actual.m_frame_time),
                      seconds_value (expected.m_frame_time),
                      1e-6f);
    MOPPE_CHECK_NEAR (actual.m_cloudiness.numerical_value_in (one),
                      expected.m_cloudiness.numerical_value_in (one),
                      1e-6f);
    MOPPE_CHECK_NEAR (actual.m_flare.numerical_value_in (one),
                      expected.m_flare.numerical_value_in (one),
                      1e-6f);
    frame_view_check_color (actual.m_fog, expected.m_fog);
    MOPPE_CHECK_NEAR (actual.m_shake.numerical_value_in (u::deg),
                      expected.m_shake.numerical_value_in (u::deg),
                      1e-6f);
    MOPPE_CHECK_NEAR (seconds_value (actual.m_shake_time),
                      seconds_value (expected.m_shake_time),
                      1e-6f);
    MOPPE_CHECK_NEAR (actual.m_fov_k.numerical_value_in (one),
                      expected.m_fov_k.numerical_value_in (one),
                      1e-6f);
    MOPPE_CHECK (actual.m_doing == expected.m_doing);
    MOPPE_CHECK (actual.m_cam_mode == expected.m_cam_mode);
    frame_view_check_vector (position_value (actual.m_fp_eye),
                             position_value (expected.m_fp_eye));
    MOPPE_CHECK (actual.m_score == expected.m_score);
    MOPPE_CHECK (actual.m_fx_rng == expected.m_fx_rng);
  }
}

MOPPE_TEST (frame_view_is_a_read_only_deterministic_value) {
  using ComposeFrameView = game::FrameView (*) (const game::FrameViewInput&);
  static_assert (
    std::is_same_v<decltype (&game::compose_frame_view), ComposeFrameView>);
  static_assert (std::is_copy_constructible_v<game::FrameView>);
  static_assert (std::is_copy_assignable_v<game::FrameView>);

  FrameFixture fixture;
  fixture.graphics.scene_scale = 0.75f * scale_factor[one];
  terrain::WaterSheets water (fixture.surface.domain ());
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (24.0f * u::m));
  std::ranges::fill (spatial::get<terrain::wave_amplitude> (water),
                     0.1f * terrain::wave_amplitude[one]);
  const game::GameState before = fixture.running ().state ();
  game::FrameViewInput input = gameplay_input (fixture);
  input.water = &water;

  const game::FrameView first = game::compose_frame_view (input);
  const game::FrameView second = game::compose_frame_view (input);
  const game::GameState after = fixture.running ().state ();

  check_logic_reading (after.logic, before.logic);
  frame_view_check_vector (position_value (after.fleet.bike.position),
                           position_value (before.fleet.bike.position));
  frame_view_check_vector (direction_value (after.fleet.bike.heading),
                           direction_value (before.fleet.bike.heading));
  frame_view_check_vector (position_value (after.camera.position),
                           position_value (before.camera.position));
  frame_view_check_vector (position_value (after.camera.target),
                           position_value (before.camera.target));
  MOPPE_CHECK (after.dust.emissions.size () == before.dust.emissions.size ());
  MOPPE_CHECK (after.stars.count == before.stars.count);

  MOPPE_CHECK (first.scene == game::FrameSceneMode::Gameplay);
  MOPPE_CHECK_NEAR (
    first.graphics.scene_scale.numerical_value_in (one), 0.75f, 0.0f);
  MOPPE_CHECK (first.camera_water_level.has_value ());
  MOPPE_CHECK (first.camera_water_level == second.camera_water_level);
  MOPPE_CHECK (first.visibility.underwater == second.visibility.underwater);
  MOPPE_CHECK (frame_view_same_matrix (first.camera.view, second.camera.view));
  MOPPE_CHECK (
    frame_view_same_matrix (first.camera.projection, second.camera.projection));
  frame_view_check_vector (position_value (first.camera.position),
                           position_value (second.camera.position));
  frame_view_check_vector (direction_value (first.camera.right),
                           direction_value (second.camera.right));
  frame_view_check_vector (direction_value (first.camera.up),
                           direction_value (second.camera.up));
  frame_view_check_vector (direction_value (first.camera.frame_forward),
                           direction_value (second.camera.frame_forward));
  frame_view_check_color (first.lighting.clear_color,
                          second.lighting.clear_color);
  MOPPE_CHECK_NEAR (
    first.lighting.sun_visibility.numerical_value_in (one),
    fixture.running ().logic ().m_flare.numerical_value_in (one),
    1e-6f);
  frame_view_check_vector (position_value (first.environment.camera_pos),
                           position_value (first.camera.position));
  frame_view_check_vector (direction_value (first.environment.cam_right),
                           direction_value (first.camera.right));
  frame_view_check_vector (direction_value (first.environment.cam_up),
                           direction_value (first.camera.up));
  frame_view_check_vector (direction_value (first.environment.cam_forward),
                           direction_value (first.camera.frame_forward));
}

MOPPE_TEST (frame_view_snapshots_hud_and_overlay_readings) {
  FrameFixture fixture;
  game::GameSession& session = fixture.running ();
  game::GameLogicState& logic = session.logic ();
  logic.m_health = 83.0f * game::health[one];
  logic.m_odometer = 1234.0 * u::m;
  logic.m_lives = 6;
  logic.m_score = 420;
  logic.m_jump_airtime = 2.75f * u::s;
  logic.m_jump_peak_spin = 1.5707963f * u::rad;
  logic.m_landed_spin = 180.0f * u::deg;
  logic.m_landed_clean = true;
  logic.m_landed_age = 0.35f * u::s;
  logic.m_frame_time = 0.0125f * u::s;

  const game::FrameView frozen =
    game::compose_frame_view (gameplay_input (fixture));
  MOPPE_CHECK_NEAR (frozen.hud.health.numerical_value_in (one), 0.83f, 1e-6f);
  MOPPE_CHECK_NEAR (meters_value (frozen.hud.odometer), 1234.0f, 1e-6f);
  MOPPE_CHECK (frozen.hud.lives == 6);
  MOPPE_CHECK (frozen.hud.score == 420);
  MOPPE_CHECK_NEAR (seconds_value (frozen.hud.airtime), 2.75f, 1e-6f);
  MOPPE_CHECK_NEAR (frozen.hud.spin.numerical_value_in (u::deg), 90.0f, 1e-4f);
  MOPPE_CHECK_NEAR (
    frozen.hud.landed_spin.numerical_value_in (u::deg), 180.0f, 1e-6f);
  MOPPE_CHECK (frozen.hud.landed_clean);
  MOPPE_CHECK_NEAR (seconds_value (frozen.hud.landed_age), 0.35f, 1e-6f);
  MOPPE_CHECK_NEAR (seconds_value (frozen.hud.frame_time), 0.0125f, 1e-6f);
  MOPPE_CHECK_NEAR (
    frozen.hud.heading.numerical_value_in (u::rad), 0.0f, 1e-6f);

  logic.m_score = 7;
  session.bike ().reset (Vec3 (96, 11.2f, 48));
  session.bike ().set_heading (Vec3 (1, 0, 0));
  const game::FrameView changed =
    game::compose_frame_view (gameplay_input (fixture));
  MOPPE_CHECK (frozen.hud.score == 420);
  frame_view_check_vector (position_value (frozen.hud.subject_position),
                           Vec3 (48, 11.2f, 48));
  MOPPE_CHECK_NEAR (
    frozen.hud.heading.numerical_value_in (u::rad), 0.0f, 1e-6f);
  MOPPE_CHECK (changed.hud.score == 7);
  MOPPE_CHECK_NEAR (
    changed.hud.heading.numerical_value_in (u::rad), 0.5f * PI, 1e-6f);

  game::FrameViewInput cinematic = gameplay_input (fixture);
  cinematic.scene = game::FrameSceneMode::Cinematic;
  cinematic.cinematic_elapsed = 5.0f * u::s;
  const game::FrameView prompt = game::compose_frame_view (cinematic);
  MOPPE_CHECK (prompt.visibility.cinematic_hud);
  MOPPE_CHECK_NEAR (
    prompt.overlay.cinematic_prompt_alpha.numerical_value_in (one),
    0.5f,
    1e-6f);
}

MOPPE_TEST (tiny_and_colossal_cameras_frame_the_walker_and_personal_car) {
  using namespace moppe::game;
  FrameFixture fixture;
  auto& s = fixture.running ();
  const auto feet = position (Vec3 (48, 10, 48));
  const auto way = unit_direction (Vec3 (0, 0, 1));
  for (auto size : { AvatarSize::Tiny, AvatarSize::Colossal }) {
    const auto k = size == AvatarSize::Tiny ? .125f : 10.f;
    s.logic ().m_customization.avatar.size = size;
    s.apply_avatar_scale ();
    s.set_mode (Doing::on_foot ());
    s.walker ().spawn (feet, way);
    s.logic ().m_cam_mode = CAM_CHASE;
    s.orbit.reset ();
    s.settle_camera (fixture.surface);
    const auto pivot = s.camera_rig ().pivot;
    MOPPE_CHECK_NEAR (meters_value (y_of (pivot - feet)), 1.35f * k, .001f);
    MOPPE_CHECK_NEAR (
      meters_value ((s.camera ().position () - pivot).magnitude ()),
      3.8f * k,
      .001f);
    MOPPE_CHECK_NEAR (
      direction_value (s.camera ().forward ())[1], -.17365f, .001f);
    s.orbit = way;
    s.settle_camera (fixture.surface);
    MOPPE_CHECK_NEAR (
      meters_value ((s.camera ().position () - pivot).magnitude ()),
      6.2f * k,
      .001f);
    mov::TrunkField field;
    const auto wall = 48 - std::max (.35f, .5f * k);
    field.append_boxes (std::array { mov::SolidBox {
      .center = position (Vec3 (48, 20, wall)),
      .half_extents = spatial_extent_in_metres (Vec3 (2, 12, .01f)) } });
    field.focus (feet);
    s.camera ().keep_clear (field);
    MOPPE_CHECK (z_of (s.camera ().position ()) > wall * u::m);
    s.logic ().m_doing = Doing::gliding ();
    const auto glider = s.camera_rig ();
    MOPPE_CHECK_NEAR (
      meters_value (y_of (glider.pivot - glider.eye)), .75f * k, .001f);
    MOPPE_CHECK_NEAR (meters_value (glider.distance), 6.5f * k, .001f);
    s.logic ().m_doing = Doing::driving (Machine::police_car);
    s.police_car ().place (feet, way);
    const auto offset = s.camera_rig ().eye - s.police_car ().driver_seat ();
    MOPPE_CHECK (y_of (offset) > .67f * k * u::m &&
                 y_of (offset) < .75f * k * u::m);
    s.logic ().m_doing = Doing::driving (Machine::school_bus);
    MOPPE_CHECK (s.camera_rig ().distance ==
                 machine_kind (Machine::school_bus).view.distance);
  }
}

MOPPE_TEST (tiny_pointer_camera_keeps_the_walker_in_view_over_a_bank) {
  using namespace moppe::game;
  FrameFixture fixture;
  auto& s = fixture.running ();
  s.logic ().m_customization.avatar.size = AvatarSize::Tiny;
  s.apply_avatar_scale ();
  s.set_mode (Doing::on_foot ());
  s.logic ().m_cam_mode = CAM_CHASE;
  s.orbit = unit_direction (Vec3 (0, 0, 1));
  // The displayed triangle bridges a dip deeper than the hiker is tall.
  s.walker ().spawn (position (Vec3 (48, 9.7f, 48)), *s.orbit);
  s.settle_camera (fixture.surface);
  MOPPE_CHECK_NEAR (
    meters_value (y_of (s.pointer_subject (fixture.surface))), 10.f, .001f);
  MOPPE_CHECK (s.camera ().state ().boom > .7f * u::m);
  s.adventure =
    AdventureIntent { .landscape = Outlook { .room = 1.f * proportion[one] },
                      .course = plan_displacement ({}, 1.f * u::m) };
  for (int i = 1; i <= 90; ++i) {
    const auto rise = .05f * std::min (i, 10);
    s.walker ().spawn (position (Vec3 (48, 10 + rise, 48 + .03f * i)),
                       *s.orbit);
    s.follow_camera (fixture.surface, seconds (1.f / 60.f));
    const auto ray = s.camera_rig ().pivot - s.camera ().position ();
    MOPPE_CHECK (ray.magnitude () < 1.f * u::m);
    MOPPE_CHECK (dot (direction_value (direction_of (ray)),
                      direction_value (s.camera ().forward ())) > .95f);
  }
}

MOPPE_TEST (loose_stone_meets_a_thin_wall_in_hand_and_in_flight) {
  using namespace moppe::game;
  FrameFixture fixture;
  auto& s = fixture.running ();
  const auto feet = position (Vec3 (48, 10, 48));
  const auto way = unit_direction (Vec3 (0, 0, 1));
  for (auto size : { AvatarSize::Tiny, AvatarSize::Colossal }) {
    mov::PhysicsWorld world;
    mov::TrunkField field;
    s.logic ().m_customization.avatar.size = size;
    s.apply_avatar_scale ();
    s.walker ().spawn (feet, way);
    LooseGear stone (Load::stone,
                     world.id (),
                     fixture.surface,
                     position (Vec3 (48, 10.16f, 48.2f)));
    Carry grip { Load::stone };
    const auto step = [&] {
      stone.prepare (&field, s.walker (), grip);
      world.step (seconds (1.f / 120.f));
    };
    for (int i = 0; i < 120; ++i)
      step ();
    MOPPE_CHECK (grip.load == Load::stone);
    const auto tiny = size == AvatarSize::Tiny;
    MOPPE_CHECK_NEAR (meters_value (y_of (stone.centre () - feet)),
                      tiny ? .145f : 11.4f,
                      .015f);
    const auto wall = z_of (stone.centre ()) + .5f * u::m;
    field.append_boxes (std::array { mov::SolidBox {
      .center = position (Vec3 (48, 18, meters_value (wall))),
      .half_extents = spatial_extent_in_metres (Vec3 (2, 10, .025f)) } });
    s.walker ().spawn (feet + as_move (along (way, .48f * u::m)), way);
    for (int i = 0; i < 90; ++i)
      step ();
    MOPPE_CHECK (grip.load == Load::stone);
    MOPPE_CHECK (z_of (stone.centre ()) < wall - .13f * u::m);
    MOPPE_CHECK (z_of (stone.centre ()) > wall - .20f * u::m);
    grip = {};
    b3Body_SetTransform (
      stone.body,
      mov::world_point (stone.centre () - as_move (along (way, .5f * u::m))),
      b3Quat_identity);
    b3Body_SetLinearVelocity (stone.body, { 0, 0, 120 });
    step ();
    MOPPE_CHECK (z_of (stone.centre ()) < wall - .12f * u::m);
  }
}

MOPPE_TEST (a_driver_starts_inside_the_cab_with_a_close_near_plane) {
  FrameFixture fixture;
  auto& session = fixture.running ();
  auto& logic = session.logic ();
  logic.m_doing = game::Doing::driving (game::Machine::police_car);
  logic.m_cam_mode = game::CAM_HELMET;
  auto& car = session.police_car ();
  car.place (position (Vec3 (48, 10, 48)), unit_direction (Vec3 (0, 0, 1)));
  logic.m_fp_eye = position (Vec3 (22, 3, 5));
  session.follow_camera (fixture.surface, seconds (1.f / 120.f));
  const position_t driver = session.camera ().position ();
  MOPPE_CHECK ((driver - session.camera_rig ().eye).magnitude () <
               .001f * u::m);
  const displacement_t offset = driver - car.driver_seat ();
  MOPPE_CHECK (y_of (offset) > .67f * u::m && y_of (offset) < .75f * u::m);
  MOPPE_CHECK (z_of (offset) > .09f * u::m);
  auto input = gameplay_input (fixture);
  const auto lens = game::compose_frame_view (input).camera;
  MOPPE_CHECK (lens.near_plane < .06f * u::m);
  MOPPE_CHECK_NEAR (lens.projection.element (14) /
                      (1.f + lens.projection.element (10)),
                    meters_value (lens.near_plane),
                    1e-6f);
  input.scene = game::FrameSceneMode::Cinematic;
  MOPPE_CHECK (game::compose_frame_view (input).camera.near_plane ==
               render::camera_near_m * u::m);
  logic.m_cam_mode = game::CAM_CHASE;
  MOPPE_CHECK (
    game::compose_frame_view (gameplay_input (fixture)).camera.near_plane ==
    render::camera_near_m * u::m);
}

MOPPE_TEST (the_snowmobile_eye_stays_above_the_snow_when_upside_down) {
  FrameFixture fixture;
  auto& session = fixture.running ();
  session.logic ().m_doing = game::Doing::driving (game::Machine::snowmobile);
  session.logic ().m_cam_mode = game::CAM_HELMET;
  auto& sled = session.snowmobile ();
  sled.place (position (Vec3 (48, 10, 48)), unit_direction (Vec3 (0, 0, 1)));
  const displacement_t offset = session.camera_rig ().eye - sled.driver_seat ();
  MOPPE_CHECK (y_of (offset) < .86f * u::m && y_of (offset) > .70f * u::m);
  MOPPE_CHECK (z_of (offset) > .05f * u::m && z_of (offset) < .20f * u::m);
  auto state = sled.state ();
  const auto centre = state.chassis.position + Vec3 (0, .3f, 0);
  const std::array<float, 4> flipped { 0, 0, 1, 0 };
  for (auto& wheel : state.wheels) {
    const auto arm = wheel.position - state.chassis.position;
    wheel.position = centre + Vec3 (-arm[0], -arm[1], arm[2]);
    wheel.rotation = flipped;
  }
  state.chassis.position = centre;
  state.chassis.rotation = flipped;
  sled.restore (state);
  MOPPE_CHECK (y_of (session.camera_rig ().eye) < 10.f * u::m);
  session.settle_camera (fixture.surface);
  MOPPE_CHECK_NEAR (
    meters_value (y_of (session.camera ().position ())), 10.2f, .001f);

  // Repeat below eight metres of rock. Neither the hilltop nor the
  // underside of the road is an acceptable place for the camera.
  terrain::RoadNetwork network;
  auto& road = network.roads.emplace_back ();
  road.points = { plan_position (48.f, 8.f),
                  plan_position (48.f, 22.f),
                  plan_position (48.f, 75.f),
                  plan_position (48.f, 96.f) };
  road.heights.assign (4, terrain::surface_elevation_point (2.f * u::m));
  road.tunnels.push_back ({ .first = 1, .last = 2 });
  const terrain::RoadSurface roads (network,
                                    plan_extent (160.f * u::m, 160.f * u::m));
  state.chassis.position = centre + Vec3 (0, -8, 0);
  for (auto& wheel : state.wheels)
    wheel.position = wheel.position + Vec3 (0, -8, 0);
  sled.restore (state);
  mov::attach_roads (fixture.surface, &roads);
  session.settle_camera (fixture.surface);
  mov::attach_roads (fixture.surface, nullptr);
  MOPPE_CHECK_NEAR (
    meters_value (y_of (session.camera ().position ())), 2.2f, .001f);
}

MOPPE_TEST (a_chase_camera_pushed_into_the_pack_keeps_the_shadow_pose) {
  FrameFixture fixture;
  auto& session = fixture.running ();
  session.logic ().m_doing = game::Doing::on_foot ();
  session.logic ().m_cam_mode = game::CAM_CHASE;
  session.walker ().spawn (position (Vec3 (60, 10, 60)),
                           unit_direction (Vec3 (1, 0, 0)));
  auto input = gameplay_input (fixture);
  input.selected_camera.position = position (Vec3 (59.6f, 11.4f, 60));
  const auto close = game::compose_frame_view (input);
  MOPPE_CHECK (close.actors.walker && close.actors.helmet_camera);
  session.logic ().m_customization.avatar.size = game::AvatarSize::Tiny;
  input.selected_camera.position = position (Vec3 (59.6f, 10.2f, 60));
  MOPPE_CHECK (!game::compose_frame_view (input).actors.helmet_camera);
  session.logic ().m_customization.avatar.size = game::AvatarSize::Normal;
  input.selected_camera.position = position (Vec3 (59.6f, 11.4f, 60));
  input.reveal_player = true;
  MOPPE_CHECK (!game::compose_frame_view (input).actors.helmet_camera);
  input.reveal_player = false;
  input.selected_camera.position = position (Vec3 (58, 11.4f, 60));
  MOPPE_CHECK (!game::compose_frame_view (input).actors.helmet_camera);
}

MOPPE_TEST (the_pan_shot_stays_on_the_shoulder_it_started_over) {
  FrameFixture fixture;
  auto& session = fixture.running ();
  auto& state = session.logic ();
  state.m_doing = game::Doing::on_foot ();
  const auto feet = position (Vec3 (60, 10, 60));
  session.walker ().spawn (feet, unit_direction (Vec3 (1, 0, 0)));
  for (const auto side : { -1.f, 1.f }) {
    auto input = gameplay_input (fixture);
    auto& eye = input.selected_camera.position;
    eye = position (Vec3 (56, 13, 60 + side * 3.f));
    auto& pan = state.m_camp.pan;
    pan = game::pan_set_on (position (Vec3 (61.3f, 10, 60)), feet, eye);
    pan.since = game::play_time (10.);
    pan.watch_until = game::play_time (22.);
    for (int i = 0; i <= 45; ++i) {
      state.m_total_time = game::play_time (10. + i / 30.);
      const auto view = game::compose_frame_view (input);
      MOPPE_CHECK ((z_of (view.camera.position) - z_of (feet)) * side >
                   .20f * u::m);
      MOPPE_CHECK (!view.actors.helmet_camera || view.actors.over_pan);
    }
    // The background orbit is still free to move during the shot.
    eye = position (Vec3 (56, 13, 60 - side * 3.f));
    const auto held = game::compose_frame_view (input);
    MOPPE_CHECK ((z_of (held.camera.position) - z_of (feet)) * side >
                 .20f * u::m);
  }
}

MOPPE_TEST (the_lens_glides_through_takeoff_and_landing_in_the_pan) {
  FrameFixture fixture;
  auto& session = fixture.running ();
  auto& state = session.logic ();
  state.m_doing = game::Doing::on_foot ();
  const auto feet = position (Vec3 (60, 10, 60));
  session.walker ().spawn (feet, unit_direction (Vec3 (1, 0, 0)));
  auto input = gameplay_input (fixture);
  auto& pan = state.m_camp.pan;
  pan = game::pan_set_on (
    position (Vec3 (61.3f, 10, 60)), feet, input.selected_camera.position);
  pan.since = game::play_time (10.);
  pan.watch_until = game::play_time (22.);
  pan.turn_at = 4.f * u::s;
  // Sample a live 30 Hz lens through the flip. A cusp in the food's
  // trajectory used to kick the frame at both ends of the arc.
  Vec3 prev, step;
  for (int i = 0; i <= 36; ++i) {
    state.m_total_time = game::play_time (13.9 + i / 30.);
    const auto view = game::compose_frame_view (input);
    MOPPE_CHECK (view.actors.over_pan);
    const auto aim = direction_value (view.camera.forward);
    if (i > 1)
      MOPPE_CHECK (length ((aim - prev) - step) < .002f);
    if (i)
      step = aim - prev;
    prev = aim;
  }
}

MOPPE_TEST (a_cut_back_to_the_cook_restores_the_whole_figure) {
  FrameFixture fixture;
  auto& session = fixture.running ();
  session.logic ().m_doing = game::Doing::on_foot ();
  session.walker ().spawn (position (Vec3 (60, 10, 60)),
                           unit_direction (Vec3 (1, 0, 0)));
  auto& pan = session.logic ().m_camp.pan;
  pan.place = position (Vec3 (61, 10, 60));
  pan.since = game::play_time (8);
  pan.watch_until = game::play_time (12.45);
  auto input = gameplay_input (fixture);
  MOPPE_CHECK (game::compose_frame_view (input).actors.over_pan);
  input.reveal_player = true;
  const auto cut = game::compose_frame_view (input);
  MOPPE_CHECK (cut.actors.walker.has_value ());
  MOPPE_CHECK (!cut.actors.over_pan && !cut.actors.helmet_camera);
}

MOPPE_TEST (frame_view_actor_snapshots_survive_session_mutation) {
  FrameFixture fixture;
  game::GameSession& session = fixture.running ();
  session.logic ().m_doing = game::Doing::on_foot ();
  session.walker ().spawn (position (Vec3 (60, 10, 60)),
                           unit_direction (Vec3 (1, 0, 0)));

  const game::FrameView frozen =
    game::compose_frame_view (gameplay_input (fixture));
  MOPPE_CHECK (frozen.actors.walker.has_value ());
  const Vec3 bike_position = position_value (frozen.actors.fleet.bike.position);
  const Vec3 walker_position = position_value (frozen.actors.walker->position);

  session.bike ().reset (Vec3 (112, 11.2f, 48));
  session.walker ().spawn (position (Vec3 (96, 10, 40)),
                           unit_direction (Vec3 (-1, 0, 0)));
  const game::FrameView changed =
    game::compose_frame_view (gameplay_input (fixture));

  frame_view_check_vector (position_value (frozen.actors.fleet.bike.position),
                           bike_position);
  frame_view_check_vector (position_value (frozen.actors.walker->position),
                           walker_position);
  MOPPE_CHECK (length2 (position_value (changed.actors.fleet.bike.position) -
                        bike_position) > 1.0f);
  MOPPE_CHECK (length2 (position_value (changed.actors.walker->position) -
                        walker_position) > 1.0f);

  session.logic ().m_doing = game::Doing::gliding ();
  session.glider ().launch (position (Vec3 (72, 42, 72)),
                            velocity (Vec3 (0, 1, 14)),
                            unit_direction (Vec3 (0, 0, 1)),
                            true);
  const game::FrameView gliding =
    game::compose_frame_view (gameplay_input (fixture));
  MOPPE_CHECK (gliding.actors.glider.has_value ());
  MOPPE_CHECK (gliding.actors.glider->bike_attached);
  const Vec3 glider_position = position_value (gliding.actors.glider->position);
  session.glider ().launch (position (Vec3 (108, 55, 72)),
                            velocity (Vec3 (0, 1, 14)),
                            unit_direction (Vec3 (0, 0, 1)));
  const game::FrameView relaunched =
    game::compose_frame_view (gameplay_input (fixture));
  frame_view_check_vector (position_value (gliding.actors.glider->position),
                           glider_position);
  MOPPE_CHECK (length2 (position_value (relaunched.actors.glider->position) -
                        glider_position) > 1.0f);
}

MOPPE_TEST (frame_view_applies_shake_to_the_reading_not_the_camera_body) {
  FrameFixture fixture;
  game::GameSession& session = fixture.running ();
  const game::FrameView steady =
    game::compose_frame_view (gameplay_input (fixture));

  session.logic ().m_shake = 0.2f * u::deg;
  session.logic ().m_shake_time = 0.031f * u::s;
  const game::FrameView shaken =
    game::compose_frame_view (gameplay_input (fixture));

  frame_view_check_vector (position_value (shaken.camera.position),
                           position_value (steady.camera.position));
  frame_view_check_vector (direction_value (shaken.camera.forward),
                           direction_value (steady.camera.forward));
  MOPPE_CHECK (
    !frame_view_same_matrix (shaken.camera.view, steady.camera.view));
  MOPPE_CHECK (length2 (direction_value (shaken.camera.frame_forward) -
                        direction_value (steady.camera.frame_forward)) > 1e-7f);
  frame_view_check_vector (direction_value (shaken.environment.cam_right),
                           direction_value (shaken.camera.right));
  frame_view_check_vector (direction_value (shaken.environment.cam_up),
                           direction_value (shaken.camera.up));
  frame_view_check_vector (direction_value (shaken.environment.cam_forward),
                           direction_value (shaken.camera.frame_forward));
}

MOPPE_TEST (precipitation_stays_below_the_tops_of_the_storm) {
  FrameFixture fixture;
  fixture.session->logic ().m_weather.rain = 2.0f * scale_factor[one];
  auto input = gameplay_input (fixture);
  input.scene = game::FrameSceneMode::Cinematic;
  const auto falling = [&] (meters_t height) {
    input.selected_camera.position =
      position (Vec3 (48, meters_value (height), 32));
    return game::compose_frame_view (input).lighting.rain.numerical_value_in (
      one);
  };
  MOPPE_CHECK_NEAR (falling (880.0f * u::m), 2.0f, 1e-6f);
  MOPPE_CHECK_NEAR (falling (2675.0f * u::m), 1.0f, 1e-6f);
  MOPPE_CHECK_NEAR (falling (4100.0f * u::m), 0.0f, 1e-6f);
  MOPPE_CHECK_NEAR (falling (200.0f * u::m), 2.0f, 1e-6f);
}

MOPPE_TEST (frame_view_selects_cinematic_rules) {
  FrameFixture fixture;
  game::GameSession& session = fixture.running ();
  session.logic ().m_shake = 0.2f * u::deg;
  session.logic ().m_shake_time = 0.031f * u::s;

  const game::FrameCameraReading cinematic_camera {
    .position = position (Vec3 (20, 60, 20)),
    .forward = unit_direction (normalized (Vec3 (1, -0.2f, 1))),
    .view =
      Mat4::look_at (Vec3 (20, 60, 20), Vec3 (80, 20, 80), Vec3 (0, 1, 0)),
    .field_of_view = 52.0f * u::deg,
  };
  game::FrameViewInput cinematic = gameplay_input (fixture);
  cinematic.selected_camera = cinematic_camera;
  cinematic.scene = game::FrameSceneMode::Cinematic;
  cinematic.cinematic_motion_blur = 0.47f * proportion[one];
  const game::FrameView flight = game::compose_frame_view (cinematic);

  MOPPE_CHECK (flight.scene == game::FrameSceneMode::Cinematic);
  MOPPE_CHECK_NEAR (
    flight.camera.field_of_view.numerical_value_in (u::deg), 52.0f, 1e-6f);
  MOPPE_CHECK (
    frame_view_same_matrix (flight.camera.view, cinematic_camera.view));
  MOPPE_CHECK_NEAR (
    flight.motion_blur_amount.numerical_value_in (one), 0.47f, 1e-6f);
  MOPPE_CHECK (flight.visibility.cinematic);
  MOPPE_CHECK (flight.visibility.sky_after_terrain);
  MOPPE_CHECK (flight.visibility.cinematic_hud);
  MOPPE_CHECK (!flight.visibility.game_hud);
}

MOPPE_TEST (frame_view_uses_a_narrow_typed_chase_lens) {
  FrameFixture fixture;
  game::FrameViewInput input = gameplay_input (fixture);

  const game::FrameView chase = game::compose_frame_view (input);
  MOPPE_CHECK_NEAR (
    chase.camera.field_of_view.numerical_value_in (u::deg), 69.5f, 1e-6f);

  fixture.running ().logic ().m_fov_k = 1.0f * blend_weight[one];
  const game::FrameView fast = game::compose_frame_view (input);
  MOPPE_CHECK_NEAR (
    fast.camera.field_of_view.numerical_value_in (u::deg), 86.0f, 1e-6f);
}

MOPPE_TEST (frame_view_preserves_the_helmet_camera_lens) {
  FrameFixture fixture;
  fixture.running ().logic ().m_cam_mode = game::CAM_HELMET;
  game::FrameViewInput input = gameplay_input (fixture);
  input.selected_camera.field_of_view = 67.0f * u::deg;

  const game::FrameView helmet = game::compose_frame_view (input);
  MOPPE_CHECK_NEAR (
    helmet.camera.field_of_view.numerical_value_in (u::deg), 67.0f, 1e-6f);
}

MOPPE_TEST (frame_view_classifies_the_selected_camera_in_an_elevated_lake) {
  FrameFixture fixture;
  terrain::WaterSheets water (fixture.surface.domain ());
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (25.0f * u::m));
  fixture.running ().logic ().m_shake = 0.2f * u::deg;
  fixture.running ().logic ().m_shake_time = 0.031f * u::s;
  game::FrameViewInput input = gameplay_input (fixture);
  input.water = &water;
  input.selected_camera.position = position (Vec3 (21, 24.5f, 73));
  input.selected_camera.view =
    Mat4::look_at (position_value (input.selected_camera.position),
                   position_value (input.selected_camera.position) +
                     direction_value (input.selected_camera.forward),
                   Vec3 (0, 1, 0));

  const game::FrameView submerged = game::compose_frame_view (input);
  MOPPE_CHECK (submerged.camera_water_level.has_value ());
  MOPPE_CHECK_NEAR (
    terrain::surface_elevation_value (*submerged.camera_water_level),
    25.0f,
    1e-6f);
  MOPPE_CHECK (submerged.visibility.underwater);
  frame_view_check_vector (position_value (submerged.camera.position),
                           position_value (input.selected_camera.position));
  MOPPE_CHECK (!frame_view_same_matrix (submerged.camera.view,
                                        input.selected_camera.view));
  MOPPE_CHECK_NEAR (
    game::sun_visibility_target (submerged, fixture.world, fixture.surface)
      .numerical_value_in (one),
    0.0f,
    1e-6f);

  // At the surface, and half a metre above, retain its height for the
  // renderer's per-pixel transition without classifying the eye as wet.
  for (const float height : { 25.0f, 25.5f }) {
    position_value (input.selected_camera.position)[1] = height;
    const game::FrameView above = game::compose_frame_view (input);
    MOPPE_CHECK (above.camera_water_level.has_value ());
    MOPPE_CHECK_NEAR (
      terrain::surface_elevation_value (*above.camera_water_level),
      25.0f,
      1e-6f);
    MOPPE_CHECK (!above.visibility.underwater);
    MOPPE_CHECK (game::sun_visibility_target (
                   above, fixture.world, fixture.surface) > 0.0f);
  }

  position_value (input.selected_camera.position)[1] = 24.5f;
  fixture.graphics.ocean = false;
  const game::FrameView hidden = game::compose_frame_view (input);
  MOPPE_CHECK (hidden.camera_water_level.has_value ());
  MOPPE_CHECK_NEAR (
    terrain::surface_elevation_value (*hidden.camera_water_level),
    25.0f,
    1e-6f);
  MOPPE_CHECK (!hidden.visibility.ocean);
  MOPPE_CHECK (!hidden.visibility.underwater);
  MOPPE_CHECK (game::sun_visibility_target (
                 hidden, fixture.world, fixture.surface) > 0.0f);
}

MOPPE_TEST (frame_view_dry_sheets_do_not_fall_back_to_sea_level) {
  FrameFixture fixture;
  terrain::WaterSheets water (fixture.surface.domain ());
  game::FrameViewInput input = gameplay_input (fixture);
  input.water = &water;
  // Below the sea datum, but inside dry ground: neither an unpainted
  // field nor a sheet exactly on the ground constitutes water.
  position_value (input.selected_camera.position)[1] = 2.0f;
  for (const float level : { 0.0f, 10.0f }) {
    std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                       terrain::surface_elevation_point (level * u::m));
    const game::FrameView dry = game::compose_frame_view (input);
    MOPPE_CHECK (!dry.camera_water_level.has_value ());
    MOPPE_CHECK (!dry.visibility.underwater);
  }

  // An explicitly dry basin below the sea datum remains dry, and the
  // sea cannot hide its sun. The sheet, not the global datum, is final.
  std::ranges::fill (spatial::get<terrain::surface_elevation> (fixture.surface),
                     terrain::surface_elevation_point (-6.0f * u::m));
  map::rebuild_geometry (fixture.surface);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (-6.0f * u::m));
  position_value (input.selected_camera.position)[1] = -2.0f;
  const game::FrameView basin = game::compose_frame_view (input);
  MOPPE_CHECK (!basin.camera_water_level.has_value ());
  MOPPE_CHECK (!basin.visibility.underwater);
  MOPPE_CHECK (
    game::sun_visibility_target (basin, fixture.world, fixture.surface) > 0.0f);
}

MOPPE_TEST (frame_view_without_a_sheet_requires_sea_above_local_ground) {
  FrameFixture fixture;
  game::FrameViewInput input = gameplay_input (fixture);
  position_value (input.selected_camera.position)[1] = 2.0f;
  for (const float sea : { 4.0f, 10.0f }) {
    fixture.world.water_level = sea * u::m;
    const game::FrameView dry = game::compose_frame_view (input);
    MOPPE_CHECK (!dry.camera_water_level.has_value ());
    MOPPE_CHECK (!dry.visibility.underwater);
  }

  fixture.world.water_level = 18.0f * u::m;
  position_value (input.selected_camera.position)[1] = 17.0f;
  const game::FrameView submerged = game::compose_frame_view (input);
  MOPPE_CHECK (submerged.camera_water_level.has_value ());
  MOPPE_CHECK_NEAR (
    terrain::surface_elevation_value (*submerged.camera_water_level),
    18.0f,
    1e-6f);
  MOPPE_CHECK (submerged.visibility.underwater);

  position_value (input.selected_camera.position)[1] = 18.5f;
  const game::FrameView above = game::compose_frame_view (input);
  MOPPE_CHECK (above.camera_water_level.has_value ());
  MOPPE_CHECK_NEAR (
    terrain::surface_elevation_value (*above.camera_water_level), 18.0f, 1e-6f);
  MOPPE_CHECK (!above.visibility.underwater);
}

MOPPE_TEST (frame_view_interpolates_sloping_water_and_its_banks) {
  FrameFixture fixture;
  terrain::WaterSheets water (fixture.surface.domain ());
  const std::array<terrain::TerrainIndex, 4> corners {
    terrain::TerrainIndex { 2, 3 }, { 3, 3 }, { 2, 4 }, { 3, 4 }
  };
  const std::array beds { 16.0f, 34.0f, 28.0f, 42.0f };
  const std::array levels { 24.0f, 26.0f, 30.0f, 32.0f };
  for (std::size_t i = 0; i < corners.size (); ++i) {
    spatial::get<terrain::surface_elevation> (fixture.surface[corners[i]]) =
      terrain::surface_elevation_point (beds[i] * u::m);
    spatial::get<terrain::surface_elevation> (water[corners[i]]) =
      terrain::surface_elevation_point (levels[i] * u::m);
  }
  map::rebuild_geometry (fixture.surface);
  const float dx =
    fixture.surface.domain ().spacing_x ().numerical_value_in (u::m);
  const float dz =
    fixture.surface.domain ().spacing_z ().numerical_value_in (u::m);
  game::FrameViewInput input = gameplay_input (fixture);
  input.water = &water;
  input.selected_camera.position =
    position (Vec3 (2.25f * dx, 28.875f, 3.75f * dz));
  const game::FrameView river = game::compose_frame_view (input);
  // Here the bed interpolates to 28.75 m and the sheet to 29 m.
  MOPPE_CHECK (river.camera_water_level.has_value ());
  MOPPE_CHECK_NEAR (
    terrain::surface_elevation_value (*river.camera_water_level), 29.0f, 1e-5f);
  MOPPE_CHECK (river.visibility.underwater);

  input.selected_camera.position =
    position (Vec3 (2.75f * dx, 28.875f, 3.25f * dz));
  const game::FrameView bank = game::compose_frame_view (input);
  // In the same cell, 31.75 m of ground stands above the 27 m sheet.
  MOPPE_CHECK (!bank.camera_water_level.has_value ());
  MOPPE_CHECK (!bank.visibility.underwater);
}

MOPPE_TEST (a_hull_reads_wave_motion_and_horizontal_river_drift_together) {
  FrameFixture fixture;
  terrain::WaterSheets water (fixture.surface.domain ());
  const auto sea = 14.f * u::m;
  const auto river = 16.f * u::m;
  const auto time = game::play_time (604800.125);
  const position_t where = position (Vec3 (0, 100, 0));
  const game::WaterColumn missing (fixture.surface, {}, where);
  MOPPE_CHECK (missing.still (sea) == sea);
  frame_view_check_vector (
    velocity_value (missing.current (sea, missing.waves (time))), Vec3 ());

  auto& levels = spatial::get<terrain::surface_elevation> (water);
  std::ranges::fill (levels, terrain::surface_elevation_point (river));
  std::ranges::fill (spatial::get<terrain::wave_amplitude> (water),
                     1.f * terrain::wave_amplitude[one]);
  std::ranges::fill (spatial::get<terrain::water_velocity> (water),
                     Vec3 (2, 8, -1) * terrain::water_velocity[u::m / u::s]);
  const terrain::RuntimeWater compact (
    water, spatial::get<terrain::surface_elevation> (fixture.surface));
  const auto waves = terrain::sea_waves_at (
    plan (where), time - game::play_began, 1.f * proportion[one]);
  for (const terrain::WaterView source :
       { terrain::WaterView (&water), terrain::WaterView (compact) }) {
    const game::WaterColumn column (fixture.surface, source, where);
    MOPPE_CHECK (column.still (sea) == river);
    const auto motion = column.waves (time);
    MOPPE_CHECK (motion.height == waves.height);
    frame_view_check_vector (velocity_value (column.current (sea, motion)),
                             velocity_value (waves.velocity) + Vec3 (2, 0, -1));
    // At the mouth only the orbital motion remains.
    frame_view_check_vector (velocity_value (column.current (river, motion)),
                             velocity_value (waves.velocity));
  }

  // A stale current on the bank cannot move the hull.
  std::ranges::fill (levels, terrain::surface_elevation_point (9.f * u::m));
  const game::WaterColumn bank (fixture.surface, &water, where);
  const auto low = 4.f * u::m;
  MOPPE_CHECK (bank.still (low) == low);
  frame_view_check_vector (
    velocity_value (bank.current (low, bank.waves (time))), Vec3 ());
}

MOPPE_TEST (the_hull_and_lens_follow_the_refined_bank_only_beside_water) {
  FrameFixture fixture;
  const auto& ground = fixture.surface;
  const auto& domain = ground.domain ();
  const auto sea = 4.f * u::m;
  const auto when = game::play_time (100.);
  terrain::WaterSheets water (domain);
  auto& levels = spatial::get<terrain::surface_elevation> (water);
  // A 10 m bank, a single 12 m wet sample and the signed margin on
  // either side. At 3/4 of a cell the sheet is 9 m, dry on the coarse
  // grid but over 1 m of water where the local riverbed cuts through.
  std::ranges::fill (levels, terrain::surface_elevation_point (8.f * u::m));
  levels[0] = terrain::surface_elevation_point (12.f * u::m);
  std::ranges::fill (spatial::get<terrain::water_velocity> (water),
                     Vec3 (0, -.3f, 2) * terrain::water_velocity[u::m / u::s]);
  const terrain::RuntimeWater compact (
    water, spatial::get<terrain::surface_elevation> (ground));
  const auto at = [&] (float cells) {
    return at_height (plan_position (cells * domain.spacing_x (), 0.f * u::m),
                      0.f * u::m);
  };
  const auto low = terrain::surface_elevation_point (7.5f * u::m);
  const auto high = terrain::surface_elevation_point (13.f * u::m);
  for (const terrain::WaterView source :
       { terrain::WaterView (&water), terrain::WaterView (compact) }) {
    for (const auto side : { -.75f, .75f }) {
      const auto where = at (side);
      const game::WaterColumn coarse (ground, source, where, std::nullopt);
      MOPPE_CHECK (coarse.still (sea) == sea);
      const game::WaterColumn river (ground, source, where, low);
      MOPPE_CHECK_NEAR (meters_value (river.still (sea)), 9.f, .0001f);
      MOPPE_CHECK (river.visible_level (sea, when).has_value ());
      frame_view_check_vector (
        velocity_value (river.current (sea, river.waves (when))),
        Vec3 (0, -.3f, 2));
    }
    // A wet corner with zero weight cannot flood a dry patch, even
    // when the camera is inside a basin below the sea datum.
    for (const auto cell : { -1.f, 1.f, 2.5f }) {
      const game::WaterColumn dry (ground, source, at (cell), low);
      MOPPE_CHECK (dry.still (sea) == sea);
      MOPPE_CHECK (!dry.visible_level (14.f * u::m, when));
      frame_view_check_vector (
        velocity_value (dry.current (sea, dry.waves (when))), Vec3 ());
    }
    const game::WaterColumn bar (ground, source, at (0.f), high);
    MOPPE_CHECK (bar.still (sea) == sea);
    MOPPE_CHECK (!bar.visible_level (sea, when));
  }
}

MOPPE_TEST (a_falling_jet_cannot_pull_the_boat_down_at_free_fall_speed) {
  FrameFixture fixture;
  terrain::WaterSheets water (fixture.surface.domain ());
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (12.f * u::m));
  std::ranges::fill (spatial::get<terrain::water_velocity> (water),
                     Vec3 (1.2f, -23, 1.6f) *
                       terrain::water_velocity[u::m / u::s]);
  const game::WaterColumn lip (fixture.surface, &water, position (Vec3 ()));
  frame_view_check_vector (velocity_value (lip.current (4.f * u::m, {})),
                           Vec3 (1.2f, -2, 1.6f));
}

MOPPE_TEST (frame_view_follows_the_rendered_sea_wave_phase) {
  FrameFixture fixture;
  fixture.world.water_level = 18.0f * u::m;
  terrain::WaterSheets water (fixture.surface.domain ());
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (18.0f * u::m));
  std::ranges::fill (spatial::get<terrain::wave_amplitude> (water),
                     1.0f * terrain::wave_amplitude[one]);
  game::FrameViewInput input = gameplay_input (fixture);
  input.water = &water;
  input.selected_camera.position = position (Vec3 (21.25f, 18.0f, 73.5f));
  bool crested = false, troughed = false;
  for (const double time : { 0.0,
                             2.5,
                             7.75,
                             13.125,
                             100000.1234,
                             604800.0,
                             604800.0 + 1.0 / 120.0 }) {
    fixture.running ().logic ().m_total_time = game::play_time (time);
    const game::FrameView view = game::compose_frame_view (input);
    const float level = game::water_surface_at (fixture.world,
                                                fixture.surface,
                                                &water,
                                                view.camera.position,
                                                game::play_time (time))
                          .numerical_value_in (u::m);
    MOPPE_CHECK (view.camera_water_level.has_value ());
    MOPPE_CHECK_NEAR (
      terrain::surface_elevation_value (*view.camera_water_level),
      level,
      1e-6f);
    MOPPE_CHECK (view.visibility.underwater == (level > 18.0f));
    MOPPE_CHECK (
      (game::sun_visibility_target (view, fixture.world, fixture.surface) >
       0.0f) == !view.visibility.underwater);
    crested = crested || level > 18.1f;
    troughed = troughed || level < 17.9f;
  }
  MOPPE_CHECK (crested);
  MOPPE_CHECK (troughed);
}

MOPPE_TEST (frame_view_carries_sun_height) {
  FrameFixture fixture;
  fixture.graphics.sun_height = 0.75f * proportion[one];
  game::FrameViewInput input = gameplay_input (fixture);

  const game::FrameView view = game::compose_frame_view (input);

  MOPPE_CHECK_NEAR (
    view.lighting.sun_height.numerical_value_in (one), 0.75f, 1e-6f);
  frame_view_check_vector (
    direction_value (view.lighting.sun_direction),
    direction_value (game::sun_direction_for (0.75f * proportion[one])));
  MOPPE_CHECK_NEAR (direction_value (view.lighting.sun_direction)[1],
                    std::sin (0.25f * 3.14159f),
                    1e-6f);
}

MOPPE_TEST (
  frame_view_sun_visibility_target_reads_clear_water_ridge_and_cloud) {
  FrameFixture clear;
  const game::FrameView view = clear_sun_view ();
  MOPPE_CHECK_NEAR (
    game::sun_visibility_target (view, clear.world, clear.surface)
      .numerical_value_in (one),
    1.0f,
    1e-6f);

  FrameFixture underwater;
  game::FrameView submerged = clear_sun_view ();
  submerged.camera_water_level =
    terrain::surface_elevation_point (24.0f * u::m);
  position_value (submerged.camera.position)[1] = 23.0f;
  submerged.visibility.underwater = true;
  MOPPE_CHECK_NEAR (game::sun_visibility_target (
                      submerged, underwater.world, underwater.surface)
                      .numerical_value_in (one),
                    0.0f,
                    1e-6f);

  FrameFixture ridge;
  for (int z = 0; z < static_cast<int> (ridge.surface.domain ().height ()); ++z)
    for (int x = 10; x <= 11; ++x)
      spatial::get<terrain::surface_elevation> (
        ridge.surface[terrain::TerrainIndex { static_cast<std::size_t> (x),
                                              static_cast<std::size_t> (z) }]) =
        moppe::terrain::surface_elevation_point ((4.0f) * 40.0f *
                                                 mp_units::si::metre);
  MOPPE_CHECK_NEAR (
    game::sun_visibility_target (view, ridge.world, ridge.surface)
      .numerical_value_in (one),
    0.0f,
    1e-6f);

  FrameFixture cloudy;
  game::FrameView overcast = clear_sun_view ();
  overcast.lighting.cloudiness = 0.4f * game::cloud_cover[one];
  MOPPE_CHECK_NEAR (
    game::sun_visibility_target (overcast, cloudy.world, cloudy.surface)
      .numerical_value_in (one),
    0.74f,
    1e-6f);
}

MOPPE_TEST (nearby_fires_share_the_grid_without_vehicle_lenses) {
  game::FrameView frame;
  game::SceneLights sources;
  sources.reset (0);
  for (int x : { -2, 4, 500 })
    sources.add_fire (frame, position (Vec3 (x, 0, 0)), 1.f * proportion[one]);
  sources.add_fire (frame, position_t {}, proportion_t {});
  MOPPE_CHECK (sources.view ().size () == 2);
  for (const auto& light : sources.view ()) {
    MOPPE_CHECK (light.shape == render::LocalLight::Shape::fire);
    MOPPE_CHECK (!light.lens);
  }
}

MOPPE_TEST (bonnet_and_roof_lamps_never_shine_back_into_the_drivers_eyes) {
  struct Glints : test::RecordingRenderer {
    std::size_t count = 0;
    void draw_list (const render::DrawList& dl, std::uint64_t) override {
      count += dl.vertices ().size ();
    }
  } renderer;
  const game::CarPose car {};
  const position_t seat = position (Vec3 (.36f, .9f, -.1f));
  const position_t ahead = position (Vec3 (.3f, .9f, 4.f));
  game::render_rally_car_lights (renderer, car, {}, seat, {}, 1);
  MOPPE_CHECK (renderer.count == 0);
  game::render_rally_car_lights (renderer, car, {}, ahead, {}, 1);
  MOPPE_CHECK (renderer.count > 0);
  renderer.count = 0;
  const game::PoliceCarEquip police { .beacons = true };
  game::render_police_car_lights (renderer, car, police, seat, {}, 2);
  MOPPE_CHECK (renderer.count == 0);
  game::render_police_car_lights (renderer, car, police, ahead, {}, 2);
  MOPPE_CHECK (renderer.count > 0);
}

MOPPE_TEST (lamp_glow_stays_on_the_lens_as_the_camera_orbits) {
  struct LensCheck : test::RecordingRenderer {
    int peak = 0;
    void draw_list (const render::DrawList& dl, std::uint64_t) override {
      MOPPE_CHECK (!dl.vertices ().empty ());
      MOPPE_CHECK (dl.runs ().front ().state.depth_test);
      MOPPE_CHECK (!dl.runs ().front ().state.depth_write);
      // The Caddy heads along Z. Even at an oblique angle the whole
      // disc must clear the lens, whose crown is 2.0016 m from centre.
      for (const auto& v : dl.vertices ()) {
        peak = std::max (peak, int (v.color.a));
        const auto z = meters_value (z_of (dl.origin ())) - 70000.f + v.pz;
        MOPPE_CHECK (z > 2.002f && z < 2.018f);
      }
    }
  } renderer;
  test::RoadFixture flat ([] (float, float) { return 12.f * u::m; },
                          160.f * u::m,
                          17,
                          4.f * u::m,
                          40.f * u::m);
  const auto ground = flat.ground ();
  game::GameSession session (flat.params, ground.surface ());
  session.set_mode (game::Doing::driving (game::Machine::caddy));
  auto& state = session.logic ();
  state.m_signal_machine = game::Machine::caddy;
  game::FrameView frame;
  frame.camera.position = position (Vec3 (70005, 14, 70006));
  frame.actors.fleet.caddy.position = position (Vec3 (70000, 13, 70000));
  frame.lighting.daylight = 0.f * proportion[one];
  game::SceneLights sources;
  auto& lights = frame.lighting.lights;
  auto illuminate = [&] {
    sources.reset (0);
    sources.add_traffic (
      frame, session, {}, {}, ground.period (), ground, false);
    lights = sources.view ();
  };
  illuminate ();
  MOPPE_CHECK (lights.size () == 4);
  MOPPE_CHECK (lights.front ().shape == render::LocalLight::Shape::full);
  MOPPE_CHECK (lights.front ().intensity == 1.f * scale_factor[one]);
  game::draw_vehicle_lamps (renderer, frame);
  const int night = renderer.peak;
  MOPPE_CHECK (night > 220);
  renderer.peak = 0;
  frame.lighting.daylight = 1.f * proportion[one];
  game::draw_vehicle_lamps (renderer, frame);
  MOPPE_CHECK (renderer.peak > 0 && renderer.peak < night / 2);
  frame.lighting.daylight = 0.f * proportion[one];
  const auto storage = lights.data ();
  const auto tail = lights[1];
  state.m_signals.brake = true;
  illuminate ();
  MOPPE_CHECK (lights.data () == storage);
  const auto& brake = lights[1];
  MOPPE_CHECK (brake.color.red > tail.color.red);
  MOPPE_CHECK (brake.intensity < .25f * scale_factor[one]);
  MOPPE_CHECK (brake.reach > tail.reach);
  MOPPE_CHECK (brake.reach < 4.f * u::m);

  // The headlamp and stop strip follow the front and rear assemblies,
  // respectively. Their positions relative to the rider should be the
  // same in the next copy of the world down to a fraction of a mm.
  session.set_mode (game::Doing::driving (game::Machine::bike));
  auto& bike = frame.actors.fleet.bike;
  bike.lean = .31f * u::rad;
  bike.fork = -.21f * u::rad;
  bike.position = frame.actors.fleet.caddy.position;
  illuminate ();
  MOPPE_CHECK (lights.size () == 2);
  auto relative = [&] (int i) {
    return displacement_value (
      quantity_cast<isq::displacement> (lights[i].source - bike.position) +
      lights[i].residual);
  };
  const auto head = relative (0), stop = relative (1);
  frame.camera.position = position (Vec3 (5, 14, 6));
  bike.position = position (Vec3 (0, 13, 0));
  illuminate ();
  frame_view_check_vector (relative (0), head);
  frame_view_check_vector (relative (1), stop);
  bike.fork = .21f * u::rad;
  illuminate ();
  MOPPE_CHECK (length2 (relative (0) - head) > 1e-4f);
  frame_view_check_vector (relative (1), stop);
  // The Ripa's lights sit on the bonnet and just beneath the rack.
  session.set_mode (game::Doing::driving (game::Machine::snowmobile));
  auto& sled = frame.actors.fleet.snowmobile;
  sled.position = position (Vec3 (0, 12.23f, 0));
  illuminate ();
  MOPPE_CHECK (lights.size () == 2);
  MOPPE_CHECK_NEAR (meters_value (y_of (lights[0].source)), 12.624f, .001f);
  MOPPE_CHECK_NEAR (meters_value (y_of (lights[1].source)), 12.438f, .001f);
  session.set_mode (game::Doing::on_foot ());
  illuminate ();
  MOPPE_CHECK (lights.empty ());
}

MOPPE_TEST (motion_blur_follows_the_speed_that_feels_fast_in_each_vehicle) {
  using game::motion_blur_for;
  const auto kmh = [] (float value) {
    return value * si::kilo<si::metre> / si::hour;
  };
  // The boat on the plane streaks; a jeep or motocross at low speed does not.
  MOPPE_CHECK (motion_blur_for (game::Doing::driving (game::Machine::boat),
                                kmh (26.0f)) > 0.3f * proportion[one]);
  MOPPE_CHECK (motion_blur_for (game::Doing::driving (game::Machine::boat),
                                kmh (10.0f)) == 0.0f);
  MOPPE_CHECK (motion_blur_for (game::Doing::driving (game::Machine::jeep),
                                kmh (26.0f)) == 0.0f);
  MOPPE_CHECK (motion_blur_for (game::Doing::driving (game::Machine::bike),
                                kmh (26.0f)) == 0.0f);
  // The jet ski idles along sharp and streaks flat out.
  MOPPE_CHECK (motion_blur_for (game::Doing::driving (game::Machine::jet_ski),
                                kmh (20.0f)) == 0.0f);
  MOPPE_CHECK (motion_blur_for (game::Doing::driving (game::Machine::jet_ski),
                                kmh (60.0f)) > 0.8f * proportion[one]);
  // The motocross and cars streak once moving briskly, and more at top speed.
  MOPPE_CHECK (motion_blur_for (game::Doing::driving (game::Machine::bike),
                                kmh (85.0f)) > 0.3f * proportion[one]);
  MOPPE_CHECK (motion_blur_for (game::Doing::driving (game::Machine::jeep),
                                kmh (85.0f)) > 0.3f * proportion[one]);
  MOPPE_CHECK (
    motion_blur_for (game::Doing::driving (game::Machine::bike), kmh (120.0f)) >
    motion_blur_for (game::Doing::driving (game::Machine::bike), kmh (70.0f)));
  // None on foot; high-speed flight gets a subtle pass.
  MOPPE_CHECK (motion_blur_for (game::Doing::on_foot (), kmh (30.0f)) == 0.0f);
  MOPPE_CHECK (
    motion_blur_for (game::Doing::driving (game::Machine::helicopter),
                     kmh (200.0f)) > 0.3f * proportion[one]);
  MOPPE_CHECK (motion_blur_for (game::Doing::gliding (), kmh (150.0f)) >
               0.3f * proportion[one]);
}

MOPPE_TEST (depth_of_field_shifts_from_intimate_on_foot_to_hyperfocal_driving) {
  const game::FrameDepthOfField foot =
    game::depth_of_field_for (game::Doing::on_foot (),
                              game::CAM_CHASE,
                              5.0f * (u::km / u::h),
                              4.0f * u::m,
                              0.0f * inclination[u::rad]);
  MOPPE_CHECK (foot.max_blur > 2.5f * u::pt);
  MOPPE_CHECK (foot.far_strength > 0.5f * proportion[one]);
  MOPPE_CHECK (foot.focus_distance > 4.0f * u::m);

  const game::FrameDepthOfField fast_drive =
    game::depth_of_field_for (game::Doing::driving (game::Machine::rally_car),
                              game::CAM_CHASE,
                              95.0f * (u::km / u::h),
                              5.0f * u::m,
                              0.0f * inclination[u::rad]);
  MOPPE_CHECK (fast_drive.focus_distance > foot.focus_distance * 2.0f);
  MOPPE_CHECK (fast_drive.far_strength == 0.0f * proportion[one]);
  MOPPE_CHECK (fast_drive.near_strength > 0.3f * proportion[one]);

  const game::FrameDepthOfField flying =
    game::depth_of_field_for (game::Doing::driving (game::Machine::helicopter),
                              game::CAM_CHASE,
                              120.0f * (u::km / u::h),
                              12.0f * u::m,
                              0.0f * inclination[u::rad]);
  MOPPE_CHECK (flying.max_blur == 0.0f * u::pt);
}

MOPPE_TEST (frame_view_freezes_trailhead_base_door_and_alarm_state) {
  FrameFixture fixture;
  fixture.running ().logic ().m_garage_door_open = 0.25f * proportion[one];
  game::FrameViewInput input = gameplay_input (fixture);
  input.base_alarm_active = true;
  const game::FrameView frame = game::compose_frame_view (input);
  fixture.running ().logic ().m_garage_door_open = 0.95f * proportion[one];
  MOPPE_CHECK_NEAR (
    frame.garage_door_open.numerical_value_in (one), 0.25f, 1e-6f);
  MOPPE_CHECK (frame.base_alarm_active);
}
