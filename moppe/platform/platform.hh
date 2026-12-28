#ifndef MOPPE_PLATFORM_HH
#define MOPPE_PLATFORM_HH

#include <moppe/platform/audio.hh>
#include <moppe/platform/wheel.hh>
#include <moppe/render/renderer.hh>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace moppe {
  namespace platform {
    // Pointer coordinates, a drag, and the safe insets are lengths on the
    // screen in display points (y down): points_t, the HUD's own unit
    // (moppe/gfx/math.hh).
    // The host's monotonic clock: seconds since some moment before the
    // game started, never the wall's time of day.
    inline constexpr struct host_clock_epoch final
        : mp_units::absolute_point_origin<mp_units::isq::time> {
    } host_clock_epoch;
    using host_time_t =
      mp_units::quantity_point<mp_units::si::second, host_clock_epoch, double>;

    // Unified key codes: removes the old ASCII/GLUT_KEY_* numeric
    // collision ('d' == GLUT_KEY_LEFT == 100).  Only keys the game
    // actually uses.
    enum class Key {
      Unknown,
      Left,
      Right,
      Up,
      Down,
      W,
      A,
      S,
      D,
      Space,
      Tab,
      F5,
      Escape,
      Mount,
      Restart,
      Screenshot,
      Record,
      E,
      B,
      C,
      G,
      H,
      J,
      L,
      M,
      N,
      R,
      T,
      Y,
      Q,
      One,
      Two,
      Three,
      Four,
      Five,
      Six,
      Seven,
      Shift,
      Enter,
      Backspace,
      // The key under Esc (`): the cheat menu.
      Cheat,
      I,
      U,
      X,
      Z,
      K,
      Control,
      O,
      CycleCamera
    };

    struct Config {
      std::string title;
      int width = 1280; // ignored when fullscreen
      int height = 800;
      std::optional<int> x;
      std::optional<int> y;
      bool fullscreen = false;
      // Explicit command-line overrides so saved window preferences do not
      // replace --fullscreen, --windowed, or --window-size.
      bool explicit_fullscreen = false;
      bool explicit_size = false;
      // Restore and persist the desktop window's mode, size, and position.
      bool remember_window = false;
      // An automated run: screenshots, captures, and benchmarks.
      bool capture_frames = false;
      frequency_t frame_limit = 0.f * u::Hz;
      bool activate = true; // let automated runs stay behind the active app
      // Materials and render targets must agree from the first draw.
      render::IndirectLight indirect = render::IndirectLight::off;
    };

    // Continuous controls used by touch/gamepad-style platforms.  The
    // driving axes are signed (-1..1); boost is a trigger (0..1).
    struct ControlState {
      control_signal_t steer {};
      control_signal_t drive {};
      proportion_t boost {};
      // How fast to turn the view, -1..1 rightward and upward: a stick
      // held over, as the mouse's pointer_move turns it by distance.
      control_signal_t look_x {};
      control_signal_t look_y {};
      // The D-pad also produces arrow key edges. Menus use those alone.
      bool dpad = false;
    };

    enum class PointerButton { Primary, Secondary, Middle };

    struct CursorPosition {
      points_t x {}, y {};
    };

    // Implemented by the game; driven by the per-OS run loop.
    //
    // Lifecycle: setup() must return quickly -- long world generation
    // belongs on a background thread (platform::async), with render()
    // drawing a loading screen until it finishes.  tick() receives
    // real dt clamped to 0.05 s.  key() edges are autorepeat-filtered;
    // releases are synthesized on focus loss / touch cancellation so
    // held inputs can't stick.  Pointer coordinates and deltas are in
    // y-down view points, matching HUD coordinates.
    class Game {
    public:
      virtual ~Game () {}
      virtual Audio* audio () {
        return nullptr;
      }
      virtual void setup (render::Renderer& r, int w_pts, int h_pts) = 0;
      virtual void resize (int w_pts, int h_pts) {
        (void)w_pts;
        (void)h_pts;
      }
      virtual void tick (seconds_t interval) = 0;
      virtual void render (render::Renderer& r) = 0;
      virtual bool loading () const {
        return false;
      }
      virtual seconds_t loading_interval () const {
        return .2f * u::s;
      }
      virtual void key (Key k, bool down) {
        (void)k;
        (void)down;
      }
      virtual void gamepad_key (Key k, bool down) {
        key (k, down);
      }
      virtual void text_input (const char* utf8) {
        (void)utf8;
      }
      virtual void controls (const ControlState& state) {
        (void)state;
      }
      // Opt in to drawing a screen cursor. Immediately before rendering the
      // host supplies the hotspot, or no position for capture, lost focus,
      // touch and gamepad play. This never generates synthetic motion.
      virtual bool draws_cursor () const {
        return false;
      }
      // Editors drag with primary, hold for secondary, pinch to zoom.
      enum class TouchMode { direct, adventure, chart, dialog, editor };
      virtual TouchMode touch_mode () const {
        return TouchMode::direct;
      }
      virtual void cursor_position (std::optional<CursorPosition>) {}
      virtual void
      pointer_move (points_t x, points_t y, points_t dx, points_t dy) {
        (void)x;
        (void)y;
        (void)dx;
        (void)dy;
      }
      virtual void
      pointer_button (PointerButton button, bool down, points_t x, points_t y) {
        (void)button;
        (void)down;
        (void)x;
        (void)y;
      }
      virtual void
      pointer_scroll (points_t x, points_t y, wheel_travel_t delta) {
        (void)x;
        (void)y;
        (void)delta;
      }
      // The moment a remote-control timeline (input.hh) should keep, for
      // a game that is not stepping by the wall's clock -- one recording
      // itself frame by frame; before the epoch until it wants the
      // timeline to start. Absent, the host keeps the wall's time.
      virtual std::optional<host_time_t> script_seconds () const {
        return std::nullopt;
      }
    };

    // The browser's animation loop outlives main. It owns the game until
    // the last frame and closes the audio stream before destroying it.
#ifdef __EMSCRIPTEN__
    int run (std::unique_ptr<Game> game, const Config& config);
#else
    int run (Game& game, const Config& config);
    inline int run (std::unique_ptr<Game> game, const Config& config) {
      return run (*game, config);
    }
#endif

    // Ask the run loop to quit (no-op on iOS, where apps don't exit).
    void request_quit ();

    // Updates desktop window chrome without touching the rendered drawable.
    // No-op on platforms without a titled window.
    void set_window_title (const std::string& title);

    // Hides the pointer and keeps it from leaving the window, so pointer
    // movement turns a free camera without a button held. No-op on
    // platforms without a pointer.
    void set_pointer_captured (bool captured);

    // Turns UTF-8 text entry on or off (for typing a multiplayer address or
    // room). No-op on platforms without a text-input host.
    void set_text_input (bool active);

    // Resolve an asset-relative path ("textures/grass3.tga") to an
    // absolute path: the app bundle on Apple platforms, or the
    // executable/source directory for loose development builds.
    std::string asset_path (const std::string& relative);

    // Probe the package without unpacking a large embedded asset.
    bool has_asset (const std::string& relative);

    // Stable for one linked executable and different when any byte of that
    // executable changes. Cache paths live in the platform's user cache root.
    std::string executable_build_id ();
    std::string cache_path (const std::string& relative);

    // Monotonic time; never wall-clock.
    host_time_t now ();

    // The host clock's moment `seconds` after its epoch, for hosts that
    // read the OS's clock.
    inline host_time_t host_time (double seconds) {
      return host_clock_epoch + seconds * mp_units::si::second;
    }

    // Screen areas covered by notches / home indicators, in points.
    // Zero on macOS.  The HUD and touch zones stay inside these.
    struct Insets {
      points_t left {}, top {}, right {}, bottom {};
    };
    Insets safe_insets ();

    // Speak a phrase, asynchronously and best-effort.
    void say (const std::string& phrase);

    // Run work on a background (user-initiated QoS) queue, then call done on
    // the main/render thread.  The platform retains context through done(),
    // so a caller can make its raw callback context shutdown-safe.
    void async (void (*work) (void*),
                void (*done) (void*),
                std::shared_ptr<void> context);
  }
}

#endif
