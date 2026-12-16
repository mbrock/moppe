#include <moppe/game/sauna_ladder.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_room.hh>

#include <algorithm>

namespace moppe::game {
  SaunaLens sauna_lens (SaunaShot shot) {
    const auto inside = shot.inside.numerical_value_in (one);
    const auto approach = shot.approach.numerical_value_in (one);
    const auto push = shot.push.numerical_value_in (one);
    const auto rest = shot.rest.numerical_value_in (one);
    const auto chair = shot.porch.numerical_value_in (one);
    const auto dry = shot.foyer.numerical_value_in (one);
    const auto upstairs = shot.upstairs.numerical_value_in (one);
    const auto profile = shot.profile;
    const auto aspect = std::max (.25f, shot.aspect.numerical_value_in (one));
    constexpr auto mm = .001f * u::m;
    // Keep the two chairs, block and latch in reach when the cutaway
    // closes. A view centred on the door loses the west end of the deck.
    const auto outside = displacement ((-4610 + 3960 * approach) * mm,
                                       (3470 - 720 * approach) * mm,
                                       (13560 - 2630 * approach) * mm);
    const auto door = displacement ((180 - 310 * approach) * mm,
                                    (1810 - 414 * approach) * mm,
                                    (2080 - 960 * approach) * mm);
    const auto hearth = displacement ((64 + 860 * push - 320 * rest) * mm,
                                      (998 + 60 * push + 154 * rest) * mm,
                                      (-60 - 410 * push - 420 * rest) * mm);
    const auto cloak = displacement (2430 * mm, 1150 * mm, 190 * mm);
    const auto lower = hearth + (cloak - hearth) * dry;
    const auto loft = displacement (
      (252 - 932 * rest) * mm, (3060 - 182 * rest) * mm, (-190 * rest) * mm);
    const auto climb = 4.f * upstairs * (1.f - upstairs);
    const auto climbing = lower + (loft - lower) * upstairs +
                          displacement (1340 * mm, 160 * mm, 0 * mm) * climb;
    const auto centre = door + (climbing - door) * inside;
    const auto table = displacement (-2760 * mm, 970 * mm, 2770 * mm);
    const auto focus = centre + (table - centre) * chair;
    const radians_t bearing = (-42.f - (profile ? 37.f : 14.f) * push +
                               11.f * rest + 26.f * dry + 19.f * upstairs) *
                              u::deg;
    const radians_t tilt = (38.f - 4.5f * push - 7.f * rest - 1.5f * dry -
                            (5.f - 9.f * rest) * upstairs) *
                           u::deg;
    const auto reach = (24700 - 3250 * push - 1800 * rest) * mm;
    const auto side = libm::cos (tilt) * reach;
    const auto retreated = displacement (libm::sin (bearing) * side,
                                         libm::sin (tilt) * reach,
                                         libm::cos (bearing) * side);
    const auto offset = outside - door;
    const auto cabin = offset + (retreated - offset) * inside;
    const auto seated = displacement (1360 * mm, 993 * mm, 4750 * mm);
    const auto boom = cabin + (seated - cabin) * chair;
    const auto porch = offset.magnitude () * .361f;
    const auto room =
      (3370 - 575 * dry - 280 * upstairs + 580 * climb -
       (profile ? 1440 : 1150) * push - (620 + 754 * upstairs) * rest) *
      mm;
    const auto outdoors = porch * std::max (1.f, 1.63f / aspect);
    const auto indoors = room * std::max (1.f, 1.26f / aspect);
    const auto framing = outdoors + (indoors - outdoors) * inside;
    const auto portrait = 1510 * mm * std::max (1.f, 1.26f / aspect);
    const auto field = framing + (portrait - framing) * chair;
    return { focus + boom,
             focus,
             2.f * libm::atan2 (field, boom.magnitude ()) };
  }

  SaunaRoom::Use
  SaunaRoom::use (displacement_t p, meters_t landing, bool pad) const {
    namespace at = sauna_layout;
    using I = SaunaIntent;
    if (film || busy () || intent != I::none || y_of (p) > 3.3f * u::m ||
        y_of (p) < -.5f * u::m)
      return {};
    if (seated)
      return { "Get up", I::rise };
    if (area == SaunaArea::loft)
      return { "Sleeping loft", I::none, SaunaOffer::landing };
    if (area == SaunaArea::lobby)
      return { "Changing room", I::none, SaunaOffer::lobby };
    if (area == SaunaArea::hot) {
      // A stick can't point at the bucket. Keep the whole room
      // reachable even when the walker is next to the inner door.
      if (pad)
        return { "Hot room", I::none, SaunaOffer::hot_room };
      if (x_of (p) < -.12f * u::m && z_of (p) < .51f * u::m)
        return { "Sit on the bench", I::sit };
      if ((p - at::inner_sill).magnitude () < 1.23f * u::m)
        return { "Hot room door", I::none, SaunaOffer::partition };
      if (!heat.burning () && !heat.ready ())
        return { "Tend the stove", I::none, SaunaOffer::stove };
      return heat.ladles () ? Use { "Pour water", I::pour }
                            : Use { "Refill bucket", I::refill };
    }
    if ((p - at::block).magnitude () < 1.23f * u::m)
      return { "Split wood", SaunaIntent::split };
    if (z_of (p) > at::half_depth && z_of (p) <= at::porch_front &&
        x_of (p) < -1.5f * u::m && x_of (p) >= at::porch_left)
      return { "Sit by the water",
               x_of (p) < -2.85f * u::m ? I::left_seat : I::right_seat };
    if ((p - at::threshold).magnitude () < 1.27f * u::m)
      return { "Sauna door", I::none, SaunaOffer::sill };
    if (abs (x_of (p) - at::landing_x) < .78f * u::m &&
        z_of (p) > at::half_depth && z_of (p) < at::deck_end + landing)
      return { "Go inside", I::enter };
    return {};
  }

  proportion_t SaunaRoom::progress () const {
    if (!climbing ())
      return (area == SaunaArea::loft ? 1.f : 0.f) * proportion[one];
    const auto t =
      std::clamp (scalar_value (travelled / sauna_ladder::duration), 0.f, 1.f);
    return (ladder == Traverse::up ? t : 1.f - t) * proportion[one];
  }

  bool SaunaRoom::climb (bool up) {
    if (busy () || seated || area != (up ? SaunaArea::lobby : SaunaArea::loft))
      return false;
    ladder = up ? Traverse::up : Traverse::down;
    travelled = {};
    return true;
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
    case SaunaAction::toggle_entry:
    case SaunaAction::toggle_door:
      outer_latch = a == SaunaAction::toggle_entry;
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
    pack.advance (dt);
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
    fade (entry, heat.entry_open, .65f * u::s);
    // Adapt slowly to the dark after the inner latch clicks shut.
    fade (acclimate,
          area == SaunaArea::hot && !heat.door_open,
          (area == SaunaArea::hot ? 6.4f : 1.4f) * u::s);
    const auto height = progress ().numerical_value_in (one);
    upstairs = smoothstep (.05f, .84f, height) * proportion[one];
    fade (foyer,
          (climbing () && height < .65f) ||
            (!climbing () && area == SaunaArea::lobby) ||
            (!under_roof && (interior || intent == SaunaIntent::enter)),
          1.61f * u::s);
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
    const auto working = intent == SaunaIntent::pour || pouring () ||
                         stove.active () ||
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
      if (area == SaunaArea::lobby && held > 1.38f * u::s)
        return skip_bath ? decide (rising, A::climb_up)
                         : decide (changing, A::bathe);
      break;
    case changing:
      if (area == SaunaArea::hot && held > .78f * u::s)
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
        return decide (dressed, A::cool);
      break;
    case dressed:
      if (area == SaunaArea::lobby && held > .84f * u::s)
        return visit_loft ? decide (rising, A::climb_up)
                          : decide (leaving, A::leave);
      break;
    case rising:
      if (area == SaunaArea::loft && held > 1.3f * u::s)
        return decide (goodnight, A::sleep_right);
      break;
    case goodnight:
      if (seated && visit_porch && held > 8.6f * u::s)
        return decide (waking, A::rise);
      break;
    case waking:
      if (!seated && held > 3.2f * u::s)
        return decide (returning, A::climb_down);
      break;
    case returning:
      if (area == SaunaArea::lobby && held > .96f * u::s)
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
