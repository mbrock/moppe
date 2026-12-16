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
    const auto rack =
      at::wood + at::split_slot (row % 2) +
      displacement (0 * mm, (-252 + 88 * (row / 2)) * mm, 0 * mm);
    const auto charge =
      at::stove + at::fire_slot (g.logs % 2) +
      displacement (0 * mm, (225 + 87 * (g.logs / 2)) * mm, 0 * mm);
    const auto pick = smoothstep (.81f, 1.18f, t);
    const auto lift = smoothstep (1.18f, 1.44f, t);
    const auto in = smoothstep (1.41f, impact, t);
    const auto back = smoothstep (impact - .13f, end - .84f, t);
    // Draw the log lengthwise until both ends clear the willow cheeks.
    // Keep its far end inside the arc of the open glass, then centre it
    // in the aperture and settle it on the grate or the preceding tier.
    const auto loose =
      rack + (displacement (1536 * mm, 403 * mm, z_of (rack)) - rack) * lift;
    const auto depth = z_of (rack) + (z_of (charge) - z_of (rack)) * in;
    const auto align = band (237 * mm, 660 * mm, -depth);
    const auto down = band (1.76f * u::s, g.contact (), g.age);
    // Pull up before drawing in. At the bottom of the basket the near
    // end needs to clear the raised heel before passing over the shin.
    const auto raised =
      y_of (loose) + (y_of (loose) - y_of (rack)) * .76f * (1.f - lift);
    const auto log = displacement (lerp (x_of (loose), x_of (charge), align),
                                   lerp (raised, y_of (charge), down),
                                   depth);
    if (t >= 1.18f && t < impact)
      m.split = log;
    // The closed fingers hang about 48 mm below the grip reference.
    const auto palm = displacement (-58 * mm, 126 * mm, 28 * mm);
    auto hand = log + palm;
    if (z_of (hand) < -660 * mm)
      hand += displacement (0 * mm, 0 * mm, -660 * mm - z_of (hand));
    m.grip += (hand - m.grip) * (pick * (1.f - back));
    // A quarter-metre arc clears the woven rim. The empty hand settles
    // onto the crown before the log starts to slide out lengthwise.
    m.grip += displacement (0 * mm, pick * (1.f - pick) * u::m, 0 * mm);
    return m;
  }
}
