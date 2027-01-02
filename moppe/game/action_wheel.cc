#include <moppe/game/action_wheel.hh>
#include <moppe/game/vehicle_missions.hh>

#include <algorithm>
#include <cmath>
#include <span>

namespace moppe::game {
  namespace wheel_detail {
    using enum Machine;
    constexpr WheelAction main_items[] { WheelAction::resume,
                                         WheelAction::controls,
                                         WheelAction::quit,
                                         WheelAction::new_world };
    // Wheel order is spatial. Fleet order is part of the network protocol.
    constexpr WheelAction road[] { bike,      jeep,      caddy,        pickup,
                                   rally_car, long_john, mountain_bike };
    constexpr WheelAction work[] { tractor,         fire_truck, police_car,
                                   ice_cream_truck, snowmobile, school_bus,
                                   crane_truck };
    constexpr WheelAction travel[] { helicopter,   plane,   spaceship,
                                     nasa_shuttle, jet_ski, boat };
    constexpr std::span<const WheelAction> pages[ActionWheel::page_count] {
      road, work, travel
    };

    static_assert (
      [] {
        std::array<int, machine_count> present {};
        for (const auto& page : pages)
          for (auto action : page)
            if (action.kind == WheelAction::vehicle)
              ++present[static_cast<int> (action.machine)];
        for (int i = 0; i < machine_count; ++i)
          if (present[i] != int (!retired_vehicle (Machine (i))))
            return false;
        return true;
      }(),
      "Place every fleet member exactly once on the wheel");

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
      return "Cast";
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
      return "Backpack";
    case rides:
      return "Rides";
    case chart:
      return "Map";
    case phone:
      return "Phone";
    case pause:
      return "Menu";
    case view:
      return "View";
    case scan:
      return "Scan";
    case leave:
      return "Get off";
    case mail:
      return "Letters";
    case sell:
      return "Market";
    case basket:
      return "Basket";
    case row:
      return "";
    case approach:
      return "Walk";
    case haul:
      return "Tow";
    case skates:
      return "Ice skates";
    case skis:
      return "Touring skis";
    case ski_run:
      return "Ski run";
    case cable_car:
      return "Cable car";
    case football:
      return "Football";
    case target:
      return "Bells";
    case toboggan:
      return "Summer toboggan";
    case bank:
      return "Bank";
    case jump_ramp:
      return "Ramp";
    case raft:
      return "Raft";
    case kiosk:
      return "Ice cream";
    case queue:
      return "Queue";
    case dispatch:
      return "Dispatch";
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
    case hola:
      return "Hola Sauna";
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
    case radar_station:
      return "Radar";
    case fire_station:
      return "Fire station";
    case rally_start:
      return "Rally";
    case downhill_start:
      return "Downhill";
    case airfield:
      return "Airfield";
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
    case customize:
      return "My world";
    case weather:
      return "Weather";
    case season:
      return "Season";
    case next_hour:
      return "Next hour";
    case freeze_time:
      return "Freeze time";
    case run_time:
      return "Run time";
    case mountains:
      return "Mountains";
    case forests:
      return "Forests";
    case snow:
      return "Snow";
    case lakes:
      return "Lakes";
    case coast:
      return "Coast";
    case layout_seed:
      return "Layout";
    case places:
      return "Places";
    case town:
      return "Town";
    case grove:
      return "Grove";
    case peak:
      return "Peak";
    case pond:
      return "Lake";
    case crater:
      return "Crater lake";
    case undo:
      return "Undo";
    case defaults:
      return "Reset";
    case create_world:
      return "Create";
    case new_world:
      return "New world";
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
      return "Air & sea";
    case places:
      return "Places";
    case gear:
      return "Equipment";
    case shortcuts:
      return "Adventure";
    case interact:
      return "Interact";
    case menu:
      return "Moppe";
    case world:
      return "My world";
    case landscape:
      return "New world";
    case sites:
      return "Places";
    case guide:
      return "Controls";
    case confirm:
      return "Confirm";
    }
    return "";
  }

  ActionWheel::Layout ActionWheel::layout (points_t w, points_t h) const {
    if (outings ()) {
      auto dial = shared::ActionWheel::layout (w, h, Style::centred);
      if (h > w) {
        dial.y = .25f * h;
        dial.radius = std::min (dial.radius, .22f * h);
      } else {
        dial.x = .245f * w;
        dial.radius = std::min (dial.radius, .218f * w);
      }
      return dial;
    }
    auto style = Style::centred;
    if (m_page == interact && m_sheet->form != ActionSheet::Form::kit)
      style = Style::nearby;
    else if (m_page == gear || (m_page == interact && count () == 2))
      style = Style::overhead;
    return shared::ActionWheel::layout (w, h, style);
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
    m_pad = pad;
    shared::ActionWheel::offer (int (sheet->options.size ()), sheet->focus);
    m_sheet = std::move (sheet);
    m_page = interact;
  }

  void ActionWheel::main_menu (bool pad, std::optional<WorldSettings> solo) {
    *this = {};
    settings = solo;
    set_page (menu);
    m_pad = pad;
  }

  void ActionWheel::adventure_menu (bool driving, bool can_scan) {
    *this = {};
    m_page = shortcuts;
    m_available.driving = driving;
    m_count = can_scan ? 7 : 6;
  }

  bool ActionWheel::navigate (std::optional<WheelAction> choice) {
    if (m_page == menu) {
      if (!choice || choice->kind == WheelAction::resume)
        return false;
      // A shortcut such as N can enter a submenu directly.
      for (int i = 0; i < count (); ++i)
        if (wheel_detail::main_items[i].kind == choice->kind ||
            action (i).kind == choice->kind)
          m_parent = i;
      m_confirm_from_creator = false;
      set_page (choice->kind == WheelAction::controls    ? guide
                : choice->kind == WheelAction::customize ? world
                                                         : confirm);
      // Start on Back, never the destructive action. A held stick
      // must return to the hub before it can move the selection.
      m_index = m_page == guide && m_pad ? gamepad : 0;
    } else if (m_page == world && choice &&
               choice->kind == WheelAction::new_world) {
      set_page (landscape);
      m_index = 0;
    } else if (m_page == landscape) {
      if (!choice || choice->kind == WheelAction::back) {
        set_page (world);
        m_index = 2;
      } else if (choice->kind == WheelAction::create_world) {
        m_confirm_from_creator = true;
        set_page (confirm);
        m_index = 0;
      } else if (choice->kind == WheelAction::layout_seed) {
        settings->fresh = !settings->fresh;
      } else if (choice->kind == WheelAction::places) {
        set_page (sites);
        m_index = 0;
      } else {
        auto& level =
          settings->landscape.levels.at (choice->kind - WheelAction::mountains);
        level = static_cast<Landscape::Level> ((level + 1) % 3);
      }
    } else if (m_page == sites) {
      auto& pins = settings->landscape.pins;
      if (!choice || choice->kind == WheelAction::back) {
        set_page (landscape);
        m_index = 7;
      } else if (choice->kind == WheelAction::undo) {
        if (!pins.empty ())
          pins.pop_back ();
      } else if (choice->kind == WheelAction::defaults) {
        pins.clear ();
      } else if (pins.size () < Landscape::capacity) {
        placing =
          static_cast<Landscape::Site> (choice->kind - WheelAction::town);
      }
    } else if (m_page == confirm && m_confirm_from_creator &&
               (!choice || choice->kind == WheelAction::back)) {
      set_page (landscape);
      m_index = 4;
    } else if (m_page == guide || m_page == confirm || m_page == world) {
      if (choice && choice->kind != WheelAction::back)
        return false;
      set_page (menu);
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
    if (!open () || m_page != guide || l.em <= points_t {})
      return {};
    if (abs (x - l.x) > (l.portrait ? 10.75f : 20.95f) * l.em ||
        abs (y - l.y) > (l.portrait ? 20.95f : 12.125f) * l.em)
      return { Hit::outside };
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
    set_page (gear);
    m_gear = choice;
    m_pad = pad;
  }

  void ActionWheel::vehicles (Machine initial, Destinations available) {
    *this = {};
    m_available = available;
    auto add = [&] (bool exists, WheelAction::Kind place) {
      if (exists)
        m_places.emplace_back (place);
    };
    add (available.fukusima, WheelAction::fukusima);
    add (available.kalna, WheelAction::kalna);
    add (available.hola, WheelAction::hola);
    add (available.toboggan, WheelAction::toboggan);
    add (available.sauna, WheelAction::sauna);
    add (available.rally, WheelAction::rally_start);
    add (available.downhill, WheelAction::downhill_start);
    add (available.fire, WheelAction::fire_station);
    add (available.radar, WheelAction::radar_station);
    add (available.airfield, WheelAction::airfield);
    add (true, WheelAction::station);
    add (available.ferry, WheelAction::ferry);
    add (available.lake, WheelAction::lake);
    add (available.ski_run, WheelAction::ski_run);
    add (available.ski_run, WheelAction::cable_car);
    for (int p = 0; p < page_count; ++p) {
      set_page (static_cast<Page> (p));
      for (int i = 0; i < count (); ++i) {
        const auto item = action (i);
        if (item.kind == WheelAction::vehicle && initial == item.machine) {
          m_index = i;
          return;
        }
      }
    }
  }

  void ActionWheel::set_page (Page page) {
    m_page = page;
    m_count = page_size ();
  }

  int ActionWheel::page_size () const {
    if (m_page == world)
      return 5;
    if (m_page == menu)
      return std::size (wheel_detail::main_items);
    if (m_page == guide)
      return chapter_count;
    if (m_page == gear || m_page == confirm)
      return 2;
    if (m_page == landscape || m_page == sites)
      return 8;
    if (m_page == places)
      return int (m_places.size ());
    return int (wheel_detail::pages[m_page].size ());
  }

  const char* ActionWheel::landscape_value (WheelAction item) const {
    if (item.kind == WheelAction::layout_seed)
      return settings->fresh ? "Fresh" : "Current";
    if (item.kind == WheelAction::create_world ||
        item.kind == WheelAction::places)
      return item.name ();
    constexpr const char* names[][3] { { "Natural", "Tall", "Rolling" },
                                       { "Mixed", "Dense", "Sparse" },
                                       { "Alpine", "Winter", "Peaks" },
                                       { "Natural", "Deep", "Shallow" },
                                       { "Natural", "Islands", "Mainland" } };
    const auto feature = item.kind - WheelAction::mountains;
    return names[feature][settings->landscape.levels.at (feature)];
  }

  WheelAction ActionWheel::action (int i) const {
    if (m_page == shortcuts) {
      using enum WheelAction::Kind;
      const WheelAction items[] { m_available.driving ? leave : pack,
                                  rides,
                                  chart,
                                  phone,
                                  pause,
                                  view,
                                  scan };
      return items[i];
    }
    if (m_page == interact)
      return m_sheet ? m_sheet->options.at (i).icon : WheelAction::back;
    if (m_page == menu) {
      const auto item = wheel_detail::main_items[i];
      if (settings && item.kind == WheelAction::new_world)
        return WheelAction::customize;
      return item;
    }
    if (m_page == world) {
      const WheelAction items[] { WheelAction::weather,
                                  WheelAction::next_hour,
                                  WheelAction::new_world,
                                  settings->frozen ? WheelAction::run_time
                                                   : WheelAction::freeze_time,
                                  WheelAction::season };
      return items[i];
    }
    if (m_page == landscape) {
      constexpr WheelAction items[] {
        WheelAction::mountains,   WheelAction::forests,      WheelAction::snow,
        WheelAction::lakes,       WheelAction::create_world, WheelAction::coast,
        WheelAction::layout_seed, WheelAction::places
      };
      return items[i];
    }
    if (m_page == sites) {
      constexpr WheelAction items[] {
        WheelAction::town, WheelAction::grove,   WheelAction::peak,
        WheelAction::pond, WheelAction::back,    WheelAction::crater,
        WheelAction::undo, WheelAction::defaults
      };
      return items[i];
    }
    if (m_page == guide)
      return WheelAction::back;
    if (m_page == confirm)
      return i == 0 ? WheelAction (WheelAction::back)
                    : wheel_detail::main_items[m_parent];
    if (m_page == places)
      return m_places.at (i);
    if (m_page != gear)
      return wheel_detail::pages[m_page][i];
    if (i == 1)
      return WheelAction::pogo;
    return m_gear;
  }

  void ActionWheel::arrow (Arrow direction) {
    using enum Arrow;
    if (!open ())
      return;
    if (reading () || m_page == guide || fleet () || outings ())
      advance (direction == left || direction == up ? -1 : 1);
    else if (m_page == world && direction == down && m_index == 0)
      focus (2); // Keep Down from Weather as the New world shortcut.
    else
      shared::ActionWheel::arrow (direction);
  }

  void ActionWheel::change_page (int step) {
    if (!open () || !fleet ())
      return;
    set_page (static_cast<Page> (
      (static_cast<int> (m_page) + step % page_count + page_count) %
      page_count));
    focus (std::min (m_index, count () - 1));
    m_emphasis = {};
  }

  void ActionWheel::stick (control_signal_t right, control_signal_t up) {
    if (!open ())
      return;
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
    if (!open () || reading () || m_page == guide || r <= points_t {})
      return {};
    if (fleet () && abs (y - layout.tab_y ()) < .18f * r &&
        abs (x - layout.x) < 1.08f * r) {
      for (int p = 0; p < page_count; ++p)
        if (abs (x - layout.tab_x (p)) < .256f * r)
          return { Hit::fleet_tab, p };
      return {};
    }
    if (can_switch () && abs (x - layout.x) < .32f * r &&
        abs (y - layout.y - .152f * r) < .087f * r)
      return { Hit::mode };
    if (auto i = option (layout, x, y, m_page == confirm))
      return { Hit::option, *i };
    if (!layout.contains (x, y))
      return { Hit::outside };
    return {};
  }

  bool ActionWheel::point (Hit target, bool tap) {
    switch (target.kind) {
    case Hit::option:
      m_pad = false;
      focus (target.index);
      return tap;
    case Hit::mode:
      if (tap) {
        toggle_mode ();
        m_pad = false;
      }
      return false;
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
    case Hit::outside:
    case Hit::depart: // The route belongs to the navigator.
      return false;
    }
    return false;
  }

}
