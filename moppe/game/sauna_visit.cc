#include <moppe/game/sauna_visit.hh>

#include <algorithm>
#include <cassert>

namespace moppe::game {
  bool SaunaOffer::offers (SaunaIntent choice) const {
    const auto end = options.begin () + count;
    return std::find (options.begin (), end, choice) != end;
  }

  std::optional<SaunaAction> sauna_action (SaunaIntent intent,
                                           const Sauna& heat) {
    using enum SaunaIntent;
    switch (intent) {
    case open:
    case close:
      if ((intent == open) != heat.door_open)
        return SaunaAction::toggle_door;
      break;
    case draw:
    case bank:
      if ((intent == draw) != heat.draft_open)
        return SaunaAction::toggle_draft;
      break;
    case light:
      return SaunaAction::light;
    case feed:
      return SaunaAction::feed;
    case pour:
      return SaunaAction::pour;
    case refill:
      return SaunaAction::refill;
    case split:
      return SaunaAction::split;
    default:
      break;
    }
    return {};
  }

  SaunaOffer sauna_offer (SaunaOffer::Fixture fixture,
                          const Sauna& heat,
                          bool inside,
                          bool seated) {
    using enum SaunaIntent;
    SaunaOffer out { fixture,
                     fixture == SaunaOffer::stove ? heat.stones : heat.bench };
    const auto add = [&] (SaunaIntent what) {
      if (auto action = sauna_action (what, heat);
          action && !heat.can (*action))
        return;
      assert (out.count < out.options.size ());
      out.options[out.count++] = what;
    };
    if (seated) {
      if ((inside && fixture == SaunaOffer::bench) ||
          (!inside &&
           (fixture == SaunaOffer::left || fixture == SaunaOffer::right)))
        add (rise);
      return out;
    }
    if (fixture == SaunaOffer::sill) {
      add (inside ? leave : enter);
      add (heat.door_open ? close : open);
    } else if (!inside) {
      if (fixture == SaunaOffer::block)
        add (split);
      if (fixture == SaunaOffer::left)
        add (left_seat);
      if (fixture == SaunaOffer::right)
        add (right_seat);
    } else if (fixture == SaunaOffer::stove) {
      if (heat.can (SaunaAction::light))
        add (light);
      else if (heat.burning ())
        add (pour);
      add (feed);
      add (heat.draft_open ? bank : draw);
    } else if (fixture == SaunaOffer::pail) {
      add (pour);
      add (refill);
    } else if (fixture == SaunaOffer::bench)
      add (sit);
    return out;
  }
}
