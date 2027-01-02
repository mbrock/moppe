// The capture cameras and the rest camera (capture_scripts.hh).

#include <moppe/environment.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/market.hh>
#include <moppe/game/water_slide.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

namespace moppe::game {
  void CaptureCameras::override_camera (GameSession& session,
                                        const WorldGround& ground,
                                        seconds_t interval,
                                        const MarketDay* day) {
    if (m_insert) {
      const auto& shot = *m_insert;
      session.camera ().place_about (shot.pivot, shot.eye, shot.target);
      m_lens = shot.lens;
      m_insert.reset ();
      return;
    }
    // Each places play's camera when it applies, in this order, so that
    // a later one wins where two do: lying in the hammock gives way to
    // the walk's side view, then the ride, boarding and wildlife cameras.
    m_lens.reset ();
    rest (session, ground, day);
    walk_side (session, ground, interval);
    ride (session, ground, interval);
    board (session, ground);
    follow_animal (session, ground, interval);
  }

  namespace {
    displacement_t camera_above (displacement_t eye, meters_t floor) {
      return displacement (
        x_of (eye), std::max (y_of (eye), floor), z_of (eye));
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
  }

  displacement_t CaptureCameras::TrackingPoint::from (position_t eye) const {
    return (pivot - eye) + offset;
  }

  displacement_t CaptureCameras::TrackingPoint::follow (position_t subject,
                                                        per_second_t rate,
                                                        seconds_t dt) {
    // Smooth only the relative lag. Integrating a world position
    // directly drops the last millimetres of every pan.
    offset = from (subject) * std::exp ((-rate * dt).numerical_value_in (one));
    pivot = subject;
    return offset;
  }

  void CaptureCameras::rest (GameSession& session,
                             const WorldGround& ground,
                             const MarketDay* day) {
    const Camp& camp = session.logic ().m_camp;
    const auto& logic = session.logic ();
    const auto now = logic.m_total_time;
    const auto load_here = place_rest_load (camp, now);
    const bool at_seat = load_here > .001f * proportion[one];
    if (!at_seat || logic.m_doing != Doing::on_foot () || session.interior ())
      seat_approach.reset ();
    if (logic.m_doing != Doing::on_foot () || session.interior ())
      return;
    if (water_park::in_pool (logic)) {
      const auto& seat = camp.place_rest;
      const auto side = spatial::left_of (seat.forward);
      const auto target = water_park::rider (logic) - seat.seat;
      const auto lift =
        std::clamp ((meters_value (y_of (target)) - 2.f) / 4.f, 0.f, 1.f);
      const auto eye =
        target + as_move (along (side,
                                 (logic.m_riga.hola.pool ? -1.f : 1.f) *
                                   (1.85f + 1.25f * lift) * u::m) +
                          along (seat.forward, (2.55f - 2.f * lift) * u::m) +
                          displacement ({}, 1.95f * u::m, {}));
      session.camera ().place_about (
        seat.seat, eye, target + displacement ({}, .5f * u::m, {}));
      return;
    }
    if (at_seat) {
      ChaseCamera& camera = session.camera ();
      const auto feet = session.walker ().position ();
      // A seated camera's whole approach lives in the same frame as the
      // seated pose. Even a small breath can be less than one world ULP.
      const auto seat = camp.place_rest.seat;
      // A seek, a change of seat or a fresh sit begins a new arc.
      // Keep the same arc while paused and throughout getting up.
      if (!seat_approach || now < seat_approach->last ||
          seat_approach->mode != logic.m_cam_mode ||
          (camp.place_rest.seat - seat_approach->seat).magnitude () >
            .01f * u::m ||
          (camp.resting && camp.rest_progress == proportion_t {} &&
           camp.rest_time > seat_approach->last))
        seat_approach =
          Approach { { position_t {} + as_move ((camera.position () - seat) +
                                                camera.view_remainder ()),
                       camera.forward () },
                     camp.place_rest.seat,
                     feet,
                     logic.m_cam_mode,
                     now };
      seat_approach->last = now;
      auto start = seat_approach->view;
      start.eye += feet - seat_approach->feet;
      const bool bench = camp.place_rest.kind == PlaceRest::Kind::bench;
      const bool first = logic.m_cam_mode == CAM_HELMET;
      const auto breath =
        (bench && !first ? .003f : .006f) * u::m *
        scalar_value (breathing_wave (logic.m_body.pose (),
                                      seconds_between (now, play_time (0))));
      auto local = camp;
      local.place_rest.seat = {};
      auto [eye, gaze] = place_view (local, start, load_here, first, breath);
      displacement_t offset = eye - position_t {};
      if (bench && !first) {
        // The usual view from behind the seat puts the guest between
        // us and the two pairs of hands. Come just over one shoulder
        // at a garden seat, following the guest as they look around.
        if (day && day->garden_seat (seat, ground.period ())) {
          const auto level = spatial::level_dir (gaze);
          const auto side = spatial::left_of (level);
          const auto t = load_here.numerical_value_in (one);
          const auto shoulder = along (level, -.21f * u::m) +
                                along (side, .626f * u::m) +
                                displacement ({}, 1.422f * u::m + breath, {});
          offset += (shoulder - offset) * t;
          gaze = unit_direction (normalized (
            direction_value (gaze) - direction_value (side) * (.366f * t) -
            Vec3 (0, .149f * t, 0)));
        }
        const auto under = ground.on_ground (plan (seat + as_move (offset)));
        offset =
          camera_above (offset, y_of (under) - y_of (seat) + .45f * u::m);
      }
      camera.place_about (seat, offset, offset + along (gaze, 10.f * u::m));
      return;
    }

    const proportion_t load = hammock_load (camp, now);
    if (!camp.has_bed () || load <= 0.001f * proportion[one])
      return;
    ChaseCamera& camera = session.camera ();
    const auto mid = hammock_middle (camp.active_bed ());
    auto site = camp.active_bed ();
    for (auto& end : site.strap)
      end -= mid.delta_from_zero ();
    const auto from = (camera.position () - mid) + camera.view_remainder ();
    const direction_t looking = camera.forward ();
    displacement_t eye;
    direction_t toward;
    if (session.logic ().m_cam_mode == CAM_HELMET) {
      eye = resting_eye (site, camp.swing) - position_t {};
      toward = resting_gaze (site, camp.gaze_yaw, camp.gaze_pitch);
    } else {
      // Stay on the side from which we climbed in. Crossing to a
      // fixed side could run the lens through the hiker and the grass.
      const meters_t span = (site.strap[1] - site.strap[0]).magnitude ();
      const direction_t up = unit_direction (Vec3 (0, 1, 0));
      const auto subject = along (up, .375f * u::m - span * .20f);
      const auto side = camp.view_from_other_side ? -1.f : 1.f;
      const auto around = camp.gaze_yaw + .384f * u::rad;
      const auto distance = 2.98f * u::m;
      const auto rise =
        (.88f + 1.24f * (1.1f - camp.gaze_pitch.numerical_value_in (u::rad))) *
        u::m;
      const auto orbit = hammock_across (site) * (side * libm::cos (around)) +
                         hammock_along (site) * libm::sin (around);
      eye = subject + along (orbit, distance) + along (up, rise);
      const auto floor = ground.elevation (plan (mid + as_move (eye)));
      eye = camera_above (eye,
                          terrain::surface_elevation_value (floor) * u::m -
                            y_of (mid) + .5f * u::m);
      toward = direction_of (subject - eye);
    }
    const auto weight = load.numerical_value_in (one);
    const auto at = from + (eye - from) * weight;
    const auto view = direction_value (looking) * (1.f - weight) +
                      direction_value (toward) * weight;
    const direction_t gaze =
      length2 (view) > 1e-6f ? unit_direction (normalized (view)) : toward;
    camera.place_about (mid, at, at + along (gaze, 10.0f * u::m));
  }

  degrees_t CaptureCameras::Lens::field_of_view (aspect_ratio_t aspect) const {
    // Reserve room on both sides for a turn, a transfer of weight or
    // the brim crossing the cheek. Change the angle once per layout,
    // never chase a moving joint or change the focus pull.
    if (aspect >= min_aspect)
      return vertical;
    const auto width =
      libm::tan (.5f * vertical) * min_aspect.numerical_value_in (one);
    return 2.f * libm::atan2 (width,
                              std::max (.25f, aspect.numerical_value_in (one)));
  }

  void CaptureCameras::walk_side (GameSession& session,
                                  const WorldGround& ground,
                                  seconds_t interval) {
    static const std::string_view view = [] {
      const char* name = moppe::environment ("MOPPE_WALK_CAMERA");
      return std::string_view (name ? name : "");
    }();
    const bool materials = view == "materials" || view == "pack" ||
                           view == "tailoring" || view == "strap" ||
                           view == "pullback";
    const bool close = materials || view == "portrait" || view == "head-on" ||
                       view == "silhouette" || view == "bust";
    const bool study = close || view == "trio" || view == "profile" ||
                       view == "quarter" || view == "face" ||
                       view == "tripod" || view == "stance";
    if ((!study && view != "side" && view != "blades" && view != "cast") ||
        session.logic ().m_doing != Doing::on_foot ())
      return;
    const Walker& walker = session.walker ();
    // Lock the bearing through pivots so the camera never spins with
    // the subject, even when they turn twice in a second.
    if ((view == "tripod" || view == "stance") && !study_heading)
      study_heading = walker.heading ();
    const direction_t heading = study_heading.value_or (walker.heading ());
    const direction_t right = camera_right (heading);
    // Keep the focus pull, bearing and position in one local frame.
    // On an 80 km map even the tiniest world-space pan can be several
    // pixels at the buckle. The renderer carries the eye remainder.
    // The trio is staged around three fixed marks, not one body.
    const auto size =
      view == "trio" ? 1.f : walker.scale ().numerical_value_in (one);
    const auto track = [&] (displacement_t target, displacement_t from) {
      session.camera ().place_about (
        walker.position (), (target + from) * size, target * size);
    };
    if (view == "trio") {
      const auto t =
        seconds_between (session.logic ().m_total_time, play_time (0));
      if (t >= 7.f * u::s) {
        const bool cecilia = t < 9.f * u::s;
        const auto side = cecilia ? -1.f : 1.f;
        const auto centre =
          along (right, side * .84f * u::m) +
          displacement ({}, (cecilia ? 1.61f : 1.69f) * u::m, {});
        const auto orbit =
          band (seconds_t {}, 2.f * u::s, t - (cecilia ? 7.f : 9.f) * u::s);
        const auto offset = lerp (.38f * u::m, .08f * u::m, orbit);
        track (centre,
               along (heading, 1.39f * u::m) - along (right, side * offset) +
                 displacement ({}, .09f * u::m, {}));
        m_lens = Lens::portrait (24.f * u::deg, 1.36f * u::m);
        return;
      }
      const auto close_in = band (4.f * u::s, 6.7f * u::s, t);
      const auto angle = lerp (
        .45f * u::rad, -.10f * u::rad, band (seconds_t {}, 5.f * u::s, t));
      const auto distance = lerp (5.6f * u::m, 3.35f * u::m, close_in);
      const auto target =
        displacement ({}, lerp (.98f * u::m, 1.47f * u::m, close_in), {});
      track (target,
             along (heading, distance * libm::cos (angle)) +
               along (right, distance * libm::sin (angle)) +
               displacement ({}, .18f * u::m, {}));
      m_lens = Lens::portrait (25.f * u::deg, distance);
      return;
    }
    if (view == "cast") {
      // Look past the casting shoulder, leaving room for the line
      // and the float in the same frame, including on a phone.
      const auto eye = along (right, 1.96f * u::m) -
                       along (heading, 2.76f * u::m) +
                       displacement (meters_t {}, 1.87f * u::m, meters_t {});
      const auto aim = along (heading, 1.77f * u::m) +
                       displacement (meters_t {}, 1.16f * u::m, meters_t {});
      session.camera ().place_about (
        walker.position (), eye * size, aim * size);
      m_lens = Lens { 36.5f * u::deg, 1.08f * aspect_ratio[one] };
      return;
    }
    if (materials && !walker.swimming ()) {
      if (view == "strap") {
        // Hold the frame on the webbing through the reach and release.
        // A camera attached to the hand would hide a slipping grip.
        const auto target =
          displacement (meters_t {}, 1.349f * u::m, meters_t {}) +
          along (heading, .115f * u::m) + along (right, .113f * u::m);
        const auto from = along (heading, 1.595f * u::m) +
                          along (right, .64f * u::m) +
                          displacement (meters_t {}, .10f * u::m, meters_t {});
        track (target, from);
        m_lens = Lens::portrait (10.6f * u::deg, from.magnitude () * size);
        return;
      }
      // One repeatable move past the cheek, bill, collar, sling and
      // bag. Keep a constant long lens and move the camera itself.
      // Derive the move from simulation time so seeks match full takes.
      const auto t =
        seconds_between (session.logic ().m_total_time, play_time (0));
      const auto ease = [&] (seconds_t start, seconds_t span) {
        const auto f = std::clamp (scalar_value ((t - start) / span), 0.f, 1.f);
        return f * f * (3.f - 2.f * f);
      };
      if (view == "pullback") {
        // A locked lens from a face to a whole figure. Keep the
        // direction fixed so changes of detail are easy to see.
        const auto pull = ease (.35f * u::s, 7.3f * u::s);
        const auto target = displacement (meters_t {},
                                          (1.652f - .741f * pull) * u::m,
                                          meters_t {}) +
                            along (heading, .056f * u::m);
        const auto bearing = unit_direction (
          normalized (direction_value (heading) +
                      .43f * direction_value (right) + Vec3 (0, .066f, 0)));
        const auto distance = (1.76f + 10.64f * pull) * u::m;
        track (target, along (bearing, distance));
        m_lens = Lens::portrait (11.f * u::deg, distance * size);
        return;
      }
      if (view == "tailoring") {
        // Start on the buckle, pass the piping, end just above the
        // shoulder. One metric dolly move, independent of resolution.
        const auto rise = ease (-.6f * u::s, 9.8f * u::s);
        const auto angle = (.04f + 1.07f * rise) * u::rad;
        const auto out =
          camera_level (direction_value (heading) * libm::cos (angle) +
                        direction_value (right) * libm::sin (angle));
        const auto target = displacement (meters_t {},
                                          (1.292f + .248f * rise) * u::m,
                                          meters_t {}) +
                            along (heading, (.085f - .098f * rise) * u::m) +
                            along (right, (.054f + .092f * rise) * u::m);
        const auto from =
          along (out, (1.63f + .26f * rise) * u::m) +
          displacement (meters_t {}, (.094f + .23f * rise) * u::m, meters_t {});
        track (target, from);
        m_lens = Lens::portrait (9.0f * u::deg, from.magnitude () * size);
        return;
      }
      const bool pack = view == "pack";
      const auto orbit = pack ? .95f : ease (-1.f * u::s, 15.f * u::s);
      const auto lower = pack ? 1.f : ease (3.3f * u::s, 6.7f * u::s);
      const auto pull = pack ? 1.f : ease (2.6f * u::s, 6.9f * u::s);
      const auto angle = (-.11f + 3.13f * orbit) * u::rad;
      const auto out =
        camera_level (direction_value (heading) * libm::cos (angle) +
                      direction_value (right) * libm::sin (angle));
      const auto target = displacement (meters_t {},
                                        (1.667f - .453f * lower) * u::m,
                                        meters_t {}) +
                          along (heading, (.055f - .255f * lower) * u::m);
      const auto from =
        along (out, (1.79f + 2.00f * pull) * u::m) +
        displacement (meters_t {}, (.055f + .512f * lower) * u::m, meters_t {});
      track (target, from);
      m_lens = Lens::portrait (10.6f * u::deg, from.magnitude () * size);
      return;
    }
    if (close && !walker.swimming ()) {
      // A long lens for comparing the head to an orthographic sculpt.
      // Keep exactly the same distance and eyeline at all three angles.
      const bool bust = view == "bust";
      const auto bearing = view == "silhouette" ? right
                           : view == "head-on"
                             ? heading
                             : camera_level (direction_value (right) * .68f +
                                             direction_value (heading) * .74f);
      track (displacement (
               meters_t {}, (bust ? 1.382f : 1.635f) * u::m, meters_t {}),
             along (bearing, 2.45f * u::m));
      m_lens =
        Lens::portrait ((bust ? 26.f : 10.6f) * u::deg, 2.45f * u::m * size);
      return;
    }
    if (study && !walker.swimming ()) {
      // Frame the body from the ground reference. A camera following
      // the head or pelvis would hide the very bob we're inspecting.
      const auto target = displacement (
        meters_t {}, (view == "face" ? 1.48f : .91f) * u::m, meters_t {});
      const auto offset =
        view == "face"
          ? along (right, .30f * u::m) + along (heading, .78f * u::m)
        : view == "stance" ? along (heading, 3.65f * u::m)
        : view == "quarter" || view == "tripod"
          ? along (right, 1.51f * u::m) + along (heading, 1.46f * u::m)
          : along (right, 2.08f * u::m);
      const auto lift = (view == "face" ? .105f : .22f) * u::m;
      track (target, offset + displacement (meters_t {}, lift, meters_t {}));
      if (view == "stance")
        m_lens = Lens { 34.0f * u::deg };
      return;
    }
    if (view == "blades") {
      // A low tracking shot for checking runner contact and ice spray.
      track (displacement (meters_t {}, .34f * u::m, meters_t {}),
             along (right, 1.14f * u::m) + along (heading, .63f * u::m));
      return;
    }
    const auto chest = displacement (Vec3 (0, 0.9f, 0));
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
      const auto out =
        along (right, 2.45f * u::m) + along (heading, 0.85f * u::m);
      const auto eye = walker.position () + as_move ((chest + out) * size);
      const auto floor =
        terrain::surface_elevation_value (ground.elevation (plan (eye))) *
          u::m +
        .25f * u::m * size;
      track (chest,
             out + displacement (meters_t {},
                                 std::max (lift, (floor - y_of (eye)) / size),
                                 meters_t {}));
      return;
    }
    track (chest,
           along (right, 4.0f * u::m) + displacement (Vec3 (0, 0.25f, 0)));
  }

  void CaptureCameras::follow_animal (GameSession& session,
                                      const WorldGround& ground,
                                      seconds_t interval) {
    const seconds_t dt = interval;
    const auto& flocks = session.logic ().m_flocks;
    if (watched_flock && *watched_flock < flocks.size ()) {
      const auto& flock = flocks[*watched_flock];
      const auto bird =
        sky::pose (flock, 0, bus_time (session.logic ()), &ground);
      const auto up = unit_direction (Vec3 (0, 1, 0));
      if (flock.kind == sky::Kind::wagtail) {
        const auto side = direction_of (flock.seats[1] - flock.seats[0]);
        const auto eye = along (watch_side, .88f * u::m) +
                         along (side, .23f * u::m) + along (up, .16f * u::m);
        session.camera ().place_about (
          bird.feet, eye, along (up, .045f * u::m));
        m_lens = Lens { 17.f * u::deg };
      } else if (flock.kind == sky::Kind::oystercatcher) {
        const auto rise = smoothstep (.28f, 1.8f, seconds_value (flock.lift));
        const auto forward =
          unit_direction ({ libm::sin (bird.yaw), 0, libm::cos (bird.yaw) });
        const auto side =
          unit_direction ({ -libm::cos (bird.yaw), 0, libm::sin (bird.yaw) });
        const auto eye = along (side, (1.24f + 2.2f * rise) * u::m) +
                         along (forward, (.38f - 2.3f * rise) * u::m) +
                         along (up, (.42f + .55f * rise) * u::m);
        session.camera ().place_about (bird.feet,
                                       eye,
                                       along (up, .13f * u::m) -
                                         along (forward, .72f * rise * u::m));
        m_lens = Lens { (22.f + 13.f * rise) * u::deg };
      } else if (flock.kind == sky::Kind::swallow) {
        const auto rise = scalar_value (flock.lift / (3.f * u::s));
        const auto side = direction_of (flock.seats[1] - flock.seats.front ());
        const auto eye = along (watch_side, (.53f + rise) * u::m) +
                         along (side, (.86f + .98f * rise) * u::m) +
                         along (up, (.11f + rise * .23f) * u::m);
        session.camera ().place_about (
          bird.feet, eye, along (up, .054f * u::m));
        m_lens = Lens { (17.f + rise * 9.f) * u::deg };
      } else if (flock.site == sky::Site::afloat && flock.count >= 2) {
        const auto mate = sky::pose (flock, 1, bus_time (session.logic ()));
        const auto rise = scalar_value (flock.lift / (3.f * u::s));
        const auto mid = bird.feet + as_move ((mate.feet - bird.feet) * .5f);
        session.camera ().place_about (
          mid,
          displacement (Vec3 (-.45f, .64f - 1.8f * rise, 2.95f + 4.f * rise)),
          along (up, .055f * u::m));
        m_lens = Lens { (30.f + 12.f * rise) * u::deg };
      } else if (flock.kind == sky::Kind::eagle) {
        const auto sweep = smoothstep (1.f, 12.f, seconds_value (flock.lift));
        const auto angle = bird.yaw - (.65f + 2.78f * sweep) * u::rad;
        const auto r = (3.5f + 2.1f * sweep) * u::m;
        const auto eye =
          displacement (r * libm::sin (angle),
                        (.68f + 2.6f * libm::sin (sweep * PI * u::rad)) * u::m,
                        r * libm::cos (angle));
        session.camera ().place_about (bird.feet, eye, along (up, .31f * u::m));
        m_lens = Lens { 30.f * u::deg };
      } else if (flock.kind == sky::Kind::tit) {
        const auto rise = smoothstep (0, .6f, seconds_value (flock.lift));
        const auto eye = displacement ((-.32f - rise * .42f) * u::m,
                                       (.08f - rise * .24f) * u::m,
                                       (.53f + rise * .84f) * u::m);
        // Let it hop across the frame before tracking the flight.
        const auto focus =
          flock.lift == seconds_t {} ? flock.centre : bird.feet;
        session.camera ().place_about (
          focus, eye, displacement (.038f * u::m, .008f * u::m, {}));
        m_lens = Lens { (22.f + rise * 3.f) * u::deg };
      } else if (flock.kind == sky::Kind::sandpiper) {
        const auto open = bird.spread.numerical_value_in (one);
        const auto eye = along (watch_side, (1.f + .6f * open) * u::m) +
                         along (up, (.16f + .26f * open) * u::m);
        session.camera ().place_about (
          bird.feet, eye, along (up, .055f * u::m));
        m_lens = Lens { 18.f * u::deg };
      } else if (flock.site == sky::Site::passage) {
        session.camera ().place_about (bird.feet,
                                       displacement (Vec3 (4, -3, 9)),
                                       displacement (Vec3 (0, 0, -5)));
        m_lens = Lens { 39.f * u::deg };
      } else if (flock.site == sky::Site::roost) {
        session.camera ().place_about (flock.centre,
                                       displacement (Vec3 (0, 46, 51)),
                                       displacement (Vec3 (0, 59, 0)));
        m_lens = Lens { 35.f * u::deg };
      } else {
        const auto rise = scalar_value (flock.lift / (3.f * u::s));
        const auto side =
          direction_of (flock.seats.front () - flock.seats.back ());
        const auto eye = along (watch_side, (.74f + 5.f * rise) * u::m) +
                         along (side, .85f * u::m) +
                         along (up, (.13f - rise * 1.5f) * u::m);
        session.camera ().place_about (
          bird.feet, eye, along (up, .065f * u::m));
        m_lens = Lens { (21.f + 25.f * rise) * u::deg };
      }
      return;
    }
    static const meters_t distance = [] {
      const char* value = moppe::environment ("MOPPE_ANIMAL_CAMERA");
      return (value ? static_cast<float> (::atof (value)) : 0.0f) * u::m;
    }();
    if (distance <= 0.0f * u::m || !watched ||
        *watched >= session.animals ().animals ().size ())
      return;
    const Animal& a = session.animals ().animals ()[*watched];
    const meters_t height = 0.7f * traits (a.species).length;
    if (!watch_target)
      watch_target = TrackingPoint { a.position };
    const auto target = watch_target->follow (a.position, 1.5f / u::s, dt) +
                        displacement (meters_t {}, height, meters_t {});
    auto eye = target + along (watch_side, distance) +
               displacement (meters_t {}, .25f * distance, meters_t {});
    const auto floor = ground.elevation (plan (a.position + as_move (eye)));
    eye = camera_above (eye,
                        terrain::surface_elevation_value (floor) * u::m -
                          y_of (a.position) + 1.2f * u::m);
    session.camera ().place_about (a.position, eye, target);
  }

  void CaptureCameras::board (GameSession& session, const WorldGround& ground) {
    static const std::string_view view = [] {
      const auto* name = moppe::environment ("MOPPE_BOARD_CAMERA");
      return std::string_view (name ? name : "");
    }();
    if (view != "side" && view != "reverse" && view != "windshield")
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
    if (view == "windshield") {
      if (cab) {
        // Keep the near shoulder and cap in shot before the duck,
        // then both hands in frame as the driver crosses the cab.
        const auto centre = along (side, board_side * .21f * u::m);
        const auto target = centre + along (up, .805f * u::m);
        const auto eye =
          centre + along (ahead, 2.71f * u::m) + along (up, 1.12f * u::m);
        m_lens = Lens { 35.f * u::deg };
        session.camera ().place_about (body.position, eye, target);
      }
      return;
    }
    const auto aim = along (side, board_side * (cab ? .92f : .60f) * u::m) +
                     along (up, .64f * u::m);
    auto eye = along (side, board_side * (cab ? 2.45f : 5.1f) * u::m) -
               along (ahead, (cab ? 3.25f : 2.15f) * u::m) +
               along (up, 1.24f * u::m);
    const auto floor = ground.on_ground (plan (body.position + as_move (eye)));
    eye = camera_above (eye, y_of (floor) - y_of (body.position) + .42f * u::m);
    m_lens = Lens { (cab ? 41.f : 34.f) * u::deg,
                    (cab ? 1.05f : .89f) * aspect_ratio[one] };
    session.camera ().place_about (body.position, eye, aim);
  }

  void CaptureCameras::ride (GameSession& session,
                             const WorldGround& ground,
                             seconds_t interval) {
    static const std::string_view view = [] {
      const char* name = moppe::environment ("MOPPE_RIDE_CAMERA");
      return std::string_view (name ? name : "");
    }();
    // Follow the bends at a fixed bearing from above the slope. Set
    // height from the chord so jumps never pitch the camera.
    if (view == "ridge" &&
        session.logic ().m_doing == Doing::driving (Machine::bike)) {
      const auto bike = session.bike ().render_position ();
      for (const auto& run : ground.generated.trails ().downhills) {
        const auto& line = run.points;
        const auto start =
          terrain::nearest_image (line.front (), plan (bike), ground.period ());
        const auto step = line.back () - line.front ();
        const auto span = hypot (step);
        const auto offset = plan (bike) - start;
        if (hypot (offset - step * .5f) > span * .65f)
          continue;
        const auto t = dot (offset, step) / dot (step, step);
        const auto h = run.heights.front () +
                       (run.heights.back () - run.heights.front ()) * t;
        const auto at = terrain::at_elevation (plan (bike), h);
        const auto axis =
          unit_direction (lift (plan_value (direction_of (step))));
        const auto eye = along (camera_right (axis), 30.f * u::m) -
                         along (axis, 48.f * u::m) +
                         displacement (meters_t {}, 42.f * u::m, meters_t {});
        session.camera ().place_about (at, eye, along (axis, 11.f * u::m));
        m_lens = Lens { 48.f * u::deg };
        return;
      }
    }
    if (view == "lip" &&
        session.logic ().m_doing == Doing::driving (Machine::bike)) {
      // Pan from the side of the nearest jump. Mount the tripod on
      // the actual hillside, so the flight can be read against it.
      const auto bike = session.bike ().render_position ();
      auto best = 100.f * u::m;
      for (const auto& run : ground.generated.trails ().downhills)
        for (const auto& jump : run.jumps) {
          const auto& line = run.points;
          const auto mid = (jump.lip + jump.landing) / 2;
          const auto at =
            terrain::nearest_image (line[mid], plan (bike), ground.period ());
          const auto gap = hypot (at - plan (bike));
          if (gap > best)
            continue;
          best = gap;
          const auto way = direction_of (line[jump.landing] - line[jump.lip]);
          const auto offset = along (spatial::right_of (way), 13.f * u::m);
          const auto tripod = ground.on_ground (at + offset);
          const auto eye = (tripod - bike) +
                           displacement (meters_t {}, 2.3f * u::m, meters_t {});
          const auto aim = displacement (meters_t {}, .5f * u::m, meters_t {});
          session.camera ().place_about (bike, eye, aim);
          m_lens = Lens { 32.f * u::deg };
        }
      return;
    }
    if (view == "helm" && driven_machine (session.logic ().m_doing)) {
      // Through play's own first-person camera, on any machine.
      session.logic ().m_cam_mode = CAM_HELMET;
      m_lens = Lens { 75.0f * u::deg };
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
      const auto at = displacement (meters_t {}, .5f * u::m, meters_t {});
      const displacement_t from =
        view == "front"
          ? along (heading, 7.5f * u::m) + along (right, 2.0f * u::m)
          : along (right, 7.5f * u::m) + along (heading, 0.6f * u::m);
      session.camera ().place_about (load.position, at + from + at, at);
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
    const position_t base = tractor ? session.tractor ().position ()
                            : two_wheeler
                              ? session.ridden_bike ().render_position ()
                              : session.subject_position ();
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
    const auto size = session.camera_rig ().scale.numerical_value_in (one);
    framing.aim_height *= size;
    framing.distance *= size;
    framing.eye_lift *= size;
    auto at = displacement (meters_t {}, framing.aim_height, meters_t {});
    if (tractor)
      at += (session.tractor ().trailer_position () - base) * .5f;
    const meters_t away = framing.distance;
    if (portrait) {
      // A low tracking lens to check fit, paint and wheel travel in play.
      // Keep the subject at the same scale throughout a revolution.
      static const radians_t start = ride_angle ();
      if (view == "orbit")
        film_time += interval;
      const radians_t angle = start + 0.42f * u::rad / u::s * film_time;
      // Pull the orbit out to keep the wingtips in a tall picture.
      static const auto distance = [] {
        const auto* raw = moppe::environment ("MOPPE_RIDE_CAMERA_DISTANCE");
        const auto d = raw ? std::strtof (raw, nullptr) : 0.f;
        return ((d >= 1.f && d <= 250.f) ? d : 0.f) * u::m;
      }();
      const auto radius = distance > meters_t {} ? distance : away;
      const meters_t lift = std::max (framing.eye_lift, radius * 0.15f);
      const auto eye = at + along (ride_offset (heading, angle), radius) +
                       displacement (meters_t {}, lift, meters_t {});
      session.camera ().place_about (base, eye, at);
      session.camera ().keep_above (ground.surface ());
      m_lens = Lens { (two_wheeler ? 34.0f : 38.0f) * u::deg };
      return;
    }
    if (sled && view == "drone") {
      session.camera ().place_about (
        base,
        at + along (right, 4.5f * u::m * size) -
          along (heading, 6.0f * u::m * size) +
          displacement (meters_t {}, 5.f * u::m * size, meters_t {}),
        at - along (heading, 1.3f * u::m * size));
      return;
    }
    const displacement_t from =
      view == "front"
        ? along (heading, away) + along (right, away * 0.27f)
        : along (right, away) + along (heading, 0.6f * u::m * size);
    auto eye =
      at + from + displacement (meters_t {}, framing.eye_lift, meters_t {});
    if (sled) {
      const auto floor = ground.elevation (plan (base + as_move (eye)));
      eye = camera_above (eye,
                          terrain::surface_elevation_value (floor) * u::m -
                            y_of (base) + 1.2f * u::m);
    }
    // A side lens may be on the bank or over an upstream drop. Clear
    // both the water at the eye and the bank between it and the hull.
    const bool watercraft =
      driven && machine_kind (*driven).medium == Medium::water;
    if (watercraft) {
      const auto here = plan (base + as_move (eye));
      const auto level = ground.still_water (here);
      eye = camera_above (eye,
                          terrain::surface_elevation_value (level) * u::m -
                            y_of (base) + .55f * u::m);
    }
    session.camera ().place_about (base, eye, at);
    if (watercraft)
      session.camera ().keep_above (ground.surface ());
  }

  bool CaptureCameras::film_boat (GameSession& session,
                                  const WorldGround& ground,
                                  std::string_view view,
                                  seconds_t interval) {
    const seconds_t dt = interval;
    const radians_t angle = ride_angle ();
    const mov::Boat& boat = session.boat ();
    const auto base = boat.position ();
    const auto at = displacement (meters_t {}, .6f * u::m, meters_t {});
    const direction_t heading =
      camera_level (direction_value (boat.forward ()));
    // The subject eased, so the waves' heave and the hull's yawing
    // do not shake a camera that is meant to be flown.
    const bool fresh = film_time <= 0.0f * u::s;
    if (fresh) {
      film_at = { base };
      film_heading = heading;
    }
    const auto target = at + film_at.follow (base, 5.f / u::s, dt);
    const auto yaw = smoothing_alpha (.9f / u::s, dt).numerical_value_in (one);
    film_heading = unit_direction (normalized (
      direction_value (film_heading + (heading - film_heading) * yaw)));
    film_time += dt;
    const direction_t h = film_heading;
    const direction_t r = camera_right (h);
    const auto around = [&] (radians_t a) { return ride_offset (h, a); };
    const direction_t up = unit_direction (Vec3 (0, 1, 0));
    const auto off = [] (const direction_t& way, float metres) {
      return along (way, metres * u::m);
    };
    const auto hull = [&] (float x, float y, float z) {
      return off (boat.left (), x) + off (boat.up (), y) +
             off (boat.forward (), z);
    };
    displacement_t eye;
    displacement_t look;
    degrees_t fov = 55.0f * u::deg;
    bool clear = true;
    if (view == "drone") {
      eye = target + off (around (angle), 26.0f) + off (up, 13.0f);
      look = target + off (h, 8.0f);
      fov = 48.0f * u::deg;
    } else if (view == "aerial") {
      eye = target + off (around (angle), 75.0f) + off (up, 48.0f);
      look = target + off (h, 6.0f);
      fov = 30.0f * u::deg;
    } else if (view == "orbit") {
      eye = target +
            off (around (angle + 0.25f * u::rad / u::s * film_time), 15.0f) +
            off (up, 3.5f);
      look = target;
      fov = 50.0f * u::deg;
    } else if (view == "top") {
      eye = target + off (up, 30.0f) - off (h, 3.0f);
      look = target + off (h, 2.0f);
      fov = 40.0f * u::deg;
    } else if (view == "fpv") {
      const radians_t sway =
        0.35f * std::sin (0.45f * seconds_value (film_time)) * u::rad;
      eye = target + off (around (angle + sway), 5.0f) + off (up, 1.0f);
      look = target + off (h, 14.0f) + off (up, 0.3f);
      fov = 84.0f * u::deg;
    } else if (view == "hull") {
      eye = hull (-1.35f, 0.45f, 1.3f);
      look = hull (0.0f, 0.85f, -1.0f);
      fov = 70.0f * u::deg;
      clear = false;
    } else if (view == "stern") {
      eye = hull (0.4f, 1.45f, -2.9f);
      look = hull (0.0f, 0.5f, 9.0f);
      fov = 72.0f * u::deg;
      clear = false;
    } else if (view == "flyby") {
      // A new stand whenever it has gone by and well off.
      const auto gone = film_stand.from (base) - at;
      if (fresh ||
          (length (displacement_value (gone)) > 65.0f &&
           dot (displacement_value (gone), direction_value (h)) < 0.0f)) {
        const bool right_side = std::sin (radians_value (angle)) >= 0.0f;
        const auto stand = at + off (heading, 45.0f) +
                           off (r, (right_side ? 1.0f : -1.0f) * 8.0f);
        const auto here = plan (base + as_move (stand));
        const auto floor = ground.elevation (here);
        const auto level = std::max (floor + ground.water_depth (here), floor);
        const auto height = terrain::surface_elevation_value (level) * u::m -
                            y_of (base) + 1.1f * u::m;
        film_stand = { base,
                       displacement (x_of (stand), height, z_of (stand)) };
      }
      // A long lens that keeps the boat the same size as it nears.
      eye = film_stand.from (base);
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
    session.camera ().place_about (base, eye, look);
    if (clear)
      session.camera ().keep_above (ground.surface ());
    m_lens = Lens { fov };
    return true;
  }
}
