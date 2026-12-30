#include <moppe/shared/walker_pose.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  WalkerPose walker_pose (const Walker& walker, inclination_t look_pitch) {
    const Walker::State state = walker.state ();
    const mov::Character::State& body = state.body;
    // At takeoff the capsule gains its full upward speed instantly.
    // Give the figure a few frames to roll off the toes and catch
    // up. Bake this into the visible position, like a step up, so
    // other players see the same arc across the takeoff snapshot.
    meters_t launch {};
    if (!walker.grounded () && !walker.swimming () &&
        body.airborne_time < .50f * u::s)
      launch = std::max (speed_t {}, y_of (body.velocity)) *
               body.airborne_time *
               std::exp (-20.f * seconds_value (body.airborne_time));
    return {
      .position =
        body.position + quantity_cast<isq::position_vector> (displacement (
                          0.0f * u::m, body.step_offset - launch, 0.0f * u::m)),
      .heading = state.facing,
      .look_aside = state.glance,
      .turn_speed = state.turn_speed,
      .velocity = body.velocity,
      .ground_normal = body.ground_normal,
      .stride_phase = state.stride_phase,
      .stride_speed = state.stride_speed,
      .grounded = walker.grounded (),
      .swimming = walker.swimming (),
      .airborne = body.airborne_time,
      .vertical_speed = y_of (body.velocity),
      .landing_dip = walker.landing_dip (),
      .crouch_drop = body.crouch_drop,
      .cloth_pitch = state.cloth_pitch.angle,
      .cloth_sway = state.cloth_sway.angle,
      .adjusting_pack = state.adjusting_pack,
      .tension = state.tension,
      .runners = state.runners,
      .look_pitch = look_pitch,
    };
  }

  WalkerPose local_walker (WalkerPose walker, position_t origin) {
    walker.position -= origin.delta_from_zero ();
    if (walker.rope_end)
      *walker.rope_end -= origin.delta_from_zero ();
    if (walker.rod)
      walker.rod->water -= origin.delta_from_zero ();
    return walker;
  }
}
