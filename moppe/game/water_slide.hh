#pragma once

#include <moppe/game/game_state.hh>
#include <moppe/shared/hola.hh>
#include <moppe/spatial/geometry.hh>

namespace moppe::game::water_park {
  // The drop and the moulded flume use the same centreline, in the
  // plunge's frame. Ease out onto the water at the end of the run.
  inline displacement_t chute (int lane, proportion_t t, bool fast = false) {
    const auto progress = t.numerical_value_in (one);
    if (progress < .72f) {
      const auto a = progress / .72f;
      const auto s = lane ? 1.f : -1.f;
      const auto arc = libm::sin (a * 3.14159265f * u::rad);
      const auto bend = libm::sin (a * 6.2831853f * u::rad);
      return displacement (s * (fast ? 1.f : 3.6f) * (1.f - a) * u::m +
                             s * (fast ? -.9f : 1.75f) * arc * u::m +
                             s * .5f * bend * u::m,
                           (3.85f + (fast ? 5.4f : 8.1f) * (1.f - a)) * u::m,
                           (-1.1f - 10.71f * a) * u::m);
    }
    const auto f = (progress - .72f) / .28f;
    const auto wave = libm::sin (f * 3.14159265f * u::rad);
    return displacement ((lane ? -.54f : .54f) * wave * u::m,
                         (1.f + 2.85f * (1.f - f * f * (3.f - 2.f * f))) * u::m,
                         (-11.81f + 2.94f * f) * u::m);
  }

  inline seconds_t landing (bool fast) {
    return (fast ? 3.2f : 5.1f) * u::s;
  }
  inline bool in_pool (const GameLogicState& logic) {
    const auto& camp = logic.m_camp;
    return camp.resting && camp.place_rest.kind == PlaceRest::Kind::bench &&
           logic.m_riga.hola.dipped == camp.rest_time &&
           camp.rest_time != play_time (0.);
  }
  inline bool riding (const GameLogicState& logic) {
    const auto& p = logic.m_riga.hola;

    return in_pool (logic) && seconds_between (logic.m_total_time, p.dipped) <
                                landing (p.cannonball);
  }

  inline position_t rider (const GameLogicState& logic) {
    const auto& p = logic.m_riga.hola;
    const auto& seat = logic.m_camp.place_rest;
    const auto age =
      seconds_value (seconds_between (logic.m_total_time, p.dipped));
    const auto duration = seconds_value (landing (p.cannonball));
    const auto t = std::clamp ((age - .23f) / (duration - .49f), 0.f, 1.f);
    const auto drop = std::clamp ((age - duration + .26f) / .26f, 0.f, 1.f);
    const auto path = chute (p.pool, t * proportion[one], p.cannonball);
    const auto delta =
      along (spatial::left_of (seat.forward), x_of (path)) +
      along (seat.forward, z_of (path) + (8.45f + .42f * drop) * u::m) +
      displacement ({}, y_of (path) - (.2f + .8f * drop * drop) * u::m, {});
    return seat.seat + quantity_cast<isq::position_vector> (delta);
  }
}
