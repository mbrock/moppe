#include "paper.hh"

#include "person.hh"

namespace moppe::garden::panel {
  void item_outline (Paper& p,
                     const Survey& s,
                     const Frame& frame,
                     const Proposal& item,
                     Outline style) {
    const bool selected =
      style == Outline::selected || style == Outline::member;
    const auto colour = style == Outline::blocked ? danger
                        : selected                ? sun
                                                  : mint;
    const int count = item.round () ? 32 : 4;
    std::array<Vec2, 32> corners;
    for (int i = 0; i < count; ++i) {
      const float angle = 2 * std::numbers::pi_v<float> * i / count;
      auto at =
        item.round ()
          ? item.point (.5f * std::cos (angle), .5f * std::sin (angle))
          : item.point (i == 0 || i == 3 ? -.5f : .5f, i < 2 ? -.5f : .5f);
      if (!s.ground.back ().sample (at))
        return;
      auto q = frame.screen (s.on_ground (at, .12f * u::m));
      if (!q)
        return;
      corners[i] = *q / p.scale;
    }
    p.dl.color (colour, selected ? .09f : .44f);
    p.dl.begin (Prim::TriangleFan);
    for (int i = 0; i < count; ++i)
      p.dl.vertex (corners[i].x (), corners[i].z ());
    p.dl.end ();
    for (int i = 0; i < count; ++i) {
      auto a = corners[i], b = corners[(i + 1) % count];
      p.line (a, b, 4, pine);
      p.line (a, b, 2.2f, colour);
    }
    const auto centre = (corners[0] + corners[count / 2]) * .5f;
    if (item.roofed () || item.fixture ()) {
      // The short tick marks the front so a half turn is visible even
      // on a symmetrical roof.
      auto front = .5f * (corners[2] + corners[3]);
      auto back = .5f * (corners[0] + corners[1]);
      p.line (front, front + (back - front) * .18f, 4.f, pine);
      p.line (front, front + (back - front) * .18f, 2.f, colour);
    }
    if (style != Outline::selected)
      return;
    auto handle = [&] (Vec2 q, Grip grip) {
      const auto v = q - centre;
      if (length2 (v) < .001f)
        return;
      if (length (v) < 14.f) {
        const auto tip = centre + 14.f * normalized (v);
        p.line (q, tip, 2, colour);
        q = tip;
      }
      const bool turn = grip == Grip::rotate;
      const auto r = turn ? 11 : 8;
      p.hit (q.x () - r, q.z () - r, r * 2, r * 2, A::grip, int (grip));
      const bool over = p.buttons.back ().contains (p.mx, p.my);
      p.dot (q.x (), q.z (), turn ? 10 : 6, pine);
      p.dot (q.x (), q.z (), turn ? 8.6f : 4.3f, over ? cream : colour);
      if (turn) {
        auto arc = [&] (int i) {
          const auto a = i * .42f + .43f;
          return q + 4.5f * Vec2 (std::cos (a), std::sin (a));
        };
        for (int i = 0; i < 12; ++i)
          p.line (arc (i), arc (i + 1), 1.4f, pine);
        p.line (arc (12), arc (12) + Vec2 (-3.7f, .4f), 1.5f, pine);
        p.line (arc (12), arc (12) + Vec2 (-.6f, -3.2f), 1.5f, pine);
      }
    };
    if (item.round ()) {
      handle (corners[0], Grip::spread);
      return;
    }
    if (tool (item.kind).form == Form::run) {
      handle ((corners[0] + corners[3]) / 2, Grip::start);
      handle ((corners[1] + corners[2]) / 2, Grip::end);
    } else if (!item.fixture ()) {
      const auto narrow = std::min (length (corners[1] - corners[0]),
                                    length (corners[3] - corners[0])) < 16;
      for (int i = 0; i < 4; ++i)
        if (!narrow || !(i % 2))
          handle (corners[i], Grip (int (Grip::corner0) + i));
    }
    auto top = (corners[0] + corners[1]) / 2;
    if (length2 (top - centre) > .001f) {
      auto knob = top + normalized (top - centre) * 25.f;
      p.line (top, knob, 3.2f, pine);
      p.line (top, knob, 1.6f, colour);
      handle (knob, Grip::rotate);
    }
  }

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

  void item_panel (Paper& p,
                   const Proposal& item,
                   const Inspect& inspect,
                   float x,
                   float y,
                   bool editing_site) {
    const float l = x + 14;
    p.panel (x, y, 242, 250);
    const bool bed = item.kind == Kind::bed && !editing_site;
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
      else if (item.fixture ()) {
        p.label (l, y + 125, "Face the tap into free space.", 14, sage);
        p.label (l, y + 147, "Open Water to try the hose.", 14, mint);
      } else if (item.round ())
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
