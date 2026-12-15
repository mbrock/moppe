#ifndef MOPPE_GAME_ACTION_WHEEL_HH
#define MOPPE_GAME_ACTION_WHEEL_HH

#include <moppe/game/machine.hh>

#include <array>

namespace moppe::game {
  // A wedge can name a machine in the fleet or an action on foot.
  // Neither the layout nor its input handling performs that action.
  struct WheelAction {
    enum Kind { vehicle, skates, boots, pogo, station, ferry, lake } kind;
    Machine machine = Machine::bike;
    constexpr WheelAction (Kind k) : kind (k) {}
    constexpr WheelAction (Machine m) : kind (vehicle), machine (m) {}
    const char* name () const;
  };

  class ActionWheel {
  public:
    enum Page { road, work, travel, gear };
    struct Layout {
      points_t x, y, radius;
      points_t tab_x (int i) const {
        return x + (i - 1) * 0.73f * radius;
      }
      points_t tab_y () const {
        return y - radius * 1.17f;
      }
    };
    static Layout layout (points_t width, points_t height);
    static const char* title (Page page);
    static constexpr int page_count = 3;

    void equipment (bool skating, bool pad = false);
    struct Destinations {
      bool ferry = false;
      bool lake = false;
    };
    void vehicles (Machine initial, Destinations available);
    void close () {
      m_open = false;
    }
    bool open () const {
      return m_open;
    }
    bool controller () const {
      return m_pad;
    }
    void controller (bool pad) {
      m_pad = pad;
    }
    Page page () const {
      return m_page;
    }
    int count () const;
    int index () const {
      return m_index;
    }
    WheelAction action (int i) const;
    WheelAction selected () const {
      return action (m_index);
    }
    // HUD angles turn counterclockwise, zero at three o'clock.
    radians_t angle (int i) const;
    void advance (int step);
    void change_page (int step);
    void stick (control_signal_t right, control_signal_t up);
    // Hover selects. A tap inside the ring confirms the highlighted
    // action. A tap on a tab switches group without taking a vehicle.
    bool point (const Layout& layout, points_t x, points_t y, bool tap);
    void tick (seconds_t dt);
    proportion_t emphasis () const {
      return m_emphasis;
    }

  private:
    void focus (int i);
    void aim (radians_t direction, radians_t margin);

    bool m_open = false;
    bool m_pad = false;
    Destinations m_available;
    bool m_skating = false;
    bool m_armed = false;
    Page m_page = road;
    int m_index = 0;
    proportion_t m_emphasis {};
  };
}

#endif
