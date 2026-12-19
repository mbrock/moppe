#include "paper.hh"

namespace moppe::garden::panel {
  void arrange_overlay (Paper& p,
                        const Survey& s,
                        const Frame& frame,
                        const Arrangement& a) {
    for (const auto& piece : a.pieces ())
      item_outline (p,
                    s,
                    frame,
                    piece.item,
                    piece.blocked ? Outline::blocked : Outline::preview);

    auto dot = [&] (plan_position_t q, DisplayColor colour) {
      if (!s.ground.back ().sample (q))
        return;
      if (auto screen = frame.screen (s.on_ground (q, .12f * u::m))) {
        auto point = *screen / p.scale;
        p.dot (point.x (), point.z (), 5.3f, pine);
        p.dot (point.x (), point.z (), 3.4f, colour);
      }
    };
    if (a.connected) {
      for (auto q : a.points ())
        dot (q, sun);
      if (auto next = a.cursor ())
        dot (*next, a.conflict ().empty () ? cream : danger);
    } else {
      for (const auto& piece : a.pieces ())
        dot (piece.item.at, piece.blocked ? danger : sun);
    }
  }

  void arrange_panel (Paper& p, const Inspect& i, float x) {
    const auto& a = i.arrangement;
    const bool run = tool (i.placing->kind).form == Form::run;
    p.panel (x, 94, 242, !a ? 54 : run ? 128 : 226);
    x += 12;
    p.button (x, 106, 106, run ? "Segment" : "Single", A::arrange, !a);
    p.button (
      x + 112, 106, 106, run ? "Connected" : "Row", A::arrange, bool (a), 1);
    if (!a)
      return;
    if (!run) {
      auto adjust = [&] (float y, std::string text, Action action) {
        p.button (x + 116, y, 30, "-", action, false, -1);
        p.label (x + 168, y + 20, text, 14, cream, true, TextAlign::Center);
        p.button (x + 188, y, 30, "+", action, false, 1);
      };
      p.label (x + 3, 167, "Count", 15);
      adjust (147, std::to_string (a->count), A::arrange_count);
      p.label (x + 3, 201, "Spacing (m)", 15);
      auto space = a->spacing.value_or (a->interval ());
      adjust (181,
              space > meters_t {} ? format ("%.2f", meters_value (space)) : "-",
              A::arrange_spacing);
      p.button (
        x, 220, 106, "Fit ends", A::arrange_spacing, !a->spacing, 0, 25);
      p.label (x + 119, 237, "Shift for 5 cm", 13, sage);
    }
    const float y = run ? 180 : 278;
    p.label (x + 3,
             y - 13,
             run ? format ("%zu sections", a->pieces ().size ())
                 : "First to last",
             14,
             sage);
    p.label (x + 215,
             y - 13,
             format ("%.2f m", meters_value (a->length ())),
             15,
             cream,
             true,
             TextAlign::Right);
    p.button (x, y, 76, "Back", A::arrange_back);
    p.button (x + 82,
              y,
              136,
              run ? "Finish" : "Place row",
              A::arrange_apply,
              a->ready () && a->conflict ().empty ());
  }
}
