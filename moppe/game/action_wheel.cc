#include <moppe/game/action_wheel.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::game {
  namespace wheel_detail {
    using enum Machine;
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
    case skates:
      return "Ice skates";
    case boots:
      return "Hiking boots";
    case pogo:
      return "Pogo stick";
    case station:
      return "Central station";
    case ferry:
      return "Ferry";
    case lake:
      return "Skating lake";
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
    }
    return "";
  }

  ActionWheel::Layout ActionWheel::layout (points_t width, points_t height) {
    const auto radius =
      std::min ({ width * .405f, height * .36f, 230.f * u::pt });
    return { width * .5f, height * .5f, radius };
  }

  void ActionWheel::equipment (bool skating, bool pad) {
    *this = {};
    m_open = true;
    m_page = gear;
    m_skating = skating;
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
    if (m_page == gear)
      return 2;
    if (m_page == travel)
      return 7 + int (m_available.ferry) + int (m_available.lake);
    return 8;
  }

  WheelAction ActionWheel::action (int i) const {
    // Append the lake after the ferry, or in its place in a world
    // without one. Never leave a disabled destination in the ring.
    if (m_page == travel && m_available.lake && i == count () - 1)
      return WheelAction::lake;
    if (m_page != gear)
      return wheel_detail::pages[m_page][i];
    if (i == 1)
      return WheelAction::pogo;
    return m_skating ? WheelAction::boots : WheelAction::skates;
  }

  radians_t ActionWheel::angle (int i) const {
    const auto start =
      m_page == gear ? wheel_detail::pi : .5f * wheel_detail::pi;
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

  void ActionWheel::change_page (int step) {
    if (m_page == gear)
      return;
    m_page = static_cast<Page> (
      (static_cast<int> (m_page) + step % page_count + page_count) %
      page_count);
    focus (std::min (m_index, count () - 1));
    m_emphasis = {};
  }

  void ActionWheel::aim (radians_t direction, radians_t margin) {
    // Staying in a wedge gets a little more room than entering it.
    const auto turn = 2.f * wheel_detail::pi;
    const auto offset =
      std::remainder (radians_value (angle (m_index) - direction),
                      radians_value (turn)) *
      u::rad;
    const auto step = turn / count ();
    if (abs (offset) > step * .5f + margin)
      advance (int (std::round (scalar_value (offset / step))));
  }

  void ActionWheel::stick (control_signal_t right, control_signal_t up) {
    const auto amount = hypot (right, up);
    // A held steering input must return to the hub before it can choose.
    if (amount < .24f * control_signal[one])
      m_armed = true;
    if (!m_armed || !(amount > .48f * control_signal[one]))
      return;
    m_pad = true;
    aim (
      std::atan2 (up.numerical_value_in (one), right.numerical_value_in (one)) *
        u::rad,
      .060f * u::rad);
  }

  bool
  ActionWheel::point (const Layout& layout, points_t x, points_t y, bool tap) {
    const auto r = layout.radius;
    if (m_page != gear && tap && abs (y - layout.tab_y ()) < .101f * r) {
      for (int p = 0; p < page_count; ++p) {
        if (abs (x - layout.tab_x (p)) < .35f * r) {
          change_page (p - static_cast<int> (m_page));
          m_pad = false;
          break;
        }
      }
      return false;
    }
    const auto dx = x - layout.x, dy = layout.y - y;
    const auto dist = hypot (dx, dy);
    if (dist < .46f * r || dist > 1.066f * r || r <= points_t {})
      return false;
    m_pad = false;
    aim (std::atan2 (points_value (dy), points_value (dx)) * u::rad,
         radians_t {});
    return tap;
  }

  void ActionWheel::tick (seconds_t dt) {
    constexpr auto full = 1.f * proportion[one];
    m_emphasis += (full - m_emphasis) *
                  (1.f - std::exp (-scalar_value (dt * (18.f / u::s))));
  }
}
