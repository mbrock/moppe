#include "digger.hh"
#include "paper.hh"

#include <algorithm>

namespace moppe::garden {
  namespace {
    using namespace panel;
    using Lever = game::SandLever;

    // The same yellow linkage and black scoop as the toy by the steps.
    void toy (Paper& p, float x, float y) {
      p.line ({ x - 16, y + 9 }, { x - 2, y + 9 }, 3, cream);
      p.line ({ x - 9, y + 8 }, { x - 9, y - 4 }, 3, sun);
      p.box (x - 16, y - 7, 12, 4, mint, 2);
      p.line ({ x - 9, y + 1 }, { x + 3, y - 9 }, 4, sun);
      p.line ({ x + 3, y - 9 }, { x + 12, y + 5 }, 3, sun);
      p.dot (x + 3, y - 9, 3.5f, sun);
      p.dot (x + 3, y - 9, 1.5f, pine);
      p.box (x + 7, y + 3, 10, 7, cream, 2);
    }

    void symbol (Paper& p,
                 float x,
                 float y,
                 Lever lever,
                 DisplayColor icon,
                 DisplayColor sand) {
      const auto bucket = lever == Lever::scoop || lever == Lever::dump;
      if (bucket) {
        const auto sign = lever == Lever::scoop ? 1.f : -1.f;
        p.line ({ x - 11, y + sign * 2 }, { x - 7, y + sign * 9 }, 3, icon);
        p.line ({ x - 7, y + sign * 9 }, { x + 7, y + sign * 9 }, 3, icon);
        p.line ({ x + 7, y + sign * 9 }, { x + 11, y - sign * 4 }, 3, icon);
        p.line ({ x + 11, y - sign * 4 }, { x + 6, y - sign * 11 }, 3, icon);
        for (auto point :
             { Vec2 (-5, -2), Vec2 (1, -6), Vec2 (-4, -10), Vec2 (2, 1) })
          p.dot (x + point.x (), y + sign * point.z (), 2.2f, sand);
        return;
      }
      const auto a = lever == Lever::left    ? Vec2 (-1, 0)
                     : lever == Lever::right ? Vec2 (1, 0)
                     : lever == Lever::raise ? Vec2 (0, -1)
                                             : Vec2 (0, 1);
      const auto b = Vec2 (-a.z (), a.x ());
      const auto c = Vec2 (x, y);
      const auto tip = c + a * 11.f;
      p.line (c - a * 11.f, tip, 3.6f, icon);
      for (float sign : { -1.f, 1.f })
        p.line (tip + a, c + b * (9.f * sign), 3.6f, icon);
    }
  }

  void Digger::controls (panel::Paper& p, float w, float h) const {
    using namespace panel;
    constexpr auto centre = TextAlign::Center;
    if (!mounted ()) {
      const auto x = w * .5f - 128, y = h - 137;
      p.hit (x, y, 256, 48, A::digger);
      p.box (x,
             y,
             256,
             48,
             p.buttons.back ().contains (p.mx, p.my) ? sea : pine,
             14);
      toy (p, x + 28, y + 24);
      p.label (x + 54,
               y + 30,
               approaching () ? "Walking over" : "Ride the digger",
               18,
               cream,
               true);
      p.box (x + 214, y + 9, 31, 30, sun, 9);
      p.label (
        x + 229, y + 30, approaching () ? "×" : "F", 18, pine, true, centre);
      return;
    }

    const auto& d = m_sand.digger;
    const auto fill =
      std::clamp (scalar_value (d.load / game::sand::shovel), 0.f, 1.f);
    p.panel (18, 18, 191, 61);
    toy (p, 46, 47);
    p.label (75, 43, "Scoop", 16, cream, true);
    p.label (
      192,
      43,
      format ("%.2f L", scalar_value (d.load / (.001f * u::m * u::m * u::m))),
      16,
      sun,
      true,
      TextAlign::Right);
    p.box (75, 54, 117, 9, sea, 4);
    if (fill > 0)
      p.box (75, 54, std::max (fill * 117, 4.f), 9, sun, 4);
    p.panel (w - 169, 18, 151, 59);
    p.button (w - 161, 26, 135, "Get off     F", A::digger, false, 0, 43);
    const auto text = m_stage == Stage::mounting  ? "Climbing on"
                      : m_stage == Stage::leaving ? "Stepping off"
                                                  : game::sand::hint (m_sand);
    const auto width = p.bold.measure (text, TextStyle { .size = 17 }) + 44;
    p.hit ((w - width) / 2, 25, width, 43, A::none);
    p.box ((w - width) / 2, 25, width, 43, pine, 13, .94f);
    p.label (w / 2, 52, text, 17, cream, true, centre);
    if (m_stage != Stage::seated)
      return;

    // The whole pad is a press-and-hold target. Keep the two actions that
    // move sand a little apart from steering and lifting.
    constexpr const char* actions[] = { "Left", "Right", "Up",
                                        "Down", "Dig",   "Pour" };
    constexpr const char* keys[] = { "A", "D", "W", "S", "Space", "R" };
    const auto x = w / 2 - 311, y = h - 104;
    p.panel (x, y, 622, 86);
    for (int i = 0; i < 6; ++i) {
      const auto lever = Lever (i);
      const auto left = x + 9 + 99 * i + 8 * (i / 2);
      p.hit (left, y + 9, 93, 68, A::digger_lever, i);
      const auto hover = p.buttons.back ().contains (p.mx, p.my);
      const bool lit =
        d.levers[i] ||
        (lever == Lever::scoop && d.stroke == game::DigStroke::curl) ||
        (lever == Lever::dump && d.stroke == game::DigStroke::tip);
      auto colour = lit ? sun : hover ? sea : tint;
      p.box (left, y + 9, 93, 68, colour, 10);
      symbol (p,
              left + 46.5f,
              y + 32,
              lever,
              lit      ? pine
              : i >= 4 ? mint
                       : cream,
              lit ? tint : sun);
      const auto label = p.bold.measure (actions[i], TextStyle { .size = 15 });
      const auto cap = std::max (
        21.f, p.bold.measure (keys[i], TextStyle { .size = 12 }) + 10);
      const auto start = left + 46.5f - (label + 6 + cap) / 2;
      p.label (start, y + 65, actions[i], 15, lit ? pine : cream, true);
      p.box (start + label + 6, y + 49, cap, 20, pine, 5);
      p.label (start + label + 6 + cap / 2,
               y + 63.5f,
               keys[i],
               12,
               lit ? sun : mint,
               true,
               centre);
    }
  }
}
