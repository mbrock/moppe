#include <moppe/game/sauna_room.hh>

#include <algorithm>

namespace moppe::game {
  SaunaLens sauna_lens (SaunaShot shot) {
    const auto inside = shot.inside.numerical_value_in (one);
    const auto approach = shot.approach.numerical_value_in (one);
    const auto push = shot.push.numerical_value_in (one);
    const auto rest = shot.rest.numerical_value_in (one);
    const auto chair = shot.porch.numerical_value_in (one);
    const auto profile = shot.profile;
    const auto aspect = std::max (.25f, shot.aspect.numerical_value_in (one));
    constexpr auto mm = .001f * u::m;
    const auto outside = displacement ((-5210 + 2530 * approach) * mm,
                                       (3320 - 740 * approach) * mm,
                                       (13060 - 3130 * approach) * mm);
    const auto door = displacement (
      (-890 + 340 * approach) * mm, 1100 * mm, (2260 - 1510 * approach) * mm);
    const auto hearth = displacement ((64 + 860 * push - 320 * rest) * mm,
                                      (998 + 60 * push + 154 * rest) * mm,
                                      (-60 - 410 * push - 420 * rest) * mm);
    const auto centre = door + (hearth - door) * inside;
    const auto table = displacement (-2760 * mm, 970 * mm, 2770 * mm);
    const auto focus = centre + (table - centre) * chair;
    const radians_t bearing =
      (-42.f - (profile ? 37.f : 14.f) * push + 11.f * rest) * u::deg;
    const radians_t tilt = (38.f - 4.5f * push - 7.f * rest) * u::deg;
    const auto reach = (24700 - 3250 * push - 1800 * rest) * mm;
    const auto side = libm::cos (tilt) * reach;
    const auto retreated = displacement (libm::sin (bearing) * side,
                                         libm::sin (tilt) * reach,
                                         libm::cos (bearing) * side);
    const auto offset = outside - door;
    const auto cabin = offset + (retreated - offset) * inside;
    const auto seated = displacement (1360 * mm, 993 * mm, 4750 * mm);
    const auto boom = cabin + (seated - cabin) * chair;
    const auto porch = offset.magnitude () * .349f;
    const auto room = (3400 - (profile ? 1440 : 1150) * push - 620 * rest) * mm;
    const auto framing = porch + (room - porch) * inside;
    const auto field = (framing + (1510 * mm - framing) * chair) *
                       std::max (1.f, 1.26f / aspect);
    return { focus + boom,
             focus,
             2.f * libm::atan2 (field, boom.magnitude ()) };
  }

  void SaunaRoom::cue (SaunaAction a) {
    switch (a) {
    case SaunaAction::split:
      split = {};
      break;
    case SaunaAction::feed:
    case SaunaAction::light:
      load = {};
      break;
    case SaunaAction::toggle_door:
      latch = {};
      break;
    case SaunaAction::pour:
      splash = {};
      break;
    default:
      break;
    }
  }

  bool SaunaRoom::lift () {
    if (!heat.can (SaunaAction::pour) || busy ())
      return false;
    dip = {};
    return true;
  }

  bool SaunaRoom::advance (seconds_t dt,
                           seconds_t stove_time,
                           sauna_temperature_t outside,
                           bool interior,
                           bool observing) {
    const auto impact =
      dip >= seconds_t {} && dip < contact && dip + dt >= contact;
    if (visit >= seconds_t {})
      visit += dt;
    for (auto clock : { &split, &load, &latch, &splash, &dip })
      if (*clock >= seconds_t {}) {
        *clock += dt;
        if (*clock >= 8.f * u::s)
          *clock = -1.f * u::s;
      }
    heat.advance (stove_time, outside);
    const auto fade = [dt] (proportion_t& t, bool towards, seconds_t span) {
      const auto step = scalar_value (dt / span) * proportion[one];
      t = std::clamp (
        t + (towards ? step : -step), proportion_t {}, 1.f * proportion[one]);
    };
    fade (door, heat.door_open, .65f * u::s);
    fade (inside, interior, .98f * u::s);
    fade (view, observing, 1.15f * u::s);
    frame (dt);
    return impact;
  }

  void SaunaRoom::frame (seconds_t dt) {
    const auto seek = [dt] (proportion_t& value, bool in, seconds_t span) {
      auto amount = scalar_value (dt / span) * proportion[one];
      value = std::clamp (in ? value + amount : value - amount,
                          proportion_t {},
                          1.f * proportion[one]);
    };
    using enum Beat;
    const auto reached = under_roof && (seated || beat == sit);
    const auto working = intent == SaunaIntent::pour || busy () ||
                         (splash >= seconds_t {} && splash < 3.2f * u::s);
    const auto filming = beat == laying || beat == match ||
                         beat == cold_splash || beat == hot_splash ||
                         beat == again || beat == rest;
    seek (closer,
          under_roof && !reached && (film ? filming : working),
          film ? 3.8f * u::s : 2.4f * u::s);
    seek (linger, reached, 1.85f * u::s);
    const auto outdoors = on_porch || intent == SaunaIntent::left_seat ||
                          intent == SaunaIntent::right_seat;
    seek (veranda, outdoors, 3.8f * u::s);
  }

  // A take calls the same actions the dial offers. Each cue waits for
  // its predecessor's actual arrival, so a short pier or cold evening
  // moves the next shot rather than missing the water strike.
  SaunaIntent SaunaRoom::direct () {
    using enum Beat;
    using A = SaunaIntent;
    quicken = false;
    if (intent != A::none || busy ()) {
      mark = visit;
      return A::none;
    }
    const auto decide = [&] (Beat next, A what = A::none) {
      beat = next;
      mark = visit;
      return what;
    };
    const auto held = visit - mark;
    switch (beat) {
    case jetty:
      if (held > .74f * u::s)
        return cold ? decide (chopping, A::split) : decide (crossing, A::enter);
      break;
    case chopping:
      if (held > 1.42f * u::s)
        return decide (crossing, A::enter);
      break;
    case crossing:
      if (under_roof && held > .68f * u::s)
        return cold ? decide (laying, A::feed) : decide (hot_splash);
      break;
    case laying:
      if (held > 1.5f * u::s)
        return decide (match, A::light);
      break;
    case match:
      if (held > 2.2f * u::s)
        return decide (cold_splash, A::pour);
      break;
    case cold_splash:
      if (held > .5f * u::s)
        return decide (sit, A::sit);
      break;
    case sit:
      if (seated && held > 2.8f * u::s)
        return decide (warm);
      break;
    case warm:
      if (!heat.ready ())
        quicken = true;
      else
        return decide (rise);
      break;
    case rise:
      if (held > 2.5f * u::s)
        return decide (hot_splash, A::rise);
      break;
    case hot_splash:
      if (held > (cold ? 1.f : 3.85f) * u::s && heat.ready () && !seated)
        return decide (again, A::pour);
      break;
    case again:
      if (held > 3.1f * u::s)
        return decide (rest, A::pour);
      break;
    case rest:
      if (held > 2.9f * u::s)
        return decide (leaving, A::leave);
      break;
    case leaving:
      if (!under_roof)
        return decide (outside);
      break;
    case outside:
      if (visit_porch && held > 1.42f * u::s)
        return decide (cooling, A::left_seat);
      break;
    case cooling:
      break;
    }
    return A::none;
  }
}
