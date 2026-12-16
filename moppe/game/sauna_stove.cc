#include <moppe/game/sauna_stove.hh>

#include <moppe/game/sauna_model.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>

namespace moppe::game {
  seconds_t StoveGesture::contact () const {
    if (action == SaunaAction::feed)
      return 2.03f * u::s;
    if (action == SaunaAction::light)
      return 1.26f * u::s;
    return .78f * u::s;
  }

  seconds_t StoveGesture::duration () const {
    if (action == SaunaAction::feed)
      return 3.18f * u::s;
    if (action == SaunaAction::light)
      return 2.35f * u::s;
    return 1.52f * u::s;
  }

  bool StoveGesture::start (const Sauna& heat, SaunaAction choice) {
    if (active () || !heat.can (choice) ||
        (choice != SaunaAction::light && choice != SaunaAction::feed &&
         choice != SaunaAction::toggle_draft))
      return false;
    action = choice;
    age = {};
    splits = heat.splits;
    logs = heat.logs ();
    draft_open = heat.draft_open;
    return true;
  }

  std::optional<SaunaAction> StoveGesture::step (seconds_t dt) {
    if (!active () || dt <= seconds_t {})
      return std::nullopt;
    const auto old = age;
    age = std::min (age + dt, duration ());
    if (old < contact () && age >= contact ())
      return action;
    return std::nullopt;
  }

  StoveMotion stove_motion (const StoveGesture& g) {
    namespace at = sauna_layout;
    constexpr auto mm = .001f * u::m;
    const auto t = seconds_value (g.age);
    const auto end = seconds_value (g.duration ());
    const auto impact = seconds_value (g.contact ());
    StoveMotion m;
    if (!g.active ())
      return m;
    if (g.action == SaunaAction::toggle_draft) {
      const auto slide = smoothstep (impact - .14f, impact + .14f, t);
      m.vent = (g.draft_open ? 1.f - slide : slide) * 19 * mm;
      m.grip =
        at::stove + displacement (179 * mm + *m.vent, 144 * mm, 399 * mm);
      return m;
    }

    // The hand and latch travel on the same circular arc. Swing the glass
    // out towards the rack, keeping the near side of the firebox clear.
    m.hatch = 78.f * u::deg * smoothstep (.42f, .82f, t) *
              (1.f - smoothstep (end - .84f, end - .42f, t));
    const auto x = -529 * mm, z = 67 * mm;
    const auto s = libm::sin (m.hatch), c = libm::cos (m.hatch);
    m.grip =
      at::hatch_hinge + displacement (x * c + z * s, 309 * mm, z * c - x * s);
    if (g.action == SaunaAction::light) {
      // Draw a burning splint from the near side and lay it right on
      // the shavings, with the hand safely outside the glass.
      const auto take = smoothstep (.81f, 1.02f, t);
      const auto touch = smoothstep (1.f, impact, t);
      const auto back = smoothstep (impact, end - .82f, t);
      const auto hand = at::stove + displacement ((-107 + 31 * touch) * mm,
                                                  (525 - 191 * touch) * mm,
                                                  (829 - 284 * touch) * mm);
      m.grip += (hand - m.grip) * (take * (1.f - back));
      m.tinder = t >= .96f && t < impact;
      return m;
    }

    // Pick the actual uppermost split, carry it clear of the cradle and
    // push it beyond the kerb. It slides the last few centimetres alone.
    const int row = std::max (0, g.splits - 1);
    const auto rack = at::wood + displacement (((row % 2) * 16 - 8) * mm,
                                               (-252 + 88 * (row / 2)) * mm,
                                               (187 * (row % 2) - 93) * mm);
    const auto charge =
      at::stove + displacement (((g.logs % 2) * 16 - 8) * mm,
                                (225 + 87 * (g.logs / 2)) * mm,
                                (98 + 136 * (g.logs % 2)) * mm);
    const auto pick = smoothstep (.81f, 1.18f, t);
    const auto lift = smoothstep (1.18f, 1.48f, t);
    const auto in = smoothstep (1.39f, impact, t);
    const auto back = smoothstep (impact - .13f, end - .84f, t);
    const auto carry = displacement (1590 * mm, 383 * mm, -46 * mm);
    const auto loose = rack + (carry - rack) * lift;
    const auto log = loose + (charge - loose) * in;
    if (t >= 1.18f && t < impact)
      m.split = log;
    const auto palm = displacement (-58 * mm, 57 * mm, 53 * mm);
    auto hand = log + palm;
    if (z_of (hand) < -660 * mm)
      hand += displacement (0 * mm, 0 * mm, -660 * mm - z_of (hand));
    m.grip += (hand - m.grip) * (pick * (1.f - back));
    return m;
  }
}
