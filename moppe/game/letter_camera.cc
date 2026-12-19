#include <moppe/environment.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/game.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/shared/fishing.hh>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace moppe::game {
  void MoppeGame::stage_letter () {
    const auto* story = environment ("MOPPE_STORY");
    const auto* walk = environment ("MOPPE_WALK");
    if (!story || !walk || environment ("MOPPE_WALK_START_ONLY"))
      return;
    const auto name = std::string_view (story);
    const auto stage = std::string_view (walk);
    const auto* take = environment ("MOPPE_STORY_TAKE");
    const auto mode = take && std::string_view (take) == "alternate"
                        ? Reading::alternate
                        : Reading::reel;
    if (name == "cork" && stage == "fish")
      m_letters.carry (Letter::cork, mode, logic ());
    if (name == "pan" && stage == "supper") {
      m_walk.small_supper ();
      m_letters.carry (Letter::pan, mode, logic ());
    }
    if (name == "dawn" && stage == "camp")
      m_letters.carry (Letter::dawn, mode, logic ());
  }

  namespace letter_camera {
    // All tracks live in a subject's own frame in metres. Looking at a
    // hook or a pan at a fraction of a metre needs the same precision as
    // posing the walker. Only the eye needs to go back into map space.
    struct Track {
      position_t origin;
      direction_t out;
      displacement_t
      at (meters_t side, meters_t rise, meters_t along_out) const {
        const auto axis = direction_value (out);
        const auto across = unit_direction (Vec3 (axis[2], 0, -axis[0]));
        return along (out, along_out) + along (across, side) +
               along (unit_direction (Vec3 (0, 1, 0)), rise);
      }
    };

    // Match the solver and hand prop used by render_walker.
    displacement_t
    catch_at (const GameSession& session, Footing footing, Track& track) {
      auto time =
        seconds (float (seconds_into_play (session.logic ().m_total_time)));
      auto local = on_foot_pose (session, time);
      track.origin = local.position;
      if (!local.rod)
        return {};
      local.position = {};
      local.rod->water -= track.origin.delta_from_zero ();
      footing.origin = track.origin;
      const auto avatar = pose_avatar (
        local, time, session.logic ().m_basket.total () > 0, footing);
      return line_end (avatar, *local.rod) - position_t {};
    }
  }

  void MoppeGame::frame_letter (FrameViewInput& input) const {
    using namespace letter_camera;
    using enum Letters::Shot;
    const auto& walker = session ().walker ();
    const auto& fire = logic ().m_camp;
    const auto& pan = fire.pan;
    const auto& line = logic ().m_fishing.line;
    const auto now = logic ().m_total_time;
    const auto t = m_letters.age ();
    const auto phase = [t] (seconds_t length) {
      return band (seconds_t {}, length, t).numerical_value_in (one);
    };
    const auto scene = world_ground ();
    Track track { walker.position (), walker.heading () };
    if (m_letters.carried () == Letter::postcard)
      track = { session ().subject_position (),
                session ().orbit.value_or (session ().subject_heading ()) };
    const auto run = [&] (displacement_t eye,
                          displacement_t focus,
                          degrees_t vertical,
                          points_t iris,
                          meters_t rack = meters_t {}) {
      auto pos = track.origin + quantity_cast<isq::position_vector> (eye);
      const auto low = scene.on_ground (plan (pos), .16f * u::m);
      const auto lift = std::max (meters_t {}, y_of (low) - y_of (pos));
      if (lift > meters_t {}) {
        pos = low;
        eye += track.at ({}, lift, {});
      }
      const auto look = focus - eye;
      auto& camera = input.selected_camera;
      camera.position = pos;
      camera.eye_residual = eye_residual (track.origin, eye, pos);
      camera.forward = direction_of (look);
      const auto forward = direction_value (camera.forward);
      camera.view = Mat4::look_at (Vec3 (), forward, Vec3 (0, 1, 0)) *
                    Mat4::translation (-position_value (pos));
      // Leave space for the action on a narrow phone.
      const auto room =
        std::clamp (1.25f / input.aspect.numerical_value_in (one), 1.f, 1.65f);
      camera.field_of_view = std::min (90.f * u::deg, room * vertical);
      input.override_depth_of_field = FrameDepthOfField {
        .focus_distance = std::max (.25f * u::m, look.magnitude () + rack),
        .max_blur = iris,
        .near_strength = .82f * proportion[one],
        .far_strength = .93f * proportion[one],
      };
    };
    // Keep the live actor pass, including contact shadows, foliage
    // displacement, spray and the actual fire. Only the lens is ours.
    input.scene = FrameSceneMode::Gameplay;
    input.hide_hud = true;
    input.reveal_player = true;
    const auto shot = m_letters.shot ();
    const bool tall = input.aspect < 1.f * aspect_ratio[one];
    switch (shot) {
    case bank: {
      const auto w = phase (2.43f * u::s);
      run (track.at (
             (-7.f + 1.8f * w) * u::m, (2.3f - .8f * w) * u::m, 4.f * u::m),
           track.at ({}, .86f * u::m, (tall ? .87f : 1.7f) * u::m),
           35.f * u::deg,
           4.f * u::pt);
      break;
    }
    case cast:
      run (track.at (-5.53f * u::m, 1.82f * u::m, 1.47f * u::m),
           track.at ({}, 1.75f * u::m, 1.6f * u::m),
           52.f * u::deg,
           4.f * u::pt);
      break;
    case wait: {
      const auto w = phase (10.f * u::s);
      // Stay off the rod's axis. Looking straight along the line would
      // draw the shaft across the angler's eyes as we come closer.
      run (track.at ((5.24f - 1.90f * w) * u::m,
                     (.75f + .48f * w) * u::m,
                     (6.2f - 3.5f * w) * u::m),
           track.at (.13f * u::m, 1.18f * u::m, (tall ? .25f : .52f) * u::m),
           (23.f - 2.f * w) * u::deg,
           8.f * u::pt);
      break;
    }
    case bobber: {
      track.origin = line.bobber;
      const auto w = phase (4.f * u::s);
      run (track.at (
             .34f * u::m, (.43f - .2f * w) * u::m, (-1.45f + .4f * w) * u::m),
           track.at (.075f * u::m, .032f * u::m, {}),
           24.f * u::deg,
           13.f * u::pt,
           -.05f * u::m);
      break;
    }
    case missed: {
      const auto w = phase (9.f * u::s);
      run (track.at ((-.61f - 1.06f * w) * u::m,
                     (1.74f + 1.34f * w) * u::m,
                     -1.78f * u::m),
           track.at (.32f * u::m, (1.47f - .65f * w) * u::m, 1.19f * u::m),
           (39.f + 11.f * w) * u::deg,
           6.f * u::pt,
           (-1.4f + 5.2f * w) * u::m);
      break;
    }
    case hooked: {
      const auto w = phase (play_seconds (line.fish));
      const auto splash = fish_in_water (line, now);
      const auto end =
        quantity_cast<isq::displacement> (splash - walker.position ());
      // Across a phone the full line won't fit broadside. Look back
      // along it from the water, with the splash below the angler.
      const auto eye = tall ? track.at (1.55f * u::m,
                                        (4.5f - 2.45f * w) * u::m,
                                        (14.2f - 5.3f * w) * u::m)
                            : track.at ((8.82f - 3.09f * w) * u::m,
                                        (1.7f - .87f * w) * u::m,
                                        3.4f * u::m);
      run (eye,
           end * .48f + track.at ({}, 1.13f * u::m, {}),
           (48.f + 7.f * w) * u::deg,
           5.f * u::pt);
      break;
    }
    case landed: {
      // Let the fish clear the water before closing in. Following the
      // hook through the full lift moves a camera several metres in half
      // a second and sweeps it straight into the branches overhead.
      const auto w =
        band (.64f * u::s, 2.06f * u::s, t).numerical_value_in (one);
      // Match the near bank in the previous wide shot. Slow down as
      // the lens approaches the fish, which fills more of the frame.
      const auto push = w * (1.84f - .84f * w);
      const auto end =
        catch_at (session (),
                  { .surface = &surface (), .obstacles = &m_trunk_field },
                  track);
      const auto wide = track.at (3.17f * u::m, 1.99f * u::m, 4.36f * u::m);
      // Keep the angler in the soft background on the other side of
      // the frame from the fish. A phone has less room between them.
      // Pull back for a long pike so its tail stays in view too.
      const auto scale = std::max (
        1.f, (line.fish.length / (.175f * u::m)).numerical_value_in (one));
      const auto close =
        end + track.at ((tall ? .3f : .43f) * u::m, .054f * u::m, .79f * u::m) *
                scale;
      const auto raise = track.at (.1f * u::m, 1.97f * u::m, 1.67f * u::m);
      const auto prize = end + track.at ((tall ? .075f : .13f) * scale * u::m,
                                         -.55f * line.fish.length,
                                         -.055f * scale * u::m);
      run (wide + (close - wide) * push,
           raise + (prize - raise) * push,
           (55.f - 30.f * w) * u::deg,
           (6.f + 5.f * w) * u::pt,
           -.08f * scale * u::m);
      break;
    }
    case departure: {
      const auto w = phase (6.2f * u::s);
      run (track.at ((-3.1f + 2.3f * w) * u::m,
                     (1.34f + 1.65f * w) * u::m,
                     (-5.1f - 2.8f * w) * u::m),
           track.at ({}, 1.33f * u::m, 1.28f * u::m),
           38.f * u::deg,
           4.f * u::pt);
      break;
    }
    case yielding: {
      const auto w = phase (5.2f * u::s);
      run (track.at ((7.88f - 1.8f * w) * u::m,
                     (2.18f - .95f * w) * u::m,
                     -3.1f * u::m),
           track.at ({}, 1.05f * u::m, 1.72f * u::m),
           33.f * u::deg,
           4.f * u::pt);
      break;
    }
    case waiting: {
      const auto w = phase (6.7f * u::s);
      run (track.at ((2.78f - .91f * w) * u::m, 1.04f * u::m, 1.52f * u::m),
           track.at ({}, 1.12f * u::m, .037f * u::m),
           29.f * u::deg,
           7.8f * u::pt);
      break;
    }
    case rolling: {
      const auto w = phase (9.5f * u::s);
      run (track.at ((-5.7f + 7.38f * w) * u::m,
                     (8.5f - 4.7f * w) * u::m,
                     (-14.4f + 6.f * w) * u::m),
           track.at ({}, 1.f * u::m, 3.2f * u::m),
           42.f * u::deg,
           2.2f * u::pt);
      break;
    }
    case country: {
      const auto w = phase (8.7f * u::s);
      run (track.at ((5.1f + 5.2f * w) * u::m,
                     (1.84f + 1.05f * w) * u::m,
                     (6.7f - 11.6f * w) * u::m),
           track.at ({}, .89f * u::m, 1.2f * u::m),
           (32.f - 4.f * w) * u::deg,
           4.f * u::pt);
      break;
    }
    case wheels: {
      const auto w = phase (7.5f * u::s);
      run (track.at ((-2.88f - 1.32f * w) * u::m,
                     (.51f + 1.36f * w) * u::m,
                     (-.3f + 3.74f * w) * u::m),
           track.at ({}, (.24f + .56f * w) * u::m, .38f * u::m),
           34.f * u::deg,
           5.4f * u::pt);
      break;
    }
    case hills: {
      const auto w = phase (11.f * u::s);
      run (track.at ((-7.5f + 8.5f * w) * u::m,
                     (5.f + 14.f * w) * u::m,
                     (-16.8f - 8.4f * w) * u::m),
           track.at ({}, 1.f * u::m, 11.4f * u::m),
           48.f * u::deg,
           1.8f * u::pt);
      break;
    }
    case crossing: {
      const auto w = phase (6.4f * u::s);
      run (track.at ((14.4f - 7.f * w) * u::m,
                     (4.2f + 5.6f * w) * u::m,
                     (7.36f - 17.45f * w) * u::m),
           track.at ({}, .47f * u::m, 1.6f * u::m),
           37.f * u::deg,
           3.8f * u::pt);
      break;
    }
    case approach: {
      const auto w = phase (3.f * u::s);
      run (track.at (2.8f * u::m, (1.75f - .69f * w) * u::m, -5.3f * u::m),
           track.at ({}, .78f * u::m, .42f * u::m),
           34.f * u::deg,
           5.8f * u::pt);
      break;
    }
    case arrival: {
      const auto w = phase (m_letters.reel () ? 7.f * u::s : 2.4f * u::s);
      // Stay on the inside of the bridge lamps in the Ulvfors take.
      run (track.at ((-3.18f + 1.58f * w) * u::m,
                     (1.27f + .32f * w) * u::m,
                     (-4.08f - .15f * w) * u::m),
           track.at (1.73f * u::m, (.9f - .09f * w) * u::m, .18f * u::m),
           (39.9f + 4.1f * w) * u::deg,
           4.7f * u::pt);
      break;
    }
    case shore:
      run (track.at (6.f * u::m, 2.18f * u::m, 6.4f * u::m),
           track.at ({}, 1.f * u::m, 2.2f * u::m),
           35.f * u::deg,
           4.f * u::pt);
      break;
    case clearing:
      run (
        track.at (3.f * u::m, (1.5f - phase (2.3f * u::s)) * u::m, 3.f * u::m),
        track.at ({}, .93f * u::m, .48f * u::m),
        40.f * u::deg,
        6.f * u::pt);
      break;
    case gathering: {
      const auto w = phase (3.f * u::s);
      run (track.at (2.32f * u::m, (.53f + .55f * w) * u::m, 1.3f * u::m),
           track.at ({}, (.83f + .24f * w) * u::m, .26f * u::m),
           48.f * u::deg,
           8.f * u::pt);
      break;
    }
    case flame: {
      track.origin = fire.hearth;
      const auto w = phase (3.4f * u::s);
      run (track.at (
             (1.05f - .81f * w) * u::m, (.32f + .35f * w) * u::m, 2.24f * u::m),
           track.at ({}, .73f * u::m, -.39f * u::m),
           49.f * u::deg,
           9.f * u::pt,
           (-.42f + .82f * w) * u::m);
      break;
    }
    case skillet:
    case toss:
    case serve: {
      const auto yaw = pan.yaw.numerical_value_in (u::rad) * u::rad;
      track = { pan.place,
                unit_direction (Vec3 (libm::cos (yaw), 0, libm::sin (yaw))) };
      const auto motion =
        pan_motion (seconds_between (now, pan.since), pan.turn_at);
      // Leave headroom for the flip. Keep the dolly on the smooth lift
      // of the pan, even at the instant the food is caught.
      const auto lift = .030f * u::m + .63f * motion.lift;
      const auto aim = track.at ({}, lift, .025f * u::m);
      if (shot == skillet) {
        const auto w = phase (4.35f * u::s);
        run (track.at ((.7f - .39f * w) * u::m, .47f * u::m, .33f * u::m),
             aim,
             42.f * u::deg,
             10.f * u::pt,
             -.08f * u::m);
      } else if (shot == toss) {
        const auto w = phase (5.f * u::s);
        run (track.at (
               -.64f * u::m, (.23f + .42f * w) * u::m, (.24f - .6f * w) * u::m),
             aim,
             48.f * u::deg,
             10.f * u::pt,
             -.065f * u::m);
      } else
        run (track.at (.25f * u::m, .59f * u::m, -.17f * u::m),
             aim,
             38.f * u::deg,
             9.f * u::pt);
      break;
    }
    case supper:
      run (track.at (-2.14f * u::m, 1.27f * u::m, 1.6f * u::m),
           track.at ({}, 1.34f * u::m, .19f * u::m),
           31.f * u::deg,
           10.f * u::pt,
           -.16f * u::m);
      break;
    case birches:
      run (track.at (-2.4f * u::m, 1.72f * u::m, -3.4f * u::m),
           track.at ({}, .97f * u::m, 1.4f * u::m),
           43.f * u::deg,
           5.f * u::pt);
      break;
    case hung:
    case sparks:
    case rest:
    case sky:
    case sunrise:
    case awake: {
      const auto& site = fire.hammock;
      track = { hammock_middle (site), hammock_across (site) };
      if (fire.fire && dot (direction_value (track.out),
                            position_value (fire.hearth) -
                              position_value (track.origin)) < 0.f)
        track.out = -track.out;
      if (shot == hung) {
        run (track.at (-3.3f * u::m, .6f * u::m, -5.3f * u::m),
             track.at ({}, -.42f * u::m, 1.4f * u::m),
             36.f * u::deg,
             5.f * u::pt);
      } else if (shot == sparks) {
        const auto w = phase (6.4f * u::s);
        run (track.at ((3.25f - 2.33f * w) * u::m,
                       (.19f + .66f * w) * u::m,
                       (7.5f - .52f * w) * u::m),
             track.at ({}, -.79f * u::m, 1.93f * u::m),
             38.f * u::deg,
             7.f * u::pt,
             (-1.52f + 2.9f * w) * u::m);
      } else if (shot == sky) {
        const auto w = phase (5.f * u::s);
        run (track.at ({}, {}, .52f * u::m),
             track.at ((-3.f + 5.f * w) * u::m, 8.5f * u::m, -3.6f * u::m),
             73.f * u::deg,
             0.f * u::pt);
      } else if (shot == sunrise || shot == awake) {
        const auto w = shot == sunrise ? 0.f : phase (3.85f * u::s);
        run (track.at ((-4.2f - .78f * w) * u::m,
                       (1.7f + 2.25f * w) * u::m,
                       (6.68f + 1.9f * w) * u::m),
             track.at ({}, -.46f * u::m, 1.27f * u::m),
             38.f * u::deg,
             4.f * u::pt);
      } else {
        const auto w = phase (6.5f * u::s);
        run (track.at ((-1.42f + 1.96f * w) * u::m,
                       (.64f - .54f * w) * u::m,
                       (3.78f - 1.24f * w) * u::m),
             track.at ({}, (-.38f - .19f * w) * u::m, (.39f - .39f * w) * u::m),
             43.f * u::deg,
             7.f * u::pt);
      }
      break;
    }
    }
    input.capture_field_of_view = input.selected_camera.field_of_view;
  }
}
