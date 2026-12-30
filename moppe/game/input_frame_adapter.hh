#ifndef MOPPE_GAME_INPUT_FRAME_ADAPTER_HH
#define MOPPE_GAME_INPUT_FRAME_ADAPTER_HH

#include <moppe/game/input_frame.hh>
#include <moppe/platform/platform.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  // A narrow adapter for the callbacks already supplied by platform::Game.
  // It retains held controls until the next tick and emits one-shot actions
  // exactly once.  It is not an input-device framework.
  class InputFrameAdapter {
  public:
    void controls (const platform::ControlState& state) {
      constexpr control_signal_t back = -1.0f * control_signal[one];
      constexpr control_signal_t ahead = 1.0f * control_signal[one];
      constexpr proportion_t none = 0.0f * proportion[one];
      constexpr proportion_t all = 1.0f * proportion[one];
      m_analog.turn = std::clamp (state.steer, back, ahead);
      m_analog.drive = std::clamp (state.drive, back, ahead);
      m_analog.boost = std::clamp (state.boost, none, all);
      m_look_rate_x = std::clamp (state.look_x, back, ahead);
      m_look_rate_y = std::clamp (state.look_y, back, ahead);
    }

    // Pointer movement in points becomes head turn in radians.
    void look (points_t dx, points_t dy) {
      m_look_yaw += 0.0035f * dx.numerical_value_in (display_point) * u::rad;
      m_look_pitch -= 0.0035f * dy.numerical_value_in (display_point) * u::rad;
    }

    void clear_arrows () {
      m_arrows = {};
    }

    bool shift_held () const {
      return m_shift || m_pad_run;
    }

    bool spyglass () const {
      return m_spyglass;
    }

    void point_hand (int side, bool down) {
      if (side == 0 || side == 1)
        m_point_hand[side] = down;
      if (down && waving ())
        signal ();
    }

    bool waving () const {
      return m_wave[0] || m_wave[1];
    }

    // Short, unaccompanied presses still scan or interact. Remember a
    // chord even if all its edges land between two simulation ticks.
    void wave_key (int side) {
      m_wave[side] = true;
      if (m_point_hand[0] || m_point_hand[1])
        signal ();
      else if (m_wave[1 - side])
        m_keys.wave = m_wave;
    }

    bool tapped (int side) {
      const bool tap = m_wave[side] && !m_keys.wave[side];
      m_wave[side] = false;
      if (!waving ())
        m_wave_age = {};
      return tap;
    }

    void clear_hands () {
      m_point_hand = m_wave = m_keys.wave = {};
      m_keys.signal = false;
      m_wave_age = {};
    }

    void key (platform::Key key, bool down, bool pad = false) {
      using platform::Key;
      const control_signal_t value = (down ? 1.0f : 0.0f) * control_signal[one];
      const proportion_t pressed = (down ? 1.0f : 0.0f) * proportion[one];

      if (key == Key::Shift) {
        (pad ? m_pad_run : m_shift) = down;
        return;
      }
      if (key == Key::Control) {
        m_control = down;
        return;
      }
      if (key == Key::O) {
        m_spyglass = down;
        return;
      }

      // E has an activation edge plus held state so deployment can wait for
      // the bike to reach a safe height. It skips the mount-combo state
      // machine.
      if (key == Key::E) {
        if (down && !m_use_held)
          m_use = true;
        m_use_held = down;
        return;
      }
      if (key == Key::Mount) {
        if (down)
          m_toggle_mount = true;
        return;
      }
      if (key == Key::B) {
        if (down)
          m_toggle_pogo = true;
        return;
      }
      if (key == Key::Tab || key == Key::F5) {
        if (down) {
          if (key == Key::Tab)
            record_mount_combo (key);
          m_cycle_camera = true;
        }
        return;
      }

      // The D-pad sends arrow events for menus. Its movement already
      // comes through controls (), independently of keyboard look.
      const bool arrow = key == Key::Left || key == Key::Right ||
                         key == Key::Up || key == Key::Down;
      if (arrow && pad)
        return;
      if (down && !arrow)
        record_mount_combo (key);

      switch (key) {
      case Key::Left:
        m_arrows.left = down;
        break;
      case Key::Right:
        m_arrows.right = down;
        break;
      case Key::Up:
        m_arrows.up = down;
        break;
      case Key::Down:
        m_arrows.down = down;
        break;
      case Key::A:
        m_keys.turn = -value;
        break;
      case Key::D:
        m_keys.turn = value;
        break;
      case Key::W:
        m_keys.drive = value;
        break;
      case Key::S:
        m_keys.drive = -value;
        break;
      case Key::Space:
        m_keys.boost = pressed;
        break;
      case Key::R:
        m_hang_hammock = m_hang_hammock || down;
        m_lean_back = down;
        break;
      case Key::T:
        m_light_fire = m_light_fire || down;
        break;
      case Key::Z:
        m_keys.sit |= down;
        break;
      default:
        break;
      }
    }

    void cinematic_key (platform::Key key, bool down) {
      using platform::Key;
      const control_signal_t value = (down ? 1.0f : 0.0f) * control_signal[one];
      const proportion_t pressed = (down ? 1.0f : 0.0f) * proportion[one];
      switch (key) {
      case Key::Space:
        if (down)
          m_leave_cinematic = true;
        break;
      case Key::Left:
      case Key::A:
        m_keys.turn = -value;
        break;
      case Key::Right:
      case Key::D:
        m_keys.turn = value;
        break;
      case Key::Up:
      case Key::W:
        m_keys.drive = value;
        break;
      case Key::Down:
      case Key::S:
        m_keys.drive = -value;
        break;
      case Key::E:
        m_keys.boost = pressed;
        break;
      default:
        break;
      }
    }

    // The arrows and look stick turn the head at these rates, independent
    // of keyboard repeat and frame rate.
    static constexpr radians_per_second_t look_yaw_rate = 3.2f * u::rad / u::s;
    static constexpr radians_per_second_t look_pitch_rate =
      2.0f * u::rad / u::s;

    InputFrame take_frame (seconds_t dt = seconds_t {}, bool walking = false) {
      InputFrame frame = m_analog;
      const auto axis =
        [] (bool positive, bool negative, control_signal_t stick) {
          return std::clamp (
            input_value (stick) + (positive - negative), -1.f, 1.f);
        };
      m_look_yaw += look_yaw_rate *
                    axis (m_arrows.right, m_arrows.left, m_look_rate_x) * dt;
      m_look_pitch +=
        look_pitch_rate * axis (m_arrows.up, m_arrows.down, m_look_rate_y) * dt;
      if (std::abs (input_value (m_keys.turn)) >
          std::abs (input_value (frame.turn)))
        frame.turn = m_keys.turn;
      if (std::abs (input_value (m_keys.drive)) >
          std::abs (input_value (frame.drive)))
        frame.drive = m_keys.drive;
      frame.boost = std::max (frame.boost, m_keys.boost);
      frame.use = m_use;
      frame.use_held = m_use_held;
      frame.toggle_mount = m_toggle_mount;
      frame.toggle_pogo = m_toggle_pogo;
      frame.cycle_camera = m_cycle_camera;
      frame.leave_cinematic = m_leave_cinematic;
      frame.hang_hammock = m_hang_hammock;
      frame.light_fire = m_light_fire;
      frame.lean_back = m_lean_back;
      frame.look_yaw = m_look_yaw;
      frame.look_pitch = m_look_pitch;
      frame.crouch = walking && m_control;
      frame.run = walking ? !m_control &&
                              (m_pad_run ||
                               (m_shift && m_keys.drive > control_signal_t {}))
                          : shift_held ();
      frame.point_hand = m_point_hand;
      constexpr auto wave_delay = .20f * u::s;
      if (waving ()) {
        m_wave_age += dt;
        if (m_wave_age >= wave_delay)
          m_keys.wave = m_wave;
      }
      frame.wave = m_keys.wave;
      frame.signal = m_keys.signal;
      frame.sit = m_keys.sit;
      m_keys.sit = false;
      for (int i : { 0, 1 })
        m_keys.wave[i] &= m_wave[i];
      m_keys.signal &= m_point_hand[0] || m_point_hand[1];
      if (!waving ())
        m_keys.signal = false;
      m_look_yaw = radians_t {};
      m_look_pitch = radians_t {};
      m_use = false;
      m_toggle_mount = false;
      m_toggle_pogo = false;
      m_cycle_camera = false;
      m_leave_cinematic = false;
      m_hang_hammock = false;
      m_light_fire = false;
      return frame;
    }

    void clear () {
      m_analog = {};
      m_keys = {};
      clear_arrows ();
      m_use = false;
      m_use_held = false;
      m_toggle_mount = false;
      m_toggle_pogo = false;
      m_cycle_camera = false;
      m_leave_cinematic = false;
      m_hang_hammock = false;
      m_light_fire = false;
      m_look_yaw = radians_t {};
      m_look_pitch = radians_t {};
      m_look_rate_x = {};
      m_look_rate_y = {};
      m_shift = m_pad_run = m_control = m_spyglass = false;
      m_lean_back = false;
      clear_hands ();
      m_combo = 0;
    }

  private:
    void signal () {
      m_keys.wave = m_wave;
      m_keys.signal = true;
    }

    void record_mount_combo (platform::Key key) {
      using platform::Key;
      static constexpr Key wanted[] = { Key::Seven, Key::Five, Key::R };
      if (key == wanted[m_combo]) {
        if (++m_combo == 3) {
          m_combo = 0;
          m_toggle_mount = true;
        }
      } else {
        m_combo = key == Key::Seven ? 1 : 0;
      }
    }

    InputFrame m_analog;
    InputFrame m_keys;
    struct Arrows {
      bool left = false, right = false, up = false, down = false;
    } m_arrows;
    bool m_use = false;
    bool m_use_held = false;
    bool m_toggle_mount = false;
    bool m_toggle_pogo = false;
    bool m_cycle_camera = false;
    bool m_leave_cinematic = false;
    bool m_hang_hammock = false;
    bool m_light_fire = false;
    radians_t m_look_yaw {};
    radians_t m_look_pitch {};
    control_signal_t m_look_rate_x {};
    control_signal_t m_look_rate_y {};
    bool m_shift = false, m_pad_run = false, m_control = false;
    bool m_spyglass = false;
    bool m_lean_back = false;
    std::array<bool, 2> m_point_hand {};
    std::array<bool, 2> m_wave {};
    seconds_t m_wave_age {};
    int m_combo = 0;
  };
}

#endif
