#pragma once

#include "view.hh"

#include <moppe/render/text.hh>

namespace moppe::garden {
  class Digger;
  class Gardener;
  class Layouts;
  struct LayoutMenu;

  enum class Action {
    none,
    layouts,
    layout_close,
    layout_create,
    layout_swap,
    layout_open,
    layout_blank,
    layout_copy,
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
    outlet,
    time,
    date,
    run_clock,
    plant,
    back,
    forward,
    remove,
    deselect,
    width,
    depth,
    height,
    turn,
    rename,
    copy,
    focus,
    centre,
    save_picture,
    garden,
    walk_to,
    inspect,
    city,
    study_month,
    study_time,
    edit,
    start_ruler,
    place,
    sow,
    sow_menu,
    mulch_menu,
    mulch_type,
    mulch_depth,
    mulch_apply,
    water,
    routes,
    departure,
    visits,
    from_here,
    digger,
    digger_lever,
    use_fixture
  };

  struct Button {
    float x, y, w, h;
    Action action;
    int argument;
    bool contains (float px, float py) const;
    float fraction (float px) const;
  };

  class Panel {
  public:
    void load (render::Renderer&);
    void plan_changed () {
      m_except.reset ();
      m_others.reset ();
    }
    std::optional<Button> button (float x, float y) const;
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
               float mx,
               float my,
               const SunMap*,
               const Shade* previous);

  private:
    std::unique_ptr<render::Font> m_font, m_bold;
    render::DrawList m_ink;
    render::TextList m_text;
    std::vector<Button> m_buttons;
    // A panel belongs to one site. Neither scrubbing the clock nor
    // changing the camera changes the day's 96 solar directions.
    std::optional<SunDay> m_day;
    Date m_date {};
    std::optional<int> m_except;
    std::optional<Shade> m_others;
  };
}
