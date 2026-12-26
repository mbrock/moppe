#include <moppe/platform/input.hh>
#include <moppe/shared/action_wheel.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::shared {
  constexpr radians_t pi = std::numbers::pi_v<float> * u::rad;

  void ActionWheel::offer (int count, int initial) {
    *this = {};
    if (count > 0) {
      m_count = count;
      m_index = std::clamp (initial, 0, count - 1);
    }
  }

  ActionWheel::Layout
  ActionWheel::layout (points_t w, points_t h, Style style) const {
    const bool near = style == Style::nearby;
    const bool tall = h > w;
    // With just two choices the hub would contain a redundant caption.
    // Keep the stick directions and give each side its own line of type.
    // The full circle stays for confirmations, which need the question.
    const bool paired = (near || style == Style::overhead) && count () == 2;
    auto r =
      paired ? std::min ({ w * .355f, h * .144f + 36.f * u::pt, 154.f * u::pt })
      : near ? std::min ({ w * .265f, h * .161f + 8.f * u::pt, 154.f * u::pt })
             : std::min ({ w * .343f, h * .266f + 7.f * u::pt, 204.f * u::pt });
    if (near && !paired && platform::touch_controls ()) {
      // The hub takes almost half the radius. Leave a finger's width
      // from the hub to the rim, even in landscape.
      constexpr auto finger_ring = 90.f * u::pt;
      r = std::max (r, std::min (finger_ring, .28f * std::min (w, h)));
    }
    // Preserve a clear view of the clicked object. Keep the centre
    // fixed as the pointer crosses the ring, even if the camera moves.
    auto x = .5f * w;
    auto y = .49f * h;
    if (style == Style::overhead) {
      // Leave the hiker and the snow underfoot visible. Budget space
      // below the choices for the keyboard or controller line too.
      y = std::max (.57f * r, std::min (.293f * h, .40f * h - .72f * r));
    }
    const auto cap = paired ? .386f : 1.f;
    if (near) {
      y = (tall ? .272f : .433f) * h;
      if (!tall)
        x += .133f * w;
      if (m_anchor && w > 2.45f * r && h > 2.65f * r) {
        const auto [px, py] = *m_anchor;
        // Prefer a short horizontal reach. When that hides the hiker
        // or clips the subject, try the other side and then above/below.
        const auto side = px < .5f * w ? 1.f : -1.f;
        const auto rise = py < .5f * h ? 1.f : -1.f;
        auto best = -r;
        // A paired menu has straight sides between two round ends.
        // Measure clearance to that centre line instead of a bounding box.
        const auto clearance = [&] (points_t dx, points_t dy) {
          const auto run = (1.f - cap) * r;
          return run + hypot (std::max (abs (dx) - run, points_t {}), dy);
        };
        const auto try_at = [&] (points_t a, points_t b) {
          a = std::clamp (a, 1.10f * r, w - 1.10f * r);
          b = std::clamp (b, (cap + .13f) * r, h - (cap + .35f) * r);
          const auto clear = std::min (clearance (a - px, b - py), 1.43f * r);
          const auto space =
            m_actor
              ? std::min (clearance (a - m_actor->first, b - m_actor->second),
                          1.57f * r)
              : points_t {};
          const auto score = 4 * clear + space;
          if (score > best) {
            best = score;
            x = a;
            y = b;
          }
        };
        try_at (px + side * 1.47f * r, py - .24f * r);
        try_at (px - side * 1.47f * r, py - .24f * r);
        try_at (px, py + rise * (cap + .47f) * r);
        try_at (px, py - rise * (cap + .47f) * r);
      }
    }
    const auto t = std::clamp (scalar_value (m_age / (.188f * u::s)), 0.f, 1.f);
    const auto ease = (1.f - t) * (1.f - t);
    return { { x,
               y + .026f * r * ease,
               r * (1.f - .056f * ease),
               (paired ? cap : .987f - .04f * ease) * proportion[one],
               (paired ? 0.f : .009f) * proportion[one],
               (paired ? 0.f
                : near ? .454f
                       : .422f) *
                 proportion[one],
               angle (m_index),
               count (),
               m_emphasis } };
  }

  radians_t ActionWheel::angle (int i) const {
    if (!count ())
      return {};
    const auto start = count () == 2 ? pi : .5f * pi;
    return start - (2.f * i / count ()) * pi;
  }

  void ActionWheel::focus (int i) {
    if (m_index != i)
      m_emphasis = {};
    m_index = i;
  }

  void ActionWheel::advance (int step) {
    const int n = count ();
    if (!n)
      return;
    focus ((m_index + step % n + n) % n);
  }

  void ActionWheel::arrow (Arrow direction) {
    using enum Arrow;
    if (!open ())
      return;
    const auto n = count ();
    const bool sideways = direction == left || direction == right;
    if (n == 2 && !sideways) {
      advance (direction == left || direction == up ? -1 : 1);
    } else if (n == 2) {
      // The first choice is on the left. In larger menus it is on top.
      focus (direction == left ? 0 : 1);
    } else {
      // Map a quarter turn to the nearest visible wedge. On a crowded
      // wheel take one step towards it so diagonal options remain reachable.
      const auto target = (int (direction) * n + 2) / 4 % n;
      if (n <= 4 || m_index == target)
        focus (target);
      else
        advance ((target - m_index + n) % n <= n / 2 ? 1 : -1);
    }
  }

  int ActionWheel::aimed_index (radians_t direction, radians_t margin) const {
    // Staying in a wedge gets a little more room than entering it.
    const auto turn = 2.f * pi;
    const auto offset =
      std::remainder (radians_value (angle (m_index) - direction),
                      radians_value (turn)) *
      u::rad;
    const auto n = count ();
    const auto step = turn / n;
    if (abs (offset) <= step * .5f + margin)
      return m_index;
    return (m_index + int (std::round (scalar_value (offset / step))) + n) % n;
  }

  bool ActionWheel::Layout::contains (points_t px, points_t py) const {
    if (paired ()) {
      const auto cap = ratio.numerical_value_in (one) * radius;
      const auto end = std::max (points_t {}, abs (px - x) - (radius - cap));
      return hypot (end, py - y) <= cap;
    }
    const auto [dx, dy] = unproject (px, py);
    return hypot (dx, dy) <= 1.013f * radius;
  }

  std::optional<int> ActionWheel::option (const Layout& layout,
                                          points_t x,
                                          points_t y,
                                          bool confirmation) const {
    const auto r = layout.radius;
    if (!open () || r <= points_t {} || !layout.contains (x, y))
      return {};
    if (layout.paired ()) {
      const auto dx = x - layout.x;
      if (abs (dx) < .024f * r)
        return {};
      return dx < points_t {} ? 0 : 1;
    }
    const auto [dx, dy] = layout.unproject (x, y);
    const auto dist = hypot (dx, dy);
    if (dist < (layout.boss.numerical_value_in (one) + .018f) * r)
      return {};
    if (confirmation && abs (dx) < .035f * r)
      return {};
    const auto angle = std::atan2 (points_value (dy), points_value (dx));
    return aimed_index (angle * u::rad, {});
  }

  bool
  ActionWheel::point (const Layout& layout, points_t x, points_t y, bool tap) {
    if (auto i = option (layout, x, y)) {
      focus (*i);
      return tap;
    }
    return false;
  }

  void ActionWheel::tick (seconds_t dt) {
    m_age = std::min (m_age + dt, 1.f * u::s);
    constexpr auto full = 1.f * proportion[one];
    m_emphasis += (full - m_emphasis) *
                  (1.f - std::exp (-scalar_value (dt * (18.f / u::s))));
  }
}
