#ifndef MOPPE_PLATFORM_INPUT_HH
#define MOPPE_PLATFORM_INPUT_HH

// Input every host shares: the gamepad's mapping onto the game, the keys
// by name, and the remote-control file that scripts and agents drive the
// game with. Hosts read their devices; these turn the readings into the
// Game's controls and key edges the same way everywhere.

#include <moppe/platform/platform.hh>

#include <filesystem>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace moppe::platform {
  // One reading of a gamepad in the Xbox layout. Sticks run -1..1 with y up,
  // before any dead zone; the trigger runs 0..1.
  struct GamepadReading {
    control_signal_t left_x {}, left_y {};
    control_signal_t right_x {}, right_y {};
    proportion_t left_trigger {}, right_trigger {};
    bool a = false, b = false, x = false, y = false;
    bool left_shoulder = false, right_shoulder = false;
    bool dpad_left = false, dpad_right = false;
    bool dpad_up = false, dpad_down = false;
    bool left_click = false, right_click = false;
    bool menu = false, view = false;
  };

  // A stick axis past its dead zone, rescaled so the edge of the dead zone
  // reads zero and full travel one.
  control_signal_t stick_axis (control_signal_t value);

  // The right stick's deflection as a look rate: a round dead zone, so a
  // push straight up does not leak sideways, and a curve that keeps small
  // deflections fine for aiming and full ones quick for turning around.
  void look_axes (control_signal_t x,
                  control_signal_t y,
                  control_signal_t& look_x,
                  control_signal_t& look_y);

  // The gamepad as every host reads one: the left stick (or the D-pad)
  // drives and steers, the right stick looks around, the right trigger
  // boosts and the left one holds Shift (runs, or skids the bikes); A
  // deploys the glider or restarts, B mounts, X cycles the camera, Y
  // boosts or flares, the left shoulder hangs the hammock and the right
  // lights the fire. Stick clicks choose equipment and vehicles. The D-pad
  // also presses the arrow keys for menus. View toggles the adventure
  // cursor on SDL hosts, with the game interpreting buttons by context.
  class GamepadMapper {
  public:
    explicit GamepadMapper (Game& game) : m_game (game) {}

    // Presses and releases the buttons' keys and returns the controls the
    // sticks and triggers ask for; the host gives them to the game.
    ControlState map (const GamepadReading& reading);
    // A controller that disappears lets go of everything it held.
    void release ();

  private:
    void edge (int index, bool down);

    Game& m_game;
    static constexpr Key gamepad_keys[] = {
      Key::E,     Key::Restart, Key::Mount, Key::Tab,   Key::Left,
      Key::Right, Key::Up,      Key::Down,  Key::Space, Key::R,
      Key::T,     Key::Shift,   Key::B,     Key::Cheat, Key::Escape,
      Key::L
    };
    bool m_buttons[std::size (gamepad_keys)] {};
  };

  // A Key by the name a Mac keyboard gives it ("Space", "F", "1"), or
  // Key::Unknown.
  Key key_named (const std::string& name);

  // Something the player can do just now, and the key that does it: the
  // prompt's words, and beside it what needs no prompt at a keyboard
  // (jumping, stepping off, dousing the fire).
  struct Offer {
    Key key = Key::Unknown;
    std::string action;
  };

  // Whether the page has put its touch controls over the canvas.
  // Read at launch and again when a finger takes over from the mouse.
  bool touch_controls ();

  // Tells the host what there is to do, each frame. A host that draws its
  // own buttons for them -- a phone's page (web/touch.js) -- answers true,
  // and the HUD then leaves the keyed prompts to it.
  bool offer_actions (const std::vector<Offer>& offers);

  // The key a touch button stands for, by the character the page knows it
  // by, and back: letters as key_named has them, a space, a tab, and '^'
  // for Shift.
  Key touch_key (int character);
  int touch_character (Key key);

  // The game driven from a file, rewritten whole by a script or agent
  // (tools/xbox-control on the console). It starts with "seq N" and is
  // read once per new N; its commands form a timeline from the moment it
  // arrives:
  //
  //   tap KEY             press and release (KEY as on a Mac keyboard)
  //   hold KEY SECONDS    press, release after SECONDS
  //   down KEY / up KEY   press or release
  //   stick STEER DRIVE BOOST   analog controls, held until changed;
  //                       "stick off" gives them back to the gamepad
  //   pad LX LY RX RY [buttons]  hold a raw pad reading, e.g. view or a
  //                              "pad off" releases buttons and sticks
  //   point X Y / click X Y      hover or click in interface points
  //   press X Y / release X Y    begin or end a held primary click
  //                             append right or middle to change the
  //                             button for a press, release or click
  //   scroll X Y TICKS    roll the wheel at the given interface point
  //   look DX DY          turn the view as a mouse would, in points
  //   text WORDS          enter UTF-8 text in the current field
  //   wait SECONDS        later commands start that much later
  //   env NAME VALUE      sets a moppe::environment switch (VALUE "-"
  //                       clears it), e.g. renderer probes
  //
  // Each command is logged as it runs.
  class RemoteControl {
  public:
    RemoteControl (Game& game, std::string path)
        : m_game (game), m_path (std::move (path)) {}

    // The analog controls the remote holds, if it holds them.
    const ControlState* controls () const {
      return m_stick ? &m_controls : nullptr;
    }

    // Reads the file now and then and runs what is due at `now`.
    void poll (host_time_t now);

    // Only an absolute command stages a cursor. The host keeps this
    // position until the real mouse takes over, even on a headless capture.
    std::optional<CursorPosition> take_cursor () {
      auto at = m_cursor;
      m_cursor.reset ();
      return at;
    }

  private:
    void read (host_time_t now);
    void schedule (const std::string& verb,
                   std::istringstream& words,
                   const std::string& line,
                   host_time_t& at);

    Game& m_game;
    GamepadMapper m_pad { m_game };
    std::string m_path;
    std::filesystem::file_time_type m_stamp {};
    long long m_sequence = -1;
    host_time_t m_next_check = host_time (0.0);
    std::multimap<host_time_t, std::function<void ()>> m_timeline;
    bool m_stick = false;
    ControlState m_controls {};
    std::optional<CursorPosition> m_cursor;
  };
}

#endif
