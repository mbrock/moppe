#include "garden.hh"
#include "library.hh"
#include "paper.hh"

#include <moppe/platform/input.hh>
#include <moppe/shared/soundtrack.hh>
#include <moppe/shared/video.hh>

#include <iostream>

namespace moppe::garden {
  namespace {
    // One SDL host for the lifetime of the app. A project can be replaced
    // without replacing the audio source or reloading the fonts.
    class Studio final : public platform::Game {
    public:
      Studio (Options options, std::optional<Survey> site)
          : m_options (std::move (options)) {
        if (site)
          m_garden =
            std::make_unique<Garden> (std::move (*site), m_options, m_panel);
      }

      void setup (render::Renderer& r, int width, int height) override {
        resize (width, height);
        m_panel.load (r);
        if (!m_options.video.empty ())
          m_video.begin (m_options.video.string (), m_options.fps);
        if (!m_options.audio.empty ())
          m_video.soundtrack (m_options.audio.string (),
                              game::SoundtrackMix::full);
        if (m_garden)
          m_garden->setup (r, width, height);
        else
          m_library.emplace (m_options.projects);
      }

      void resize (int w, int h) override {
        m_width = w;
        m_height = h;
        if (m_garden)
          m_garden->resize (w, h);
      }

      platform::Audio* audio () override {
        return m_options.automated () ? nullptr : &m_air;
      }

      TouchMode touch_mode () const override {
        if (m_garden && m_garden->riding ())
          return TouchMode::direct;
        return m_garden ? m_garden->touch_mode () : TouchMode::editor;
      }

      void controls (const platform::ControlState& state) override {
        if (m_garden)
          m_garden->controls (state);
      }

      std::optional<platform::host_time_t> script_seconds () const override {
        if (!m_options.automated ())
          return {};
        return platform::host_time (double (m_frames) / m_options.fps);
      }

      void tick (seconds_t dt) override {
        if (m_options.automated ())
          dt = (1.f / m_options.fps) * u::s;
        if (m_garden)
          m_garden->tick (dt, m_frames);
      }

      void render (render::Renderer& r) override {
        if (m_garden)
          switch_session (r);
        else if (m_library)
          open_project (r);
        if (m_garden && m_garden->on_bike ())
          platform::offer_actions ({ { Key::Mount, "Kliv av" },
                                     { Key::R, "Bakhjul" },
                                     { Key::Shift, "Bromsa" },
                                     { Key::Space, "Boost" } });
        else if (m_garden && m_garden->riding ())
          platform::offer_actions (
            { { Key::Mount, "Kliv av" }, { Key::Space, "Bromsa" } });
        else
          platform::offer_actions ({});
        if (m_options.automated ()) {
          const auto elapsed = m_last_press ? float (m_frames - *m_last_press) /
                                                m_options.fps * u::s
                                            : 1.f * u::s;
          m_panel.record_pointer (m_x, m_y, elapsed);
        }
        game::Soundscape sound;
        if (m_garden) {
          if (!m_garden->draw (r, sound))
            return;
          if (!m_options.automated ())
            m_air.listen (sound);
        } else {
          render::FrameParams fp;
          fp.view = Mat4 ();
          fp.proj = Mat4 ();
          fp.clear_color = panel::pine;
          if (!r.begin_frame (fp))
            return;
          m_panel.welcome (r, *m_library, m_width, m_height, m_x, m_y);
        }

        // A take can include the library, a site draft and several layouts.
        // Count only completed frames, on one clock for the entire take.
        const bool done =
          m_options.automated () && m_frames + 1 >= m_options.frames;
        if (done && !m_options.capture.empty ())
          r.request_screenshot (m_options.capture.string ());
        m_video.request (r, sound);
        r.end_frame ();
        ++m_frames;
        if (done) {
          if (m_garden)
            m_garden->report ();
          m_video.finish ();
          platform::request_quit ();
        }
      }

      bool draws_cursor () const override {
        return !m_options.automated () && m_garden && m_garden->draws_cursor ();
      }

      void
      cursor_position (std::optional<platform::CursorPosition> tip) override {
        if (m_garden)
          m_garden->cursor_position (tip);
      }

      void key (Key k, bool down) override {
        if (m_garden)
          m_garden->key (k, down);
        else
          m_library->key (k, down);
      }

      void text_input (const char* utf8) override {
        if (m_garden)
          m_garden->text_input (utf8);
        else
          m_library->text (utf8);
      }

      void
      pointer_move (points_t x, points_t y, points_t dx, points_t dy) override {
        m_x = x;
        m_y = y;
        if (m_garden)
          m_garden->pointer_move (x, y, dx, dy);
        else
          m_library->pointer (Library::Pointer::move, m_width, m_height, x, y);
      }

      void
      pointer_button (Mouse b, bool down, points_t x, points_t y) override {
        m_x = x;
        m_y = y;
        if (down)
          m_last_press = m_frames;
        if (m_garden)
          m_garden->pointer_button (b, down, x, y);
        else if (b == Mouse::Primary) {
          if (down)
            if (auto hit = m_panel.button (m_x, m_y))
              return m_library->act (hit->action, hit->argument);
          using P = Library::Pointer;
          m_library->pointer (
            down ? P::press : P::release, m_width, m_height, x, y);
        }
      }

      void pointer_scroll (points_t x,
                           points_t y,
                           platform::wheel_travel_t delta) override {
        if (m_garden)
          m_garden->pointer_scroll (x, y, delta);
      }

    private:
      void switch_session (render::Renderer& r) {
        using Change = Garden::Change;
        const auto change = m_garden->change ();
        if (change == Change::none)
          return;
        try {
          switch (change) {
          case Change::library: {
            const auto site = m_garden->directory ();
            m_garden.reset ();
            m_air.listen ({});
            m_library->browse (site);
            break;
          }
          case Change::edit_site: {
            auto draft = m_garden->edit_site (r);
            m_previous = std::exchange (m_garden, std::move (draft));
            break;
          }
          case Change::apply_site:
            m_garden = m_garden->apply_site (r, *m_previous);
            m_previous.reset ();
            break;
          case Change::discard_site:
            m_garden = std::move (m_previous);
            m_garden->resize (m_width, m_height);
            m_garden->say ("Site changes discarded.");
            break;
          case Change::none:
            break;
          }
          m_panel.reset ();
          r.reset_temporal_state ();
        } catch (const std::exception& e) {
          if (m_garden)
            m_garden->say (e.what ());
          std::cerr << "Dārzs: " << e.what () << '\n';
        }
      }

      void open_project (render::Renderer& r) {
        auto& menu = *m_library;
        try {
          if (auto site = menu.open ()) {
            auto options = m_options;
            options.directory = site->directory;
            if (options.use_arrival && site->arrival && !menu.revising)
              options.mode = Mode::garden;
            options.plan = site->directory.parent_path () / "design.garden";
            options.resume = true;
            m_panel.reset ();
            m_garden =
              std::make_unique<Garden> (std::move (*site), options, m_panel);
            m_garden->setup (r, m_width, m_height);
            platform::set_text_input (false);
            menu.preview.reset ();
            menu.relief.clear ();
            menu.source.reset ();
            menu.layout = {};
          }
        } catch (const std::exception& e) {
          // A problem with one project must leave the others accessible.
          m_garden.reset ();
          menu.error = e.what ();
          std::cerr << "Dārzs: " << menu.error << '\n';
        }
      }

      Options m_options;
      game::Atmosphere m_air;
      game::VideoRecorder m_video;
      Panel m_panel;
      std::optional<Library> m_library;
      std::optional<int> m_last_press;
      std::unique_ptr<Garden> m_garden, m_previous;
      int m_width = 0, m_height = 0, m_frames = 0;
      points_t m_x = -1.f * u::pt, m_y = -1.f * u::pt;
    };
  }

  int run_planner (Options options,
                   const platform::Config& window,
                   std::optional<Survey> site) {
    return platform::run (
      std::make_unique<Studio> (std::move (options), std::move (site)), window);
  }
}
