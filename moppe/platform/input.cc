#include <moppe/environment.hh>
#include <moppe/platform/input.hh>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

namespace moppe::platform {
  namespace {
    using mp_units::one;

    constexpr control_signal_t signal (float value) {
      return value * control_signal[one];
    }

  }

  control_signal_t stick_axis (control_signal_t value) {
    if (!std::isfinite (value.numerical_value_in (one)))
      return {};
    constexpr control_signal_t dead_zone = signal (0.12f);
    constexpr control_signal_t full = signal (1.0f);
    const control_signal_t magnitude = abs (value);
    if (magnitude <= dead_zone)
      return {};
    const proportion_t travel =
      std::min (1.0f,
                ((magnitude - dead_zone) / (full - dead_zone))
                  .numerical_value_in (one)) *
      proportion[one];
    return signal (std::copysign (travel.numerical_value_in (one),
                                  value.numerical_value_in (one)));
  }

  void look_axes (control_signal_t x,
                  control_signal_t y,
                  control_signal_t& look_x,
                  control_signal_t& look_y) {
    constexpr control_signal_t dead_zone = signal (0.15f);
    constexpr control_signal_t full = signal (1.0f);
    look_x = look_y = {};
    if (!std::isfinite (x.numerical_value_in (one)) ||
        !std::isfinite (y.numerical_value_in (one)))
      return;
    // The deflection's size, as the stick's own axes measure it.
    const control_signal_t magnitude =
      signal (std::sqrt ((x * x + y * y).numerical_value_in (one)));
    if (magnitude <= dead_zone)
      return;
    const float travel = std::min (
      1.0f,
      ((magnitude - dead_zone) / (full - dead_zone)).numerical_value_in (one));
    const control_signal_t rate =
      signal (travel * (0.25f + 0.75f * travel * travel));
    look_x = signal ((x / magnitude * rate).numerical_value_in (one));
    look_y = signal ((y / magnitude * rate).numerical_value_in (one));
  }

  ControlState GamepadMapper::map (const GamepadReading& r) {
    const control_signal_t dpad_x =
      signal ((r.dpad_right ? 1.0f : 0) - (r.dpad_left ? 1.0f : 0));
    const control_signal_t dpad_y =
      signal ((r.dpad_up ? 1.0f : 0) - (r.dpad_down ? 1.0f : 0));
    const control_signal_t stick_x = stick_axis (r.left_x);
    const control_signal_t stick_y = stick_axis (r.left_y);
    ControlState controls;
    controls.dpad = r.dpad_left || r.dpad_right || r.dpad_up || r.dpad_down;
    controls.steer = stick_x != control_signal_t {} ? stick_x : dpad_x;
    controls.drive = stick_y != control_signal_t {} ? stick_y : dpad_y;
    constexpr proportion_t none = 0.0f * proportion[one];
    constexpr proportion_t all = 1.0f * proportion[one];
    const proportion_t trigger =
      std::isfinite (r.right_trigger.numerical_value_in (one))
        ? std::clamp (r.right_trigger, none, all)
        : none;
    controls.boost = std::max (trigger, r.y ? all : none);
    look_axes (r.right_x, r.right_y, controls.look_x, controls.look_y);
    edge (0, r.a);
    edge (1, r.a);
    edge (2, r.b);
    edge (3, r.x);
    edge (4, r.dpad_left);
    edge (5, r.dpad_right);
    edge (6, r.dpad_up);
    edge (7, r.dpad_down);
    edge (8, r.y);
    edge (9, r.left_shoulder);
    edge (10, r.right_shoulder);
    edge (11, r.left_trigger > 0.4f * proportion[one]);
    edge (12, r.left_click);
    edge (13, r.right_click);
    edge (14, r.menu);
    edge (15, r.view);
    return controls;
  }

  void GamepadMapper::release () {

    for (std::size_t i = 0; i < std::size (m_buttons); ++i)
      if (m_buttons[i]) {
        m_game.gamepad_key (gamepad_keys[i], false);
        m_buttons[i] = false;
      }
    m_game.controls ({});
  }

  void GamepadMapper::edge (int index, bool down) {
    if (m_buttons[index] == down)
      return;
    m_buttons[index] = down;
    m_game.gamepad_key (gamepad_keys[index], down);
  }

  Key key_named (const std::string& name) {
    static const std::map<std::string, Key> keys {
      { "Left", Key::Left },
      { "Right", Key::Right },
      { "Up", Key::Up },
      { "Down", Key::Down },
      { "W", Key::W },
      { "A", Key::A },
      { "S", Key::S },
      { "D", Key::D },
      { "Space", Key::Space },
      { "Tab", Key::Tab },
      { "F5", Key::F5 },
      { "Escape", Key::Escape },
      { "Mount", Key::Mount },
      { "F", Key::Mount },
      { "Restart", Key::Restart },
      { "E", Key::E },
      { "B", Key::B },
      { "C", Key::C },
      { "G", Key::G },
      { "H", Key::H },
      { "J", Key::J },
      { "K", Key::K },
      { "L", Key::L },
      { "I", Key::I },
      { "U", Key::U },
      { "X", Key::X },
      { "Z", Key::Z },
      { "M", Key::M },
      { "N", Key::N },
      { "O", Key::O },
      { "R", Key::R },
      { "T", Key::T },
      { "Y", Key::Y },
      { "Q", Key::Q },
      { "1", Key::One },
      { "2", Key::Two },
      { "3", Key::Three },
      { "4", Key::Four },
      { "5", Key::Five },
      { "6", Key::Six },
      { "7", Key::Seven },
      { "Shift", Key::Shift },
      { "Ctrl", Key::Control },
      { "Control", Key::Control },
      { "Enter", Key::Enter },
      { "Backspace", Key::Backspace },
      { "P", Key::Screenshot },
      { "V", Key::Record },
      { "`", Key::Cheat },
      { "§", Key::Cheat },
    };
    const auto found = keys.find (name);
    return found == keys.end () ? Key::Unknown : found->second;
  }

  Key touch_key (int character) {
    switch (character) {
    case ' ':
      return Key::Space;
    case '\t':
      return Key::Tab;
    case 27:
      return Key::Escape;
    case '^':
      return Key::Shift;
    default:
      return key_named (std::string (1, char (character)));
    }
  }

  int touch_character (Key key) {
    switch (key) {
    case Key::Space:
      return ' ';
    case Key::Tab:
      return '\t';
    case Key::Escape:
      return 27;
    case Key::Cheat:
      return '`';
    case Key::Shift:
      return '^';
    case Key::Mount:
      return 'F';
    case Key::E:
      return 'E';
    case Key::B:
      return 'B';
    case Key::C:
      return 'C';
    case Key::Q:
      return 'Q';
    case Key::R:
      return 'R';
    case Key::T:
      return 'T';
    default:
      return 0;
    }
  }

#if !defined(__APPLE__) || !TARGET_OS_IOS
  bool offer_actions (const std::vector<Offer>& offers) {
#ifdef __EMSCRIPTEN__
    // One line an offer, its key's character and its words; the page hears
    // of them only when they change.
    static std::string told = "\n";
    std::string lines;
    for (const Offer& offer : offers)
      if (const int character = touch_character (offer.key))
        lines += std::to_string (character) + ' ' + offer.action + '\n';
    if (lines != told) {
      told = lines;
      EM_ASM ({ Module['moppeOffers'](UTF8ToString ($0)); }, lines.c_str ());
    }
#else
    (void)offers;
#endif
    return touch_controls ();
  }

  bool touch_controls () {
#ifdef __EMSCRIPTEN__
    return EM_ASM_INT ({ return Module['moppeTouching'] ? 1 : 0; }) != 0;
#else
    return false;
#endif
  }
#endif

  void RemoteControl::poll (host_time_t now) {
    if (now >= m_next_check) {
      m_next_check = now + 0.2 * mp_units::si::second;
      read (now);
    }
    while (!m_timeline.empty () && m_timeline.begin ()->first <= now) {
      auto event = m_timeline.begin ();
      event->second ();
      m_timeline.erase (event);
    }
  }

  void RemoteControl::read (host_time_t now) {
    std::error_code error;
    const auto stamp = std::filesystem::last_write_time (m_path, error);
    if (error || stamp == m_stamp)
      return;
    m_stamp = stamp;
    std::ifstream input (m_path);
    std::string word;
    long long sequence = -1;
    if (!(input >> word) || word != "seq" || !(input >> sequence) ||
        sequence == m_sequence)
      return;
    m_sequence = sequence;
    std::cerr << "moppe: control " << sequence << std::endl;
    host_time_t at = now;
    std::string line;
    std::getline (input, line);
    while (std::getline (input, line)) {
      std::istringstream words (line);
      std::string verb;
      if (!(words >> verb) || verb[0] == '#')
        continue;
      schedule (verb, words, line, at);
    }
  }

  void RemoteControl::schedule (const std::string& verb,
                                std::istringstream& words,
                                const std::string& line,
                                host_time_t& at) {
    using mp_units::si::second;
    auto later = [&] (host_time_t when, std::function<void ()> action) {
      m_timeline.emplace (when, [line, action] {
        std::cerr << "moppe: remote " << line << std::endl;
        action ();
      });
    };
    const auto read_axis =
      [] (std::istream& in) -> std::optional<control_signal_t> {
      if (float raw = 0; in >> raw && std::isfinite (raw))
        return signal (std::clamp (raw, -1.0f, 1.0f));
      return std::nullopt;
    };
    std::string name;
    // Read off the line as written, then a duration.
    double seconds = 0;
    if (verb == "wait" && words >> seconds) {
      if (std::isfinite (seconds) && seconds > 0.0)
        at += seconds * second;
    } else if ((verb == "tap" || verb == "down" || verb == "up" ||
                verb == "hold") &&
               words >> name && key_named (name) != Key::Unknown) {
      const Key key = key_named (name);
      if (verb == "hold" &&
          (!(words >> seconds) || !std::isfinite (seconds) || seconds < 0.0))
        seconds = 0.5;
      if (verb != "up")
        later (at, [this, key] { m_game.key (key, true); });
      if (verb == "tap" || verb == "hold")
        m_timeline.emplace (at + (verb == "tap" ? 0.1 : seconds) * second,
                            [this, key] { m_game.key (key, false); });
      else if (verb == "up")
        later (at, [this, key] { m_game.key (key, false); });
    } else if (verb == "pad") {
      if (!(words >> name))
        return;
      if (name == "off") {
        later (at, [this] {
          m_pad.release ();
          m_stick = false;
        });
        return;
      }
      GamepadReading pad;
      std::istringstream first (name);
      for (auto* axis :
           { &pad.left_x, &pad.left_y, &pad.right_x, &pad.right_y }) {
        const auto value = read_axis (axis == &pad.left_x ? first : words);
        if (!value)
          return;
        *axis = *value;
      }
      while (words >> name) {
        if (name == "view")
          pad.view = true;
        else if (name == "a")
          pad.a = true;
        else if (name == "b")
          pad.b = true;
        else if (name == "x")
          pad.x = true;
        else if (name == "y")
          pad.y = true;
        else if (name == "lb")
          pad.left_shoulder = true;
        else if (name == "rb")
          pad.right_shoulder = true;
        else
          return;
      }
      later (at, [this, pad] {
        m_stick = true;
        m_controls = m_pad.map (pad);
      });
    } else if (verb == "stick") {
      ControlState c;
      std::string first;
      if (!(words >> first))
        return;
      const bool off = first == "off";
      if (!off) {
        std::istringstream parse (first);
        const auto steer = read_axis (parse);
        if (!steer)
          return;
        c.steer = *steer;
        if (const auto drive = read_axis (words))
          c.drive = *drive;
        if (const auto boost = read_axis (words))
          c.boost = std::clamp (boost->numerical_value_in (one), 0.0f, 1.0f) *
                    proportion[one];
      }
      later (at, [this, c, off] {
        m_stick = !off;
        m_controls = c;
        if (off)
          m_game.controls ({});
      });
    } else if (verb == "text") {
      std::string input;
      if (std::getline (words >> std::ws, input) && !input.empty ())
        later (at, [this, input] { m_game.text_input (input.c_str ()); });
    } else if (verb == "env" && words >> name) {
      std::string value;
      words >> value;
      later (at, [name, value] {
        moppe::set_environment (name.c_str (),
                                value == "-" ? nullptr : value.c_str ());
      });
    } else if (verb == "point" || verb == "click" || verb == "press" ||
               verb == "release" || verb == "look" || verb == "scroll") {
      // A click on a caption and a held target moving across the
      // terrain both arrive in the same display points.
      const auto read = [&] (auto& quantity) {
        auto& value = quantity.numerical_value_ref_in (quantity.unit);
        return (words >> value) && std::isfinite (value);
      };
      points_t x {}, y {};
      if (!read (x) || !read (y))
        return;
      if (verb == "scroll") {
        wheel_travel_t delta {};
        if (!read (delta))
          return;
        later (at, [this, x, y, delta] {
          m_cursor = CursorPosition { x, y };
          m_game.pointer_scroll (x, y, delta);
        });
        return;
      }
      PointerButton button = PointerButton::Primary;
      if (verb != "look" && verb != "point" && words >> name) {
        if (name == "right")
          button = PointerButton::Secondary;
        else if (name == "middle")
          button = PointerButton::Middle;
        else if (name != "left" && !name.starts_with ('#'))
          return;
      }
      later (at, [this, verb, x, y, button] {
        if (verb == "look") {
          m_game.pointer_move ({}, {}, x, y);
          return;
        }
        m_cursor = CursorPosition { x, y };
        m_game.pointer_move (x, y, {}, {});
        if (verb == "click" || verb == "press")
          m_game.pointer_button (button, true, x, y);
        if (verb == "click" || verb == "release")
          m_game.pointer_button (button, false, x, y);
      });
    } else {
      std::cerr << "moppe: remote cannot " << line << std::endl;
    }
  }
}
