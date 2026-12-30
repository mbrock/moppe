// The person persists when the means of travel changes. These drives
// come from the completed physics step, regardless of camera and FPS.
#include <moppe/game/game_session_internal.hh>

#include <moppe/game/camp.hh>
#include <moppe/game/wildfire.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::session_detail {
  namespace body_motion {
    constexpr auto full = 1.f * proportion[one];

    template <Quantity Q>
    proportion_t share (Q x, Q maximum) {
      return std::clamp (scalar_value (x / maximum), 0.f, 1.f) * full;
    }

    // Only approaching traffic counts. A parked bus beside the road
    // and a companion keeping pace are both ordinary company. Estimate
    // closest approach over the next second in the traveller's frame.
    void notice_traffic (BodyDrive& drive,
                         position_t here,
                         velocity_t motion,
                         const direction_t& facing,
                         std::span<const MachineBody> others) {
      for (const auto& other : others) {
        const auto offset = other.position - here;
        if (abs (y_of (offset)) > 3.f * u::m)
          continue;
        const auto relative = other.velocity - motion;
        const auto rate = relative.magnitude ();
        if (rate < 5.f * u::m / u::s)
          continue;
        const seconds_t t = -dot (offset, relative) / (rate * rate);
        if (t <= seconds_t {} || t > 1.f * u::s)
          continue;
        const auto miss =
          offset + quantity_cast<isq::position_vector> (relative * t);
        const auto gap = length (plan (miss));
        const auto near = share (4.f * u::m - gap, 2.4f * u::m);
        const auto imminent = share (1.f * u::s - t, .65f * u::s);
        const auto alarm = near * imminent.numerical_value_in (one);
        if (alarm > drive.threat) {
          drive.threat = alarm;
          drive.notice = yaw_between (facing, direction_of (offset));
        }
      }
    }

    // Visit clocks move with play even when the shared stove runs fast.
    // Sample the air where the walker is, never the camera cutaway.
    void bathhouse (const GameLogicState& logic,
                    BodyDrive& d,
                    figure::Exposure& sky) {
      const auto& room = logic.m_sauna;
      if (room.climbing ()) {
        // The ladder positions the feet directly, bypassing stride speed.
        d.moving = true;
        d.effort =
          (room.ladder == SaunaRoom::Traverse::up ? .52f : .28f) * full;
        d.load = .36f * full;
      } else if (room.busy ()) {
        d.effort = std::max (d.effort, .16f * full);
        d.load = std::max (d.load, .30f * full);
      }
      const auto guest = logic.m_riga.in_hot_room;
      if (!guest && room.area != SaunaArea::hot)
        return;

      // The bather steps up to a warmer layer. Fresh vapour is first
      // at the stove. Only what rises reaches the upper bench.
      const auto& camp = logic.m_camp;
      const bool ledge =
        guest ? camp.place_rest.fireside
              : camp.place_rest.transfer == PlaceRest::Transfer::ledge;
      const auto seat =
        ledge ? place_rest_load (camp, logic.m_total_time) : proportion_t {};
      const auto high =
        band (.33f * full, .82f * full, seat).numerical_value_in (one);
      const auto& heat = guest ? logic.m_riga.stove : room.heat;
      const auto air = heat.air + (heat.bench - heat.air) * high;
      sky.vapour = std::min (full,
                             heat.humidity * (.48f + .52f * high) +
                               heat.steam * (.78f * (1.f - high)));
      sky.hearth = std::min (
        full,
        share ((air - sauna_celsius (19.f)).in (u::K), delta<u::K> (40.f)) +
          .37f * sky.vapour);
      d.cold =
        share ((sauna_celsius (14.f) - air).in (u::K), delta<u::K> (28.f));
      // Hot boards retain their benefit even after the last ladle
      // has cooled the stones. A splash on cold rock does nothing.
      const bool seated = guest ? camp.resting : room.seated;
      d.sauna = (seated && high > .9f && air >= sauna_celsius (55.f)) ||
                (sky.vapour > .12f * full && air >= sauna_celsius (22.f));
    }

    velocity_t motion_of (const GameSession& session) {
      const auto& logic = session.logic ();
      switch (logic.m_doing.way) {
      case Doing::Way::foot:
        return session.walker ().velocity ();
      case Doing::Way::driving:
        return visit (session.fleet (),
                      logic.m_doing.machine,
                      [] (Machine, const auto& v) { return v.velocity (); });
      case Doing::Way::glider:
        return session.glider ().velocity ();
      case Doing::Way::parachute:
        return session.parachute ().velocity ();
      case Doing::Way::pogo:
        return session.pogo ().velocity ();
      default:
        return logic.m_seat_velocity;
      }
    }

    BodyDrive activity (const GameSession& s, velocity_t motion) {
      const auto& logic = s.logic ();
      const auto mode = logic.m_doing;
      const auto& camp = logic.m_camp;
      BodyDrive d;
      d.moving = mode != Doing::on_foot ();
      if (mode == Doing::on_foot ()) {
        const auto& w = s.walker ();
        const auto state = w.state ();
        d.turning = share (abs (w.turn_speed ()), 5.f * u::rad / u::s);
        if (camp.resting) {
          const bool bench = camp.place_rest.kind == PlaceRest::Kind::bench;
          d.rest = bench ? .68f * full : full;
          d.sleeping = camp.asleep (logic.m_total_time);
        } else if (w.swimming ()) {
          // Stroke speed excludes the current. Drifting and treading
          // need less effort than swimming against a river.
          d.effort =
            .26f * full + .64f * share (state.stride_speed, 2.4f * u::m / u::s);
          d.submerged = w.submerged ();
          d.moving = true;
        } else {
          // A left strike starts the gait cycle. During the next half
          // cycle its support grows, peaks and passes to the right.
          d.moving = !w.grounded () || w.on_runners () ||
                     state.stride_speed > .23f * u::m / u::s ||
                     abs (w.turn_speed ()) > .64f * u::rad / u::s;
          if (w.grounded () && !w.on_runners ()) {
            if (d.moving)
              d.planted =
                -std::sin (PI2 * state.stride_phase.numerical_value_in (one)) *
                control_signal[one];
            const auto right =
              cross (Vec3 (0, 1, 0), direction_value (state.facing));
            d.downhill =
              dot (right, direction_value (state.body.ground_normal)) *
              control_signal[one];
          }
          const auto pace = share (state.stride_speed, Walker::run_speed);
          const auto climb = w.grounded ()
                               ? share (y_of (motion), 2.f * u::m / u::s)
                               : proportion_t {};
          // Fast downhill skis can coast. A skate push costs more.
          if (w.on_runners ()) {
            const auto push =
              share (abs (logic.m_controls.go), 1.f * control_signal[one]);
            d.effort = (w.skiing () ? .14f : .27f) * pace + .32f * push +
                       .20f * d.turning;
          } else {
            d.effort = pace * (.42f + .46f * pace.numerical_value_in (one));
          }
          d.effort = std::min (full, d.effort + .27f * climb);
          d.load =
            std::max (state.tension, share (w.landing_dip (), .16f * u::m));
          if (s.hauling () || logic.m_fire_hose_spraying) {
            d.effort = std::max (d.effort, .45f * full + .32f * pace);
            d.load = std::max (d.load, .62f * full);
          }
        }
      } else if (mode.way == Doing::Way::driving) {
        if (mode == Doing::driving (Machine::bike) || pedalled (mode)) {
          const auto& bike = s.ridden_bike ();
          const auto push = share (bike.thrust (), 1.f * control_signal[one]);
          d.turning = bike.rider_tension ();
          d.load = std::max (d.turning, bike.skid ());
          d.effort = pedalled (mode) ? .66f * push : .13f * push;
          d.effort += .21f * d.load;
          if (!bike.grounded ())
            d.load = std::max (d.load, .42f * full);
        } else {
          const auto moving = share (motion.magnitude (), 11.f * u::m / u::s);
          d.turning =
            moving * std::abs (logic.m_controls.turn.numerical_value_in (one));
          d.load = .48f * d.turning;
        }
      } else if (mode == Doing::pogoing ()) {
        d.effort = .38f * full + .5f * s.pogo ().charge ();
        d.load = share (abs (y_of (motion)), 8.f * u::m / u::s);
      } else if (mode == Doing::gliding () || mode == Doing::parachuting ()) {
        d.load = .23f * full;
        d.effort = .17f * full;
      } else {
        d.rest = .36f * full;
      }
      // A bite interrupts an easy wait. A fight keeps the arms loaded.
      using Phase = Line::Phase;
      switch (logic.m_fishing.line.phase) {
      case Phase::casting:
        d.load = std::max (d.load, .52f * full);
        break;
      case Phase::biting:
        d.threat = .38f * full;
        break;
      case Phase::playing:
        d.effort = std::max (d.effort, .43f * full);
        d.load = std::max (d.load, .75f * full);
        break;
      default:
        break;
      }
      return d;
    }
  }

  void advance_body (GameSession& s,
                     seconds_t dt,
                     const GroundCover& ground,
                     std::span<const MachineBody> traffic) {
    using namespace body_motion;
    if (dt <= seconds_t {})
      return;
    auto& logic = s.logic ();
    const auto motion = motion_of (s);
    const auto at = s.subject_position ();
    const auto mode = logic.m_doing;
    const auto& camp = logic.m_camp;
    const bool walking = mode == Doing::on_foot ();
    const bool swimming = walking && s.walker ().swimming ();
    const bool inside = walking && !logic.m_on_moon &&
                        (logic.m_sauna.under_roof || logic.m_riga.in_hot_room);
    const bool sheltered =
      inside || mode.on_transit () ||
      ((mode.way == Doing::Way::driving || mode.way == Doing::Way::passenger) &&
       enclosed_cab (mode.machine)) ||
      (camp.resting && camp.place_rest.kind == PlaceRest::Kind::shelter);
    const auto time =
      static_cast<float> (seconds_into_play (logic.m_total_time)) * u::s;
    figure::Exposure sky;
    if (!logic.m_on_moon && !sheltered) {
      const auto rain =
        (ground.under_cover ? scale_factor_t {} : logic.m_weather.rain) *
        share (3100.f * u::m - y_of (at), 850.f * u::m)
          .numerical_value_in (one);
      sky =
        figure::exposure_at (time,
                             rain,
                             logic.m_sun_above_horizon,
                             logic.m_cloudiness.numerical_value_in (one) * full,
                             WildfireSystem::wind_direction (time));
    }
    auto drive = activity (s, motion);
    if (inside)
      bathhouse (logic, drive, sky);
    else if (walking && camp.fire) {
      const auto near =
        share (4.f * u::m - (camp.hearth - at).magnitude (), 2.8f * u::m);
      sky.hearth =
        near * fire_burn (camp, logic.m_total_time).numerical_value_in (one);
    }
    logic.m_fabric.step (dt, sky, sheltered ? velocity_t {} : motion, swimming);
    if (swimming || logic.m_on_moon || logic.m_game_over)
      logic.m_burning = {};
    else {
      const auto wet = logic.m_fabric.saturation.numerical_value_in (one);
      bool contact = false;
      if (walking && !camp.resting) {
        contact = camp.fire && (camp.hearth - at).magnitude () < .55f * u::m;
        for (const auto& tree : s.firefighting ().wildfire.trees ()) {
          if (tree.intensity > .2f * full &&
              (tree.root - at).magnitude () < tree.radius + .85f * u::m) {
            contact = true;
            break;
          }
        }
      }
      if (contact)
        logic.m_burning = (3.f - 2.8f * wet) * u::s;
      if (logic.m_burning > seconds_t {}) {
        drive.threat = full;
        logic.m_health -=
          12.f * seconds_value (std::min (dt, logic.m_burning)) * health[one];
        logic.m_burning = std::max (seconds_t {}, logic.m_burning - dt);
      }
    }
    if (walking && !inside)
      drive.sauna = in_steam (camp, logic.m_total_time);
    if (!logic.m_on_moon && !sheltered) {
      drive.cold = std::max (
        ground.snow, .55f * share (y_of (at) - 800.f * u::m, 1200.f * u::m));
      if (swimming)
        drive.cold = std::max (drive.cold, .60f * full);
    }
    drive.wetness = logic.m_fabric.saturation.numerical_value_in (one) * full;
    drive.warmth = std::max (
      sky.hearth, .46f * logic.m_fabric.warmth.numerical_value_in (one) * full);
    if (logic.m_shake_time == seconds_t {})
      drive.impact = share (logic.m_shake, .28f * u::deg);
    if (walking || mode.way == Doing::Way::driving)
      notice_traffic (drive, at, motion, s.walker ().facing (), traffic);
    logic.m_body.step (dt, drive);
  }
}
