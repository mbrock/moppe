#include <moppe/environment.hh>
#include <moppe/game/forest.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/opening_director.hh>
#include <moppe/game/sky_clock.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/game/world_places.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/platform/platform.hh>
#include <moppe/profile.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/terrain/fine_terrain_cache.hh>

#include <cmath>
#include <fstream>
#include <iostream>

namespace moppe::game {
  // Frame the built timber, so the same reel works on a different bake.
  void OpeningDirector::plan_landings (const WorldLayout& places) {
    m_shots.clear ();
    for (const auto& landing : places.lake_landings) {
      const auto& pier = places.layout.stages[landing.stage];
      const SiteFrame frame { pier.root, pier.out };
      const auto shot =
        [&] (displacement_t offset, meters_t aim, meters_t truck) {
          const auto eye = frame.world (offset);
          const auto gaze =
            direction_of (frame.world (displacement ({}, {}, aim)) - eye);
          m_shots.push_back ({ .name = std::to_string (landing.lake.value),
                               .eye = eye,
                               .heading_deg = heading_degrees (gaze),
                               .pitch_deg = pitch_degrees (gaze),
                               .fov_deg = 49.f * u::deg,
                               .hold = 3.f * u::s,
                               .truck = truck });
        };
      switch (m_shots.size () % 3) {
      case 0:
        shot (displacement (9.f * u::m, 6.f * u::m, pier.length + 9.f * u::m),
              pier.length * .6f,
              2.f * u::m);
        break;
      case 1:
        shot (displacement (-5.f * u::m, 1.1f * u::m, pier.length + 4.f * u::m),
              pier.length - 1.f * u::m,
              -.8f * u::m);
        break;
      default:
        shot (
          displacement ({}, 1.5f * u::m, 1.f * u::m), pier.length, .45f * u::m);
      }
    }
  }

  void OpeningDirector::plan (const GeneratedWorld& world,
                              const WorldGround& ground,
                              const SkyReading& sky,
                              GameSession& session,
                              const position_t& home_base,
                              const position_t& spawn) {
    MOPPE_PROFILE_ZONE ("startup.plan_opening");
    m_shots.clear ();
    const char* choice = moppe::environment ("MOPPE_OPENING");
    if (!choice || !*choice || std::string_view (choice) == "none")
      return;
    if (std::string_view (choice) == "default")
      choice = nullptr;
    const bool flight = choice && std::string_view (choice) == "flight";
    const auto flight_trees = [&] () {
      std::vector<RiverFlightTree> trees;
      trees.reserve (world.forest ().sites.size ());
      for (const ForestSite& site : world.forest ().sites)
        trees.push_back (
          { .at = moppe::plan (site.position), .height = tree_height (site) });
      return trees;
    };
    const char* seconds_env = moppe::environment ("MOPPE_FLYOVER_SECONDS");
    const seconds_t requested_seconds = [&] () {
      if (!seconds_env)
        return 0.0f * u::s;
      const seconds_t parsed = std::strtof (seconds_env, nullptr) * u::s;
      return std::isfinite (seconds_value (parsed)) && parsed > 0.0f * u::s
               ? parsed
               : 0.0f * u::s;
    }();
    if (choice && std::string_view (choice) == "river") {
      const std::vector<RiverFlightTree> trees = flight_trees ();
      m_flight_plan = plan_river_flight (world.surface (),
                                         trees,
                                         world.water_surface (),
                                         world.lake_census (),
                                         world.drainage (),
                                         world.rivers (),
                                         requested_seconds);
      return;
    }
    if (!flight) {
      plan_reel (choice, world, ground, sky, session, home_base, spawn);
      return;
    }
    const std::vector<RiverFlightTree> trees = flight_trees ();
    std::vector<position_t> sanctuaries;
    for (const terrain::RoadPlace& place : world.roads ().places)
      if (place.kind == terrain::RoadPlace::Kind::Sanctuary)
        sanctuaries.push_back (terrain::at_elevation (place.at, place.height));
    m_flight_plan = plan_cinematic_flight (world.surface (),
                                           world.standing_water (),
                                           world.lake_census (),
                                           world.drainage (),
                                           world.rivers (),
                                           spawn,
                                           &world.trails (),
                                           trees,
                                           requested_seconds,
                                           sanctuaries);
    if (m_flight_plan.empty ())
      return;
    std::cerr << "cinematic flight: " << m_flight_plan.waypoints.size ()
              << " gates through ";
    for (std::size_t i = 0; i < m_flight_plan.landmarks.size (); ++i) {
      if (i)
        std::cerr << ", ";
      std::cerr << cinematic_landmark_name (m_flight_plan.landmarks[i].kind);
    }
    std::cerr << '\n';
  }

  namespace {
    // Lays a following shot's line down the middle of the road it stands
    // on, eased through the survey's corners as a driver would take them.
    void lay_line (OpeningShot& shot, const GeneratedWorld& world) {
      if (shot.follow <= meters_t {})
        return;
      const auto& roads = world.road_surface ();
      const auto sample = roads.nearest (plan (shot.eye));
      const auto link = roads.link (sample);
      if (!link) {
        std::cerr << "moppe: opening: shot " << shot.name
                  << " has no road to follow\n";
        return;
      }
      const auto& points = world.roads ().roads[link->road].points;
      const direction_t facing = forward_from (shot.heading_deg, {});
      const plan_displacement_t first =
        points[link->first + 1] - points[link->first];
      const bool forward =
        meters_value (x_of (first)) * direction_value (facing)[0] +
          meters_value (z_of (first)) * direction_value (facing)[2] >
        0.0f;
      // The survey may run on past the seam. Bring it back to the eye.
      const auto& domain = world.surface ().domain ();
      const plan_position_t here = plan (shot.eye);
      const plan_displacement_t home =
        terrain::nearest_image (
          points[link->first],
          here,
          plan_extent (domain.period_x (), domain.period_z ())) -
        points[link->first];

      constexpr int ease = 7;
      const std::size_t wanted = std::size_t (std::ceil (
        ((shot.follow + OpeningShot::look_ahead) / OpeningShot::line_step)
          .numerical_value_in (one)));
      std::vector<plan_position_t> walked { here };
      std::ptrdiff_t next = std::ptrdiff_t (link->first) + (forward ? 1 : 0);
      while (walked.size () < wanted + ease && next >= 0 &&
             next < std::ptrdiff_t (points.size ())) {
        const plan_displacement_t left =
          points[std::size_t (next)] + home - walked.back ();
        const meters_t gap = libm::hypot (x_of (left), z_of (left));
        if (gap <= OpeningShot::line_step) {
          next += forward ? 1 : -1;
          continue;
        }
        walked.push_back (
          walked.back () +
          (OpeningShot::line_step / gap).numerical_value_in (one) * left);
      }
      if (walked.size () < wanted)
        std::cerr << "moppe: opening: the road under shot " << shot.name
                  << " ends after " << walked.size () << " m\n";
      const int last = int (walked.size ()) - 1;
      for (int i = 0; i <= last; ++i) {
        const int reach = std::min ({ ease, i, last - i });
        plan_displacement_t sum = plan_displacement (0.0f * u::m, 0.0f * u::m);
        for (int j = i - reach; j <= i + reach; ++j)
          sum += walked[std::size_t (j)] - here;
        shot.line.push_back (here + (1.0f / float (2 * reach + 1)) * sum);
      }
    }

    // Surveys the ground under a moving shot. One with a height to keep
    // follows it, smoothed over a few metres like a camera on a car. Any
    // other is flown as written, and says so when it dives into a hill.
    void lay_track (OpeningShot& shot,
                    const GeneratedWorld& world,
                    const WorldGround& ground) {
      lay_line (shot, world);
      const meters_t run =
        shot.line.empty () ? abs (shot.push) + abs (shot.truck) : shot.follow;
      if (!shot.above && run <= meters_t {})
        return;
      const auto& roads = world.road_surface ();
      const auto* fine = mov::attached_refinement (ground.surface ());
      constexpr meters_t pace = 0.5f * u::m;
      constexpr int reach = 6;
      const int steps =
        std::max (1, int (std::ceil ((run / pace).numerical_value_in (one))));
      const auto share = [&] (int i) {
        return float (i) / float (steps) * proportion[one];
      };
      std::vector<meters_t> marks;
      for (int i = 0; i <= steps; ++i) {
        const auto at = shot_place (shot, share (i));
        auto h = ground.elevation (at);
        if (const auto tile =
              fine ? fine->snapshot_around (at, meters_t {}) : nullptr)
          if (const auto detail = tile->sample_height (at))
            h = *detail;
        marks.push_back (meters_t (roads.ground (at, h).delta_from_zero ()));
      }
      if (shot.above) {
        for (int i = 0; i <= steps; ++i) {
          const int lo = std::max (0, i - reach);
          const int hi = std::min (steps, i + reach);
          meters_t sum {};
          for (int j = lo; j <= hi; ++j)
            sum += marks[j];
          shot.track.push_back (sum / float (hi - lo + 1));
        }
        return;
      }
      const proportion_t slope =
        std::sin (radians_value (shot.pitch_deg)) * proportion[one];
      for (int i = 0; i <= steps; ++i) {
        const meters_t eye =
          y_of (shot.eye) +
          meters_t (share (i) * (meters_t (shot.push * slope) + shot.rise));
        const auto at = terrain::at_elevation (
          shot_place (shot, share (i)), terrain::SurfaceElevation {} + eye);
        if (marks[i] > eye && !roads.inside_tunnel (at)) {
          std::cerr << "moppe: opening: shot " << shot.name
                    << " goes underground "
                    << meters_value (share (i).numerical_value_in (one) * run)
                    << " m along its move; give it a height to keep (above)\n";
          return;
        }
      }
    }
  }

  std::optional<OpeningReel>
  OpeningDirector::authored (const char* choice,
                             const GeneratedWorld& world,
                             const WorldGround& ground,
                             const SkyReading& sky) {
    if (choice && std::string_view (choice) == "generated")
      return std::nullopt;
    const std::string path =
      choice ? std::string (choice) : platform::asset_path ("data/opening.txt");
    std::ifstream input (path);
    if (!input) {
      std::cerr << "moppe: opening: no shot list at " << path << '\n';
      return std::nullopt;
    }
    std::string error;
    std::optional<OpeningReel> reel = parse_opening_reel (input, error);
    if (!reel) {
      std::cerr << "moppe: opening: " << path << ": " << error << '\n';
      return std::nullopt;
    }
    const terrain::WorldRecipe& recipe = world.recipe ();
    if (!reel->matches (static_cast<int> (recipe.seed ().value),
                        recipe.resolution (),
                        terrain::profile_id (recipe.generation_profile ()),
                        world.surface ().domain ().period_x ())) {
      std::cerr << "moppe: opening: " << path
                << " was composed for another world\n";
      return std::nullopt;
    }
    for (OpeningShot& shot : reel->shots) {
      lay_track (shot, world, ground);
      // Replaying an eye track across a portal starts on the approach
      // cut. The ungraded hillside can be metres above the road here.
      const auto at = moppe::plan (shot.eye);
      const auto& roads = world.road_surface ();
      const auto graded = [&] (terrain::SurfaceElevation h) {
        return meters_t (roads.ground (at, h).delta_from_zero ());
      };
      auto floor = graded (ground.elevation (at));
      const auto limit = y_of (shot.eye) - 0.2f * u::m;
      // The spawn window need not contain a distant saved pose.
      // Before rejecting it, fit the ground the camera will actually
      // find there. Leave the live window under the player.
      if (const auto* fine = mov::attached_refinement (ground.surface ());
          floor > limit && fine) {
        const auto tile = fine->snapshot_around (at, meters_t {});
        if (const auto h = tile ? tile->sample_height (at) : std::nullopt)
          floor = graded (*h);
      }
      if (!shot.above && floor > limit && !roads.inside_tunnel (shot.eye)) {
        std::cerr << "moppe: opening: shot " << shot.name
                  << " stands underground in this world (the ground is at "
                  << meters_value (floor) << " m)\n";
        return std::nullopt;
      }
      if (shot.sun &&
          abs (*shot.sun - sky.sun_height) > 0.01f * proportion[one])
        std::cerr << "moppe: opening: shot " << shot.name
                  << " was composed under sun "
                  << shot.sun->numerical_value_in (one)
                  << ", the world is lit at "
                  << sky.sun_height.numerical_value_in (one) << '\n';
    }
    return reel;
  }

  std::vector<OpeningShot>
  OpeningDirector::generated (const WorldGround& ground,
                              const position_t& home_base,
                              const position_t& spawn) {
    const direction_t heading = ground.trail_heading ();
    position_t eye = home_base + quantity_cast<isq::position_vector> (
                                   along (heading, 20.0f * u::m));
    eye = terrain::at_elevation (
      moppe::plan (eye), ground.elevation (moppe::plan (eye)) + 3.6f * u::m);
    const plan_displacement_t span = moppe::plan (spawn) - moppe::plan (eye);
    const direction_t look =
      length (span) > 1e-3f * u::m
        ? direction_of (displacement (Vec3 (
            meters_value (x_of (span)), 0.0f, meters_value (z_of (span)))))
        : heading;
    OpeningShot still;
    still.name = "trailhead";
    still.eye = eye;
    still.heading_deg = heading_degrees (look);
    still.pitch_deg = -3.0f * u::deg;
    still.fov_deg = 46.0f * u::deg;
    still.hold = 11.0f * u::s;
    still.push = 3.0f * u::m;
    still.fade = 2.5f * u::s;
    still.captions.push_back ({ OpeningCaption::Style::Title,
                                "moppe",
                                1.6f * u::s,
                                4.4f * u::s,
                                0.28f * proportion[one] });
    still.captions.push_back ({ OpeningCaption::Style::Credit,
                                "a game by Mikael Brockman",
                                6.2f * u::s,
                                3.8f * u::s });
    return { still };
  }

  void OpeningDirector::plan_reel (const char* choice,
                                   const GeneratedWorld& world,
                                   const WorldGround& ground,
                                   const SkyReading& sky,
                                   GameSession& session,
                                   const position_t& home_base,
                                   const position_t& spawn) {
    const std::optional<OpeningReel> reel =
      authored (choice, world, ground, sky);
    m_shots = reel ? reel->shots : generated (ground, home_base, spawn);
    m_arrival = reel && reel->arrival ? *reel->arrival : OpeningArrival {};
    const OpeningShot last = arrival (session, world.surface ());
    m_shots.push_back (last);
    std::cerr << "moppe: opening: the player starts at "
              << format_opening_shot ("start",
                                      session.camera ().position (),
                                      session.camera ().forward (),
                                      last.fov_deg,
                                      static_cast<float> (seconds_into_play (
                                        session.logic ().m_total_time)) *
                                        u::s,
                                      sky.sun_height)
              << '\n';
    seconds_t duration = 0.0f * u::s;
    for (const OpeningShot& shot : m_shots)
      duration += shot.hold;
    std::cerr << "moppe: opening: " << m_shots.size ()
              << (reel ? " authored" : " generated") << " shots, "
              << seconds_value (duration) << " s\n";
  }

  OpeningShot
  OpeningDirector::arrival (GameSession& session,
                            const map::SurfaceGeometry& surface) const {
    session.settle_camera (surface);
    const ChaseCamera& camera = session.camera ();
    const degrees_t fov = session.logic ().m_cam_mode == CAM_HELMET
                            ? 70.0f * u::deg
                            : CHASE_FIELD_OF_VIEW;
    return arrival_shot (m_arrival, camera.position (), camera.forward (), fov);
  }

  void OpeningDirector::start (GameSession& session,
                               const map::SurfaceGeometry& surface,
                               SkyClock& sky) {
    if (!m_flight_plan.empty ()) {
      m_flight.start (m_flight_plan, surface);
      return;
    }
    if (m_shots.empty ())
      return;
    m_reel.start (m_shots);
    m_shot_seen = SIZE_MAX;
    m_drawn_shot = SIZE_MAX;
    follow_clock (session, sky);
  }

  void OpeningDirector::forget () {
    stop ();
    m_flight_plan = {};
    m_shots.clear ();
  }

  void OpeningDirector::follow_clock (GameSession& session, SkyClock& sky) {
    if (!m_reel.active () || m_reel.shot_index () == m_shot_seen)
      return;
    m_shot_seen = m_reel.shot_index ();
    if (const std::optional<seconds_t> clock = m_reel.shot ().clock) {
      GameLogicState& logic = session.logic ();
      logic.m_total_time =
        play_time (seconds_value (*clock + m_reel.shot_time ()));
      sky.update (
        logic,
        seconds (static_cast<float> (seconds_into_play (logic.m_total_time))));
    }
  }

  OpeningDirector::Step
  OpeningDirector::step (InputFrame& input,
                         seconds_t interval,
                         GameSession& session,
                         const map::SurfaceGeometry& surface,
                         SkyClock& sky) {
    if (m_flight.active ()) {
      if (input.leave_cinematic) {
        input = {};
        return { .left = true };
      }
      const CinematicFlightControls controls {
        .lateral = input.turn,
        // The boost key, held, is the lift stick.
        .lift = quantity_cast<control_signal> (
          quantity_cast<dimensionless> (input.boost)),
        .pace = input.drive,
      };
      m_flight.tick (interval, surface, controls);
      return { .left = !m_flight.active (), .played = true };
    }
    if (m_reel.active ()) {
      if (input.leave_cinematic) {
        input = {};
        return { .left = true };
      }
      m_reel.tick (interval);
      follow_clock (session, sky);
      return { .left = !m_reel.active (), .played = true };
    }
    return {};
  }

  std::optional<FrameCameraReading> OpeningDirector::camera () const {
    if (m_reel.active ())
      return FrameCameraReading {
        .position = m_reel.position (),
        .forward = m_reel.forward (),
        .view = m_reel.view_matrix (),
        .field_of_view = m_reel.field_of_view (),
      };
    if (m_flight.active ())
      return FrameCameraReading {
        .position = m_flight.position (),
        .forward = m_flight.forward (),
        .view = m_flight.view_matrix (),
        .field_of_view = m_flight.field_of_view (),
      };
    return std::nullopt;
  }

  bool OpeningDirector::take_cut () {
    if (!m_reel.active () || m_reel.shot_index () == m_drawn_shot)
      return false;
    m_drawn_shot = m_reel.shot_index ();
    return true;
  }

  void OpeningDirector::reaim (GameSession& session,
                               const map::SurfaceGeometry& surface) {
    if (m_reel.active ())
      m_reel.replace_arrival (arrival (session, surface));
  }

  void OpeningDirector::draw_titles (const Hud& hud,
                                     render::DrawList& dl,
                                     render::TextList& text,
                                     int width_pts,
                                     int height_pts) const {
    if (!m_reel.active ())
      return;
    if (const proportion_t veil = m_reel.veil ();
        veil > 0.002f * proportion[one]) {
      render::DrawState over;
      over.blend = true;
      over.depth_test = false;
      over.depth_write = false;
      over.cull = false;
      dl.state (over);
      dl.lit (false);
      dl.fogged (false);
      dl.color (0.0f, 0.0f, 0.0f, veil.numerical_value_in (one));
      dl.begin (render::Prim::Quads);
      dl.vertex (-64.0f, -64.0f);
      dl.vertex (width_pts + 64.0f, -64.0f);
      dl.vertex (width_pts + 64.0f, height_pts + 64.0f);
      dl.vertex (-64.0f, height_pts + 64.0f);
      dl.end ();
      dl.state (render::DrawState ());
      dl.lit (true);
      dl.fogged (true);
      dl.color (1.0f, 1.0f, 1.0f, 1.0f);
    }
    for (const OpeningCaptionView& caption : m_reel.captions ())
      hud.draw_title_card (text,
                           caption.style == OpeningCaption::Style::Title,
                           *caption.text,
                           caption.alpha.numerical_value_in (one) *
                             opacity[one],
                           caption.y,
                           static_cast<float> (width_pts) * u::pt,
                           static_cast<float> (height_pts) * u::pt);
  }
}
