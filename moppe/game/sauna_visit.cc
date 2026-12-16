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
      if ((intent == open) != heat.entry_open)
        return SaunaAction::toggle_entry;
      break;
    case open_inner:
    case close_inner:
      if ((intent == open_inner) != heat.door_open)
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
                          SaunaArea area,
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
    const auto outside = area == SaunaArea::outside;
    const auto hot = area == SaunaArea::hot;
    const auto dry = area == SaunaArea::lobby;
    if (seated) {
      if ((area == SaunaArea::loft && (fixture == SaunaOffer::futon_left ||
                                       fixture == SaunaOffer::futon_right ||
                                       fixture == SaunaOffer::landing)) ||
          (hot && fixture == SaunaOffer::bench) ||
          (outside &&
           (fixture == SaunaOffer::left || fixture == SaunaOffer::right)))
        add (rise);
      return out;
    }
    if (dry && fixture == SaunaOffer::lobby) {
      add (bathe);
      add (climb_up);
      add (leave);
    } else if (dry && fixture == SaunaOffer::stairs) {
      add (climb_up);
    } else if (dry && fixture == SaunaOffer::rack) {
      add (hang_pack);
    } else if (dry && fixture == SaunaOffer::bag) {
      add (fetch_pack);
    } else if (area == SaunaArea::loft) {
      if (fixture == SaunaOffer::futon_left || fixture == SaunaOffer::landing)
        add (sleep_left);
      if (fixture == SaunaOffer::futon_right || fixture == SaunaOffer::landing)
        add (sleep_right);
      if (fixture == SaunaOffer::stairs || fixture == SaunaOffer::landing)
        add (climb_down);
    } else if ((outside || dry) && fixture == SaunaOffer::sill) {
      add (outside ? enter : leave);
      add (heat.entry_open ? close : open);
    } else if ((hot || dry) && fixture == SaunaOffer::partition) {
      add (hot ? cool : bathe);
      add (heat.door_open ? close_inner : open_inner);
    } else if (outside) {
      if (fixture == SaunaOffer::block)
        add (split);
      if (fixture == SaunaOffer::left)
        add (left_seat);
      if (fixture == SaunaOffer::right)
        add (right_seat);
    } else if (!hot) {
      return out;
    } else if (fixture == SaunaOffer::stove ||
               fixture == SaunaOffer::hot_room) {
      if (heat.can (SaunaAction::light))
        add (light);
      else if (heat.burning ())
        add (pour);
      if (fixture == SaunaOffer::hot_room) {
        add (sit);
        if (!heat.ladles ())
          add (refill);
        else if (!out.offers (pour))
          add (pour);
      }
      add (feed);
      add (heat.draft_open ? bank : draw);
      if (fixture == SaunaOffer::hot_room)
        add (cool);
    } else if (fixture == SaunaOffer::pail) {
      add (pour);
      add (refill);
    } else if (fixture == SaunaOffer::bench)
      add (sit);
    return out;
  }
}
