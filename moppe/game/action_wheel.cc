#include <moppe/game/action_wheel.hh>
#include <moppe/platform/input.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::game {
  namespace wheel_detail {
    using enum Machine;
    constexpr WheelAction main_items[] { WheelAction::resume,
                                         WheelAction::controls,
                                         WheelAction::quit,
                                         WheelAction::new_world };
    // Wheel order is spatial. Fleet order is part of the network protocol.
    constexpr WheelAction pages[ActionWheel::page_count][8] {
      { bike,
        jeep,
        caddy,
        pickup,
        rally_car,
        monster_truck,
        long_john,
        mountain_bike },
      { tractor,
        harvester,
        timber_truck,
        garbage_truck,
        fire_truck,
        police_car,
        ice_cream_truck,
        snowmobile },
      { helicopter,
        plane,
        spaceship,
        nasa_shuttle,
        jet_ski,
        boat,
        WheelAction::station,
        WheelAction::ferry }
    };

    static_assert (
      [] {
        std::array<int, machine_count> present {};
        for (const auto& page : pages)
          for (auto action : page)
            if (action.kind == WheelAction::vehicle)
              ++present[static_cast<int> (action.machine)];
        return std::ranges::all_of (present, [] (int n) { return n == 1; });
      }(),
      "Place every fleet member exactly once on the wheel");

    constexpr radians_t pi = std::numbers::pi_v<float> * u::rad;
  }

  const char* WheelAction::name () const {
    switch (kind) {
    case vehicle:
      return machine_labels[static_cast<int> (machine)];
    case mushroom:
      return "Mushroom";
    case egg:
      return "Egg";
    case inspect:
      return "Inspect";
    case hammock:
      return "Hang";
    case cast_line:
      return "Cast here";
    case canteen:
      return "Fill canteen";
    case skillet:
      return "Cook";
    case rest:
      return "Lie down";
    case chair:
      return "Sit";
    case blanket:
      return "Red blanket";
    case quilt:
      return "Blue quilt";
    case pack:
      return "Pack";
    case row:
      return "";
    case approach:
      return "Walk";
    case skates:
      return "Ice skates";
    case skis:
      return "Touring skis";
    case ski_run:
      return "Ski run";
    case boots:
      return "Hiking boots";
    case pogo:
      return "Pogo stick";
    case ladder:
      return "Loft ladder";
    case sauna:
      return "Wood-fired sauna";
    case fukusima:
      return "Fukušima";
    case kalna:
      return "Kalna garden";
    case door:
      return "Door";
    case flame:
      return "Light the stove";
    case log:
      return "Firewood";
    case draft:
      return "Air vent";
    case ladle:
      return "Pour water";
    case station:
      return "Central station";
    case ferry:
      return "Ferry";
    case lake:
      return "Skating lake";
    case resume:
      return "Resume";
    case controls:
      return "Controls";
    case quit:
      return "Quit";
    case new_world:
      return "New world";
    case sprout:
      return "Plant";
    case spade:
      return "Dig";
    case tree:
      return "Tree";
    case drop:
      return "Water";
    case back:
      return "Back";
    }
    return "";
  }

  const char* ActionWheel::title (Page page) {
    switch (page) {
    case road:
      return "Road & trail";
    case work:
      return "Work";
    case travel:
      return "Travel";
    case gear:
      return "Equipment";
    case interact:
      return "Interact";
    case menu:
      return "Moppe";
    case guide:
      return "Controls";
    case confirm:
      return "Confirm";
    }
    return "";
  }

  ActionWheel::Layout ActionWheel::layout (points_t w, points_t h) const {
    const bool near = m_page == interact;
    const bool tall = h > w;
    // With just two choices the hub would contain a redundant caption.
    // Keep the stick directions and give each side its own line of type.
    // The full circle stays for confirmations, which need the question.
    const bool paired = (near || m_page == gear) && count () == 2;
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
    if (m_page == gear) {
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

  ActionWheel::GuideLayout ActionWheel::guide_layout (points_t w, points_t h) {
    const bool portrait = h > 1.16f * w;
    const auto em =
      portrait ? std::min (w / 23.f, h / 44.f) : std::min (w / 44.f, h / 26.f);
    return { .5f * w, .5f * h, std::min (em, 25.f * u::pt), portrait };
  }

  void ActionWheel::offer (Sheet sheet, bool pad) {
    *this = {};
    if (!sheet || sheet->options.empty ())
      return;
    m_open = true;
    m_pad = pad;
    m_page = interact;
    m_index = std::clamp (sheet->focus, 0, int (sheet->options.size ()) - 1);
    m_sheet = std::move (sheet);
  }

  void ActionWheel::main_menu (bool pad) {
    *this = {};
    m_open = true;
    m_page = menu;
    m_pad = pad;
  }

  bool ActionWheel::navigate (std::optional<WheelAction> choice) {
    if (m_page == menu) {
      if (!choice || choice->kind == WheelAction::resume)
        return false;
      // A shortcut such as N can enter a submenu directly.
      for (int i = 0; i < count (); ++i)
        if (action (i).kind == choice->kind)
          m_parent = i;
      m_page = choice->kind == WheelAction::controls ? guide : confirm;
      // Start on Back, never the destructive action. A held stick
      // must return to the hub before it can move the selection.
      m_index = m_page == guide && m_pad ? gamepad : 0;
    } else if (m_page == guide || m_page == confirm) {
      if (choice && choice->kind != WheelAction::back)
        return false;
      m_page = menu;
      m_index = m_parent;
    } else {
      return false;
    }
    m_armed = false;
    m_emphasis = {};
    return true;
  }

  ActionWheel::Hit
  ActionWheel::hit (const GuideLayout& l, points_t x, points_t y) const {
    if (!m_open || m_page != guide || l.em <= points_t {})
      return {};
    if (abs (x - l.back_x ()) < 3.36f * l.em &&
        abs (y - l.footer_y ()) < .95f * l.em)
      return { Hit::back };
    if (abs (y - l.tab_y ()) > 1.03f * l.em)
      return {};
    for (int i = 0; i < chapter_count; ++i)
      if (abs (x - l.tab_x (i)) <= (l.portrait ? 2.48f : 3.82f) * l.em)
        return { Hit::chapter, i };
    return {};
  }

  void ActionWheel::equipment (WheelAction::Kind choice, bool pad) {
    *this = {};
    m_open = true;
    m_page = gear;
    m_gear = choice;
    m_pad = pad;
  }

  void ActionWheel::vehicles (Machine initial, Destinations available) {
    *this = {};
    m_open = true;
    m_available = available;
    for (int p = 0; p < page_count; ++p) {
      m_page = static_cast<Page> (p);
      for (int i = 0; i < count (); ++i) {
        const auto item = action (i);
        if (item.kind == WheelAction::vehicle && initial == item.machine) {
          m_index = i;
          return;
        }
      }
    }
  }

  int ActionWheel::count () const {
    if (m_page == menu)
      return std::size (wheel_detail::main_items);
    if (m_page == guide)
      return chapter_count;
    if (m_page == interact)
      return m_sheet ? int (m_sheet->options.size ()) : 0;
    if (m_page == gear || m_page == confirm)
      return 2;
    if (m_page == travel)
      return 7 + int (m_available.ferry) + int (m_available.lake) +
             int (m_available.ski_run) + int (m_available.sauna) +
             int (m_available.fukusima) + int (m_available.kalna);
    return 8;
  }

  WheelAction ActionWheel::action (int i) const {
    if (m_page == interact)
      return m_sheet ? m_sheet->options.at (i).icon : WheelAction::back;
    if (m_page == menu)
      return wheel_detail::main_items[i];
    if (m_page == guide)
      return WheelAction::back;
    if (m_page == confirm)
      return i == 0 ? WheelAction (WheelAction::back)
                    : wheel_detail::main_items[m_parent];
    // Pack optional destinations directly after the station.
    if (m_page == travel && i >= 7) {
      auto choice = i - 7;
      if (m_available.ferry && choice-- == 0)
        return WheelAction::ferry;
      if (m_available.lake && choice-- == 0)
        return WheelAction::lake;
      if (m_available.ski_run && choice-- == 0)
        return WheelAction::ski_run;
      if (m_available.sauna && choice-- == 0)
        return WheelAction::sauna;
      if (m_available.fukusima && choice-- == 0)
        return WheelAction::fukusima;
      return WheelAction::kalna;
    }
    if (m_page != gear)
      return wheel_detail::pages[m_page][i];
    if (i == 1)
      return WheelAction::pogo;
    return m_gear;
  }

  radians_t ActionWheel::angle (int i) const {
    const auto start =
      count () == 2 ? wheel_detail::pi : .5f * wheel_detail::pi;
    return start - (2.f * i / count ()) * wheel_detail::pi;
  }

  void ActionWheel::focus (int i) {
    if (m_index != i)
      m_emphasis = {};
    m_index = i;
  }

  void ActionWheel::advance (int step) {
    const int n = count ();
    focus ((m_index + step % n + n) % n);
  }

  void ActionWheel::arrow (Arrow direction) {
    using enum Arrow;
    if (!m_open)
      return;
    const auto n = count ();
    const bool sideways = direction == left || direction == right;
    if (reading () || m_page == guide || fleet () || (n == 2 && !sideways)) {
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

  void ActionWheel::change_page (int step) {
    if (!fleet ())
      return;
    m_page = static_cast<Page> (
      (static_cast<int> (m_page) + step % page_count + page_count) %
      page_count);
    focus (std::min (m_index, count () - 1));
    m_emphasis = {};
  }

  int ActionWheel::aimed_index (radians_t direction, radians_t margin) const {
    // Staying in a wedge gets a little more room than entering it.
    const auto turn = 2.f * wheel_detail::pi;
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

  void ActionWheel::stick (control_signal_t right, control_signal_t up) {
    const auto amount = hypot (right, up);
    // A held steering input must return to the hub before it can choose.
    if (amount < .24f * control_signal[one])
      m_armed = true;
    if (!m_armed || !(amount > .48f * control_signal[one]))
      return;
    m_pad = true;
    if (reading ()) {
      if (abs (up) > .48f * control_signal[one]) {
        advance (up > 0.f ? -1 : 1);
        m_armed = false;
      }
      return;
    }
    if (m_page == guide) {
      if (abs (right) > .48f * control_signal[one]) {
        advance (right > 0.f ? 1 : -1);
        m_armed = false;
      }
      return;
    }
    const auto angle =
      std::atan2 (up.numerical_value_in (one), right.numerical_value_in (one));
    focus (aimed_index (angle * u::rad, .060f * u::rad));
  }

  ActionWheel::Hit
  ActionWheel::hit (const Layout& layout, points_t x, points_t y) const {
    const auto r = layout.radius;
    if (!m_open || reading () || m_page == guide || r <= points_t {})
      return {};
    if (fleet () && abs (y - layout.tab_y ()) < .101f * r) {
      for (int p = 0; p < page_count; ++p)
        if (abs (x - layout.tab_x (p)) < .35f * r)
          return { Hit::fleet_tab, p };
      return {};
    }
    if (layout.paired ()) {
      const auto dx = x - layout.x;
      const auto cap = layout.ratio.numerical_value_in (one) * r;
      const auto end = std::max (points_t {}, abs (dx) - (r - cap));
      if (abs (dx) < .024f * r || hypot (end, y - layout.y) > cap)
        return {};
      return { Hit::option, dx < points_t {} ? 0 : 1 };
    }
    const auto [dx, dy] = layout.unproject (x, y);
    const auto dist = hypot (dx, dy);
    if (dist < (layout.boss.numerical_value_in (one) + .018f) * r ||
        dist > 1.013f * r)
      return {};
    if (m_page == confirm && abs (dx) < .035f * r)
      return {};
    const auto angle = std::atan2 (points_value (dy), points_value (dx));
    return { Hit::option, aimed_index (angle * u::rad, {}) };
  }

  bool ActionWheel::point (Hit target, bool tap) {
    switch (target.kind) {
    case Hit::option:
      m_pad = false;
      focus (target.index);
      return tap;
    case Hit::fleet_tab:
      if (tap) {
        change_page (target.index - int (m_page));
        m_pad = false;
      }
      return false;
    case Hit::chapter:
      if (tap) {
        focus (target.index);
        m_pad = false;
      }
      return false;
    case Hit::back:
      return tap;
    case Hit::none:
    case Hit::depart: // The route belongs to the navigator.
      return false;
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
