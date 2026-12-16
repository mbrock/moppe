// The capture cameras and the rest camera (capture_scripts.hh).

#include <moppe/environment.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/capture_scripts.hh>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

namespace moppe::game {
  void CaptureCameras::override_camera (GameSession& session,
                                        const WorldGround& ground,
                                        seconds_t interval) {
    // Each places play's camera when it applies, in this order, so that
    // a later one wins where two do: lying in the hammock gives way to
    // the walk's side view, then the ride, boarding and wildlife cameras.
    rest (session, ground);
    walk_side (session, ground, interval);
    ride (session, ground, interval);
    board (session, ground);
    follow_animal (session, ground, interval);
  }

  namespace {
    // A displacement as what moves a position_t (docs/typed-quantities.md).
    auto camera_shift (const displacement_t& by) {
      return quantity_cast<isq::position_vector> (by);
    }

    // A quarter turn right of `way`, level.
    direction_t camera_right (const direction_t& way) {
      return unit_direction (
        Vec3 (direction_value (way)[2], 0.0f, -direction_value (way)[0]));
    }

    // Which way `facing` points, seen from above.
    direction_t camera_level (Vec3 facing) {
      facing[1] = 0.0f;
      return unit_direction (normalized (facing));
    }

    radians_t ride_angle () {
      const char* value = moppe::environment ("MOPPE_RIDE_CAMERA_ANGLE");
      return (value ? std::strtof (value, nullptr) * PI / 180.0f : 0.0f) *
             u::rad;
    }

    // Positive angles go from behind around the same way as the boat.
    direction_t ride_offset (direction_t heading, radians_t angle) {
      return unit_direction (-direction_value (heading) *
                               std::cos (radians_value (angle)) -
                             direction_value (camera_right (heading)) *
                               std::sin (radians_value (angle)));
    }

    void camera_place (ChaseCamera& camera,
                       const position_t& eye,
                       const position_t& target) {
      camera.place (eye, target);
    }
  }

  void CaptureCameras::rest (GameSession& session, const WorldGround& ground) {
    const Camp& camp = session.logic ().m_camp;
    if (session.logic ().m_doing != Doing::on_foot ())
      return;
    const play_time_t now = session.logic ().m_total_time;
    const proportion_t place_load = place_rest_load (camp, now);
    if (camp.place_rest.kind != PlaceRest::Kind::none &&
        place_load > 0.001f * proportion[one]) {
      ChaseCamera& camera = session.camera ();
      const position_t from = camera.position ();
      const direction_t looking = camera.forward ();
      const bool is_bench = camp.place_rest.kind == PlaceRest::Kind::bench;
      const direction_t fwd = [&] {
        const auto& f_raw = direction_value (camp.place_rest.forward);
        const auto flat = Vec3 (f_raw[0], 0.0f, f_raw[2]);
        return length2 (flat) > 1e-6f
                 ? unit_direction (normalized (flat))
                 : unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
      }();
      const direction_t right = unit_direction (
        Vec3 (-direction_value (fwd)[2], 0.0f, direction_value (fwd)[0]));
      const radians_t yaw = camp.gaze_yaw;
      const radians_t pitch =
        camp.gaze_pitch.numerical_value_in (u::rad) * u::rad;
      const auto cy = libm::cos (yaw);
      const auto sy = libm::sin (yaw);
      const auto cp = libm::cos (pitch);
      const auto sp = libm::sin (pitch);
      const direction_t flat_gaze = unit_direction (
        normalized (direction_value (fwd) * cy + direction_value (right) * sy));
      const direction_t gaze_dir = unit_direction (
        normalized (direction_value (flat_gaze) * cp + Vec3 (0.0f, sp, 0.0f)));
      const meters_t breath =
        (0.014f *
         static_cast<float> (std::sin (seconds_into_play (now) * 1.15))) *
        u::m;
      const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      position_t eye;
      direction_t toward;
      if (session.logic ().m_cam_mode == CAM_HELMET || !is_bench) {
        // Seated eye on bench or reclined head inside vindskydd shelter.
        const meters_t eye_h = (is_bench ? 1.12f : 0.64f) * u::m + breath;
        const meters_t eye_f = (is_bench ? 0.14f : 0.30f) * u::m;
        eye = camp.place_rest.seat + camera_shift (along (fwd, eye_f)) +
              camera_shift (along (up, eye_h));
        toward = gaze_dir;
      } else {
        // Scenic over-the-shoulder bench framing looking out across the vista.
        const position_t anchor =
          camp.place_rest.seat +
          camera_shift (along (up, 1.38f * u::m + breath));
        eye = anchor + camera_shift (along (flat_gaze, -2.15f * u::m)) +
              camera_shift (along (right, 0.55f * u::m)) +
              camera_shift (along (up, 0.25f * u::m));
        position_value (eye)[1] = std::max (
          static_cast<float> (position_value (eye)[1]),
          terrain::surface_elevation_value (ground.elevation (plan (eye))) +
            0.45f);
        toward = gaze_dir;
      }
      const auto w = place_load.numerical_value_in (one);
      const position_t at = from + camera_shift ((eye - from) * w);
      const direction_t gaze = unit_direction (normalized (
        direction_value (looking) +
        (direction_value (toward) - direction_value (looking)) * w));
      camera_place (camera, at, at + camera_shift (along (gaze, 10.0f * u::m)));
      return;
    }

    const proportion_t load = hammock_load (camp, now);
    if (!camp.hung || load <= 0.001f * proportion[one])
      return;
    ChaseCamera& camera = session.camera ();
    const position_t from = camera.position ();
    const direction_t looking = camera.forward ();
    position_t eye;
    direction_t toward;
    if (session.logic ().m_cam_mode == CAM_HELMET) {
      eye = resting_eye (camp.hammock, camp.swing);
      toward = resting_gaze (camp.hammock, camp.gaze_yaw, camp.gaze_pitch);
    } else {
      // Stay on the side from which we climbed in. Crossing to a
      // fixed side could run the lens through the hiker and the grass.
      const position_t mid = hammock_middle (camp.hammock);
      const meters_t span =
        (camp.hammock.strap[1] - camp.hammock.strap[0]).magnitude ();
      const direction_t up = unit_direction (Vec3 (0, 1, 0));
      const position_t subject =
        mid + camera_shift (along (up, .375f * u::m - span * .20f));
      const auto side = camp.view_from_other_side ? -1.f : 1.f;
      const auto around = camp.gaze_yaw + .384f * u::rad;
      const auto distance = 2.98f * u::m;
      const auto rise =
        (.88f + 1.24f * (1.1f - camp.gaze_pitch.numerical_value_in (u::rad))) *
        u::m;
      const auto orbit =
        hammock_across (camp.hammock) * (side * libm::cos (around)) +
        hammock_along (camp.hammock) * libm::sin (around);
      eye = subject + camera_shift (along (orbit, distance) + along (up, rise));
      eye = at_height (plan (eye),
                       std::max (y_of (eye),
                                 terrain::surface_elevation_value (
                                   ground.elevation (plan (eye))) *
                                     u::m +
                                   .5f * u::m));
      toward = direction_of (subject - eye);
    }
    const auto weight = load.numerical_value_in (one);
    const position_t at = from + camera_shift ((eye - from) * weight);
    const auto view = direction_value (looking) * (1.f - weight) +
                      direction_value (toward) * weight;
    const direction_t gaze =
      length2 (view) > 1e-6f ? unit_direction (normalized (view)) : toward;
    camera_place (camera, at, at + camera_shift (along (gaze, 10.0f * u::m)));
  }

  void CaptureCameras::walk_side (GameSession& session,
                                  const WorldGround& ground,
                                  seconds_t interval) {
    static const std::string_view view = [] {
      const char* name = moppe::environment ("MOPPE_WALK_CAMERA");
      return std::string_view (name ? name : "");
    }();
    const bool study = view == "profile" || view == "quarter" ||
                       view == "face" || view == "tripod";
    if ((!study && view != "side" && view != "blades") ||
        session.logic ().m_doing != Doing::on_foot ())
      return;
    const Walker& walker = session.walker ();
    // Lock the bearing through pivots so the camera never spins with
    // the subject, even when they turn twice in a second.
    if (view == "tripod" && !study_heading)
      study_heading = walker.heading ();
    const direction_t heading = study_heading.value_or (walker.heading ());
    const direction_t right = camera_right (heading);
    if (study && !walker.swimming ()) {
      // Frame the body from the ground reference. A camera following
      // the head or pelvis would hide the very bob we're inspecting.
      const auto target =
        walker.position () +
        camera_shift (displacement (
          meters_t {}, (view == "face" ? 1.48f : .91f) * u::m, meters_t {}));
      const auto offset =
        view == "face"
          ? along (right, .30f * u::m) + along (heading, .78f * u::m)
        : view == "quarter" || view == "tripod"
          ? along (right, 1.51f * u::m) + along (heading, 1.46f * u::m)
          : along (right, 2.08f * u::m);
      const auto lift = (view == "face" ? .105f : .22f) * u::m;
      const auto eye =
        target +
        camera_shift (offset + displacement (meters_t {}, lift, meters_t {}));
      camera_place (session.camera (), eye, target);
      return;
    }
    if (view == "blades") {
      // A low tracking shot for checking runner contact and ice spray.
      const auto target =
        walker.position () +
        camera_shift (displacement (meters_t {}, .34f * u::m, meters_t {}));
      const auto eye = target + camera_shift (along (right, 1.14f * u::m) +
                                              along (heading, .63f * u::m));
      camera_place (session.camera (), eye, target);
      return;
    }
    const position_t at =
      position (position_value (walker.position ()) + Vec3 (0, 0.9f, 0));
    if (walker.swimming ()) {
      // Above the stroke while afloat, level with the swimmer once they
      // dive, easing between the two; the game keeps it off the surface
      // on the swimmer's side, so it dips under as they do. Clear of the
      // bed in the shallows.
      const meters_t want = walker.submerged () ? -0.2f * u::m : 1.25f * u::m;
      swim_lift +=
        (want - swim_lift) *
        smoothing_alpha (1.5f / u::s, interval).numerical_value_in (one);
      const meters_t lift = swim_lift;
      position_t eye = at + camera_shift (along (right, 2.45f * u::m) +
                                          along (heading, 0.85f * u::m));
      eye = at_height (plan (eye),
                       std::max (position_value (at)[1] * u::m + lift,
                                 terrain::surface_elevation_value (
                                   ground.elevation (plan (eye))) *
                                     u::m +
                                   0.25f * u::m));
      camera_place (session.camera (), eye, at);
      return;
    }
    camera_place (session.camera (),
                  at + camera_shift (along (right, 4.0f * u::m)) +
                    camera_shift (displacement (Vec3 (0, 0.25f, 0))),
                  at);
  }

  void CaptureCameras::follow_animal (GameSession& session,
                                      const WorldGround& ground,
                                      seconds_t interval) {
    const seconds_t dt = interval;
    static const meters_t distance = [] {
      const char* value = moppe::environment ("MOPPE_ANIMAL_CAMERA");
      return (value ? static_cast<float> (::atof (value)) : 0.0f) * u::m;
    }();
    if (distance <= 0.0f * u::m || !watched ||
        *watched >= session.animals ().animals ().size ())
      return;
    const Animal& a = session.animals ().animals ()[*watched];
    const meters_t height = 0.7f * traits (a.species).length;
    const position_t target =
      a.position +
      camera_shift (displacement (Vec3 (0.0f, meters_value (height), 0.0f)));
    // Eased, so that the view glides after it.
    const blend_weight_t ease =
      (1.0f - std::exp (-1.5f * seconds_value (dt))) * blend_weight[one];
    watch_target = watch_target ? *watch_target +
                                    camera_shift ((target - *watch_target) *
                                                  ease.numerical_value_in (one))
                                : target;
    position_t eye =
      *watch_target + camera_shift (along (watch_side, distance)) +
      camera_shift (
        displacement (Vec3 (0.0f, meters_value (0.25f * distance), 0.0f)));
    position_value (eye)[1] = std::max<float> (
      position_value (eye)[1],
      terrain::surface_elevation_value (ground.elevation (plan (eye))) + 1.2f);
    camera_place (session.camera (), eye, *watch_target);
  }

  void CaptureCameras::board (GameSession& session, const WorldGround& ground) {
    static const std::string_view view = [] {
      const auto* name = moppe::environment ("MOPPE_BOARD_CAMERA");
      return std::string_view (name ? name : "");
    }();
    if (view != "side" && view != "reverse")
      return;
    const auto mode = session.logic ().m_doing;
    auto machine = driven_machine (mode);
    if (mode == Doing::on_foot ())
      machine = session.mount_within_reach ();
    if (!machine)
      return;

    const auto body = session.machine_body (*machine);
    const auto ahead = camera_level (direction_value (body.forward));
    const auto side = camera_right (ahead);
    if (board_machine != machine) {
      board_machine = machine;
      board_side = 1;
      if (mode == Doing::on_foot () &&
          dot (
            displacement_value (session.walker ().position () - body.position),
            direction_value (side)) < 0.f)
        board_side = -1;
      if (view == "reverse")
        board_side = -board_side;
    }

    // An oblique angle separates the swinging leg from the planted
    // boot and looks past the door as it opens. The axle stays still
    // in the frame even when the subject of play changes.
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const bool cab = machine == Machine::caddy;
    const auto aim =
      body.position +
      camera_shift (along (side, board_side * (cab ? .92f : .60f) * u::m) +
                    along (up, .64f * u::m));
    auto eye =
      body.position +
      camera_shift (along (side, board_side * (cab ? 2.45f : 5.1f) * u::m) -
                    along (ahead, (cab ? 3.25f : 2.15f) * u::m) +
                    along (up, 1.24f * u::m));
    eye =
      at_height (plan (eye),
                 std::max (y_of (eye),
                           y_of (ground.on_ground (plan (eye))) + .42f * u::m));
    film_fov = (cab ? 41.f : 34.f) * u::deg;
    camera_place (session.camera (), eye, aim);
  }

  void CaptureCameras::ride (GameSession& session,
                             const WorldGround& ground,
                             seconds_t interval) {
    static const std::string_view view = [] {
      const char* name = moppe::environment ("MOPPE_RIDE_CAMERA");
      return std::string_view (name ? name : "");
    }();
    film_fov.reset ();
    if (view == "helm" && driven_machine (session.logic ().m_doing)) {
      // Through play's own first-person camera, on any machine.
      session.logic ().m_cam_mode = CAM_HELMET;
      film_fov = 75.0f * u::deg;
      return;
    }
    const bool portrait = view == "detail" || view == "orbit";
    if (view != "detail" &&
        session.logic ().m_doing == Doing::driving (Machine::boat) &&
        film_boat (session, ground, view, interval))
      return;
    // Flying, it is the machine on the line it stands beside.
    const bool slung =
      session.logic ().m_doing == Doing::driving (Machine::helicopter) &&
      session.logic ().m_sling.hooked;
    if (view.empty () || session.logic ().m_doing == Doing::on_foot () ||
        (session.logic ().m_doing == Doing::driving (Machine::helicopter) &&
         !slung && !portrait))
      return;
    if (slung && !portrait) {
      const MachineBody load =
        session.machine_body (session.logic ().m_sling.load);
      const direction_t heading =
        length2 (Vec3 (direction_value (load.forward)[0],
                       0.0f,
                       direction_value (load.forward)[2])) > 1e-6f
          ? camera_level (direction_value (load.forward))
          : unit_direction (Vec3 (0, 0, 1));
      const direction_t right = camera_right (heading);
      const position_t at =
        position (position_value (load.position) + Vec3 (0, 0.5f, 0));
      const displacement_t from =
        view == "front"
          ? along (heading, 7.5f * u::m) + along (right, 2.0f * u::m)
          : along (right, 7.5f * u::m) + along (heading, 0.6f * u::m);
      camera_place (session.camera (),
                    at + camera_shift (from) +
                      camera_shift (displacement (Vec3 (0, 0.5f, 0))),
                    at);
      return;
    }
    const Doing doing = session.logic ().m_doing;
    const std::optional<Machine> driven = driven_machine (doing);
    const bool gliding = doing == Doing::gliding ();
    const bool pogo = doing == Doing::pogoing ();
    const bool chute = doing == Doing::parachuting ();
    const bool tractor = driven == Machine::tractor;
    const bool sled = driven == Machine::snowmobile;
    const bool two_wheeler =
      driven && (*driven == Machine::bike || machine_kind (*driven).pedalled);
    // The tractor with its trailer, from their middle.
    const position_t base = position (
      tractor ? (position_value (session.tractor ().position ()) +
                 position_value (session.tractor ().trailer_position ())) *
                  0.5f
      : two_wheeler ? position_value (session.ridden_bike ().render_position ())
                    : position_value (session.subject_position ()));
    const direction_t heading = camera_level (
      gliding ? direction_value (session.glider ().heading ())
      : two_wheeler
        ? direction_value (session.ridden_bike ().render_orientation ())
        : direction_value (session.subject_heading ()));
    const direction_t right = camera_right (heading);
    CaptureFraming framing {};
    if (gliding)
      framing = { .aim_height = -0.9f * u::m, .distance = 7.0f * u::m };
    else if (chute)
      framing = { .aim_height = 2.5f * u::m, .distance = 8.5f * u::m };
    else if (pogo)
      framing = { .aim_height = 1.15f * u::m, .distance = 4.6f * u::m };
    else if (driven)
      framing = machine_kind (*driven).capture_camera;
    const position_t at =
      base + camera_shift (
               displacement (Vec3 (0, meters_value (framing.aim_height), 0)));
    const meters_t away = framing.distance;
    if (portrait) {
      // A low tracking lens to check fit, paint and wheel travel in play.
      // Keep the subject at the same scale throughout a revolution.
      static const radians_t start = ride_angle ();
      if (view == "orbit")
        film_time += interval;
      const radians_t angle = start + 0.42f * u::rad / u::s * film_time;
      const meters_t lift = std::max (framing.eye_lift, away * 0.15f);
      const position_t eye =
        at + camera_shift (along (ride_offset (heading, angle), away) +
                           displacement (Vec3 (0, meters_value (lift), 0)));
      camera_place (session.camera (), eye, at);
      session.camera ().keep_above (ground.surface ());
      film_fov = (two_wheeler ? 34.0f : 38.0f) * u::deg;
      return;
    }
    if (sled && view == "drone") {
      camera_place (session.camera (),
                    at + camera_shift (along (right, 4.5f * u::m) -
                                       along (heading, 6.0f * u::m) +
                                       displacement (Vec3 (0, 5.0f, 0))),
                    at - camera_shift (along (heading, 1.3f * u::m)));
      return;
    }
    const displacement_t from =
      view == "front" ? along (heading, away) + along (right, away * 0.27f)
                      : along (right, away) + along (heading, 0.6f * u::m);
    position_t eye = at + camera_shift (from) +
                     camera_shift (displacement (
                       Vec3 (0, meters_value (framing.eye_lift), 0)));
    if (sled)
      position_value (eye)[1] = std::max<float> (
        position_value (eye)[1],
        terrain::surface_elevation_value (ground.elevation (plan (eye))) +
          1.2f);
    camera_place (session.camera (), eye, at);
  }

  bool CaptureCameras::film_boat (GameSession& session,
                                  const WorldGround& ground,
                                  std::string_view view,
                                  seconds_t interval) {
    const seconds_t dt = interval;
    const radians_t angle = ride_angle ();
    const mov::Boat& boat = session.boat ();
    const position_t at =
      position (position_value (boat.position ()) + Vec3 (0, 0.6f, 0));
    const direction_t heading =
      camera_level (direction_value (boat.forward ()));
    // The subject eased, so the waves' heave and the hull's yawing
    // do not shake a camera that is meant to be flown.
    const bool fresh = film_time <= 0.0f * u::s;
    const auto ease = [dt] (per_second_t rate) {
      return 1.0f - std::exp ((-rate * dt).numerical_value_in (one));
    };
    if (fresh) {
      film_at = at;
      film_heading = heading;
    }
    film_at += (at - film_at) * ease (5.0f / u::s);
    film_heading = unit_direction (normalized (direction_value (
      film_heading + (heading - film_heading) * ease (0.9f / u::s))));
    film_time += dt;
    const direction_t h = film_heading;
    const direction_t r = camera_right (h);
    const auto around = [&] (radians_t a) { return ride_offset (h, a); };
    const direction_t up = unit_direction (Vec3 (0, 1, 0));
    const auto off = [] (const direction_t& way, float metres) {
      return camera_shift (along (way, metres * u::m));
    };
    position_t eye;
    position_t look;
    degrees_t fov = 55.0f * u::deg;
    bool clear = true;
    if (view == "drone") {
      eye = film_at + off (around (angle), 26.0f) + off (up, 13.0f);
      look = film_at + off (h, 8.0f);
      fov = 48.0f * u::deg;
    } else if (view == "aerial") {
      eye = film_at + off (around (angle), 75.0f) + off (up, 48.0f);
      look = film_at + off (h, 6.0f);
      fov = 30.0f * u::deg;
    } else if (view == "orbit") {
      eye = film_at +
            off (around (angle + 0.25f * u::rad / u::s * film_time), 15.0f) +
            off (up, 3.5f);
      look = film_at;
      fov = 50.0f * u::deg;
    } else if (view == "top") {
      eye = film_at + off (up, 30.0f) - off (h, 3.0f);
      look = film_at + off (h, 2.0f);
      fov = 40.0f * u::deg;
    } else if (view == "fpv") {
      const radians_t sway =
        0.35f * std::sin (0.45f * seconds_value (film_time)) * u::rad;
      eye = film_at + off (around (angle + sway), 5.0f) + off (up, 1.0f);
      look = film_at + off (h, 14.0f) + off (up, 0.3f);
      fov = 84.0f * u::deg;
    } else if (view == "hull") {
      eye = boat.point (displacement (Vec3 (-1.35f, 0.45f, 1.3f)));
      look = boat.point (displacement (Vec3 (0.0f, 0.85f, -1.0f)));
      fov = 70.0f * u::deg;
      clear = false;
    } else if (view == "stern") {
      eye = boat.point (displacement (Vec3 (0.4f, 1.45f, -2.9f)));
      look = boat.point (displacement (Vec3 (0.0f, 0.5f, 9.0f)));
      fov = 72.0f * u::deg;
      clear = false;
    } else if (view == "flyby") {
      // A new stand whenever it has gone by and well off.
      const displacement_t gone = film_stand - at;
      if (fresh ||
          (length (displacement_value (gone)) > 65.0f &&
           dot (displacement_value (gone), direction_value (h)) < 0.0f)) {
        const bool right_side = std::sin (radians_value (angle)) >= 0.0f;
        film_stand = at + off (heading, 45.0f) +
                     off (r, (right_side ? 1.0f : -1.0f) * 8.0f);
        const plan_position_t stand = plan (film_stand);
        const terrain::SurfaceElevation floor = ground.elevation (stand);
        position_value (film_stand)[1] =
          terrain::surface_elevation_value (
            std::max (floor + ground.water_depth (stand), floor)) +
          1.1f;
      }
      // A long lens that keeps the boat the same size as it nears.
      eye = film_stand;
      look = at;
      fov = std::clamp (
              2.0f * std::atan (5.0f / length (displacement_value (at - eye))) *
                180.0f / PI,
              8.0f,
              60.0f) *
            u::deg;
    } else {
      return false;
    }
    camera_place (session.camera (), eye, look);
    if (clear)
      session.camera ().keep_above (ground.surface ());
    film_fov = fov;
    return true;
  }
}
