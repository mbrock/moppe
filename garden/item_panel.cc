#include "paper.hh"

#include "person.hh"

namespace moppe::garden::panel {
  std::string covering_text (const Proposal& a) {
    return std::string (name (a.mulch.material)) +
           format ("   %.0f cm   /   %.1f L",
                   meters_value (a.mulch.thickness) * 100,
                   scalar_value (a.mulch_volume () / Watering::litre));
  }

  void item_title (Paper& p,
                   const Proposal& item,
                   const Inspect& inspect,
                   float x,
                   float y,
                   float width) {
    const auto& edit = inspect.editing;
    const bool active = edit && edit->field == Field::label;
    const auto title =
      active ? edit->text + (edit->replace ? "" : "|")
      : !item.label.empty ()
        ? item.label
        : std::string (item.crop == Crop::soil ? name (item.kind)
                                               : name (item.crop));
    const auto size = width > 240 ? 18.f : 17.f;
    auto span = width - 70;
    if (active)
      p.box (x - 3, y, span, 25, edit->replace ? sea : tint, 5);
    const auto text = active ? std::string (p.bold.visible_tail (
                                 title, { .size = size }, (span - 6) * u::pt))
                             : fit (p, title, span - 4, size);
    p.label (x, y + 18, text, size, active ? sun : cream, true);
    p.hit (x, y, span, 25, A::edit_field, int (Field::label));
    p.button (x + width - 59,
              y,
              59,
              "Name",
              A::edit_field,
              active,
              int (Field::label),
              25);
  }

  void item_fields (Paper& p,
                    const Proposal& item,
                    const Inspect& inspect,
                    float x,
                    float y,
                    float width,
                    int step) {
    const auto& edit = inspect.editing;
    const auto height = step > 30 ? 27 : 24;
    const auto right = x + width;
    for (auto field : dimensions (item, inspect.position)) {
      const auto baseline = y + height * .5f + 5;
      const auto left = x + (width > 240 ? 92 : 67);
      const auto span = right - 79 - left;
      const bool active = edit && edit->field == field;
      auto value = active ? edit->text + (edit->replace ? "" : "|")
                          : value_of (item, field, true);
      const int arg = int (field);
      p.label (x, baseline, caption (item, field), 14, sage);
      p.hit (left, y, span, height, A::edit_field, arg);
      if (active || p.buttons.back ().contains (p.mx, p.my))
        p.box (left, y, span, height, active && edit->replace ? sea : tint, 5);
      const auto text =
        p.bold.visible_tail (value, { .size = 15 }, (span - 7) * u::pt);
      p.label (right - 84,
               baseline,
               text,
               15,
               active ? sun : cream,
               true,
               TextAlign::Right);
      p.box (left + 3, y + height - 2, span - 6, 1, active ? sun : sea);
      p.button (right - 73, y, 34, "−", A::decrease, false, arg, height);
      p.button (right - 34, y, 34, "+", A::increase, false, arg, height);
      y += step;
    }
  }

  void item_panel (
    Paper& p, const Proposal& item, const Inspect& inspect, float x, float y) {
    const float l = x + 14;
    p.panel (x, y, 242, 250);
    const bool bed = item.kind == Kind::bed;
    if (item.existing)
      p.label (l, y + 24, "EXISTING BED", 12, sage, true);
    else {
      p.button (l, y + 8, 48, "Size", A::position, !inspect.position, 0, 23);
      p.button (
        l + 52, y + 8, 72, "Position", A::position, inspect.position, 1, 23);
      if (bed)
        p.button (l + 128, y + 8, 52, "Copy", A::copy, false, 0, 23);
    }
    p.button (x + 199, y + 8, 30, "×", A::deselect, false, 0, 23);
    item_title (p, item, inspect, l, y + 35, 215);
    if (item.existing) {
      p.label (l, y + 89, "Surveyed position", 14, sage);
      p.label (l,
               y + 118,
               value_of (item, Field::width, true) + " × " +
                 value_of (item, Field::depth, true),
               17,
               cream,
               true);
      if (item.mulch.present ())
        p.label (l, y + 153, covering_text (item), 15, mint, true);
      else
        p.label (l, y + 153, "No mulch planned", 14, sage);
      p.label (l, y + 174, "The original bed stays put.", 14, sage);
    } else {
      item_fields (p,
                   item,
                   inspect,
                   l,
                   y + 67,
                   215,
                   item.roofed () && !inspect.position ? 27 : 33);
      if (inspect.position)
        p.label (l, y + 188, "Centre from plot origin", 14, sage);
      else if (item.round ())
        p.label (l, y + 167, "Drag to move", 14, sage);
    }
    p.button (x + 13,
              y + 207,
              103,
              bed ? "Tend bed" : "Duplicate",
              bed ? A::sow_menu : A::copy,
              bed);
    p.button (
      x + 121, y + 207, 108, item.existing ? "Clear bed" : "Remove", A::remove);
  }
}
