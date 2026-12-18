#pragma once

#include "view.hh"

#include <moppe/render/text.hh>

namespace moppe::garden {
  class Gardener;

  enum class Action {
    none,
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
    export_csv,
    grid,
    trees,
    foliage,
    labels,
    parcel,
    cut,
    plan_visible,
    measure,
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
    water,
    routes,
    departure,
    visits,
    from_here,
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
    std::optional<Button> button (float x, float y) const;
    void draw (render::Renderer&,
               const Survey&,
               const Frame&,
               const View&,
               const game::SkyReading&,
               const Plan&,
               const Inspect&,
               const Gardener&,
               const Shade& world,
               const Shade& proposals,
               float mx,
               float my,
               bool studying);

  private:
    std::unique_ptr<render::Font> m_font, m_bold;
    render::DrawList m_ink;
    render::TextList m_text;
    std::vector<Button> m_buttons;
  };
}
