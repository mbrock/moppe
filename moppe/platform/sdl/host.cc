// The game in an SDL3 window, on every desktop SDL carries and in the
// browser, where the window is the page's canvas: the NHAL renderer draws
// into the window through the platform's device (sdl.hh), and the keyboard,
// mouse, and first gamepad drive the game. The window is sized in points;
// the drawable is its pixels.

#include <moppe/environment.hh>
#include <moppe/platform/frame_clock.hh>
#include <moppe/platform/input.hh>
#include <moppe/platform/platform.hh>
#include <moppe/platform/sdl/cursor.hh>
#ifdef MOPPE_VOICE_EDIT
#include <moppe/platform/sdl/live_edit.hh>
#endif
#include <moppe/platform/sdl/sdl.hh>
#include <moppe/platform/sdl/voice.hh>
#include <moppe/platform/sdl/window_size.hh>
#include <moppe/platform/sdl/window_state.hh>
#include <moppe/profile.hh>
#include <moppe/renderer/nhal_renderer.hh>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>

#include <SDL3/SDL.h>

#ifdef FTLC_LIVE_DIR
#include <live/host.hh>
#endif

#ifdef MOPPE_PROFILE_ALLOCATIONS
#include <nxtrt/alloc_trace.hpp>
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifdef MOPPE_SPARKLE
extern "C" void game_updates_start (void (*quit_game) (void));
#endif

namespace {
  using moppe::platform::Audio;
  using moppe::platform::ControlState;
  using moppe::platform::Game;
  using moppe::platform::Key;
  using moppe::platform::PointerButton;
  using moppe::platform::RemoteControl;

  std::atomic<bool> quitting = false;
  SDL_Window* active_window = nullptr;
  bool text_input_active = false;

  void SDLCALL play_audio (void* source,
                           SDL_AudioStream* stream,
                           int needed,
                           int) {
    Audio::Stereo frames[512];
    constexpr int stride = sizeof (Audio::Stereo);
    while (needed > 0) {
      const int count =
        std::min (int (std::size (frames)), (needed + stride - 1) / stride);
      static_cast<Audio*> (source)->mix ({ frames, std::size_t (count) });
      const int bytes = count * stride;
      if (!SDL_PutAudioStreamData (stream, frames, bytes))
        break;
      needed -= bytes;
    }
  }

  // The game the page's touch controls drive (below), once it is set up,
  // and whether a thumb is on their stick, which then outranks a gamepad.
  Game* touched_game = nullptr;
  bool touch_stick_held = false;

  // The game's keys. The left hand's cluster goes by where the QWERTY
  // W, A, S, D, E, and F keys sit, so it stays under the hand on any
  // layout; the rest go by what the key types, so their letters follow
  // the layout.
  Key map_key (const SDL_KeyboardEvent& key) {
    switch (key.scancode) {
    case SDL_SCANCODE_W:
      return Key::W;
    case SDL_SCANCODE_A:
      return Key::A;
    case SDL_SCANCODE_S:
      return Key::S;
    case SDL_SCANCODE_D:
      return Key::D;
    case SDL_SCANCODE_E:
      return Key::E;
    case SDL_SCANCODE_F:
      return Key::Mount;
    case SDL_SCANCODE_LEFT:
      return Key::Left;
    case SDL_SCANCODE_RIGHT:
      return Key::Right;
    case SDL_SCANCODE_UP:
      return Key::Up;
    case SDL_SCANCODE_DOWN:
      return Key::Down;
    case SDL_SCANCODE_TAB:
      return Key::Tab;
    case SDL_SCANCODE_F5:
      return Key::F5;
    case SDL_SCANCODE_SPACE:
      return Key::Space;
    case SDL_SCANCODE_ESCAPE:
      return Key::Escape;
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
      return Key::Shift;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
      return Key::Control;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
      return Key::Enter;
    case SDL_SCANCODE_BACKSPACE:
      return Key::Backspace;
    case SDL_SCANCODE_GRAVE:
      return Key::Cheat;
    default:
      break;
    }
    switch (key.key) {
    case 0x00a7: // §, including ISO layouts where the scancode differs.
      return Key::Cheat;
    case SDLK_P:
      return Key::Screenshot;
    case SDLK_V:
      return Key::Record;
    case SDLK_B:
      return Key::B;
    case SDLK_C:
      return Key::C;
    case SDLK_G:
      return Key::G;
    case SDLK_H:
      return Key::H;
    case SDLK_J:
      return Key::J;
    case SDLK_L:
      return Key::L;
    case SDLK_M:
      return Key::M;
    case SDLK_N:
      return Key::N;
    case SDLK_O:
      return Key::O;
    case SDLK_R:
      return Key::R;
    case SDLK_T:
      return Key::T;
    case SDLK_I:
      return Key::I;
    case SDLK_U:
      return Key::U;
    case SDLK_X:
      return Key::X;
    case SDLK_Z:
      return Key::Z;
    case SDLK_K:
      return Key::K;
    case SDLK_Y:
      return Key::Y;
    case SDLK_Q:
      return Key::Q;
    case SDLK_1:
      return Key::One;
    case SDLK_2:
      return Key::Two;
    case SDLK_3:
      return Key::Three;
    case SDLK_4:
      return Key::Four;
    case SDLK_5:
      return Key::Five;
    case SDLK_6:
      return Key::Six;
    case SDLK_7:
      return Key::Seven;
    default:
      return Key::Unknown;
    }
  }

  // The first gamepad, read into the shared mapping (input.hh).
  class Pad {
  public:
    explicit Pad (Game& game) : m_mapper (game) {}

    ~Pad () {
      if (m_pad)
        SDL_CloseGamepad (m_pad);
    }

    void added (SDL_JoystickID id) {
      if (m_pad)
        return;
      m_pad = SDL_OpenGamepad (id);
      if (const char* name = m_pad ? SDL_GetGamepadName (m_pad) : nullptr)
        std::cerr << "moppe: gamepad connected: " << name << std::endl;
    }

    void removed (SDL_JoystickID id) {
      if (!m_pad || SDL_GetGamepadID (m_pad) != id)
        return;
#ifdef MOPPE_VOICE_EDIT
      m_view_tap = m_chord = false;
      if (auto* edit = moppe::platform::live_edit)
        edit->talk = edit->undo = edit->toggle = edit->save = false;
#endif
      m_mapper.release ();
      SDL_CloseGamepad (m_pad);
      m_pad = nullptr;
    }

    bool connected () const {
      return m_pad != nullptr;
    }

    SDL_Gamepad* device () const {
      return m_pad;
    }

    // The controls the sticks and triggers ask for, after pressing and
    // releasing the buttons' keys.
    moppe::platform::ControlState poll () {
      if (!m_pad)
        return {};
      auto held = [&] (SDL_GamepadButton b) {
        return SDL_GetGamepadButton (m_pad, b);
      };
      auto axis = [&] (SDL_GamepadAxis a) {
        return std::clamp (
          float (SDL_GetGamepadAxis (m_pad, a)) / 32767.0f, -1.0f, 1.0f);
      };
      moppe::platform::GamepadReading r;
      r.left_x =
        axis (SDL_GAMEPAD_AXIS_LEFTX) * moppe::control_signal[mp_units::one];
      // SDL's sticks point down for positive y; driving forward is up.
      r.left_y =
        -axis (SDL_GAMEPAD_AXIS_LEFTY) * moppe::control_signal[mp_units::one];
      r.right_x =
        axis (SDL_GAMEPAD_AXIS_RIGHTX) * moppe::control_signal[mp_units::one];
      r.right_y =
        -axis (SDL_GAMEPAD_AXIS_RIGHTY) * moppe::control_signal[mp_units::one];
      r.left_trigger =
        axis (SDL_GAMEPAD_AXIS_LEFT_TRIGGER) * moppe::proportion[mp_units::one];
      r.right_trigger = axis (SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) *
                        moppe::proportion[mp_units::one];
      r.a = held (SDL_GAMEPAD_BUTTON_SOUTH);
      r.b = held (SDL_GAMEPAD_BUTTON_EAST);
      r.x = held (SDL_GAMEPAD_BUTTON_WEST);
      r.y = held (SDL_GAMEPAD_BUTTON_NORTH);
      r.left_click = held (SDL_GAMEPAD_BUTTON_LEFT_STICK);
      r.right_click = held (SDL_GAMEPAD_BUTTON_RIGHT_STICK);
      r.menu = held (SDL_GAMEPAD_BUTTON_START);
      r.view = held (SDL_GAMEPAD_BUTTON_BACK);
      r.left_shoulder = held (SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
      r.right_shoulder = held (SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
      r.dpad_left = held (SDL_GAMEPAD_BUTTON_DPAD_LEFT);
      r.dpad_right = held (SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
      r.dpad_up = held (SDL_GAMEPAD_BUTTON_DPAD_UP);
      r.dpad_down = held (SDL_GAMEPAD_BUTTON_DPAD_DOWN);
#ifdef MOPPE_VOICE_EDIT
      if (auto* edit = moppe::platform::live_edit) {
        // Steam Input may hide the paddles. Defer View until release so
        // chords don't change camera. Swallow either release order.
        const bool face = r.a || r.b || r.x || r.y;
        m_chord = (r.view && face) || (m_chord && (r.view || face));
        edit->talk = r.view && r.a;
        edit->undo = r.view && r.b;
        edit->toggle = r.view && r.x;
        edit->save = r.view && r.y;
        if (m_chord)
          r.a = r.b = r.x = r.y = false;
        const bool tap = m_view_tap && !r.view;
        m_view_tap = r.view && !m_chord;
        r.view = tap;
      }
#endif
      return m_mapper.map (r);
    }

  private:
#ifdef MOPPE_VOICE_EDIT
    bool m_view_tap = false, m_chord = false;
#endif
    moppe::platform::GamepadMapper m_mapper;
    SDL_Gamepad* m_pad = nullptr;
  };

  // Keys and buttons held, so losing focus can let go of them all.
  struct Held {
    std::set<Key> keys;
    std::set<PointerButton> buttons;

    void release (Game& game, moppe::points_t x, moppe::points_t y) {
      for (Key k : keys)
        game.key (k, false);
      keys.clear ();
      for (PointerButton b : buttons)
        game.pointer_button (b, false, x, y);
      buttons.clear ();
    }
  };

#ifndef __EMSCRIPTEN__
  // Standard desktop fullscreen shortcuts: F11, Alt/Option+Enter, and
  // Ctrl+Cmd+F on macOS.
  bool is_fullscreen_toggle (const SDL_KeyboardEvent& key) {
    const bool ctrl = (key.mod & SDL_KMOD_CTRL) != 0;
    const bool alt = (key.mod & SDL_KMOD_ALT) != 0;
    const bool gui = (key.mod & SDL_KMOD_GUI) != 0;
    if (key.scancode == SDL_SCANCODE_F11 && !ctrl && !alt && !gui)
      return true;
    if (alt && !ctrl && !gui &&
        (key.scancode == SDL_SCANCODE_RETURN ||
         key.scancode == SDL_SCANCODE_KP_ENTER))
      return true;
#ifdef __APPLE__
    if (gui && ctrl && !alt &&
        (key.key == SDLK_F || key.scancode == SDL_SCANCODE_F))
      return true;
#endif
    return false;
  }

  bool visible_on_any_display (int x, int y, int width, int height) {
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays (&count);
    if (!displays || count <= 0) {
      SDL_free (displays);
      return true;
    }
    const SDL_Rect window { x, y, width, height };
    bool intersects = false;
    for (int i = 0; i < count; ++i) {
      SDL_Rect bounds {};
      if (SDL_GetDisplayUsableBounds (displays[i], &bounds) &&
          SDL_HasRectIntersection (&window, &bounds)) {
        intersects = true;
        break;
      }
    }
    SDL_free (displays);
    return intersects;
  }
#endif

}

#ifdef __EMSCRIPTEN__
namespace {
  // A direct camera still wants the mouse when the next input is a
  // mouse. Locking it during a tap redirects the next finger to a
  // different button (or to the stick).
  bool mouse_requested = false;
}

// A phone's page draws its own controls over the canvas and reads the
// fingers on them (moppe/platform/web/touch.js), as the iOS host does;
// these are what it calls. Its buttons are what the game offers to do
// (platform::offer_actions), and a key goes by its character there.
extern "C" {
EMSCRIPTEN_KEEPALIVE void moppe_touch_active () {
  if (touched_game)
    moppe::platform::set_pointer_captured (mouse_requested);
}

EMSCRIPTEN_KEEPALIVE void moppe_touch_key (int character, int down) {
  const Key key = moppe::platform::touch_key (character);
  if (touched_game && key != Key::Unknown)
    touched_game->key (key, down != 0);
}

// The stick, -1..1 rightward and forward; `held` while a thumb is on it.
EMSCRIPTEN_KEEPALIVE void
moppe_touch_stick (float steer, float drive, int held) {
  touch_stick_held = held != 0;
  if (!touched_game)
    return;
  auto unit = [] (float v) {
    return std::isfinite (v) ? std::clamp (v, -1.0f, 1.0f) : 0.0f;
  };
  ControlState state;
  state.steer = unit (steer) * moppe::control_signal[mp_units::one];
  state.drive = unit (drive) * moppe::control_signal[mp_units::one];
  touched_game->controls (state);
}

EMSCRIPTEN_KEEPALIVE void
moppe_touch_button (int button, int down, float x, float y) {
  if (touched_game && std::isfinite (x) && std::isfinite (y))
    touched_game->pointer_button (PointerButton (button),
                                  down != 0,
                                  moppe::display_points (x),
                                  moppe::display_points (y));
}

EMSCRIPTEN_KEEPALIVE void moppe_touch_scroll (float x, float y, float ticks) {
  if (touched_game && std::isfinite (x) && std::isfinite (y) &&
      std::isfinite (ticks))
    touched_game->pointer_scroll (moppe::display_points (x),
                                  moppe::display_points (y),
                                  ticks * moppe::wheel_travel[mp_units::one]);
}

// Both camera drags and held pointers travel in display points.
EMSCRIPTEN_KEEPALIVE void
moppe_touch_look (float x, float y, float dx, float dy) {
  if (touched_game && std::isfinite (x) && std::isfinite (y) &&
      std::isfinite (dx) && std::isfinite (dy))
    touched_game->pointer_move (moppe::display_points (x),
                                moppe::display_points (y),
                                moppe::display_points (dx),
                                moppe::display_points (dy));
}
}
#endif

namespace moppe::platform {
  namespace {
    // The window, the renderer drawing into it, and the loop's state from
    // one turn to the next.
    class Host {
    public:
      Host (Game& game, const Config& config) : m_game (game), m_pad (game) {
        if (!SDL_Init (SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
          throw std::runtime_error (std::string ("SDL_Init: ") +
                                    SDL_GetError ());
        m_automated = config.capture_frames || !config.activate;
        m_mouse = SDL_HasMouse ();
#ifndef __EMSCRIPTEN__
        m_window_state_path = cache_path ("window.txt");
        std::optional<sdl::WindowState> saved_window;
        if (config.remember_window && !m_automated)
          saved_window = sdl::load_window_state (m_window_state_path);
        m_window_state = sdl::resolve_window_state (config, saved_window);
        if (m_window_state.x && m_window_state.y &&
            !visible_on_any_display (*m_window_state.x,
                                     *m_window_state.y,
                                     m_window_state.width,
                                     m_window_state.height)) {
          m_window_state.x.reset ();
          m_window_state.y.reset ();
        }
        m_remember_window =
          config.remember_window && !m_automated && !config.explicit_size;
#else
        m_window_state = sdl::resolve_window_state (config, std::nullopt);
#endif
        // Automated runs leave the active app in front.
        if (!config.activate)
          SDL_SetHint (SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
        SDL_WindowFlags flags = SDL_WindowFlags (sdl::window_flags ()) |
                                SDL_WINDOW_RESIZABLE |
                                SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if (m_window_state.fullscreen)
          flags |= SDL_WINDOW_FULLSCREEN;
#ifdef __APPLE__
        // A visible window is constrained to the usable desktop. Keep the
        // requested aspect and resolution for tall or oversized captures.
        // The extra pacing below is only for background movie exports.
        if (!config.activate) {
          m_background_video = moppe::environment ("MOPPE_VIDEO") &&
                               moppe::environment ("MOPPE_VIDEO_BACKGROUND");
          if (config.capture_frames || m_background_video)
            flags |= SDL_WINDOW_HIDDEN;
        }
#endif
        const SDL_PropertiesID props = SDL_CreateProperties ();
        SDL_SetStringProperty (props,
                               SDL_PROP_WINDOW_CREATE_TITLE_STRING,
                               config.title.empty () ? "Moppe"
                                                     : config.title.c_str ());
        SDL_SetNumberProperty (
          props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, m_window_state.width);
        SDL_SetNumberProperty (
          props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, m_window_state.height);
        if (m_window_state.x && m_window_state.y) {
          SDL_SetNumberProperty (
            props, SDL_PROP_WINDOW_CREATE_X_NUMBER, *m_window_state.x);
          SDL_SetNumberProperty (
            props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, *m_window_state.y);
        }
        SDL_SetNumberProperty (
          props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, flags);
        m_window = SDL_CreateWindowWithProperties (props);
        SDL_DestroyProperties (props);
        if (!m_window)
          throw std::runtime_error (
            std::string ("SDL_CreateWindowWithProperties: ") + SDL_GetError ());
        active_window = m_window;

        if (const char* most = moppe::environment ("MOPPE_PIXELDENSITY"))
          if (const float cap = std::strtof (most, nullptr);
              std::isfinite (cap) && cap > 0.f)
            m_density_limit = cap * render::px_per_pt;
        const auto initial = window_size ();
        const auto request = sdl::drawable (initial, m_density_limit);
        auto device =
          sdl::create_device (m_window, request.width, request.height);
        // Keep a device's own choice (4K behind a 1080p window on Xbox).
        // A browser tab need not have a size yet.
        if (initial.width > 0)
          m_oversample = request.magnification (device->surface_width ());
        const auto scale = request.density.numerical_value_in (u::px / u::pt) *
                           m_oversample.numerical_value_in (one);
        std::cerr << "moppe: NHAL on " << device->info ().backend << ", "
                  << device->info ().adapter << ", " << device->surface_width ()
                  << "x" << device->surface_height () << " pixels at " << scale
                  << " per point" << std::endl;
        m_device = device.get ();
        display_changed ();
        // The game keeps the renderer's textures and meshes until main
        // returns, so the renderer outlives the host, even when an error
        // ends it; the process's end releases it.
        if (const char* ms = moppe::environment ("MOPPE_HITCH_MS"))
          profile::hitch_ms = std::atoi (ms);
        {
          profile::SlowZone renderer_zone ("startup.renderer");
          m_renderer =
            nhal::create_renderer (
              std::move (device), sdl::world_shaders (), scale, config.indirect)
              .release ();
        }
        size_view ();
        m_game.setup (
          *m_renderer, m_renderer->width_pts (), m_renderer->height_pts ());
        m_automated |= m_game.script_seconds ().has_value ();
        if (!m_automated && config.frame_limit > 0.f * u::Hz)
          m_frame_period = std::chrono::duration_cast<Clock::duration> (
            std::chrono::duration<double> (
              1.0 / config.frame_limit.numerical_value_in (u::Hz)));
        touched_game = &m_game;

        if (sdl::silent ())
          std::cerr << "moppe: silent, skipping playback and speech\n";
        else if (auto* source = game.audio ();
                 source && !config.capture_frames) {
          const SDL_AudioSpec spec { SDL_AUDIO_F32, 2, Audio::rate };
          if (SDL_InitSubSystem (SDL_INIT_AUDIO))
            m_audio.reset (SDL_OpenAudioDeviceStream (
              SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, play_audio, source));
          if (!m_audio || !SDL_ResumeAudioStreamDevice (m_audio.get ()))
            std::cerr << "moppe: no audio: " << SDL_GetError () << '\n';
        }

#ifndef __EMSCRIPTEN__
        if (const char* enabled = moppe::environment ("MOPPE_VOICE");
            m_audio && !m_automated && enabled && std::string (enabled) == "1")
          voice = &m_voice;
#endif
        // MOPPE_CONTROL_FILE names a remote-control file (input.hh).
        if (const char* path = moppe::environment ("MOPPE_CONTROL_FILE"))
          m_remote = std::make_unique<RemoteControl> (m_game, path);
        // MOPPE_FPS_REPORT=1 logs the frame rate every ten seconds.
        const char* fps_report = moppe::environment ("MOPPE_FPS_REPORT");
        m_report_fps = fps_report && *fps_report && *fps_report != '0';
        m_start = m_last = m_report_start = std::chrono::steady_clock::now ();
#ifdef MOPPE_SPARKLE
        game_updates_start (&moppe::platform::request_quit);
#endif
      }

      // A normal quit validates retirement before returning to main.
      // If a frame threw, only drain actual GPU work during unwinding.
      void finish () {
        m_renderer->finish_frames ();
        m_device = nullptr;
      }

      ~Host () {
        confine_mouse (false);
        if (m_window_state_dirty)
          persist_window_state ();
        hide_system_cursor (false);
        if (m_device) {
          try {
            m_device->wait_idle ();
          } catch (const std::exception& e) {
            std::cerr << "moppe: GPU drain: " << e.what () << '\n';
          }
        }
        touched_game = nullptr;
        active_window = nullptr;
      }

      // One turn of the loop: the events since the last, a step of the
      // game, and a frame.
      void turn () {
#ifdef FTLC_LIVE_DIR
        // A loading turn may skip both tick and draw. Wait for play so
        // the first frame of an edit is a useful measurement boundary.
        const auto revision = m_game.loading () ? 0UL : ftl::live::prepare ();
        const bool swapped = revision && ftl::live::commit (revision);
#endif
        ++profile::turn;
        profile::SlowZone turn_zone ("host.turn");
        ControlState held_controls;
        {
          profile::SlowZone events_zone ("host.events");
#ifdef __EMSCRIPTEN__
          // Dragging a tab between displays need not resize the CSS box.
          if (pixel_density () != m_last_density)
            resize_window ();
#endif
          SDL_Event event;
          while (SDL_PollEvent (&event))
            handle (event);
          sdl::run_main_thread_tasks ();
          held_controls = m_pad.poll ();
        }
        const auto now = std::chrono::steady_clock::now ();
        // A game recording itself steps its world frame by frame however
        // long frames take, so its remote control keeps the game's time.
        if (m_remote) {
          profile::SlowZone remote_zone ("host.remote");
          const std::optional<host_time_t> script = m_game.script_seconds ();
          if (!script)
            m_remote->poll (host_time (
              std::chrono::duration<double> (now - m_start).count ()));
          else if (*script >= host_time (0.0))
            m_remote->poll (*script);
          if (auto at = m_remote->take_cursor ())
            m_staged = at;
        }
        if (m_remote && m_remote->controls ())
          m_game.controls (*m_remote->controls ());
        else if (m_pad.connected () && !touch_stick_held)
          m_game.controls (held_controls);
        const double wall =
          std::chrono::duration<double> (now - m_last).count ();
#ifndef __EMSCRIPTEN__
        // Leave GPU bandwidth to the world builder between surveys.
        if (m_game.loading ()) {
          if (now < m_next_loading_frame) {
            SDL_Delay (4);
            return;
          }
          m_next_loading_frame =
            now + std::chrono::milliseconds (
                    int (seconds_value (m_game.loading_interval ()) * 1000.f));
        }
#endif
        m_last = now;
        const nhal::FrameTiming timing = m_device->next_frame_timing ();
        const FrameStep step = m_frame_clock.select (wall * u::s, timing);
        const double dt = step.elapsed.numerical_value_in (u::s);
        const double safe_dt =
          std::isfinite (dt) ? std::clamp (dt, 0.0, 0.05) : 0.0;
        if (step.by_display) {
          ++m_report_displayed;
          if (!m_announced_display) {
            m_announced_display = true;
            std::cerr << "moppe: stepping by display time, "
                      << timing.refresh_seconds * 1000 << " ms refresh"
                      << std::endl;
          }
        }
        m_shortest_step = std::min (m_shortest_step, safe_dt);
        m_longest_step = std::max (m_longest_step, safe_dt);
#ifdef MOPPE_PROFILE_ALLOCATIONS
        using nxtrt::alloc_trace::snapshot;
        const bool playing = !m_game.loading ();
        const auto start = snapshot ();
#endif
        {
          profile::SlowZone tick_zone ("host.tick");
#ifdef MOPPE_VOICE_EDIT
          m_editor.update (m_pad.device (),
                           !m_game.loading () && !text_input_active &&
                             SDL_GetKeyboardFocus () == m_window,
                           *m_renderer);
#endif
          if (voice)
            m_voice.begin_frame ((m_talk || m_voice_chord) &&
                                 !text_input_active &&
                                 SDL_GetKeyboardFocus () == m_window);
          m_game.tick (seconds (float (safe_dt)));
          if (voice)
            m_voice.end_frame ();
        }
#ifdef MOPPE_PROFILE_ALLOCATIONS
        const auto tick = snapshot () - start;
#endif
        sync_cursor ();
#ifdef MOPPE_PROFILE_ALLOCATIONS
        const auto draw = snapshot ();
#endif
        m_game.render (*m_renderer);
#ifdef MOPPE_PROFILE_ALLOCATIONS
        const auto rendered = snapshot () - draw;
        if (playing)
          std::fprintf (stderr,
                        "heap %zu tick %zu %zu render %zu %zu\n",
                        ++m_profile_frame,
                        tick.calls,
                        tick.bytes,
                        rendered.calls,
                        rendered.bytes);
#endif
        sdl::frame_rendered ();
#ifdef FTLC_LIVE_DIR
        if (swapped)
          std::fprintf (stderr,
                        "ftlc: rendered revision %lu on turn %llu\n",
                        revision,
                        static_cast<unsigned long long> (profile::turn));
#endif
#ifdef MOPPE_VOICE_EDIT
        m_editor.rendered (profile::turn);
#endif
        const auto load = m_renderer->display_load ();
#ifdef __APPLE__
        // Resize at most once per display. This rebuilds full-size
        // targets and history, so avoid chasing short-term headroom.
        if (load.reduce_display && !m_reduced && !m_game.loading () &&
            m_density_limit == render::DisplayScale {} &&
            m_renderer->viewport_pixels ().height >
              pixels_value (sdl::reduced_height)) {
          m_reduced = true;
          resize_window ();
          const auto view = m_renderer->viewport_pixels ();
          std::cerr << "moppe: adapting display to " << view.width << 'x'
                    << view.height << " pixels" << std::endl;
        }
#endif
        // Captures step a fixed simulation clock. Limit submissions in
        // wall time without changing any input time or encoded frame.
        if (m_background_video && !m_game.loading ())
          std::this_thread::sleep_until (
            now + std::chrono::microseconds (1000000 / 24));
        // Pace live play against a steady deadline. A missed frame must
        // not cause a burst of catch-up submissions.
        const bool half_rate = load.half_rate && !m_game.loading () &&
                               m_frame_period == Clock::duration::zero ();
        if (m_half_rate != half_rate) {
          m_half_rate = half_rate;
          m_deadline = now;
          std::cerr << "moppe: adapting play to " << (half_rate ? 30 : 60)
                    << " fps" << std::endl;
        }
        constexpr auto second = std::chrono::duration_cast<Clock::duration> (
          std::chrono::seconds (1));
        const auto pace = half_rate ? second / 30 : m_frame_period;
        if (pace > Clock::duration::zero () && !m_game.loading ()) {
          m_deadline += pace;
          if (m_deadline <= now)
            m_deadline = now + pace;
          std::this_thread::sleep_until (m_deadline);
        }
        if (m_report_fps)
          report (now, wall);
      }

    private:
#ifdef __EMSCRIPTEN__
      static render::DisplayScale pixel_density () {
        return render::valid_density (
          float (emscripten_get_device_pixel_ratio ()) * render::px_per_pt);
      }
#endif

      sdl::WindowSize window_size () {
        sdl::WindowSize size {};
        SDL_GetWindowSize (m_window, &size.width, &size.height);
#ifdef __EMSCRIPTEN__
        // SDL caches the browser density at the last window resize.
        size.density = m_last_density = pixel_density ();
#else
        SDL_GetWindowSizeInPixels (
          m_window, &size.pixels_wide, &size.pixels_high);
        size.density = render::valid_density (
          SDL_GetWindowPixelDensity (m_window) * render::px_per_pt);
#endif
        return size;
      }

      void confine_mouse (bool confined) {
#ifndef __EMSCRIPTEN__
        if (m_automated || !m_window)
          return;
        if (confined == m_mouse_confined)
          return;
        if (SDL_SetWindowMouseGrab (m_window, confined))
          m_mouse_confined = confined;
#else
        (void)confined;
#endif
      }

      void capture_windowed_bounds () {
        if (!m_window || (SDL_GetWindowFlags (m_window) &
                          (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED)) != 0)
          return;
        int w = 0, h = 0, x = 0, y = 0;
        if (SDL_GetWindowSize (m_window, &w, &h) && w >= 64 && h >= 64) {
          m_window_state.width = w;
          m_window_state.height = h;
        }
        if (SDL_GetWindowPosition (m_window, &x, &y)) {
          m_window_state.x = x;
          m_window_state.y = y;
        }
      }

      void persist_window_state () {
#ifndef __EMSCRIPTEN__
        if (!m_remember_window || m_automated || m_window_state_path.empty ())
          return;
        if (sdl::save_window_state (m_window_state_path, m_window_state))
          m_window_state_dirty = false;
#endif
      }

      void toggle_fullscreen () {
#ifndef __EMSCRIPTEN__
        if (!m_window)
          return;
        const bool fullscreen =
          (SDL_GetWindowFlags (m_window) & SDL_WINDOW_FULLSCREEN) != 0;
        if (!fullscreen)
          capture_windowed_bounds ();
        if (SDL_SetWindowFullscreen (m_window, !fullscreen)) {
          m_window_state.fullscreen = !fullscreen;
          persist_window_state ();
        }
#endif
      }

      void resize_window () {
        // Read a consistent pair. Queued pixel and point size events can
        // describe different intermediate steps of a single display move.
        const auto window = window_size ();
        if (window.width <= 0 || window.height <= 0)
          return;
        const auto limit =
          m_reduced ? sdl::reduced_density (window) : m_density_limit;
        const auto draw = sdl::drawable (window, limit, m_oversample);
        if (draw.width != m_device->surface_width () ||
            draw.height != m_device->surface_height ())
          m_renderer->resize_surface (draw.width, draw.height);
        auto ratio = 1.f * scale_factor[one];
        if (m_reduced)
          ratio *= (window.density / draw.density).numerical_value_in (one);
        m_renderer->set_display_scale (draw.density, ratio);
        size_view ();
        m_game.resize (m_renderer->width_pts (), m_renderer->height_pts ());
      }

      void size_view () {
#ifndef __EMSCRIPTEN__
        // Spend an ultrawide display's pixels on a sharper central view,
        // not peripheral scenery. Windowed play and the browser stay whole.
        const bool fullscreen =
          (SDL_GetWindowFlags (m_window) & SDL_WINDOW_FULLSCREEN) != 0;
        m_renderer->set_aspect_limit (fullscreen ? 16.0f / 9.0f : 0.0f);
#endif
        sample_mouse ();
      }

      void sample_mouse () {
        if (!m_automated && SDL_GetMouseFocus () == m_window) {
          float x = 0, y = 0;
          SDL_GetMouseState (&x, &y);
          remember_pointer (x, y);
        }
      }

      void remember_pointer (float x, float y) {
        if (!std::isfinite (x) || !std::isfinite (y))
          return;
        const render::Viewport view = m_renderer->viewport_pixels ();
        const float raw_scale = m_renderer->scale_factor ();
        const float scale =
          std::isfinite (raw_scale) && raw_scale > 0.0f ? raw_scale : 1.0f;
        m_pointer_x = display_points (x - float (view.x) / scale);
        m_pointer_y = display_points (y - float (view.y) / scale);
      }

      void hide_system_cursor (bool hide) {
        if (hide != m_hidden && (hide ? SDL_HideCursor () : SDL_ShowCursor ()))
          m_hidden = hide;
      }

      void sync_cursor () {
        const bool relative = SDL_GetWindowRelativeMouseMode (m_window);
        // SDL flushes motion events on unlock, including the restored tip.
        if (!relative)
          sample_mouse ();
#ifdef __EMSCRIPTEN__
        EM_ASM ({ Module['moppeTouchMode']($0); }, int (m_game.touch_mode ()));
        // The browser can grant a pending lock after SDL has released it.
        if (!relative) {
          EM_ASM ({
            if (document.pointerLockElement == Module['canvas'])
              document.exitPointerLock ();
          });
        }
#endif
        const sdl::CursorView view {
          .width = display_points (m_renderer->width_pts ()),
          .height = display_points (m_renderer->height_pts ()),
          .draws = m_game.draws_cursor (),
          .relative = relative,
          .focused = !m_automated && SDL_GetKeyboardFocus () == m_window &&
                     SDL_GetMouseFocus () == m_window,
          .automated = m_automated,
          .using_mouse = m_mouse && !touch_controls ()
        };
        const auto cursor =
          view.choose ({ m_pointer_x, m_pointer_y }, m_staged);
        hide_system_cursor (cursor.hide_system);
        m_game.cursor_position (cursor.tip);
      }

      void use_mouse (bool mouse) {
        m_mouse = mouse;
        if (!m_automated)
          m_staged.reset ();
      }

      void display_changed () {
        const SDL_DisplayMode* mode =
          SDL_GetCurrentDisplayMode (SDL_GetDisplayForWindow (m_window));
        double refresh = 0;
        if (mode) {
          if (mode->refresh_rate_numerator > 0 &&
              mode->refresh_rate_denominator > 0)
            refresh = double (mode->refresh_rate_denominator) /
                      mode->refresh_rate_numerator;
          else if (mode->refresh_rate > 0)
            refresh = 1.0 / mode->refresh_rate;
        }
        m_device->set_display_refresh (refresh);
      }

      void handle (const SDL_Event& event) {
        // A control file owns an automated run from its first event, even
        // during an initial wait. Never mix a real press (or its later
        // release on focus loss) with a staged drag of the same button.
        if (m_automated && m_remote &&
            (event.type == SDL_EVENT_MOUSE_MOTION ||
             event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
             event.type == SDL_EVENT_MOUSE_BUTTON_UP ||
             event.type == SDL_EVENT_MOUSE_WHEEL))
          return;
        switch (event.type) {
        case SDL_EVENT_QUIT:
          quitting = true;
          break;
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
          display_changed ();
          break;
        case SDL_EVENT_WINDOW_MOVED:
          capture_windowed_bounds ();
          m_window_state_dirty = true;
          break;
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
          m_reduced = false;
          display_changed ();
          [[fallthrough]];
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
          resize_window ();
          if (event.type == SDL_EVENT_WINDOW_RESIZED) {
            capture_windowed_bounds ();
            m_window_state_dirty = true;
          }
          break;
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
          m_window_state.fullscreen =
            event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
          if (!m_window_state.fullscreen)
            capture_windowed_bounds ();
          persist_window_state ();
          size_view ();
          m_game.resize (m_renderer->width_pts (), m_renderer->height_pts ());
          break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
          m_talk = m_voice_chord = false;
          confine_mouse (false);
          m_held.release (m_game, m_pointer_x, m_pointer_y);
          [[fallthrough]];
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
          hide_system_cursor (false);
          break;
        case SDL_EVENT_WINDOW_MOUSE_ENTER:
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
          sample_mouse ();
          break;
        case SDL_EVENT_TEXT_INPUT:
          if (text_input_active && event.text.text)
            m_game.text_input (event.text.text);
          break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
          const bool down = event.type == SDL_EVENT_KEY_DOWN;
          if (event.key.scancode == SDL_SCANCODE_F5 && !event.key.repeat)
            m_talk = down && !text_input_active;
#ifdef __APPLE__
          const auto scan = event.key.scancode;
          if (!event.key.repeat &&
              (scan == SDL_SCANCODE_LALT || scan == SDL_SCANCODE_RALT ||
               scan == SDL_SCANCODE_LGUI || scan == SDL_SCANCODE_RGUI))
            m_voice_chord = !text_input_active &&
                            (event.key.mod & SDL_KMOD_ALT) &&
                            (event.key.mod & SDL_KMOD_GUI);
#endif
          if (down && text_input_active &&
              (event.key.mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL)) &&
              event.key.key == SDLK_V) {
            if (char* clip = SDL_GetClipboardText ()) {
              m_game.text_input (clip);
              SDL_free (clip);
            }
            break;
          }
          const bool backspace_repeat =
            text_input_active && event.key.scancode == SDL_SCANCODE_BACKSPACE;
          if (down && event.key.repeat && !backspace_repeat)
            break;
#ifndef __EMSCRIPTEN__
          if (!m_automated && is_fullscreen_toggle (event.key)) {
            if (down)
              toggle_fullscreen ();
            break;
          }
#endif
          if (down && !text_input_active && event.key.key == SDLK_X &&
              (event.key.mod & SDL_KMOD_GUI)) {
            m_game.key (Key::CycleCamera, true);
            m_game.key (Key::CycleCamera, false);
            break;
          }
          const Key k = map_key (event.key);
          if (k == Key::Unknown)
            break;
          if (down && k == Key::Escape)
            confine_mouse (false);
          if (text_input_active && down && k != Key::Enter &&
              k != Key::Escape && k != Key::Backspace && k != Key::Up &&
              k != Key::Down && k != Key::Tab)
            break;
          if (down)
            m_held.keys.insert (k);
          else
            m_held.keys.erase (k);
          m_game.key (k, down);
          break;
        }
        case SDL_EVENT_FINGER_DOWN:
          use_mouse (false);
          break;
        case SDL_EVENT_MOUSE_REMOVED:
          if (!SDL_HasMouse ())
            use_mouse (false);
          break;
        case SDL_EVENT_MOUSE_MOTION:
#ifdef __EMSCRIPTEN__
          // touch.js handles gestures outside direct mode. The original
          // tap may already have switched the editor to a dialog.
          if (event.motion.which == SDL_TOUCH_MOUSEID &&
              m_game.touch_mode () != Game::TouchMode::direct)
            break;
#endif
          use_mouse (event.motion.which != SDL_TOUCH_MOUSEID);
          remember_pointer (event.motion.x, event.motion.y);
          if (std::isfinite (event.motion.xrel) &&
              std::isfinite (event.motion.yrel))
            m_game.pointer_move (m_pointer_x,
                                 m_pointer_y,
                                 display_points (event.motion.xrel),
                                 display_points (event.motion.yrel));
          break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
          const bool touch = event.button.which == SDL_TOUCH_MOUSEID;
#ifdef __EMSCRIPTEN__
          if (touch && m_game.touch_mode () != Game::TouchMode::direct)
            break;
#endif
          use_mouse (!touch);
          const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
          if (down && !touch)
            confine_mouse (true);
          const Uint8 pressed = event.button.button;
          if (pressed != SDL_BUTTON_LEFT && pressed != SDL_BUTTON_RIGHT &&
              pressed != SDL_BUTTON_MIDDLE)
            break;
          const PointerButton button =
            pressed == SDL_BUTTON_RIGHT    ? PointerButton::Secondary
            : pressed == SDL_BUTTON_MIDDLE ? PointerButton::Middle
                                           : PointerButton::Primary;
          remember_pointer (event.button.x, event.button.y);
          if (down)
            m_held.buttons.insert (button);
          else
            m_held.buttons.erase (button);
          m_game.pointer_button (button, down, m_pointer_x, m_pointer_y);
          break;
        }
        case SDL_EVENT_MOUSE_WHEEL:
          use_mouse (event.wheel.which != SDL_TOUCH_MOUSEID);
          if (std::isfinite (event.wheel.y))
            m_game.pointer_scroll (m_pointer_x,
                                   m_pointer_y,
                                   event.wheel.y * wheel_travel[mp_units::one]);
          break;
        case SDL_EVENT_GAMEPAD_ADDED:
          m_pad.added (event.gdevice.which);
          break;
        case SDL_EVENT_GAMEPAD_REMOVED:
          m_pad.removed (event.gdevice.which);
          if (!m_pad.connected () && SDL_HasMouse ())
            use_mouse (true);
          break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
          use_mouse (false);
          break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
          // A controller resting on a desk still reports stick noise.
          if (std::abs (int (event.gaxis.value)) > 9000)
            use_mouse (false);
          break;
        default:
          break;
        }
      }

      void report (std::chrono::steady_clock::time_point now, double wall) {
        m_slowest = std::max (m_slowest, wall);
        const double span =
          std::chrono::duration<double> (now - m_report_start).count ();
        if (++m_report_frames > 1 && span >= 10.0) {
          std::cerr << "moppe: " << m_report_frames / span
                    << " fps, slowest frame " << m_slowest * 1000
                    << " ms, steps " << m_shortest_step * 1000 << "-"
                    << m_longest_step * 1000 << " ms, " << m_report_displayed
                    << " of " << m_report_frames << " by display time"
                    << std::endl;
          m_report_start = now;
          m_report_frames = m_report_displayed = 0;
          m_slowest = m_longest_step = 0;
          m_shortest_step = 1;
        }
      }

      Game& m_game;
      std::unique_ptr<SDL_AudioStream, decltype (&SDL_DestroyAudioStream)>
        m_audio { nullptr, SDL_DestroyAudioStream };
      sdl::VoiceChat m_voice;
#ifdef MOPPE_VOICE_EDIT
      sdl::VoiceEditor m_editor;
#endif
      bool m_talk = false;
      bool m_voice_chord = false;
      SDL_Window* m_window = nullptr;
      nhal::Device* m_device = nullptr;
      nhal::SurfaceRenderer* m_renderer = nullptr;
      scale_factor_t m_oversample = 1.f * scale_factor[one];
      render::DisplayScale m_density_limit {};
      bool m_reduced = false;
      bool m_half_rate = false;
#ifdef __EMSCRIPTEN__
      render::DisplayScale m_last_density {};
#endif
      Pad m_pad;
      Held m_held;
      std::unique_ptr<RemoteControl> m_remote;
      points_t m_pointer_x {}, m_pointer_y {};
      std::optional<CursorPosition> m_staged;
      bool m_automated = false, m_mouse = false, m_hidden = false;
      bool m_mouse_confined = false;
      bool m_background_video = false;
      bool m_remember_window = false;
      bool m_window_state_dirty = false;
      sdl::WindowState m_window_state {};
      std::string m_window_state_path;
      using Clock = std::chrono::steady_clock;
      Clock::duration m_frame_period {};
      Clock::time_point m_deadline {};
      FrameClock m_frame_clock;
      bool m_announced_display = false;
      std::chrono::steady_clock::time_point m_next_loading_frame {};
      std::chrono::steady_clock::time_point m_start, m_last, m_report_start;
      bool m_report_fps = false;
#ifdef MOPPE_PROFILE_ALLOCATIONS
      std::size_t m_profile_frame = 0;
#endif
      long m_report_frames = 0, m_report_displayed = 0;
      double m_slowest = 0, m_shortest_step = 1, m_longest_step = 0;
    };
  }

#ifdef __EMSCRIPTEN__
  // Device loss and allocation errors arrive between animation frames.
  extern "C" EMSCRIPTEN_KEEPALIVE void moppe_stop () {
    quitting = true;
  }

  namespace {
    // Says what stopped the game where the player sees it (pre.js).
    void fail (const std::exception& error) {
      std::cerr << "moppe: " << error.what () << std::endl;
      EM_ASM ({ Module['moppeFail'](UTF8ToString ($0)); }, error.what ());
    }
  }

  // A browser's loop is the page's: it calls for a turn at each animation
  // frame, and run returns once that is arranged, leaving the host (and the
  // caller's game) to live as long as the page.
  int run (std::unique_ptr<Game> game, const Config& config) {
    struct Loop {
      std::unique_ptr<Game> game;
      Host host;

      Loop (std::unique_ptr<Game> owner, const Config& cfg)
          : game (std::move (owner)), host (*game, cfg) {}
    };
    try {
      auto loop = new Loop (std::move (game), config);
      emscripten_set_main_loop_arg (
        [] (void* state) {
          auto* loop = static_cast<Loop*> (state);
          try {
            if (!quitting)
              loop->host.turn ();
          } catch (const std::exception& e) {
            fail (e);
            quitting = true;
          }
          if (quitting) {
            emscripten_cancel_main_loop ();
            delete loop;
          }
        },
        loop,
        0,
        false);
    } catch (const std::exception& e) {
      fail (e);
      return -1;
    }
    return 0;
  }
#else
  int run (Game& game, const Config& config) {
    Host host (game, config);
    while (!quitting)
      host.turn ();
    host.finish ();
    return 0;
  }
#endif

  void request_quit () {
    quitting = true;
  }

  void set_window_title (const std::string& title) {
    if (active_window)
      SDL_SetWindowTitle (active_window, title.c_str ());
  }

  void set_pointer_captured (bool captured) {
#ifdef __EMSCRIPTEN__
    mouse_requested = captured;
    captured = captured && !touch_controls ();
#endif
    if (!active_window ||
        SDL_GetWindowRelativeMouseMode (active_window) == captured)
      return;
    // Relative motion still accumulates an absolute position, often right
    // in a corner. Restore the pre-look hotspot before SDL unlocks it.
    static SDL_FPoint tip {};
    if (captured) {
      SDL_GetMouseState (&tip.x, &tip.y);
    } else if (SDL_GetKeyboardFocus () == active_window &&
               SDL_GetMouseFocus () == active_window) {
      int w = 0, h = 0;
      SDL_GetWindowSize (active_window, &w, &h);
      if (tip.x < 0 || tip.y < 0 || tip.x >= w || tip.y >= h)
        tip = { w * .5f, h * .5f };
      SDL_WarpMouseInWindow (active_window, tip.x, tip.y);
    }
    SDL_SetWindowRelativeMouseMode (active_window, captured);
  }

  void set_text_input (bool active) {
    text_input_active = active;
    if (!active_window)
      return;
    if (active)
      SDL_StartTextInput (active_window);
    else
      SDL_StopTextInput (active_window);
  }
}
