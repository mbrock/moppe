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
#include <memory>
#include <set>
#include <utility>

namespace moppe::garden {
  using Key = platform::Key;
  using Mouse = platform::PointerButton;

  // One open property. All background studies end with this session.
  class Garden {
  public:
    Garden (Survey site, Options options, Panel&, game::Atmosphere&);
    ~Garden ();
    void setup (render::Renderer& r, int width, int height);
    void resize (int w, int h);
    void tick (seconds_t dt, int frame);
    bool render (render::Renderer& r, int frame);
    enum class Change { none, library, edit_site, apply_site, discard_site };
    Change change () {
      return std::exchange (m_change, Change::none);
    }
    std::unique_ptr<Garden> edit_site (render::Renderer&);
    std::unique_ptr<Garden> apply_site (render::Renderer&,
                                        const Garden& previous);
    void say (std::string message);
    const fs::path& directory () const {
      return m_site.directory;
    }
    void key (Key k, bool down);
    void text_input (const char* utf8);
    void pointer_move (points_t, points_t, points_t, points_t);
    void pointer_button (Mouse, bool, points_t, points_t);
    void pointer_scroll (points_t, points_t, platform::wheel_travel_t);

  private:
    game::Soundscape listen (const game::SkyReading& sky,
                             const Frame& view) const;
    Visibility camera_visibility () const;
    Frame camera () const;
    void clock (hours_t h);
    void routes (render::Renderer& r);
    const Plan& visible_plan () const;
    void sync_supply ();
    void show_plan (bool visible);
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
    void act (Action action, int arg = 0, proportion_t fraction = {});
    void cancel (bool keep_ruler = false);
    void begin_edit (Field);
    bool finish_edit (bool accept);
    bool change_item (Proposal, bool geometry = true);
    void layout_action (Action, int arg);
    void group_action (Action, int arg);
    void arrange_at (std::optional<plan_position_t> at = {});
    void pin_arrangement ();
    void arrange_action (Action, int arg);
    void load_reference ();
    void open_reference (const fs::path&);
    void picture_ready ();
    void trace_action (TraceAction);
    void trace_key (Key);
    void trace_down ();
    void trace_move ();
    void trace_up ();
    void select_action (Action, int arg = 0);
    void finish_selection (bool drop);
    void select_down ();
    void select_move ();
    void select_up ();
    std::optional<plan_position_t> pointer_ground () const;
    void click ();
    void menu ();
    void water (seconds_t dt);
    std::optional<Chore> fixture () const;
    bool digger_hit () const;
    std::optional<plan_position_t> pick () const;
    std::optional<Proposal> bed_here () const;
    void tend (std::optional<Crop> crop);
    void place_here (Proposal);
    void preview (Proposal, int except = -1);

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
    Panel& m_panel;
    game::Atmosphere& m_air;
    Shade m_world, m_proposals, m_unplanted;
    std::optional<Shade> m_other;
    Access m_access;
    std::optional<meters_t> m_painted_reach;
    bool m_layout_dirty = true, m_origin_dirty = true;
    int m_w = 0, m_h = 0;
    Change m_change = Change::none;
    std::optional<Plan> m_original;
    points_t m_x = -1.f * u::pt, m_y = -1.f * u::pt, m_x0 {}, m_y0 {};
    degrees_t m_initial {};
    std::set<Key> m_held;
    bool m_changed = false, m_reset = true, m_export = false;
    bool m_down = false, m_secondary = false, m_dragged = false;
    std::optional<seconds_t> m_trigger;
    std::optional<Button> m_button;
    // A drag never mutates the committed design. Its origin stays fixed
    // through invalid positions and Escape can discard it at any time.
    std::optional<plan_position_t> m_anchor;
    fs::path m_snapshot;
    std::future<fs::path> m_picture_picker;
    game::VideoRecorder m_video;
    std::optional<game::Soundtrack> m_soundtrack;
    seconds_t m_due {};
    std::optional<SunMap> m_map;
    std::stop_source m_cancel;
    std::future<SunMap> m_job;
    std::future<PrintFiles> m_print;
  };
}
