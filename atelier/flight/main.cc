#include <atelier/flight/preview.hh>
#include <atelier/flight/scene.hh>
#include <atelier/flight/surface.hh>
#include <atelier/flight/timing.hh>
#include <atelier/flight/trail.hh>
#include <moppe/renderer/core/frames.hh>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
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
      Recipe recipe;
      int era = -1;
      bool help = false, trace = false, grow = false, preview = true;
      bool descent = false, walk = false, duet = false;
      std::optional<Peer> peer;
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
        else if (arg == "--walk")
          o.walk = true;
        else if (arg == "--duet")
          o.duet = o.walk = true;
        else if (arg == "--pair") {
          const auto ports = value ();
          const auto split = ports.find (':');
          if (split == ports.npos)
            throw std::invalid_argument ("Use --pair LOCAL:REMOTE");
          const auto own =
            number<std::uint16_t> (ports.substr (0, split), 1, 65535);
          const auto other =
            number<std::uint16_t> (ports.substr (split + 1), 1, 65535);
          if (own == other)
            throw std::invalid_argument ("Use two distinct companion ports");
          o.peer = Peer { own, other, 0, own > other };
          o.walk = true;
        } else if (arg == "--land")
          o.land = value ();
        else if (arg == "--grow")
          o.grow = true;
        else if (arg == "--descent") {
          o.grow = true;
          o.descent = true;
        } else if (arg == "--no-preview") {
          o.grow = true;
          o.preview = false;
        } else if (arg == "--seed") {
          o.grow = true;
          o.recipe.seed = terrain::Seed { number (
            value (), 0u, std::numeric_limits<std::uint32_t>::max ()) };
        } else if (arg == "--world-size") {
          o.grow = true;
          o.recipe.period = (1000.0f * number (value (), 1.0f, 100.0f)) * u::m;
        } else if (arg == "--resolution") {
          o.grow = true;
          o.recipe.resolution = number (value (), 128, 4096);
        } else if (arg == "--era") {
          o.grow = true;
          o.era = number (value (), 0, 40);
        } else if (arg == "--frames")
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
      if (!o.land.empty () && o.grow)
        throw std::invalid_argument ("Choose either --land or --grow");
      if (!o.preview && (o.era >= 0 || o.descent))
        throw std::invalid_argument ("--era and --descent require the preview");
      if (o.duet && o.peer)
        throw std::invalid_argument ("Choose either --duet or --pair");
      if (o.walk && o.era >= 0)
        throw std::invalid_argument ("Walking needs the finished landscape");
      if (o.era >= 0 && o.descent)
        throw std::invalid_argument ("Choose either --descent or --era");
      if (o.grow)
        o.recipe.backend = terrain::local_evolution_backend ();
      if ((!o.capture.empty () || o.era >= 0) && !o.frames)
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
      case Kind::resize:
        std::cerr << "resize " << e.window.width << 'x' << e.window.height
                  << '\n';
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
      case Kind::recorded:
        std::cerr << "recorded";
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
            m_field (options.land.empty ()
                       ? valley ()
                       : load_land (options.land,
                                    options.peer || options.duet ? &m_world
                                                                 : nullptr)),
            m_scene (device, m_field),
            m_view (tour (options.walk ? seconds_t {} : options.start,
                          !options.land.empty ())),
            m_recipe (options.recipe) {
        if (options.grow)
          grow ();
        else if (options.walk)
          land ();
      }

      nhal::FrameProgress progress () const override {
        return m_device.frame_progress ().value ();
      }
      void resize (std::uint32_t w, std::uint32_t h) override {
        m_device.resize_surface (w, h);
      }
      bool acquire () override {
        return m_device.begin_frame ();
      }
      void land () {
        m_scene.prepare_walk ();
        auto ground = walking_ground (m_field);
        const auto place = landfall (ground, m_view);
        const auto yaw = m_view.yaw.numerical_value_in (u::rad);
        const auto beside =
          place + plan_displacement (
                    (1.6f * std::cos (yaw) + .62f * std::sin (yaw)) * u::m,
                    (-1.6f * std::sin (yaw) + .62f * std::cos (yaw)) * u::m);
        auto peer = m_options.peer;
        if (m_options.duet)
          peer = Peer { .shared_clock = true };
        if (peer)
          peer->world = m_world;
        m_trail = std::make_unique<Trail> (
          ground, peer && peer->second ? beside : place, m_view, peer);
        if (m_options.duet) {
          m_partner = std::make_unique<Trail> (
            std::move (ground),
            beside,
            m_view,
            Peer { 0, m_trail->port (), m_world, true, true });
          m_trail->join (m_partner->port ());
        }
        walk_step (m_options.frames ? m_options.start : seconds_t {});
        m_free = true;
        m_paused = false;
      }

      void take_off () {
        m_trail.reset ();
        m_partner.reset ();
      }

      void walk_step (seconds_t dt, std::optional<Controls> controls = {}) {
        // For a scripted seek, keep the two independent hosts in step.
        // Each talks only to its own loopback socket.
        if (m_partner && !controls) {
          const auto batches = std::max (
            1, static_cast<int> (std::ceil (seconds_value (dt) * 60)));
          for (int i = 0; i < batches; ++i) {
            m_partner->tour (dt / batches);
            m_trail->tour (dt / batches);
          }
        } else if (controls) {
          if (m_partner)
            m_partner->tour (dt);
          m_trail->advance (dt, *controls);
        } else
          m_trail->tour (dt);
        m_view = m_trail->camera ();
      }

      void grow () {
        m_land = m_trail || (!m_generated && m_options.walk);
        take_off ();
        m_recipe.backend = terrain::local_evolution_backend ();
        if (m_generated)
          ++m_recipe.seed.value;
        m_started = Clock::now ();
        m_growth = std::make_unique<Formation> (
          m_recipe, m_options.preview, m_options.era);
        if (m_options.preview) {
          if (!m_preview)
            m_preview = std::make_unique<Preview> (m_device, m_recipe);
        }
        m_arrival = tour (m_land ? seconds_t {} : m_options.start, true);
        m_staged.reset ();
        m_display = 0.0f * proportion[one];
        m_elapsed = 0.0f * u::s;
        m_seen = m_previews = 0;
        m_skip = false;
        m_reported = false;
      }

      bool growing () const {
        return bool (m_growth);
      }

      bool finished () const {
        return m_options.frames && m_shots >= m_options.frames;
      }

      std::string label () const {
        if (m_trail) {
          if (m_trail->walkers ().size () > 1)
            return "Walking together";
          if (m_trail->steps ().rejected)
            return "Check companion world";
          return m_trail->walkers ().front ().swimming ? "Swimming" : "On foot";
        }
        if (!m_growth)
          return std::to_string (drawing ().patches) + " patches";
        const auto maps = m_growth->history ();
        if (maps.empty ())
          return "Surveying seed " + std::to_string (m_recipe.seed.value);
        return "Orogeny  " + std::to_string (maps.back ().step) + " / " +
               std::to_string (maps.back ().total);
      }

      void depart () {
        m_growth.reset ();
        m_fade.reset ();
        if (m_preview)
          m_preview->release ();
        if (m_land)
          land ();
        std::cerr << "flight_ms=" << elapsed_ms () << '\n';
      }

      bool update (seconds_t dt) {
        // Each game is pumped by its host. A blocked acquire can cause
        // many polls of the same script frame. Advance its input once.
        if (!m_growth) {
          if (m_trail && m_options.frames && m_shots != m_played) {
            walk_step (m_options.step);
            m_played = m_shots;
          }
          return true;
        }
        if (m_fade) {
          *m_fade += dt;
          if (m_skip || *m_fade >= dissolve)
            depart ();
          return true;
        }
        m_growth->poll ();
        m_elapsed += dt;
        const auto maps = m_growth->history ();
        if (m_options.trace && maps.size () != m_seen) {
          for (std::size_t i = m_seen; i < maps.size (); ++i)
            std::cerr << "map step=" << maps[i].step << "/" << maps[i].total
                      << " samples=" << maps[i].heights.size ()
                      << " at=" << elapsed_ms () << "ms\n";
          m_seen = maps.size ();
        }
        const World world = m_growth->result ();
        if (world && !m_reported) {
          m_reported = true;
          std::cerr << "world seed=" << m_recipe.seed.value
                    << " size=" << m_recipe.resolution
                    << " backend=" << terrain::backend_name (m_recipe.backend)
                    << " geology_ms=" << seconds_value (world->geology) * 1000
                    << " evolution_ms="
                    << seconds_value (world->evolution) * 1000
                    << " ready_ms=" << elapsed_ms () << " maps=" << maps.size ()
                    << " preview_frames=" << m_previews
                    << " height_hash=" << std::hex << world->fingerprint
                    << std::dec << '\n';
          clearance (m_arrival, world->field);
          if (m_options.era < 0) {
            m_staged.emplace (world->field);
            m_staged->prime (plan (m_arrival.eye));
          }
        }
        if (!maps.empty ()) {
          const auto available =
            static_cast<float> (maps.back ().step) / maps.back ().total;
          const auto current = m_display.numerical_value_in (one);
          const auto speed = std::max (0.25f, (available - current) * 2.4f);
          m_display =
            std::min (available, current + speed * seconds_value (dt)) *
            proportion[one];
          if (world && m_options.era >= 0)
            m_display = static_cast<float> (m_options.era) /
                        maps.back ().total * proportion[one];
        }
        const bool skip = m_skip || !m_options.preview ||
                          (m_options.frames && !m_options.descent);
        if (m_staged && m_staged->ready () &&
            (skip || m_display >= 1.0f * proportion[one])) {
          m_field = world->field;
          const auto n = world->recipe.resolution;
          const auto dx = world->recipe.period / n;
          m_world = world_id (world->fingerprint,
                              terrain::TerrainDomain (n, n, dx, dx));
          m_scene.install (std::move (*m_staged));
          m_staged.reset ();
          m_free = m_paused = false;
          m_generated = true;
          m_view = m_arrival;
          if (skip)
            depart ();
          else
            m_fade = 0.0f * u::s;
          return true;
        }
        return !maps.empty ();
      }

      void retire (Frame frame) override {
        m_scene.retire (frame);
      }

      void record (Frame frame) {
        if (m_fade) {
          const auto image =
            m_preview->snapshot (m_growth->history (), m_arrival, m_elapsed);
          const auto t = (*m_fade / dissolve).numerical_value_in (one);
          m_scene.draw (frame,
                        m_arrival,
                        image,
                        (1 - t * t * (3 - 2 * t)) * proportion[one]);
          return;
        }
        const bool specimen =
          m_growth && m_options.era >= 0 && m_growth->result ();
        if (m_growth) {
          const auto time =
            specimen
              ? m_options.start + m_options.step * static_cast<float> (m_shots)
              : m_elapsed;
          m_preview->draw (m_growth->history (), m_display, m_arrival, time);
          ++m_previews;
          if (!specimen)
            return;
        } else {
          if (m_options.frames) {
            if (!m_trail)
              m_view = tour (m_options.start +
                               m_options.step * static_cast<float> (m_shots),
                             from_land ());
            // Settle the final sample regardless of worker or GPU timing.
            m_view.synchronous = m_shots + 1 == m_options.frames;
          }
          if (!m_trail)
            clearance (m_view, m_field);
          m_scene.draw (frame, m_view, {}, {}, m_trail.get ());
        }
        ++m_shots;
        if (!m_options.capture.empty () && finished ()) {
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
        Controls walk;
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
            if (key == SDLK_G && !m_growth)
              grow ();
            if (m_growth) {
              if (key == SDLK_SPACE)
                m_skip = true;
              continue;
            }
            if (key == SDLK_F) {
              if (m_trail) {
                take_off ();
                m_free = true;
              } else
                land ();
            }
            if (key == SDLK_SPACE && m_trail)
              walk.jump = true;
            if (key == SDLK_P || (key == SDLK_SPACE && !m_trail))
              m_paused = !m_paused;
            if (key == SDLK_R) {
              take_off ();
              m_view = tour (m_options.start, from_land ());
              m_free = m_paused = false;
            }
          }
          if (!m_growth && e.type == SDL_EVENT_MOUSE_MOTION &&
              (e.motion.state & SDL_BUTTON_LMASK)) {
            m_free = true;
            if (m_trail) {
              walk.turn += e.motion.xrel * .003f * u::rad;
              walk.tilt -= e.motion.yrel * .003f * u::rad;
            } else {
              m_view.yaw += e.motion.xrel * 0.003f * heading[u::rad];
              m_view.pitch -= e.motion.yrel * 0.003f * inclination[u::rad];
            }
          }
        }
        int w = 0, h = 0;
        if (!(SDL_GetWindowFlags (window) & SDL_WINDOW_MINIMIZED))
          SDL_GetWindowSizeInPixels (window, &w, &h);
        size.width = std::max (0, w);
        size.height = std::max (0, h);
        if (!w || !h || m_growth)
          return true;

        const auto* keys = SDL_GetKeyboardState (nullptr);
        const auto forward = keys[SDL_SCANCODE_W] - keys[SDL_SCANCODE_S];
        const auto right = keys[SDL_SCANCODE_D] - keys[SDL_SCANCODE_A];
        const auto up = keys[SDL_SCANCODE_E] - keys[SDL_SCANCODE_Q];
        const auto pan = keys[SDL_SCANCODE_RIGHT] - keys[SDL_SCANCODE_LEFT];
        const auto tilt = keys[SDL_SCANCODE_UP] - keys[SDL_SCANCODE_DOWN];
        if (m_trail) {
          walk.forward = static_cast<float> (forward) * control_signal[one];
          walk.right = static_cast<float> (right) * control_signal[one];
          walk.lift =
            (keys[SDL_SCANCODE_SPACE] ? 1.f : static_cast<float> (up)) *
            control_signal[one];
          walk.run = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
          walk.turn += pan * (1.95f * u::rad / u::s) * dt;
          walk.tilt += tilt * (1.2f * u::rad / u::s) * dt;
          if (!m_paused)
            walk_step (dt, walk);
          else
            m_trail->advance ({}, {});
          return true;
        }
        if (forward || right || up || pan || tilt)
          m_free = true;
        if (!m_paused)
          m_view.time += dt;
        if (!m_free) {
          m_view = tour (m_view.time, from_land ());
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

      void report () const {
        if (m_trail) {
          const auto steps = m_trail->steps ();
          const auto feet = position_value (m_trail->walkers ()[0].position);
          std::cerr << "trail ticks=" << steps.ticks << " jumps=" << steps.jumps
                    << " landings=" << steps.landings
                    << " swimming=" << steps.strokes << " feet=" << feet[0]
                    << "," << feet[1] << "," << feet[2] << '\n';
          if (m_trail->port ())
            std::cerr << "companion port=" << m_trail->port ()
                      << " sent=" << steps.sent
                      << " accepted=" << steps.received
                      << " rejected=" << steps.rejected
                      << " players=" << m_trail->walkers ().size () << '\n';
        }
      }

      Drawing drawing () const {
        return m_scene.stats ();
      }

    private:
      static void clearance (View& view, const terrain::ElevationField& field) {
        const auto at = plan (view.eye);
        const auto ground =
          terrain::surface_elevation_value (field (at)) * u::m;
        view.eye =
          at_height (at,
                     std::max (y_of (view.eye),
                               std::max (ground, view.sea) + 7.0f * u::m));
      }

      bool from_land () const {
        return m_generated || !m_options.land.empty ();
      }

      double elapsed_ms () const {
        return std::chrono::duration<double, std::milli> (Clock::now () -
                                                          m_started)
          .count ();
      }

      struct Receipt {
        std::exception_ptr failure;
        bool saved = false;
      };

      nhal::Device& m_device;
      const Options& m_options;
      // The procedural valley has no elevation file. Its revision
      // identifies both the generator and its fixed seed.
      std::uint64_t m_world = 0x56414c4c45590001ULL;
      terrain::ElevationField m_field;
      Scene m_scene;
      View m_view;
      std::unique_ptr<Trail> m_trail, m_partner;
      bool m_land = false;
      Recipe m_recipe;
      std::unique_ptr<Formation> m_growth;
      std::unique_ptr<Preview> m_preview;
      std::optional<Tiles> m_staged;
      View m_arrival {};
      Clock::time_point m_started {};
      static constexpr seconds_t dissolve = 0.38f * u::s;
      std::optional<seconds_t> m_fade;
      seconds_t m_elapsed {};
      proportion_t m_display {};
      std::size_t m_seen = 0, m_previews = 0;
      std::uint64_t m_shots = 0, m_played = 0;
      bool m_skip = false, m_generated = false, m_reported = false;
      std::shared_ptr<Receipt> m_receipt;
      bool m_free = false, m_paused = false;
    };

    int run (const Options& options) {
      if (options.help) {
        std::cout << "atelier-flight [--land FILE.arrows] [--size WxH] "
                     "[--limit 1|2|3] [--start SEC]\n"
                     "  [--grow [--seed N] [--resolution N] [--world-size KM]\n"
                     "    [--era 0..40 | --no-preview | --descent]]\n"
                     "  [--frames N] [--step SEC] [--capture OUTPUT.png] "
                     "[--trace]\n"
                     "--duet walks with a scripted companion on loopback.\n"
                     "--pair LOCAL:REMOTE links two hosts on this computer.\n"
                     "--walk starts on foot. F lands or flies again.\n"
                     "On foot WASD moves, Space jumps, Shift runs, P pauses.\n"
                     "WASD fly, Q/E lower/raise, Shift boost, arrows or drag "
                     "to look.\nG grows a new world, Space pauses time "
                     "or skips the descent.\nR restarts the tour, "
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
      Cadence cadence;
      bool survey = target.growing ();
      auto title = last;
      auto next_map = last;
      Surface::run ([&] {
        const auto now = Clock::now ();
        const auto dt = seconds (
          std::min (0.05f, std::chrono::duration<float> (now - last).count ()));
        last = now;
        if (window && !target.input (window.get (), size, dt))
          return false;
        if (!target.update (dt)) {
          SDL_Delay (1);
          last_submission = Clock::now ();
          return true;
        }
        // The survey shares a GPU with the solver. Limit its offers
        // while allowing input and completed work to make progress.
        if (target.growing () && now < next_map) {
          SDL_Delay (1);
          return true;
        }
        if (const auto frame = frames.acquire (size)) {
          target.record (*frame);
          frames.present (*frame);
          if (target.growing ())
            next_map = now + std::chrono::microseconds (16667);
          if (survey != target.growing ()) {
            cadence.report (survey ? "survey" : "flight");
            cadence.reset ();
            survey = target.growing ();
          }
          cadence.submit ();
          last_submission = now;
          if (target.finished ())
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
                             target.label () + "     ·     " +
                             std::to_string (size.limit) + " in flight max";
          SDL_SetWindowTitle (window.get (), label.c_str ());
          title = now;
        }
        return true;
      });
      frames.finish ();
      cadence.report (survey ? "survey" : "flight");
      target.report ();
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
