#include <moppe/environment.hh>
#include <moppe/game/game.hh>
#include <moppe/game/home_start.hh>
#include <moppe/game/launch_options.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/traffic.hh>
#include <moppe/terrain/site_earthworks.hh>

#include <tests/game/road_fixture.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <array>
#include <chrono>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// A game session on a test host has no window to capture or close.
namespace moppe::platform {
  void request_quit () {}
  void set_window_title (const std::string&) {}
  static bool pointer_captured = false;
  void set_pointer_captured (bool captured) {
    pointer_captured = captured;
  }
  void set_text_input (bool) {}
  Insets safe_insets () {
    return {};
  }

#ifndef __APPLE__
  // Apple tests already get these services from apple_common.
  std::string executable_build_id () {
    return {};
  }
  void say (const std::string&) {}
  host_time_t now () {
    const auto now = std::chrono::steady_clock::now ().time_since_epoch ();
    return host_time (std::chrono::duration<double> (now).count ());
  }
  void async (void (*work) (void*),
              void (*done) (void*),
              std::shared_ptr<void> context) {
    work (context.get ());
    if (done)
      done (context.get ());
  }
#endif
}

namespace moppe::test {
#ifndef __APPLE__
  // The synchronous test host above completes generation before returning
  // to the menu. Apple's completion needs a running main dispatch queue.
  static auto loaded_game (RecordingRenderer& renderer,
                           bool point_controls,
                           game::Landscape design = {}) {
    using namespace game;
    LaunchOptions options;
    options.world.landscape = design;
    options.point_controls = point_controls;
    options.world_cache.mode = WorldCacheMode::Disabled;
    options.screenshot_path = "unused.png"; // Do not persist a player seed.
    const auto recipe = terrain::make_world_recipe (
      spatial_extent_in_metres (Vec3 (1024, 256, 1024)),
      128,
      terrain::Seed { 91 },
      10.f * u::m,
      terrain::TerrainGenerationProfile::Smoke);
    auto app = std::make_unique<MoppeGame> (options, recipe);
    app->setup (renderer, 640, 360);
    app->render_loading (renderer);
    MOPPE_CHECK (!app->loading ());
    return app;
  }

  MOPPE_TEST (the_first_adventure_frame_releases_mouse_look) {
    using platform::Key;
    RecordingRenderer renderer;
    auto app = loaded_game (renderer, true);
    app->session ().start_on_foot ();
    const auto tap = [&] (Key key) {
      app->key (key, true);
      app->key (key, false);
      app->tick_simulation (1.f * u::s / 120.f);
    };
    MOPPE_CHECK (app->play_plan ().pointing ());
    tap (Key::Tab);
    tap (Key::Tab);
    MOPPE_CHECK (!app->draws_cursor () && platform::pointer_captured);
    tap (Key::Escape);
    MOPPE_CHECK (app->draws_cursor () && !platform::pointer_captured);
    tap (Key::Escape);
    MOPPE_CHECK (!app->draws_cursor () && platform::pointer_captured);
    tap (Key::Tab);
    MOPPE_CHECK (app->play_plan ().pointing ());
    MOPPE_CHECK (app->draws_cursor () && !platform::pointer_captured);

    // Stepping off restores the on-foot lens without a camera key.
    app->session ().set_mode (game::Doing::driving (game::Machine::jeep));
    tap (Key::Tab);
    MOPPE_CHECK (!app->draws_cursor () && platform::pointer_captured);
    tap (Key::Mount);
    MOPPE_CHECK (app->logic ().m_doing == game::Doing::on_foot ());
    MOPPE_CHECK (app->draws_cursor () && !platform::pointer_captured);
  }

  MOPPE_TEST (spyglass_needs_continuous_sunlight_to_light_a_fire) {
    using namespace game;
    RecordingRenderer renderer;
    auto app = loaded_game (renderer, false);
    auto& session = app->session ();
    session.start_on_foot ();
    auto& state = app->logic ();
    const auto initial = play_date ();
    const auto june = GameDate::from_month_day (6, 24);
    state.m_day_hours =
      clock_time (24 * (june.index - initial.index + 360) + 12);
    app->update_sky ({});
    auto& walker = session.walker ();
    walker.spawn (walker.position (), unit_direction (Vec3 (0, 0, 1)));
    const auto sun = Almanac ().at (state.m_day_hours, june).sun;
    const auto pitch =
      std::asin (direction_value (sun)[1]) * inclination[u::rad];
    const auto wait = [&] (int frames) {
      for (int i = 0; i < frames; ++i)
        app->tick_simulation (1.f * u::s / 60.f);
    };
    wait (15);
    const auto hearth = fire_place (session, app->surroundings ());
    MOPPE_CHECK (hearth.has_value ());
    app->key (platform::Key::O, true);
    state.m_look_pitch = pitch;
    const auto before = state.m_health;
    wait (60);
    MOPPE_CHECK (state.m_health == before);
    wait (300);
    MOPPE_CHECK (state.m_health < before && !state.m_camp.fire);
    const auto hurt = state.m_health;
    const auto down =
      std::asin (
        normalized (displacement_value (*hearth - walker.eye_position ()))[1]) *
      inclination[u::rad];
    state.m_look_pitch = down;
    wait (360);
    MOPPE_CHECK (!state.m_camp.fire && state.m_health > hurt);
    light_fire (session, *hearth);
    douse_fire (session);
    wait (180);
    state.m_look_pitch = {};
    wait (1);
    state.m_look_pitch = down;
    wait (315);
    MOPPE_CHECK (!state.m_camp.fire);
    wait (30);
    MOPPE_CHECK (state.m_camp.fire && state.m_health == before);
    app->key (platform::Key::O, false);
    active_date () = initial;
  }

  MOPPE_TEST (my_world_cycles_seasons_without_restarting_the_trip) {
    using namespace game;
    using platform::Key;
    RecordingRenderer renderer;
    auto app = loaded_game (renderer, true);
    app->session ().start_on_foot ();
    app->logic ().m_coins = 7;
    const auto tap = [&] (Key key) {
      app->key (key, true);
      app->key (key, false);
      app->tick_simulation (1.f * u::s / 120.f);
    };
    tap (Key::Escape);
    tap (Key::Left);
    tap (Key::Enter);
    tap (Key::Left);
    const auto initial = play_season ();
    const auto time = app->logic ().m_day_hours;
    auto& avatar = app->logic ().m_customization.avatar;
    for (int step = 1; step <= 4; ++step) {
      tap (Key::Enter);
      const auto expected = Season ((int (initial) + step) % 4);
      MOPPE_CHECK (play_season () == expected);
      MOPPE_CHECK (avatar == AvatarCustomization::for_season (expected));
      MOPPE_CHECK (app->world_ground ().winter == (expected == Season::Winter));
      MOPPE_CHECK (app->logic ().m_day_hours == time);
      MOPPE_CHECK (app->logic ().m_coins == 7);
    }
    tap (Key::Escape);
    tap (Key::Escape);
    avatar.kind = AvatarKind::Elf;
    const auto midnight = std::floor (hours_since_midnight (time) / 24.) * 24.;
    for (int step = 1; step <= 4; ++step) {
      const auto boundary = midnight + step * 90 * 24;
      app->logic ().m_day_hours = clock_time (boundary - .01);
      app->tick_simulation (1.f * u::s / 120.f);
      MOPPE_CHECK (play_season () == Season ((int (initial) + step - 1) % 4));
      app->logic ().m_day_hours = clock_time (boundary);
      app->tick_simulation (1.f * u::s / 120.f);
      MOPPE_CHECK (avatar.kind == AvatarKind::Elf);
      const auto expected = Season ((int (initial) + step) % 4);
      MOPPE_CHECK (play_season () == expected);
      MOPPE_CHECK (app->world_ground ().winter == (expected == Season::Winter));
    }
  }

  MOPPE_TEST (plan_pays_only_for_items_sold) {
    using platform::Key;
    RecordingRenderer renderer;
    auto app = loaded_game (renderer, true);
    app->session ().start_on_foot ();
    auto& state = app->logic ();
    const auto tap = [&] (Key key) {
      app->key (key, true);
      app->key (key, false);
      app->tick_simulation (1.f * u::s / 120.f);
    };
    state.m_basket.eggs = 1;
    state.m_fishing.creel.fish.emplace_back ();
    tap (Key::Enter);
    tap (Key::Enter);
    MOPPE_CHECK (state.m_coins == 0 && state.m_basket.eggs == 1);
    tap (Key::Enter);
    MOPPE_CHECK (state.m_coins == 2 && state.m_basket.eggs == 0);
    MOPPE_CHECK (state.m_fishing.creel.kept () == 1);
    tap (Key::Enter);
    tap (Key::Enter);
    MOPPE_CHECK (state.m_coins == 7 && state.m_fishing.creel.kept () == 0);
    tap (Key::Enter);
    tap (Key::Enter);
    MOPPE_CHECK (state.m_coins == 7);

    // A picked tree stays empty. Nearby non-fruit trees and an orchard
    // beyond reach must not offer free fruit.
    const auto ground = app->world_ground ();
    mov::TrunkField trees;
    const game::WorldGround wood { ground.world, ground.generated, trees };
    const auto here = app->session ().subject_position ();
    const auto tree =
      [&] (meters_t distance, render::ForestSpecies kind, unsigned id) {
        return mov::Trunk { .root =
                              position (position_value (here) +
                                        Vec3 (meters_value (distance), 0, 0)),
                            .axis = unit_direction (Vec3 (0, 1, 0)),
                            .height = 6.f * u::m,
                            .radius = .2f * u::m,
                            .tree_index = id,
                            .species = std::uint8_t (kind),
                            .tree_seed = id };
      };
    using enum render::ForestSpecies;
    trees.set_trunks ({ tree (1.f * u::m, Oak, 1),
                        tree (2.f * u::m, Pine, 2),
                        tree (4.f * u::m, Apple, 3),
                        tree (6.f * u::m, Apple, 4) },
                      ground.period ());
    const auto harvest = [&] {
      return game::pack_for (app->session (), wood, app->surroundings ())
        .harvest;
    };
    const auto berries = harvest ();
    MOPPE_CHECK (berries && berries->goods == game::Pack::blueberries);
    state.m_basket.harvested_trees.push_back (berries->tree);
    const auto apple = harvest ();
    MOPPE_CHECK (apple && apple->goods == game::Pack::apple);
    state.m_basket.harvested_trees.push_back (apple->tree);
    MOPPE_CHECK (!harvest ());
  }

  MOPPE_TEST (custom_places_shape_the_playable_world) {
    using namespace game;
    RecordingRenderer renderer;
    Landscape design;
    design.pins = { { Landscape::peak, plan_position (0.f, 128.f) },
                    { Landscape::town, plan_position (512.f, 128.f) },
                    { Landscape::grove, plan_position (128.f, 640.f) },
                    { Landscape::crater, plan_position (640.f, 640.f) } };
    auto app = loaded_game (renderer, false, design);
    const auto& ground = app->hud_world ().ground;
    // The peak at x = 0 reaches the last column across the seam.
    const auto& heights =
      spatial::get<terrain::surface_elevation> (app->surface ());
    MOPPE_CHECK (heights[16 * 128 + 127] >
                 terrain::surface_elevation_point (150.f * u::m));
    const auto basin = design.pins.back ().at;
    MOPPE_CHECK (ground.still_water (basin) > ground.elevation (basin));
    const auto& places = app->hud_world ().places;
    MOPPE_CHECK (std::ranges::any_of (places.farms, [&] (const auto& farm) {
      return farm.homestead && farm.buildings.size () > 2 &&
             length (plan (farm.buildings.front ().at) - design.pins[1].at) <
               80.f * u::m;
    }));
    MOPPE_CHECK (std::ranges::any_of (places.plantings, [&] (const auto& tree) {
      return length (tree.at - design.pins[2].at) < 55.f * u::m;
    }));
  }

  MOPPE_TEST (new_world_retires_the_previous_walk_before_arrival) {
    using namespace game;
    using platform::Key;
    struct RestoreSurvey {
      std::optional<std::string> previous;
      ~RestoreSurvey () {
        set_environment ("MOPPE_SURVEY",
                         previous ? previous->c_str () : nullptr);
      }
    } restore;
    if (const char* value = environment ("MOPPE_SURVEY"))
      restore.previous = value;
    set_environment ("MOPPE_SURVEY", "1");
    struct : RecordingRenderer {
      bool survey = false;
      bool supports_survey () const override {
        return survey;
      }
    } renderer;
    auto app = loaded_game (renderer, false);
    auto checkpoint = app->session ().state ();
    checkpoint.logic.m_customization.avatar.jacket = 7;
    app->session ().restore (checkpoint);
    MOPPE_CHECK (app->hud_world ().customization->avatar.jacket == 7);
    auto seed = app->generated_world ().recipe ().seed ();
    for (bool survey : { false, true }) {
      renderer.survey = survey;
      app->session ().start_on_foot ();
      app->tick_simulation (1.f * u::s / 120.f);
      for (auto key : { Key::N, Key::Right, Key::Enter }) {
        app->key (key, true);
        app->key (key, false);
      }
      MOPPE_CHECK (app->loading ());
      app->render_loading (renderer);
      seed = terrain::next_seed (seed);
      MOPPE_CHECK (app->generated_world ().recipe ().seed () == seed);
      MOPPE_CHECK (app->loading () == survey);
      // The recorder never gets a survey drawable. Setup must still make
      // progress while play stays frozen, even as village layout runs.
      const auto deadline =
        std::chrono::steady_clock::now () + std::chrono::seconds (30);
      while (app->loading ()) {
        MOPPE_CHECK (std::chrono::steady_clock::now () < deadline);
        const auto frozen = app->logic ().m_total_time;
        app->tick_simulation (1.f * u::s / 120.f);
        MOPPE_CHECK (app->logic ().m_total_time == frozen);
        std::this_thread::yield ();
        app->render_loading (renderer);
      }
      MOPPE_CHECK (app->generated_world ().recipe ().seed () == seed);
      MOPPE_CHECK (app->logic ().m_customization.avatar.jacket == 7);
      const auto before = app->logic ().m_total_time;
      app->tick_simulation (1.f * u::s / 120.f);
      MOPPE_CHECK (app->logic ().m_total_time > before);
    }
  }
#endif

  MOPPE_TEST (scheduled_traffic_crosses_the_seam_and_lifts_for_the_ferry) {
    using namespace game;
    using u::m;
    RoadFixture site (
      [] (auto, auto z) -> meters_t {
        const meters_t bank = abs (z * u::m - 512.f * u::m);
        return bank < 48.f * u::m ? 6.f * u::m : 11.f * u::m;
      },
      1024.f * m,
      256,
      10.f * m,
      20.f * m);
    const auto ground = site.ground ();
    const auto period = ground.period ();
    terrain::Road track;
    track.loop = true;
    for (int i = 0; i <= 256; ++i) {
      track.points.push_back (plan_position (i * 4.f * m, 512.f * m));
      track.heights.push_back (terrain::surface_elevation_point (20.f * m));
    }
    WorldLayout places;
    places.layout.period = period;
    places.rail = BusLine (track, {}, period, BusLine::Service::rail);
    terrain::Road road;
    road.loop = true;
    road.points = { plan_position (0.f * m, 420.f * m),
                    plan_position (1024.f * m, 420.f * m) };
    road.heights.assign (2, terrain::surface_elevation_point (11.f * m));
    places.bus = BusLine (road, {}, period);
    places.lift.plan (ground, places.rail);
    const auto& lift = places.lift;
    MOPPE_CHECK (lift.active () && !lift.ferry ().empty ());
    GameSession s (site.params, ground.surface ());
    s.start_on_foot ();
    s.walker ().spawn (position (Vec3 (0, 20, 515)),
                       unit_direction (Vec3 (1, 0, 0)));
    TrafficBuffers buffers;
    const auto sample = [&] (play_time_t now) {
      s.logic ().m_total_time = now;
      const TrafficSample traffic (buffers, s, places, period, {}, false);
      s.sync_traffic (traffic.visitors ());
      lift.sync (s, period, {});
    };
    const mov::MoverScene scene (nullptr, s.physics ().id ());
    const auto hit = [&] (meters_t x, meters_t y, meters_t z = 512.f * u::m) {
      return scene
        .cast_down (at_height (plan_position (x, z), y), .1f * m, 2.f * m)
        .hit;
    };
    sample (play_time (0));
    for (meters_t x : { 14.f * m, 0.f * m, -14.f * m, -28.f * m })
      MOPPE_CHECK (hit (x, 25.f * m));
    MOPPE_CHECK (!hit (-36.f * m, 25.f * m));
    // The leading cab pushes a loose stone while a bus on the bank
    // runs into the side of a parked Jeep.
    s.jeep ().place (position (Vec3 (7, 11, 420)),
                     unit_direction (Vec3 (0, 0, 1)));
    LooseGear stone (Load::stone,
                     s.physics ().id (),
                     ground.surface (),
                     position (Vec3 (21, 21.46f, 512)));
    for (int i = 0; i < 18; ++i)
      s.physics ().step (1.f * u::s / 120);
    MOPPE_CHECK (x_of (stone.centre ()) > 21.5f * m);
    MOPPE_CHECK (x_of (s.jeep ().position ()) > 7.5f * m);
    const meters_t x = lift.centre ();
    const meters_t weight = x - 16.87f * m;
    sample (lift.passage () - 16.0 * u::s);
    MOPPE_CHECK (hit (x, 21.f * m) && !hit (x, 31.f * m));
    MOPPE_CHECK (hit (weight, 36.f * m, 514.85f * m));
    sample (lift.passage ());
    MOPPE_CHECK (!hit (x, 21.f * m) && hit (x, 31.f * m));
    MOPPE_CHECK (!hit (weight, 36.f * m, 514.85f * m));
    MOPPE_CHECK (hit (weight, 26.f * m, 514.85f * m));
    MOPPE_CHECK (hit (x, 15.f * m) && hit (x, 12.f * m, 516.f * m));
    sample (lift.passage () + 16.0 * u::s);
    MOPPE_CHECK (!hit (x, 15.f * m) && hit (x, 21.f * m));
  }

  MOPPE_TEST (a_dismount_borrows_its_own_traffic_while_the_driver_reads) {
    using namespace game;
    const auto world =
      RoadFixture::level_world (10.f * u::m, 512.f * u::m, 128, {});
    GameSession s (world->params (), world->surface ());
    s.start_on_foot ();
    s.jeep ().place (s.subject_position (), unit_direction (Vec3 (1, 0, 0)));
    const auto period = plan_extent (512.f * u::m, 512.f * u::m);
    WorldLayout places;
    places.layout.period = period;
    TrafficBuffers buffers;
    {
      TrafficSample empty (buffers, s, places, period, {}, false);
      MOPPE_CHECK (empty.all ().empty () && empty.visitors ().empty ());
    }

    terrain::Road loop;
    loop.loop = true;
    for (int i = 0; i <= 128; ++i) {
      loop.points.push_back (plan_position (i * 4.f * u::m, 10.f * u::m));
      loop.heights.push_back (terrain::surface_elevation_point (10.f * u::m));
    }
    places.bus = BusLine (loop, {}, period);
    MOPPE_CHECK (places.bus.buses () > 0);
    std::array<MachineBody, max_companions * machine_count> peers {};
    peers.front ().machine = Machine::tractor;
    const TrafficSample drive (buffers, s, places, period, peers, true);
    MOPPE_CHECK (drive.visitors ().size () ==
                 peers.size () + places.bus.buses ());
    MOPPE_CHECK (drive.all ().size () > drive.visitors ().size ());
    MOPPE_CHECK (drive.visitors ().data () == drive.all ().data ());

    peers.front ().machine = Machine::pickup;
    for (int i = 0; i < 2; ++i) {
      const TrafficSample landing (buffers, s, places, period, peers, true);
      MOPPE_CHECK (drive.all ().data () != landing.all ().data ());
      MOPPE_CHECK (drive.visitors ().front ().machine == Machine::tractor);
      MOPPE_CHECK (landing.visitors ().front ().machine == Machine::pickup);
      bool exhausted = false;
      try {
        TrafficSample third (buffers, s, places, period, {}, false);
      } catch (const std::logic_error&) {
        exhausted = true;
      }
      MOPPE_CHECK (exhausted);
    }
    const TrafficSample collision (buffers, s, places, period, peers, false);
    MOPPE_CHECK (collision.all ().size () == drive.visitors ().size ());
  }

  MOPPE_TEST (atlas_bike_rides_down_the_drive_and_home_again) {
    using namespace game;
    // Two drives meet a through road at an angle. Home is uphill of the
    // road, the garden below it. The public T is between the entrances.
    constexpr auto height = 10.f * u::m;
    constexpr auto span = 512.f * u::m;
    const auto period = plan_extent (span, span);
    terrain::RoadNetwork net;
    const auto middle = plan_position (160, 160);
    for (const auto& points :
         { std::vector {
             plan_position (40, 160), middle, plan_position (280, 160) },
           std::vector { middle, plan_position (160, 260) } }) {
      auto& road = net.roads.emplace_back ();
      road.points = points;
      road.heights.assign (points.size (),
                           terrain::surface_elevation_point (height));
    }
    const std::array home { plan_position (100, 160),
                            plan_position (84, 176),
                            plan_position (68, 200) };
    const std::array garden { plan_position (220, 160),
                              plan_position (236, 144),
                              plan_position (252, 120) };
    auto world = RoadFixture::level_world (height, span, 128, std::move (net));
    terrain::SiteEarthworks works (period);
    works.add ({ .center = middle,
                 .half_x = 140.f * u::m,
                 .half_z = 60.f * u::m,
                 .elevation = terrain::surface_elevation_point (height),
                 .along_grade = .04f * grade[one] });
    world->apply_earthworks (works);
    world->add_driveway (home);
    world->add_driveway (garden);
    LaunchOptions options;
    options.point_controls = true;
    options.world = world->params ();
    auto app = std::make_unique<MoppeGame> (options, world->recipe ());
    app->activate_completed_world (std::move (world));
    const auto ground = app->world_ground ();
    const auto& roads = ground.generated.roads ();
    RoadSigns signs;
    signs.plan (roads, period);
    signs.add_driveway (plan_position (95, 164), 0, "Home", home);
    signs.add_driveway (plan_position (225, 156), 1, "Garden", garden);
    MOPPE_CHECK (y_of (ground.on_ground (home.back ())) >
                 y_of (ground.on_ground (garden.back ())) + 2.f * u::m);

    auto& s = app->session ();
    const auto spawn = home_start (ground, home);
    MOPPE_CHECK (spawn.has_value ());
    s.bike ().reset (position_value (
      ground.on_ground (spawn->bike, WorldGround::bike_spawn_height)));
    s.bike ().set_heading (lift (plan_value (spawn->out)));
    s.settle_bike ();
    s.walker ().spawn (ground.on_ground (spawn->feet),
                       unit_direction (lift (-plan_value (spawn->out))));
    s.start_on_foot ();
    constexpr auto dt = 1.f * u::s / 60.f;
    auto elapsed = seconds_t {};
    const auto step = [&] (InputFrame input = {}) {
      elapsed += dt;
      s.logic ().m_total_time += dt;
      app->step_field (app->play_plan (), input, dt, elapsed, false);
    };
    const auto here = [&] { return plan (s.subject_position ()); };
    step ({ .toggle_mount = true });
    const auto riding = Doing::driving (Machine::bike);
    MOPPE_CHECK (s.logic ().m_doing == riding);

    // Replan at the actual stop. The rider has to turn the bike round
    // under power, without resetting it or supplying a new heading.
    for (bool back : { false, true }) {
      const auto goal = back ? home.back () : garden.back ();
      TripPlanner atlas;
      atlas.update (signs.graph (),
                    roads,
                    period,
                    here (),
                    riding,
                    goal,
                    back ? "Home" : "Garden",
                    true,
                    signs.path_to (goal, period));
      const auto preview = atlas.current ();
      MOPPE_CHECK (preview && preview->plan.route);
      const auto route = preview->plan.route;
      MOPPE_CHECK (route->sections.front ().driveway &&
                   route->sections.back ().driveway);
      MOPPE_CHECK (atlas.reply (preview, TripPlanner::Answer::ride));
      MOPPE_CHECK (app->ride_to (route));
      bool passed_junction = false;
      int stopped = 0;
      for (int i = 0; i < 60 * 60 && stopped < 30; ++i) {
        const auto before = here ();
        step ();
        MOPPE_CHECK (s.logic ().m_doing == riding);
        MOPPE_CHECK (length (here () - before) < 1.f * u::m);
        passed_junction |= length (here () - middle) < 4.f * u::m;
        if (length (here () - goal) < 2.5f * u::m &&
            s.subject_speed_kmh () < 1.f * u::km / u::h)
          ++stopped;
        else
          stopped = 0;
      }
      MOPPE_CHECK (passed_junction);
      MOPPE_CHECK (stopped == 30);
    }
  }

  MOPPE_TEST (the_jeep_takes_its_turn_while_the_atlas_is_open) {
    using namespace game;
    const auto point = [] (int x, int z) {
      return plan_position (x * u::m, z * u::m);
    };
    constexpr auto height = 10.f * u::m;
    terrain::RoadNetwork net;
    for (const auto& line :
         { std::vector { point (50, 100), point (140, 100), point (290, 100) },
           std::vector { point (140, 100), point (140, 220) } }) {
      auto& arm = net.roads.emplace_back ();
      arm.points = line;
      arm.heights.assign (line.size (),
                          terrain::surface_elevation_point (height));
    }
    auto world =
      RoadFixture::level_world (height, 512.f * u::m, 128, std::move (net));
    LaunchOptions options;
    options.point_controls = true;
    // Use the scripted fleet, independent of the player's garage badges.
    options.screenshot_path = "unused.png";
    options.world = world->params ();
    auto app = std::make_unique<MoppeGame> (options, world->recipe ());
    app->activate_completed_world (std::move (world));
    const auto ground = app->world_ground ();
    const auto& roads = ground.generated.roads ();
    PostGraph graph;
    (void)plan_fingerposts (roads, ground.period (), nullptr, &graph);
    const auto start = point (80, 100), finish = point (140, 178);
    const auto drive =
      plan_drive (graph, roads, ground.period (), start, finish, "Å");
    MOPPE_CHECK (drive.route && drive.route->junctions.size () == 1);

    auto& s = app->session ();
    constexpr auto dt = 1.f * u::s / 60.f;
    auto elapsed = seconds_t {};
    const auto step = [&] (InputFrame input = {}) {
      elapsed += dt;
      s.logic ().m_total_time += dt;
      app->step_field (app->play_plan (), input, dt, elapsed, false);
    };
    const auto here = [&] { return plan (s.subject_position ()); };
    const auto east = unit_direction (Vec3 (1, 0, 0));
    s.start_on_foot ();
    s.jeep ().place (ground.on_ground (start), east);
    s.walker ().spawn (ground.on_ground (point (80, 102)), east);
    MOPPE_CHECK (!app->ride_to (drive.route));
    step ({ .toggle_mount = true });
    MOPPE_CHECK (s.logic ().m_doing == Doing::driving (Machine::jeep));
    MOPPE_CHECK (app->ride_to (drive.route));
    MOPPE_CHECK (app->hud_world ().pace == RidePace::cruise);
    MOPPE_CHECK (app->play_plan ().pointing ());
    for (int i = 0; i < 4 * 60; ++i)
      step ();
    MOPPE_CHECK (x_of (here ()) > 92.f * u::m && x_of (here ()) < 135.f * u::m);

    // Open the same map the kiosk requests, before the turn. The pointer
    // belongs to the atlas but the active driver still holds the wheel.
    read_kiosk (s);
    step ();
    MOPPE_CHECK (!app->play_plan ().pointing () &&
                 app->play_plan ().guiding ());
    for (int i = 0; i < 10 * 60; ++i)
      step ();
    MOPPE_CHECK (abs (x_of (here ()) - 140.f * u::m) < 4.f * u::m);
    MOPPE_CHECK (z_of (here ()) > 120.f * u::m);
    MOPPE_CHECK (s.subject_speed_kmh () > 12.f * u::km / u::h);
    for (int i = 0; i < 9 * 60; ++i)
      step ();
    MOPPE_CHECK (app->play_plan ().hands == Hands::map);
    MOPPE_CHECK (length (here () - finish) < 1.8f * u::m);
    MOPPE_CHECK (s.subject_speed_kmh () < .8f * u::km / u::h);

    // The atlas still owns the pointer. The player can take back the
    // controls immediately, including releasing the driver's brake.
    const auto before = s.subject_heading ();
    for (int i = 0; i < 60; ++i)
      step ({ .turn = .8f * control_signal[one],
              .drive = 1.f * control_signal[one] });
    MOPPE_CHECK (s.subject_speed_kmh () > 5.f * u::km / u::h);
    MOPPE_CHECK (dot (direction_value (before),
                      direction_value (s.subject_heading ())) < .99f);
  }
}
