// Camera rig framing, chase/helmet/front camera following, look settling,
// and speed-based FOV widening for GameSession.

#include <moppe/game/bus.hh>
#include <moppe/game/crane_truck.hh>
#include <moppe/game/game_session_internal.hh>
#include <moppe/game/ride_view.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/camera_reading.hh>
#include <moppe/shared/indoor_view.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>

namespace moppe::game {
  namespace {
    // Where the driver sits, in the world: a bike's rider over its
    // reference point.
    position_t seat_of (const mov::Vehicle& bike) {
      return bike.position ();
    }
    position_t seat_of (const mov::Tractor& tractor) {
      return tractor.driver_seat ();
    }
    position_t seat_of (const mov::Helicopter& heli) {
      return heli.pilot_seat ();
    }
    position_t seat_of (const mov::Boat& boat) {
      return boat.helm_seat ();
    }
    position_t seat_of (const mov::JetSki& ski) {
      return ski.seat ();
    }

    // Riding, driving, or gliding, a look the player has let go of finds
    // its way back to the way ahead: soon after a glance, later after a
    // long look aside, and gently, gathering pace as it comes round. A
    // machine at rest leaves the view where it was put, there being no
    // way ahead to watch. On foot the walker turns with the look, so it
    // is always ahead.
    void settle_look (GameLogicState& logic, speed_t speed, seconds_t elapsed) {
      if (!std::isfinite (seconds_value (elapsed)) || elapsed < seconds_t {})
        return;
      logic.m_look_idle += elapsed;
      if (logic.m_doing == Doing::on_foot () ||
          logic.m_doing == Doing::on_the_train () ||
          logic.m_doing == Doing::on_the_ferry () ||
          logic.m_doing == Doing::pogoing ())
        return;
      const radians_t aside =
        std::max (abs (logic.m_look_yaw), radians_t (abs (logic.m_look_pitch)));
      const auto settle =
        settle_glance (aside, logic.m_look_idle, speed, elapsed);
      logic.m_look_yaw -= logic.m_look_yaw * settle.numerical_value_in (one);
      logic.m_look_pitch -=
        logic.m_look_pitch * settle.numerical_value_in (one);
    }
  }

  CameraRig GameSession::camera_rig () const {
    CameraRig rig;
    switch (m_logic.m_doing.way) {
    case Doing::Way::foot: {
      rig.scale = m_logic.m_customization.avatar.scale ();
      const auto size = rig.scale.numerical_value_in (one);
      rig.eye = m_walker.eye_position ();
      const auto sit =
        band (proportion_t {}, 1.f * proportion[one], m_logic.m_sit);
      const auto drop = .82f * u::m * sit.numerical_value_in (one) * size;
      rig.eye = at_height (plan (rig.eye), y_of (rig.eye) - drop);
      rig.ahead = m_walker.heading ();
      // Lower the chase camera with the skating crouch. Stay close
      // enough to read the feet as the boom extends during a sprint.
      rig.pivot =
        m_walker.position () +
        quantity_cast<isq::position_vector> (displacement (
          meters_t {},
          (m_walker.on_runners () ? 1.04f : 1.35f) * u::m * size - .76f * drop,
          meters_t {}));
      rig.velocity = m_walker.velocity ();
      rig.distance = (m_walker.skiing ()    ? 3.96f
                      : m_walker.skating () ? 3.10f
                                            : 3.8f) *
                     u::m;
      rig.nearest = 0.9f * u::m;
      rig.elevation = (m_walker.skiing ()    ? 14.f
                       : m_walker.skating () ? 8.f
                                             : 10.f) *
                      u::deg;
      break;
    }
    case Doing::Way::glider:
      rig.scale = m_logic.m_customization.avatar.scale ();
      rig.eye = m_glider.position () -
                as_move (displacement (
                  {}, .75f * u::m * rig.scale.numerical_value_in (one), {}));
      rig.ahead = m_glider.heading ();
      rig.pivot = m_glider.position ();
      rig.velocity = m_glider.velocity ();
      break;
    case Doing::Way::pogo:
      rig.eye = m_pogo.eye_position ();
      rig.ahead = m_pogo.heading ();
      rig.pivot = moppe::position (position_value (m_pogo.position ()) +
                                   Vec3 (0, 1.65f, 0));
      rig.velocity = m_pogo.velocity ();
      rig.distance = 4.9f * u::m;
      rig.nearest = 1.6f * u::m;
      rig.elevation = 14.0f * u::deg;
      break;
    case Doing::Way::parachute:
      rig.eye = moppe::position (position_value (m_parachute.position ()) +
                                 Vec3 (0, 1.55f, 0));
      rig.ahead = m_parachute.heading ();
      rig.pivot = moppe::position (position_value (m_parachute.position ()) +
                                   Vec3 (0, 2.3f, 0));
      rig.velocity = m_parachute.velocity ();
      rig.distance = 8.2f * u::m;
      rig.nearest = 3.2f * u::m;
      rig.elevation = 14.0f * u::deg;
      break;
    case Doing::Way::market:
    case Doing::Way::passenger: {
      // From the seat, or from behind as the machine's driver is seen.
      const SeatView& view = machine_kind (m_logic.m_doing.machine).view;
      const position_t seat = m_logic.m_seat_position;
      rig.eye = seat +
                quantity_cast<isq::position_vector> (
                  along (m_logic.m_seat_up, 0.78f * u::m)) +
                quantity_cast<isq::position_vector> (
                  along (m_logic.m_seat_heading, 0.08f * u::m));
      rig.ahead = m_logic.m_seat_heading;
      rig.pivot = seat + quantity_cast<isq::position_vector> (
                           displacement (Vec3 (0, 0.5f, 0)));
      rig.velocity = m_logic.m_seat_velocity;
      rig.distance = view.distance;
      rig.nearest = view.nearest;
      rig.elevation = view.elevation;
      break;
    }
    case Doing::Way::ferry: {
      // A seated passenger's eyes over the bench at her end, or the
      // whole ferry from off her quarter.
      rig.ahead = m_logic.m_seat_heading;
      rig.pivot =
        m_logic.m_seat_position + quantity_cast<isq::position_vector> (
                                    along (rig.ahead, -3.6f * u::m) +
                                    along (m_logic.m_seat_up, 1.0f * u::m));
      rig.eye =
        m_logic.m_seat_position + quantity_cast<isq::position_vector> (
                                    along (rig.ahead, 0.08f * u::m) +
                                    along (m_logic.m_seat_up, 0.74f * u::m));
      rig.velocity = m_logic.m_seat_velocity;
      if (m_logic.m_cam_mode != CAM_HELMET)
        rig.ahead = unit_direction (Quaternion::rotate (
          direction_value (rig.ahead), Vec3 (0, 1, 0), 0.55f * u::rad));
      rig.distance = 17.0f * u::m;
      rig.nearest = 6.0f * u::m;
      rig.elevation = 17.0f * u::deg;
      break;
    }
    case Doing::Way::train: {
      // Window seat in the first coach, looking towards the platform.
      rig.ahead = m_logic.m_seat_heading;
      const direction_t left = unit_direction (normalized (cross (
        direction_value (m_logic.m_seat_up), direction_value (rig.ahead))));
      rig.eye =
        m_logic.m_seat_position +
        quantity_cast<isq::position_vector> (
          along (left, 0.84f * u::m) - along (m_logic.m_seat_up, 0.13f * u::m));
      // Fly down over the centre of the roof before the portal. The
      // collision limit remains a guard for orbiting under the arch.
      const auto low = m_logic.m_train_enclosure.numerical_value_in (one);
      rig.pivot = m_logic.m_seat_position +
                  quantity_cast<isq::position_vector> (
                    along (m_logic.m_seat_up, 2.17f * low * u::m));
      rig.velocity = m_logic.m_seat_velocity;
      if (m_logic.m_cam_mode == CAM_HELMET)
        rig.ahead = left;
      else
        rig.ahead =
          unit_direction (Quaternion::rotate (direction_value (rig.ahead),
                                              Vec3 (0, 1, 0),
                                              .25f * (1.f - low) * u::rad));
      rig.distance = (42.f - 32.f * low) * u::m;
      rig.nearest = (12.f - 6.f * low) * u::m;
      rig.elevation = (38.f - 37.5f * low) * u::deg;
      break;
    }
    case Doing::Way::bus: {
      // From the front seat, a sitter's head over it, looking out
      // through the windscreen; or from well behind and above the bus.
      const position_t seat = m_logic.m_seat_position;
      const direction_t up = m_logic.m_seat_up;
      rig.eye = seat +
                quantity_cast<isq::position_vector> (along (up, 0.8f * u::m)) +
                quantity_cast<isq::position_vector> (
                  along (m_logic.m_seat_heading, 0.1f * u::m));
      rig.ahead = m_logic.m_seat_heading;
      rig.pivot =
        seat + quantity_cast<isq::position_vector> (along (up, 1.3f * u::m));
      rig.velocity = m_logic.m_seat_velocity;
      rig.distance = 15.0f * u::m;
      rig.nearest = 7.0f * u::m;
      rig.elevation = 14.0f * u::deg;
      break;
    }
    case Doing::Way::driving: {
      const Machine machine = m_logic.m_doing.machine;
      rig.scale = m_logic.m_customization.avatar.vehicle_scale (machine);
      const auto size = rig.scale.numerical_value_in (one);
      const SeatView& view = machine_kind (machine).view;
      const displacement_t eye = view.eye;
      visit (m_fleet, machine, [&] (Machine, const Drivable auto& b) {
        // Locate the eye once in the same frame as the seat mesh. A
        // separately rounded seat, eye and aim shake by several mm on
        // distant roads. Include a small turn around the driver's neck.
        auto anchor = b.position ();
        displacement_t offset;
        if constexpr (std::same_as<std::remove_cvref_t<decltype (b)>,
                                   mov::Car>) {
          auto local = b.rig ().seat + eye;
          if (m_logic.m_cam_mode == CAM_HELMET) {
            const auto glance = libm::sin (m_logic.m_look_yaw);
            local += displacement (
              -.075f * glance * u::m, {}, .035f * glance * glance * u::m);
          }
          offset = along (b.left (), x_of (local)) +
                   along (b.up (), y_of (local)) +
                   along (b.forward (), z_of (local));
        } else {
          anchor = seat_of (b);
          offset =
            along (b.up (), y_of (eye)) + along (b.forward (), z_of (eye));
        }
        offset *= size;
        rig.eye = anchor + quantity_cast<isq::position_vector> (offset);
        rig.eye_residual = eye_residual (anchor, offset, rig.eye);
        rig.ahead = b.forward ();
        rig.pivot = b.position () +
                    quantity_cast<isq::position_vector> (displacement (
                      0.0f * u::m, view.pivot_height * size, 0.0f * u::m));
        rig.velocity = b.velocity ();
      });
      rig.distance = view.distance;
      rig.nearest = view.nearest;
      rig.elevation = view.elevation;
      if (machine == Machine::crane_truck && operating_crane (*this)) {
        // Back and up, to see the hook as well as the truck.
        rig.pivot =
          moppe::position (position_value (rig.pivot) * 0.55f +
                           position_value (crane_hook (*this)) * 0.45f);
        rig.distance = crane_view;
        rig.nearest = 8.0f * u::m;
      }
      if (machine_kind (machine).medium != Medium::air)
        break;
      // Look through the helicopter's screen as its nose dips. A level
      // chase heading here would be looking up through the cabin roof.
      if (machine == Machine::helicopter && m_logic.m_cam_mode == CAM_HELMET)
        break;
      // Behind the way it heads, level, whatever its nose is doing.
      const plan_displacement_t flat =
        plan_displacement (direction_value (rig.ahead)[0] * u::m,
                           direction_value (rig.ahead)[2] * u::m);
      rig.ahead =
        hypot (flat) > 1e-3f * u::m
          ? unit_direction (normalized (Vec3 (direction_value (rig.ahead)[0],
                                              0.0f,
                                              direction_value (rig.ahead)[2])))
          : unit_direction (Vec3 (0, 0, 1));
      if (machine == Machine::nasa_shuttle) {
        const NasaShuttleEquip& sq = m_logic.m_equip.nasa_shuttle;
        if (sq.chute_open > 0.02f * proportion[one]) {
          const proportion_t open = sq.chute_open;
          const proportion_t overhead =
            open * (1.0f - sq.chute_trail.numerical_value_in (one));
          const proportion_t drag =
            open * sq.chute_trail.numerical_value_in (one);
          rig.distance += (15.5f * overhead.numerical_value_in (one) +
                           12.0f * drag.numerical_value_in (one)) *
                          u::m;
          rig.pivot += quantity_cast<isq::position_vector> (
            displacement (0.0f * u::m,
                          (5.6f * overhead.numerical_value_in (one) +
                           1.2f * drag.numerical_value_in (one)) *
                            u::m,
                          0.0f * u::m));
          rig.elevation =
            (16.0f - 6.5f * overhead.numerical_value_in (one)) * u::deg;
        }
        break;
      }
      if (machine != Machine::helicopter)
        break;
      // Further off and lower, to see what hangs under it too.
      if (m_logic.m_sling.hooked) {
        rig.pivot = moppe::position (
          position_value (rig.pivot) * 0.65f +
          position_value (machine_body (m_logic.m_sling.load).position) *
            0.35f);
        rig.distance = 24.0f * u::m;
        rig.nearest = 8.0f * u::m;
        rig.elevation = 14.0f * u::deg;
      } else if (m_logic.m_heli_bucket) {
        rig.pivot =
          moppe::position (position_value (rig.pivot) * 0.68f +
                           position_value (m_logic.m_heli_bucket_pos) * 0.32f);
        rig.distance = 22.0f * u::m;
        rig.nearest = 8.0f * u::m;
        rig.elevation = 16.0f * u::deg;
      }
      break;
    }
    }
    rig.distance *= rig.scale.numerical_value_in (one);
    rig.nearest *= rig.scale.numerical_value_in (one);
    return rig;
  }

  position_t
  GameSession::pointer_subject (const map::SurfaceGeometry& surface) const {
    const auto feet = subject_position ();
    if (m_logic.m_doing != Doing::on_foot () || m_walker.swimming () ||
        m_walker.scale () >= .5f * scale_factor[one])
      return feet;
    // Like pose_avatar, stand on the visible triangle when it bridges
    // a dip in the capsule's field. At grass height the difference can
    // hide the entire figure or put the boom underground.
    const auto floor = mov::terrain_floor (surface, plan (feet), y_of (feet));
    return at_height (plan (feet), std::max (floor, y_of (feet)));
  }

  void GameSession::follow_camera (const map::SurfaceGeometry& surface,
                                   seconds_t dt) {
    if (!std::isfinite (seconds_value (dt)) || dt < seconds_t {})
      dt = seconds_t {};
    CameraRig rig = camera_rig ();
    const auto size = rig.scale.numerical_value_in (one);
    m_interior.reset ();
    if (!orbit || !adventure || m_logic.m_cam_mode != CAM_CHASE ||
        dt == seconds_t {})
      m_adventure.reset ();
    if (orbit && m_logic.m_cam_mode == CAM_CHASE) {
      const bool walking = m_logic.m_doing == Doing::on_foot ();
      rig.ahead = *orbit;
      const auto zoom = orbit_zoom.numerical_value_in (one);
      rig.distance = (walking                   ? 6.2f * u::m
                      : operating_crane (*this) ? crane_view
                                                : 8.5f * u::m) *
                     zoom * size;
      // Keep the close approach. As the boom extends, bring the horizon
      // inside the top of the 64-degree view, with more road for riders.
      const auto normal = (walking ? 33.f : 27.f) * u::deg;
      const auto wide = (walking ? 26.f : 22.f) * u::deg;
      const auto pullback =
        band (1.f * scale_factor[one], max_orbit_zoom, orbit_zoom);
      rig.elevation = zoom < 1.f ? normal + (zoom - 1.f) * 17.f * u::deg
                                 : lerp (normal, wide, pullback);
      // At grass height, look down past the bank rather than through it.
      const auto small = walking ? 1.f - smoothstep (.125f, .5f, size) : 0.f;
      rig.elevation += 14.f * u::deg * small;
      if (small > 0.f)
        rig.pivot += pointer_subject (surface) - m_walker.position ();
      if (!walking)
        rig.elevation -= orbit_lower;
      const auto body = rig.pivot;
      if (walking && !m_logic.m_on_moon) {
        // Select the storey with the feet, never a scouting pivot or eye.
        for (const auto& room : m_rooms)
          if (room.cutaway &&
              indoor::contains (room, m_room_period, m_walker.position ())) {
            m_interior = room;
            break;
          }
      }
      if (m_interior) {
        // Keep yaw, pitch and the player's zoom. Let the same spring come
        // closer and higher so the floor stays legible over the near wall.
        m_adventure.reset ();
        rig.distance = indoor::boom * zoom * size;
        rig.elevation = indoor::elevation;
        if (m_logic.m_riga.in_hot_room) {
          // The lounge wall otherwise hides the bench and the ladle.
          // Keep the orbit free and carry its pivot from the standing
          // guest to halfway between the seat and the stones.
          const auto& camp = m_logic.m_camp;
          const auto& rest = camp.place_rest;
          rig.elevation = 59.f * u::deg;
          rig.distance = 3.75f * u::m * zoom * size;
          if (rest.fireside && rest.kind == PlaceRest::Kind::bench) {
            const auto load = place_rest_load (camp, m_logic.m_total_time);
            const auto t = load.numerical_value_in (one);
            const auto face =
              rest.seat + quantity_cast<isq::position_vector> (displacement (
                            meters_t {}, 1.f * u::m, meters_t {}));
            const auto across = camp.hot_stones - face;
            // Keep old checkpoints without a recorded stove in the room.
            if (across.magnitude () < 3.f * u::m) {
              const auto pivot =
                face + quantity_cast<isq::position_vector> (across * .44f);
              rig.pivot +=
                quantity_cast<isq::position_vector> ((pivot - rig.pivot) * t);
              rig.distance +=
                (2.65f * u::m * std::clamp (zoom, .88f, 1.65f) - rig.distance) *
                t;
              rig.elevation -= 8.f * u::deg * t;
            }
          }
        }
        if (adventure)
          adventure->pan = {};
      } else if (small > 0.f && adventure && !adventure->cinematic &&
                 !adventure->framing &&
                 adventure->course != plan_displacement_t {}) {
        // A bank can be several hikers high. Keep collision anchored on
        // the hiker during a hold instead of the previous scenic shot.
        m_adventure.reset ();
      } else if (walking && m_logic.m_riga.yard.pushing &&
                 !(adventure && adventure->framing)) {
        // Once the handles are up, follow the load directly. The usual
        // walking shot can leave the tub below the bottom of the view.
        m_adventure.reset ();
      } else if (adventure && dt > seconds_t {}) {
        const auto raised = std::clamp (
          radians_t (rig.elevation.numerical_value_in (u::rad) * u::rad -
                     m_logic.m_look_pitch),
          -.75f * u::rad,
          1.35f * u::rad);
        const auto shot = m_adventure.update ({ .pivot = body,
                                                .velocity = rig.velocity,
                                                .ahead = *orbit,
                                                .period = m_room_period,
                                                .distance = rig.distance,
                                                .elevation = raised,
                                                .walking = walking },
                                              *adventure,
                                              dt);
        // Never leave the lens in the yard after the hiker has entered
        // a house, or let a scouting drag put the pivot behind a wall.
        const bool indoors =
          walking &&
          std::ranges::any_of (m_rooms, [&] (const IndoorRoom& room) {
            return indoor::contains (room, m_room_period, body) ||
                   indoor::contains (room, m_room_period, shot.pivot);
          });
        // A held shot assumes room for the whole boom. When a jamb
        // forces the lens against its pivot, follow the walker until
        // it clears. Otherwise a side view can stay pinned inside a
        // doorway long after the walker has left the frame.
        const auto previous = m_camera.state ();
        const bool pinned = walking && !previous.is_uninitialized &&
                            previous.boom < 2.f * rig.nearest;
        if (indoors || pinned) {
          m_adventure.reset ();
        } else {
          rig.pivot = shot.pivot;
          rig.velocity = shot.velocity;
          rig.distance *= shot.width.numerical_value_in (one);
          rig.elevation -= shot.lower;
          if (shot.sweep != radians_t {})
            rig.ahead =
              unit_direction (yawed (direction_value (rig.ahead), shot.sweep));
          const auto floor =
            session_detail::ground_at (surface, rig.pivot) + .55f * u::m * size;
          if (y_of (rig.pivot) < floor)
            rig.pivot = at_height (plan (rig.pivot), floor);
          if (walking && adventure->pan != plan_displacement_t {})
            m_camera.pan_to (rig.pivot);
        }
        adventure->pan = {};
      }
      if (walking) {
        // Come down to hand height for the reach, then return the view
        // to the trail before the next stride.
        const auto since = seconds_value (seconds_between (
          m_logic.m_total_time, m_logic.m_basket.last_reach_time));
        const proportion_t close = smoothstep (0.f, .38f, since) *
                                   (1.f - smoothstep (1.2f, 2.f, since)) *
                                   proportion[one];
        rig.distance -= 2.3f * u::m * size * close.numerical_value_in (one);
        rig.pivot += quantity_cast<isq::position_vector> (
          (body - rig.pivot) * close.numerical_value_in (one));
        rig.pivot -= quantity_cast<isq::position_vector> (
          displacement (meters_t {},
                        .57f * u::m * size * close.numerical_value_in (one),
                        meters_t {}));
      }
    }
    const auto& help = m_logic.m_hospitality;
    if ((help.carrying || !help.book.empty ()) && !m_interior &&
        m_logic.m_doing == Doing::on_foot () && !m_logic.m_camp.resting &&
        m_logic.m_cam_mode == CAM_CHASE && !(adventure && adventure->framing)) {
      // Let the walker see someone coming along the same narrow path.
      // Move both springs across, keeping look and steering aligned.
      const auto now = bus_time (m_logic);
      const auto age = [&] (play_time_t at) {
        return seconds_value (seconds_between (now, at));
      };
      auto shoulder =
        help.carrying ? smoothstep (.31f, 1.84f, age (help.carrying->collected))
                      : 0.f;
      for (const auto& w : help.book)
        if (w.meeting && now >= w.given)
          shoulder =
            std::max (shoulder, 1.f - smoothstep (3.3f, 6.2f, age (w.given)));
      const auto across =
        SiteFrame { rig.pivot, m_walker.heading () }.across ();
      // When the keeper turns and we follow, keep the near backpack
      // clear of the second figure. Let the player turn away freely.
      const auto company = help.in_company.numerical_value_in (one);
      const auto side = std::max (.665f * shoulder, 1.18f * company);
      rig.pivot += quantity_cast<isq::position_vector> (
        along (across, side * u::m * size) +
        displacement ({}, .21f * u::m * size * company, {}));
    }
    if (m_logic.m_riga.yard.pushing && m_logic.m_cam_mode == CAM_CHASE) {
      // Offset the boom over one shoulder so the tub remains visible
      // beyond the backpack. Keep orbit, wall limits and zoom intact.
      const auto leaning = (m_interior ? .36f : .63f) * u::rad;
      rig.ahead = yard::turned ({ rig.pivot, rig.ahead }, leaning).forward;
      rig.pivot += quantity_cast<isq::position_vector> (
        along (m_walker.heading (), .58f * u::m * size) -
        displacement ({}, .31f * u::m * size, {}));
    }
    if (m_logic.m_cam_mode == CAM_HELMET) {
      // Ride inside the head, keeping gaze pitch steadier than chassis bounce
      // (vestibulo-ocular reflex) while keeping heading turns crisp.
      direction_t gaze = rig.ahead;
      if (m_logic.m_doing.way == Doing::Way::driving &&
          machine_kind (m_logic.m_doing.machine).medium != Medium::air) {
        const plan_displacement_t flat =
          plan_displacement (direction_value (rig.ahead)[0] * u::m,
                             direction_value (rig.ahead)[2] * u::m);
        const meters_t flat_len = hypot (flat);
        if (flat_len > 0.01f * u::m) {
          // Attenuate fast chassis pitch chatter while still tilting cleanly
          // on steep hills and wheelies.
          gaze = unit_direction (normalized (Vec3 (
            meters_value (x_of (flat) / flat_len.numerical_value_in (u::m)),
            direction_value (rig.ahead)[1] * 0.45f,
            meters_value (z_of (flat) / flat_len.numerical_value_in (u::m)))));
        }
      }
      const direction_t up = unit_direction (Vec3 (0, 1, 0));
      direction_t look = unit_direction (Quaternion::rotate (
        direction_value (gaze), direction_value (up), -m_logic.m_look_yaw));
      const displacement_t right_raw =
        displacement (cross (direction_value (look), direction_value (up)));
      if (right_raw.magnitude () > 1e-3f * u::m) {
        const direction_t right = direction_of (right_raw);
        // A relaxed gaze takes in a little of the road and controls.
        // Let deliberate upward or downward looks use their whole range.
        auto pitch = radians_t (m_logic.m_look_pitch);
        if (m_logic.m_doing.way == Doing::Way::driving &&
            machine_kind (m_logic.m_doing.machine).medium == Medium::land) {
          const auto machine = m_logic.m_doing.machine;
          const bool saddle =
            machine == Machine::bike || machine == Machine::snowmobile ||
            machine == Machine::mountain_bike || machine == Machine::long_john;
          const auto rest = (saddle ? .135f : .087f) * u::rad;
          pitch -=
            rest *
            (1.f - smoothstep (.05f, 1.25f, std::abs (radians_value (pitch))));
        }
        look = unit_direction (Quaternion::rotate (
          direction_value (look), direction_value (right), pitch));
      }
      // Never spring from an exterior camera through a vehicle's shell,
      // or trail a turning seat into its headrest. Suspension chatter is
      // absorbed by the gaze above. Walkers still get a soft footfall.
      const auto way = m_logic.m_doing.way;
      const auto delta = rig.eye - m_logic.m_fp_eye;
      displacement_t remainder = rig.eye_residual;
      if ((way == Doing::Way::foot || way == Doing::Way::glider ||
           way == Doing::Way::pogo || way == Doing::Way::parachute) &&
          delta.magnitude () < .45f * u::m * size) {
        m_logic.m_fp_eye += quantity_cast<isq::position_vector> (
          delta * smoothing_alpha (25.0f / u::s, dt).numerical_value_in (one));
      } else {
        m_logic.m_fp_eye = rig.eye;
      }
      if (way == Doing::Way::driving || way == Doing::Way::passenger) {
        // The vehicle can land on its side. Resolve the triangle, deck
        // or tunnel floor on the subject's level, never the mountain
        // above the bore. Leave clearance for the near plane's corners.
        const position_t body = subject_position ();
        const auto floor =
          mov::terrain_floor (surface, plan (rig.eye), y_of (body));
        const auto clearance = .20f * u::m * std::min (1.f, size);
        const auto lift = floor + clearance - y_of (rig.eye) - y_of (remainder);
        if (lift > meters_t {} && floor < y_of (body) + 2.5f * u::m) {
          m_logic.m_fp_eye = at_height (plan (rig.eye), floor + clearance);
          remainder = displacement (x_of (remainder), {}, z_of (remainder));
        }
      }
      m_camera.place_about (
        m_logic.m_fp_eye, remainder, remainder + along (look, 10.0f * u::m));
      return;
    }
    // Looking up swings the camera down behind the subject, below its
    // level and in close over the ground; looking down lifts it nearly
    // overhead. The look is held to what the camera can show, so turning
    // back answers at once.
    const radians_t base = rig.elevation.numerical_value_in (u::rad) * u::rad;
    const radians_t low =
      m_interior ? radians_t (20.f * u::deg) : -.75f * u::rad;
    const radians_t raised =
      std::clamp (radians_t (base - m_logic.m_look_pitch), low, 1.35f * u::rad);
    m_logic.m_look_pitch = inclination_t (base - raised);
    // Behind the subject, or before it facing back.
    const scale_factor_t flip =
      (m_logic.m_cam_mode == CAM_FRONT ? -1.0f : 1.0f) * scale_factor[one];
    m_camera.frame (rig.elevation, rig.distance, rig.nearest, rig.scale);
    m_camera.aim (m_logic.m_look_yaw, raised - base);
    m_camera.update (rig.pivot,
                     unit_direction (direction_value (rig.ahead) *
                                     flip.numerical_value_in (one)),
                     rig.velocity,
                     dt);
    m_camera.limit (surface, dt);
    if (m_interior)
      return;
    const plan_position_t pivot = plan (rig.pivot);
    const plan_extent_t period = m_room_period;
    for (IndoorRoom room : m_rooms) {
      if (room.cutaway && orbit)
        continue;
      const meters_t sx = terrain::whole_periods (
                            meters_value (x_of (pivot) - x_of (room.centre)),
                            plan_value (period).x ()) *
                          u::m;
      const meters_t sz = terrain::whole_periods (
                            meters_value (z_of (pivot) - z_of (room.centre)),
                            plan_value (period).z ()) *
                          u::m;
      room.centre += quantity_cast<isq::position_vector> (
        displacement (sx, 0.0f * u::m, sz));
      m_camera.confine (room);
    }
  }

  void GameSession::settle_camera (const map::SurfaceGeometry& surface) {
    m_logic.m_fp_eye = camera_rig ().eye;
    m_camera.reset ();
    follow_camera (surface, 0 * u::s);
  }

  namespace session_detail {
    void advance_session_camera (GameSession& session,
                                 const map::SurfaceGeometry& surface,
                                 seconds_t dt) {
      GameLogicState& logic = session.logic ();
      settle_look (logic,
                   length (velocity_value (session.camera_rig ().velocity)) *
                     (u::m / u::s),
                   dt);
      session.follow_camera (surface, dt);

      // Perspective responds smoothly to pace and travel mode: grounded 64 deg
      // on foot (opening a touch while sprinting), widening smoothly from
      // 70 deg when mounting a vehicle up to 86 deg at high velocity.
      const kilometres_per_hour_t kmh = session.subject_speed_kmh ();
      const blend_weight_t fov_target =
        (logic.m_doing == Doing::on_foot ()
           ? std::clamp ((kmh.numerical_value_in (u::km / u::h) - 8.0f) / 22.0f,
                         0.0f,
                         1.0f) *
               (session.walker ().skiing ()    ? .28f
                : session.walker ().skating () ? .21f
                                               : .12f)
           : ride_widening (kmh).numerical_value_in (one)) *
        blend_weight[one];
      const seconds_t step =
        std::isfinite (seconds_value (dt)) && dt > seconds_t {} ? dt
                                                                : seconds_t {};
      logic.m_fov_k +=
        (fov_target - logic.m_fov_k) *
        smoothing_alpha (4.5f / u::s, step).numerical_value_in (one);
    }
  }
}
