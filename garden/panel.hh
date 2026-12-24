#pragma once

#include "view.hh"

#include <moppe/render/label_layout.hh>
#include <moppe/render/screen.hh>
#include <moppe/render/text.hh>

#include <moppe/shared/action_wheel.hh>

namespace moppe::garden {
  struct Chore;
  namespace panel {
    struct Paper;
    std::string_view water_verb (const Chore&, game::WaterService);
  }
  struct Library;
  class Digger;
  class Gardener;
  class Layouts;
  struct LayoutMenu;

  enum class Action {
    none,
    pack,
    avatar,
    projects,
    site_edit,
    site_apply,
    site_discard,
    project_new,
    project_sample,
    project_copy,
    project_edit,
    project_design,
    project_survey,
    project_open,
    project_select,
    project_field,
    project_shape,
    outline_command,
    project_gate,
    project_fence,
    project_page,
    layouts,
    layout_close,
    groups,
    save_group,
    layout_create,
    layout_swap,
    layout_open,
    layout_blank,
    layout_copy,
    layout_download,
    layout_import,
    layout_print,
    layout_page,
    plan,
    orbit,
    walk,
    district,
    scan,
    help,
    close,
    photos,
    trace,
    terrain,
    choose_drone,
    heat,
    difference,
    export_csv,
    grid,
    snap,
    trees,
    foliage,
    mature_crops,
    labels,
    parcel,
    cut,
    plan_visible,
    measure,
    contours,
    reverse_section,
    sample_section,
    walk_section,
    save_section,
    rain_depth,
    rain_loss,
    rain_roof,
    rain_source,
    rain_target,
    time,
    date,
    run_clock,
    collection,
    choose_tool,
    select,
    select_all,
    select_none,
    select_one,
    move_selection,
    turn_selection,
    align_selection,
    stop_moving,
    arrange,
    arrange_count,
    arrange_spacing,
    arrange_back,
    arrange_apply,
    back,
    forward,
    remove,
    deselect,
    position,
    edit_field,
    grip,
    increase,
    decrease,
    copy,
    focus,
    centre,
    save_picture,
    garden,
    walk_to,
    visit_bed,
    toggle_door,
    enter,
    stairs,
    inspect,
    city,
    study_month,
    study_time,
    edit,
    start_ruler,
    place,
    sow,
    water_bed,
    harvest,
    sabrage,
    outing,
    approach_ride,
    driveway,
    hour,
    calendar,
    step_day,
    sun_card,
    sow_menu,
    mulch_menu,
    mulch_type,
    mulch_depth,
    mulch_apply,
    water,
    hose_length,
    hose_fit,
    routes,
    hose_reach,
    departure,
    visits,
    from_here,
    digger,
    digger_lever,
    use_fixture
  };

  struct Button {
    render::ScreenRect area;
    Action action;
    int argument;
    bool contains (points_t px, points_t py) const {
      return area.contains_half_open (px, py);
    }
  };

  enum class Icon {
    chair,
    pack,
    inspect,
    approach,
    controls,
    ladder,
    door,
    log,
    house,
    sprout,
    spade,
    tree,
    drop,
    steering,
    timepiece,
    back
  };
  struct WheelChoice {
    Action action;
    int arg;
    Icon icon;
    std::string label;
    std::string caption;
    std::optional<plan_position_t> bed;
    Mulch mulch;
  };

  class Panel {
  public:
    void swedish (bool enabled) {
      m_swedish = enabled;
    }
    void load (render::Renderer&);
    void toast (render::Renderer&, const Frame&, seconds_t);
    void wheel (render::Renderer&,
                const Frame&,
                const shared::ActionWheel&,
                const Inspect&,
                std::span<const WheelChoice>);
    // Recorded pointer feedback follows the host across session changes.
    void record_pointer (points_t x, points_t y, seconds_t since_press) {
      m_cursor = Cursor { x, y, since_press };
    }
    void welcome (render::Renderer&,
                  const Library&,
                  int width,
                  int height,
                  points_t mx,
                  points_t my);
    void reset () {
      m_buttons.clear ();
      m_day.reset ();
    }
    std::optional<Button> button (points_t x, points_t y) const;
    void draw (render::Renderer&,
               const Survey&,
               const Frame&,
               const View&,
               const game::SkyReading&,
               const Plan&,
               const Inspect&,
               const Layouts&,
               const LayoutMenu&,
               const Gardener&,
               const Digger&,
               const Shade& world,
               const Shade& proposals,
               points_t mx,
               points_t my,
               const SunMap*,
               const Shade* previous);

  private:
    bool m_swedish = false;
    struct Cursor {
      points_t x, y;
      seconds_t since_press;
    };
    std::optional<Cursor> m_cursor;
    panel::Paper paper (float scale, points_t mx, points_t my);
    void finish (render::Renderer&, panel::Paper&);
    render::GlyphSetPtr m_shapes;
    std::array<render::SlugGlyph, int (Icon::back) + 1> m_icons;
    std::unique_ptr<render::Font> m_font;
    std::unique_ptr<render::Font> m_bold;
    render::DrawList m_ink;
    render::TextList m_text;
    std::vector<Button> m_buttons;
    render::LabelLayout m_labels;
    // reset() clears site data between projects. Neither the clock nor
    // changing the camera changes the day's 96 solar directions.
    std::optional<SunDay> m_day;
    Date m_date {};
  };
}
