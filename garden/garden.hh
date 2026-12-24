#pragma once

#include "christmas.hh"
#include "digger.hh"
#include "launch.hh"
#include "layouts.hh"
#include "panel.hh"
#include "person.hh"
#include "print.hh"
#include "scene.hh"
#include "survey_fleet.hh"
#include "wheel.hh"

#include <moppe/game/chase_camera.hh>
#include <moppe/game/input_frame_adapter.hh>
#include <moppe/platform/local_file.hh>
#include <moppe/platform/threads.hh>
#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/cursor.hh>
#include <moppe/shared/point_tap.hh>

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
    Garden (Survey site, Options options, Panel&);
    ~Garden ();
    void setup (render::Renderer& r, int width, int height);
    void resize (int w, int h);
    void tick (seconds_t dt, int frame);
    // A successful draw leaves a frame open for Studio to record and end.
    bool draw (render::Renderer&, game::Soundscape&);
    void report () const;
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
    bool riding () const {
      return m_view.riding.has_value ();
    }
    bool on_bike () const {
      return m_view.riding == Ride::bike;
    }
    void controls (const platform::ControlState& state) {
      if (riding ())
        m_driver.controls (state);
    }
    void text_input (const char* utf8);
    platform::Game::TouchMode touch_mode () const {
      using Touch = platform::Game::TouchMode;
      if (m_wheel.open ())
        return Touch::dialog;
      if (m_view.on_foot () && m_person.water ().armed () && !m_menu.visible ())
        return Touch::adventure;
      return Touch::editor;
    }
    bool draws_cursor () const {
      return !toasting () && !m_view.riding && m_view.on_foot () &&
             m_view.hud && !m_menu.visible () && !m_digger.mounted ();
    }
    void cursor_position (std::optional<platform::CursorPosition> tip) {
      m_cursor = tip;
    }
    void pointer_move (points_t, points_t, points_t, points_t);
    void pointer_button (Mouse, bool, points_t, points_t);
    void pointer_scroll (points_t, points_t, platform::wheel_travel_t);

  private:
    bool toasting () const {
      return m_christmas && m_christmas->playing;
    }
    bool bottle_hit () const;
    std::array<game::SiteFrame, 3> parking () const;
    std::optional<Ride> ride_hit () const;
    void approach (Ride, bool mount);
    void board (Ride);
    void dismount ();
    void drive (seconds_t dt);
    void read_fleet ();
    void follow_ride (seconds_t dt);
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
    struct Choice;
    void menu ();
    bool actor_hit () const;
    void pack ();
    void back ();
    void draw_cursor (render::Renderer&);
    GardenWheel planting_tools (Collection) const;
    std::string bed_label (const Proposal&) const;
    GardenWheel bed_choices (const Proposal&) const;
    GardenWheel pack_choices () const;
    GardenWheel ground_choices ();
    void show ();
    void choose ();
    void point_wheel (bool tap);
    void water (seconds_t dt);
    std::optional<Chore> fixture () const;
    std::optional<Choice> house_action () const;
    std::string house_label (Choice) const;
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
    std::optional<Christmas> m_christmas;
    std::unique_ptr<SurveyFleet> m_fleet;
    game::ChaseCamera m_chase { 18.f * u::deg, 8.5f * u::m };
    std::optional<Ride> m_boarding;
    game::SiteFrame m_driveway;
    bool m_to_driveway = false;
    game::InputFrameAdapter m_driver;
    degrees_t m_orbit {};
    seconds_t m_look_idle {};
    blend_weight_t m_widening {};
    Digger m_digger;
    std::optional<degrees_t> m_yaw;
    std::optional<meters_t> m_distance;
    std::optional<degrees_t> m_pitch;
    View m_view;
    Inspect m_inspect;
    Scene m_scene;
    Panel& m_panel;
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
    proportion_t m_inside {};
    bool m_down = false, m_secondary = false, m_dragged = false;
    std::optional<seconds_t> m_trigger;
    game::PointTap m_walk_tap;
    std::optional<platform::CursorPosition> m_cursor;
    render::CurveList m_curves;
    shared::ActionWheel m_wheel;
    struct Choice {
      Action action;
      int arg;
    };
    GardenWheel m_menu_tree;
    std::vector<WheelChoice> m_choices;
    std::optional<Button> m_button;
    // A drag never mutates the committed design. Its origin stays fixed
    // through invalid positions and Escape can discard it at any time.
    std::optional<plan_position_t> m_anchor;
    fs::path m_snapshot;
    platform::FileChoice m_picture_picker, m_layout_picker;
    seconds_t m_due {};
    std::optional<SunMap> m_map;
#if MOPPE_THREADLESS
    std::optional<SunSampler> m_study;
    std::size_t m_next_reading = 0;
#else
    std::stop_source m_cancel;
    std::future<SunMap> m_job;
#endif
    std::future<PrintFiles> m_print;
  };
}
