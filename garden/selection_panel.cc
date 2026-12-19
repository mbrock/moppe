#include "paper.hh"

namespace moppe::garden::panel {
  void selection_overlay (Paper& p,
                          const Survey& s,
                          const Frame& frame,
                          const Plan& plan,
                          const Inspect& inspect) {
    const auto& group = *inspect.selection;
    const auto& move = group.motion ();
    for (auto i : group.indices ())
      item_outline (p, s, frame, plan.items[i], Outline::member);
    if (move) {
      for (const auto& piece : move->pieces)
        item_outline (p,
                      s,
                      frame,
                      piece.item,
                      piece.blocked ? Outline::blocked : Outline::preview);
    }
    if (auto box = inspect.marquee) {
      ScreenBounds b { box->left / p.scale,
                       box->top / p.scale,
                       box->right / p.scale,
                       box->bottom / p.scale };
      p.dl.color (mint, .16f);
      ui::rectangle (p.dl, b);
      p.dl.color (pine, .94f);
      ui::border (p.dl, b.inset (-1.f * u::pt), 3.5f * u::pt);
      p.dl.color (mint);
      ui::border (p.dl, b, 1.5f * u::pt);
    }
  }

  void selection_panel (Paper& p,
                        const Plan& plan,
                        const Selection& group,
                        float x) {
    const auto& move = group.motion ();
    const auto n = move ? move->pieces.size () : group.indices ().size ();
    const float extra = n > 1 ? 36 : 0;
    p.panel (x, 94, 242, move ? 180 : n ? 288 + extra : 183);
    x += 12;
    auto heading = !move                    ? "SELECT"
                   : !move->source.empty () ? "PLACE GROUP"
                   : move->copying          ? "COPY"
                                            : "MOVE";
    p.label (x + 3, 119, heading, 13, mint, true, TextAlign::Left, .08f);
    p.label (x + 215,
             120,
             format (n == 1 ? "%zu item" : "%zu items", n),
             16,
             cream,
             true,
             TextAlign::Right);
    if (!n) {
      p.label (x + 3, 148, "Click items or drag a box.", 15);
      p.label (x + 3, 172, "Shift adds another box.", 14, sage);
      p.button (x, 198, 106, "Select all", A::select_all);
      p.button (x + 112, 198, 106, "Done", A::deselect);
      p.button (x, 234, 218, "Saved groups", A::groups);
      return;
    }
    auto row = [&] (float y, std::string_view title, std::string value) {
      p.label (x + 3, y, title, 14, sage);
      p.label (x + 215, y, value, 15, cream, true, TextAlign::Right);
    };
    auto turns = [&] (float y) {
      p.button (x, y, 106, "-90°", A::turn_selection, false, -90);
      p.button (x + 112, y, 106, "+90°", A::turn_selection, false, 90);
    };
    if (move) {
      if (move->source.empty ())
        row (150,
             "Distance",
             format ("%.2f m",
                     meters_value (length (move->target - move->pivot))));
      else
        row (150,
             "Centre",
             format ("%.1f, %.1f m",
                     meters_value (x_of (move->target)),
                     meters_value (z_of (move->target))));
      row (
        173, "Turn", format ("%.0f°", move->turn.numerical_value_in (u::deg)));
      turns (190);
      p.button (x, 231, 218, "Cancel", A::stop_moving);
      return;
    }
    const auto box = group.bounds (plan);
    row (148,
         "Span",
         format ("%.2f × %.2f m",
                 meters_value (box.width ()),
                 meters_value (box.depth ())));
    p.button (x, 165, 106, "Move", A::move_selection);
    p.button (x + 112, 165, 106, "Copy", A::copy);
    turns (201);
    p.button (x, 237, 106, "Select all", A::select_all);
    p.button (x + 112, 237, 106, "Clear", A::select_none);
    if (n > 1) {
      p.button (x,
                273,
                106,
                "Make row",
                A::align_selection,
                false,
                int (Selection::Line::row));
      p.button (x + 112,
                273,
                106,
                "Make column",
                A::align_selection,
                false,
                int (Selection::Line::column));
    }
    p.button (x, 273 + extra, 106, "Save group", A::save_group);
    p.button (x + 112, 273 + extra, 106, "Groups", A::groups);
    p.box (x + 1, 318 + extra, 216, 1, sea);
    p.button (x, 335 + extra, 106, "Remove", A::remove);
    p.button (x + 112,
              335 + extra,
              106,
              n == 1 ? "Edit item" : "Done",
              n == 1 ? A::select_one : A::deselect,
              true);
  }
}
