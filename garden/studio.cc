#include "garden.hh"
#include "library.hh"
#include "paper.hh"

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
          m_garden.emplace (std::move (*site), m_options, m_panel, m_air);
      }

      void setup (render::Renderer& r, int width, int height) override {
        resize (width, height);
        m_panel.load (r);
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

      std::optional<platform::host_time_t> script_seconds () const override {
        if (!m_options.automated ())
          return {};
        return platform::host_time (double (m_frames) / m_options.fps);
      }

      void tick (seconds_t dt) override {
        if (m_garden)
          m_garden->tick (dt, m_frames);
      }

      void render (render::Renderer& r) override {
        if (m_library)
          switch_project (r);
        if (m_garden) {
          if (m_garden->render (r, m_frames))
            ++m_frames;
          return;
        }
        render::FrameParams fp;
        fp.view = Mat4 ();
        fp.proj = Mat4 ();
        fp.clear_color = panel::pine;
        if (!r.begin_frame (fp))
          return;
        m_panel.welcome (r, *m_library, m_width, m_height, m_x, m_y);
        const bool done =
          !m_options.capture.empty () && m_frames + 1 == m_options.frames;
        if (done)
          r.request_screenshot (m_options.capture.string ());
        r.end_frame ();
        ++m_frames;
        if (done)
          platform::request_quit ();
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
      void switch_project (render::Renderer& r) {
        auto& menu = *m_library;
        if (m_garden) {
          if (!m_garden->leaving ())
            return;
          const auto site = m_garden->directory ();
          m_garden.reset ();
          m_air.listen ({});
          m_panel.reset ();
          menu.browse (site);
          r.reset_temporal_state ();
          return;
        }
        try {
          if (auto site = menu.open ()) {
            auto options = m_options;
            options.directory = site->directory;
            options.plan = site->directory.parent_path () / "design.garden";
            options.resume = true;
            m_panel.reset ();
            m_garden.emplace (std::move (*site), options, m_panel, m_air);
            m_garden->setup (r, m_width, m_height);
            platform::set_text_input (false);
            menu.preview.reset ();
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
      Panel m_panel;
      std::optional<Library> m_library;
      std::optional<Garden> m_garden;
      int m_width = 0, m_height = 0, m_frames = 0;
      points_t m_x = -1.f * u::pt, m_y = -1.f * u::pt;
    };
  }

  int run_planner (Options options,
                   const platform::Config& window,
                   std::optional<Survey> site) {
    Studio studio (std::move (options), std::move (site));
    return platform::run (studio, window);
  }
}
