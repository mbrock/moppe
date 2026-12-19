#pragma once

#include "digger.hh"
#include "launch.hh"
#include "layouts.hh"
#include "panel.hh"
#include "person.hh"
#include "print.hh"
#include "scene.hh"

#include <moppe/game/soundtrack.hh>
#include <moppe/game/video.hh>

#include <future>
#include <set>

namespace moppe::garden {
  using Key = platform::Key;
  using Mouse = platform::PointerButton;

  class Garden : public platform::Game {
  public:
    Garden (Survey site, Options options);
    ~Garden () override;
    void setup (render::Renderer& r, int width, int height) override;
    void resize (int w, int h) override;
    platform::Audio* audio () override;
    std::optional<platform::host_time_t> script_seconds () const override;
    void tick (seconds_t dt) override;
    void render (render::Renderer& r) override;
    void key (Key k, bool down) override;
    void text_input (const char* utf8) override;
    void pointer_move (points_t, points_t, points_t, points_t) override;
    void pointer_button (Mouse, bool, points_t, points_t) override;
    void pointer_scroll (points_t, points_t, platform::wheel_travel_t) override;

  private:
    game::Soundscape listen (const game::SkyReading& sky,
                             const Frame& view) const;
    bool automated () const;
    Visibility camera_visibility () const;
    Frame camera () const;
    void say (std::string message);
    void clock (hours_t h);
    void routes (render::Renderer& r);
    void invalidate ();
    const Shade* light_reference () const {
      if (m_other)
        return &*m_other;
      return m_view.difference ? &m_unplanted : nullptr;
    }

    void study (render::Renderer& r);
    void compare_light ();
    void save (bool geometry = true);
    void hover ();
    void act (Action action, int arg = 0, float fraction = 0);
    void cancel (bool keep_ruler = false);
    void finish_name (bool accept);
    void layout_action (Action, int arg);
    void click ();
    void menu ();
    void water (seconds_t dt);
    std::optional<Chore> fixture () const;
    bool digger_hit () const;
    std::optional<plan_position_t> pick () const;
    std::optional<Plant> bed_here () const;
    void tend (std::optional<Crop> crop);
    void plant_here (Plant);
    void preview (Plant, int except = -1);

    Survey m_site;
    Options m_options;
    Layouts m_layouts;
    LayoutMenu m_menu;
    Plan m_plan;
    Gardener m_person;
    Digger m_digger;
    std::optional<degrees_t> m_yaw;
    std::optional<meters_t> m_distance;
    std::optional<degrees_t> m_pitch;
    View m_view;
    Inspect m_inspect;
    Scene m_scene;
    Panel m_panel;
    Shade m_world, m_proposals, m_unplanted;
    std::optional<Shade> m_other;
    Access m_access;
    bool m_layout_dirty = true, m_origin_dirty = true;
    int m_frames = 0, m_w = 0, m_h = 0;
    float m_x = -1, m_y = -1, m_x0 = 0, m_y0 = 0;
    degrees_t m_initial {};
    std::set<Key> m_held;
    bool m_changed = false, m_reset = true, m_export = false;
    bool m_down = false, m_secondary = false, m_dragged = false;
    std::optional<seconds_t> m_trigger;
    std::optional<Button> m_button;
    // A drag never mutates the committed design. Its origin stays fixed
    // through invalid positions and Escape can discard it at any time.
    std::optional<plan_position_t> m_anchor;
    std::string m_old_name;
    fs::path m_snapshot;
    game::VideoRecorder m_video;
    game::Atmosphere m_air;
    std::optional<game::Soundtrack> m_soundtrack;
    seconds_t m_due {};
    std::optional<SunMap> m_map;
    std::stop_source m_cancel;
    std::future<SunMap> m_job;
    std::future<PrintFiles> m_print;
  };
}
