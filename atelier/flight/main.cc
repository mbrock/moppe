#include <atelier/flight/frames.hh>
#include <atelier/flight/scene.hh>
#include <atelier/flight/surface.hh>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include <SDL3/SDL.h>

namespace moppe::flight {
  namespace {
    using Clock = std::chrono::steady_clock;

    struct Options {
      Window window { 1280, 720, 3 };
      std::string capture, land;
      std::uint32_t frames = 0;
      seconds_t start = 0.0f * u::s;
      seconds_t step = (1.0f / 60) * u::s;
      bool help = false, trace = false;
    };

    template <class T>
    T number (std::string_view text, T low, T high) {
      T result {};
      const auto end = text.data () + text.size ();
      const auto [p, ec] = std::from_chars (text.data (), end, result);
      if (p != end || ec != std::errc {} || !(result >= low && result <= high))
        throw std::invalid_argument ("Invalid number " + std::string (text));
      return result;
    }

    Options parse (int argc, char** argv) {
      Options o;
      for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const auto value = [&] () -> std::string_view {
          if (++i == argc)
            throw std::invalid_argument ("Missing value for " +
                                         std::string (arg));
          return argv[i];
        };
        if (arg == "--capture")
          o.capture = value ();
        else if (arg == "--land")
          o.land = value ();
        else if (arg == "--frames")
          o.frames = number (value (), 1u, 10000000u);
        else if (arg == "--limit")
          o.window.limit = number (value (), 1u, 3u);
        else if (arg == "--size") {
          const auto size = value ();
          const auto x = size.find ('x');
          if (x == size.npos)
            throw std::invalid_argument ("Use --size WIDTHxHEIGHT");
          o.window.width = number (size.substr (0, x), 1u, 8192u);
          o.window.height = number (size.substr (x + 1), 1u, 8192u);
        } else if (arg == "--start")
          o.start = seconds (number (value (), 0.0f, 86400.0f));
        else if (arg == "--step")
          o.step = seconds (number (value (), 0.0f, 10.0f));
        else if (arg == "--trace")
          o.trace = true;
        else if (arg == "--help")
          o.help = true;
        else
          throw std::invalid_argument ("Unknown option " + std::string (arg));
      }
      if (!o.capture.empty () && !o.frames)
        o.frames = 1;
      return o;
    }

    void save (const nhal::Capture& c, const std::string& path) {
      if (c.format != nhal::Format::bgra8_unorm &&
          c.format != nhal::Format::rgba8_unorm)
        throw std::runtime_error ("Unexpected flight image format");
      const auto format = c.format == nhal::Format::bgra8_unorm
                            ? SDL_PIXELFORMAT_BGRA32
                            : SDL_PIXELFORMAT_RGBA32;
      std::unique_ptr<SDL_Surface, decltype (&SDL_DestroySurface)> image (
        SDL_CreateSurfaceFrom (c.width,
                               c.height,
                               format,
                               const_cast<std::byte*> (c.pixels.data ()),
                               c.row_bytes),
        SDL_DestroySurface);
#if SDL_VERSION_ATLEAST(3, 4, 0)
      if (!image || !SDL_SavePNG (image.get (), path.c_str ()))
        throw std::runtime_error ("Saving " + path + " failed, " +
                                  SDL_GetError ());
#else
      throw std::runtime_error ("Saving " + path + " requires SDL 3.4");
#endif
    }

    void trace (const Event& e) {
      switch (e.kind) {
      case Kind::tick:
        std::cerr << "tick " << e.window.width << 'x' << e.window.height
                  << " limit=" << e.window.limit << '\n';
        return;
      case Kind::quit:
        std::cerr << "quit\n";
        return;
      case Kind::acquire:
        std::cerr << "acquire";
        break;
      case Kind::acquired:
        std::cerr << "acquired";
        break;
      case Kind::missed:
        std::cerr << "missed";
        break;
      case Kind::present:
        std::cerr << "present";
        break;
      case Kind::submitted:
        std::cerr << "submitted";
        break;
      case Kind::retired:
        std::cerr << "retired";
        break;
      }
      std::cerr << " frame=" << e.frame.serial << " slot=" << e.frame.slot
                << '\n';
    }

    // Follow the winding valley until the pilot takes the controls.
    // The tour is a function of time, so individual frames are repeatable.
    View tour (seconds_t time, bool baked) {
      const auto z = -840.0f * u::m + time * (92.0f * u::m / u::s);
      const auto x =
        channel (z) +
        (std::sin (seconds_value (time) * 0.088f) * 245.0f - 185.0f) * u::m;
      const auto target = channel (z + 1170.0f * u::m);
      const auto bearing = std::atan2 (meters_value (target - x), 1170.0f);
      const auto lift = 52.0f * std::cos (seconds_value (time) * 0.14f);
      return { at_height (plan_position (x, z),
                          ((baked ? 255.0f : 176.0f) + lift) * u::m),
               bearing * heading[u::rad],
               (baked ? -0.23f : -0.125f) * inclination[u::rad],
               time,
               (baked ? 50.0f : 0.0f) * u::m };
    }

    class Flight final : public Target {
    public:
      Flight (nhal::Device& device, const Options& options)
          : m_device (device), m_options (options),
            m_field (options.land.empty () ? valley ()
                                           : load_land (options.land)),
            m_scene (device, m_field),
            m_view (tour (options.start, !options.land.empty ())) {}

      nhal::FrameProgress progress () const override {
        return m_device.frame_progress ().value ();
      }
      void resize (std::uint32_t w, std::uint32_t h) override {
        m_device.resize_surface (w, h);
      }
      bool acquire () override {
        return m_device.begin_frame ();
      }
      void record (Frame f) override {
        if (m_options.frames) {
          m_view = tour (m_options.start +
                           m_options.step * static_cast<float> (f.serial - 1),
                         !m_options.land.empty ());
          // Stream during the run, then settle the final sample so a
          // capture is repeatable regardless of worker or GPU timing.
          m_view.synchronous = f.serial == m_options.frames;
        }
        // Keep a minimum clearance even when flying into a steep wall.
        const auto at = plan (m_view.eye);
        const auto ground =
          terrain::surface_elevation_value (m_field (at)) * u::m;
        m_view.eye =
          at_height (at,
                     std::max (y_of (m_view.eye),
                               std::max (ground, m_view.sea) + 7.0f * u::m));
        m_scene.draw (m_view);
        if (!m_options.capture.empty () && f.serial == m_options.frames) {
          m_receipt = std::make_shared<Receipt> ();
          m_device.capture_frame (
            [receipt = m_receipt,
             path = m_options.capture] (const nhal::Capture& image) {
              try {
                save (image, path);
                receipt->saved = true;
              } catch (...) {
                receipt->failure = std::current_exception ();
              }
            });
        }
      }
      void present () override {
        m_device.end_frame ();
      }
      void wait_idle () override {
        m_device.wait_idle ();
        if (m_receipt && m_receipt->failure)
          std::rethrow_exception (m_receipt->failure);
        if (!m_options.capture.empty () && (!m_receipt || !m_receipt->saved))
          throw std::runtime_error ("Flight capture was not delivered");
      }

      bool input (SDL_Window* window, Window& size, seconds_t dt) {
        SDL_Event e;
        while (SDL_PollEvent (&e)) {
          if (e.type == SDL_EVENT_QUIT ||
              e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            return false;
          if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            const auto key = e.key.key;
            if (key == SDLK_ESCAPE)
              return false;
            if (key >= SDLK_1 && key <= SDLK_3)
              size.limit = 1 + key - SDLK_1;
            if (key == SDLK_SPACE)
              m_paused = !m_paused;
            if (key == SDLK_R) {
              m_view = tour (m_options.start, !m_options.land.empty ());
              m_free = m_paused = false;
            }
          }
          if (e.type == SDL_EVENT_MOUSE_MOTION &&
              (e.motion.state & SDL_BUTTON_LMASK)) {
            m_free = true;
            m_view.yaw += e.motion.xrel * 0.003f * heading[u::rad];
            m_view.pitch -= e.motion.yrel * 0.003f * inclination[u::rad];
          }
        }
        int w = 0, h = 0;
        if (!(SDL_GetWindowFlags (window) & SDL_WINDOW_MINIMIZED))
          SDL_GetWindowSizeInPixels (window, &w, &h);
        size.width = std::max (0, w);
        size.height = std::max (0, h);
        if (!w || !h)
          return true;

        const auto* keys = SDL_GetKeyboardState (nullptr);
        const auto forward = keys[SDL_SCANCODE_W] - keys[SDL_SCANCODE_S];
        const auto right = keys[SDL_SCANCODE_D] - keys[SDL_SCANCODE_A];
        const auto up = keys[SDL_SCANCODE_E] - keys[SDL_SCANCODE_Q];
        const auto pan = keys[SDL_SCANCODE_RIGHT] - keys[SDL_SCANCODE_LEFT];
        const auto tilt = keys[SDL_SCANCODE_UP] - keys[SDL_SCANCODE_DOWN];
        if (forward || right || up || pan || tilt)
          m_free = true;
        if (!m_paused)
          m_view.time += dt;
        if (!m_free) {
          m_view = tour (m_view.time, !m_options.land.empty ());
          return true;
        }
        const auto angle = 1.45f * seconds_value (dt);
        m_view.yaw += pan * angle * heading[u::rad];
        m_view.pitch =
          std::clamp (m_view.pitch + tilt * angle * inclination[u::rad],
                      -1.5f * inclination[u::rad],
                      1.5f * inclination[u::rad]);
        const auto yaw = m_view.yaw.numerical_value_in (u::rad);
        const auto pitch = m_view.pitch.numerical_value_in (u::rad);
        const auto speed =
          (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT] ? 460.0f
                                                                  : 98.0f) *
          u::m / u::s;
        const auto distance = speed * dt;
        const auto horizontal = forward * std::cos (pitch);
        const auto x = std::cos (yaw) * right + std::sin (yaw) * horizontal;
        const auto z = std::cos (yaw) * horizontal - std::sin (yaw) * right;
        const auto y = forward * std::sin (pitch) + up;
        m_view.eye = at_height (
          plan (m_view.eye) + plan_displacement (x * distance, z * distance),
          y_of (m_view.eye) + y * distance);
        return true;
      }

      Drawing drawing () const {
        return m_scene.stats ();
      }

    private:
      struct Receipt {
        std::exception_ptr failure;
        bool saved = false;
      };

      nhal::Device& m_device;
      const Options& m_options;
      terrain::ElevationField m_field;
      Scene m_scene;
      View m_view;
      std::shared_ptr<Receipt> m_receipt;
      bool m_free = false, m_paused = false;
    };

    int run (const Options& options) {
      if (options.help) {
        std::cout << "atelier-flight [--land FILE.arrows] [--size WxH] "
                     "[--limit 1|2|3] [--start SEC]\n"
                     "  [--frames N] [--step SEC] [--capture OUTPUT.png] "
                     "[--trace]\n"
                     "WASD fly, Q/E lower/raise, Shift boost, arrows or drag "
                     "to look.\nSpace pauses time, R restarts the tour, "
                     "1/2/3 set the frame limit, Esc exits.\n";
        return 0;
      }

      Window size = options.window;
      std::unique_ptr<SDL_Window, decltype (&SDL_DestroyWindow)> window (
        nullptr, SDL_DestroyWindow);
      if (!options.frames) {
        if (!SDL_Init (SDL_INIT_VIDEO))
          throw std::runtime_error (SDL_GetError ());
        window.reset (SDL_CreateWindow ("Moppe  /  Flight Atelier",
                                        size.width,
                                        size.height,
                                        Surface::flags () |
                                          SDL_WINDOW_RESIZABLE |
                                          SDL_WINDOW_HIGH_PIXEL_DENSITY));
        if (!window)
          throw std::runtime_error (SDL_GetError ());
      }
      Surface surface (window.get (), size.width, size.height);
      auto& device = surface.device ();
      const auto adapter = device.info ();
      std::cerr << "Flight Atelier on " << adapter.backend << " ("
                << adapter.adapter << "), " << adapter.frames_in_flight
                << " slots\n";
      Flight target (device, options);
      Frames frames (
        target, adapter.frames_in_flight, options.trace ? trace : nullptr);
      auto last = Clock::now ();
      auto last_submission = last;
      auto title = last;
      Surface::run ([&] {
        const auto now = Clock::now ();
        const auto dt = seconds (
          std::min (0.05f, std::chrono::duration<float> (now - last).count ()));
        last = now;
        if (window && !target.input (window.get (), size, dt))
          return false;
        if (frames.pump (size)) {
          last_submission = now;
          if (options.frames && frames.counts ().submitted >= options.frames)
            return false;
        } else if (!size.width || !size.height) {
          SDL_Delay (40);
          last_submission = Clock::now ();
        } else {
          if (now - last_submission > std::chrono::seconds (8))
            throw std::runtime_error ("No drawable or GPU progress for 8 s");
          if (const auto watch = frames.waiting_for ())
            device.wait_for_frame (watch->serial,
                                   std::chrono::milliseconds (4));
          else
            SDL_Delay (1);
        }
        if (window && now - title > std::chrono::milliseconds (400)) {
          const auto label = "Moppe  /  Flight Atelier     ·     " +
                             std::to_string (target.drawing ().patches) +
                             " patches     ·     " +
                             std::to_string (size.limit) + " in flight max";
          SDL_SetWindowTitle (window.get (), label.c_str ());
          title = now;
        }
        return true;
      });
      frames.finish ();
      const auto counts = frames.counts ();
      const auto drawing = target.drawing ();
      std::cerr << "submitted=" << counts.submitted
                << " retired=" << counts.retired << " peak=" << counts.peak
                << " deferred=" << counts.deferred
                << " misses=" << counts.misses << " patches=" << drawing.patches
                << " uploads=" << drawing.uploads
                << " batches=" << drawing.scrolls << '\n';
      for (const auto& timing : device.pass_timings ())
        std::cerr << "  " << timing.label << " " << timing.milliseconds
                  << " ms\n";
      return 0;
    }
  }
}

int main (int argc, char** argv) {
  try {
    const auto result = moppe::flight::run (moppe::flight::parse (argc, argv));
    SDL_Quit ();
    return result;
  } catch (const std::exception& e) {
    std::cerr << "atelier-flight failed, " << e.what () << '\n';
    SDL_Quit ();
    return -1;
  }
}
