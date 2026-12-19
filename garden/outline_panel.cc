#include "library.hh"
#include "welcome.hh"

namespace moppe::garden::panel {
  namespace {
    using C = OutlineCommand;
    using OutlineHit = OutlineEditor::Pick;

    void control (Paper& p,
                  float x,
                  float y,
                  float w,
                  std::string_view text,
                  C command,
                  bool active = false,
                  float height = 37) {
      p.button (
        x, y, w, text, A::outline_command, active, int (command), height);
    }

    void coordinate (Paper& p,
                     const OutlineEditor& editor,
                     float x,
                     float y,
                     float w,
                     std::string_view label,
                     C field) {
      auto on = editor.input && editor.input->field == field;
      auto value = on ? editor.input->text : editor.reading (field);
      entry (p,
             x,
             y,
             w,
             label,
             value,
             on,
             on && editor.input->replace,
             A::outline_command,
             int (field));
    }

    void inspector (Paper& p, const OutlineEditor& e, float x, float y) {
      bool gate = e.gate_selected ();
      control (p, x, y, 145, "Corners", C::corner, !gate);
      control (p, x + 154, y, 145, "Entrance", C::gate, gate);
      const auto& d = e.drawing;
      const auto n = int (d.corners.size ());
      auto edge_length = [&] (size_t i) {
        auto side = d.edge (i);
        return meters_value (length (side.b - side.a));
      };
      if (gate) {
        p.label (x,
                 y + 82,
                 format ("Side %d to %d",
                         int (d.entrance) + 1,
                         int (d.entrance + 1) % n + 1),
                 23,
                 cream,
                 true);
        coordinate (
          p,
          e,
          x,
          y + 121,
          299,
          format ("Centre from corner %d   /   m", int (d.entrance) + 1),
          C::offset);
        p.label (x,
                 y + 201,
                 format ("Side length    %.5g m", edge_length (d.entrance)),
                 17,
                 cream,
                 true);
        p.label (x, y + 240, "Click a side or drag the gold dot.", 16, sage);
        p.label (x, y + 267, "The white dot is your walking start.", 16, sage);
      } else {
        p.label (x,
                 y + 82,
                 format ("Corner %d of %d", int (e.selected) + 1, n),
                 22,
                 cream,
                 true);
        control (p, x + 209, y + 56, 41, "<", C::previous);
        control (p, x + 258, y + 56, 41, ">", C::next);
        coordinate (p, e, x, y + 121, 145, "East   /   m", C::east);
        coordinate (p, e, x + 154, y + 121, 145, "South   /   m", C::south);
        p.label (
          x, y + 198, "Measured from the top left of the grid.", 15, sage);
        p.label (x,
                 y + 231,
                 format ("From previous    %.5g m",
                         edge_length ((e.selected + n - 1) % n)),
                 16,
                 cream,
                 true);
        p.label (x,
                 y + 258,
                 format ("To next    %.5g m", edge_length (e.selected)),
                 16,
                 cream,
                 true);
        control (p, x, y + 278, 145, "Split next side", C::split);
        if (n > 3)
          control (p, x + 154, y + 278, 145, "Remove corner", C::remove);
      }
      p.box (x, y + 335, 299, 1, sea);
      control (p, x, y + 355, 145, "Snap   /   25 cm", C::snap, e.snap);
      if (e.history.can_undo ())
        control (p, x + 154, y + 355, 69, "Undo", C::undo);
      if (e.history.can_redo ())
        control (p, x + 230, y + 355, 69, "Redo", C::redo);
      if (e.preview) {
        auto area = e.preview->parcel.area ().numerical_value_in (u::m2);
        p.label (x, y + 442, format ("%.6g sq m", area), 24, mint, true);
      }
    }

    void board (Paper& p, const Library& menu, WelcomePage page) {
      const auto& e = *menu.editor;
      const auto& drawing = e.drawing;
      DrawingBoard map (page, drawing);
      auto x = page.x, y = page.y;
      p.box (x, y + 107, 704, 455, tint, 16);
      int pitch = map.drawing.grid (p);
      if (menu.revising) {
        const auto& s = menu.source->site;
        auto existing = map.drawing;
        existing.view.center += s.parcel.bounds ().lo - plan_position (0, 0);
        existing.features (p, s, menu.layout, Sketch::Style::guide);
      }
      p.label (x + 18, y + 132, format ("%d m grid", pitch), 14, sage, true);
      const auto at = map.plot (p.mx, p.my);
      auto hover = e.dragging () ? std::nullopt : e.pick (at, map.radius ());
      auto over = [&] (OutlineHit::Part part, size_t i) {
        return hover && hover->part == part && hover->index == i;
      };

      auto gate = map.screen (drawing.gate (e.fence.opening));
      for (size_t i = 0; i < drawing.corners.size (); ++i) {
        auto [a, b] = drawing.edge (i);
        auto u = map.screen (a), v = map.screen (b);
        auto hot = over (OutlineHit::side, i);
        auto color = !e.preview ? danger : hot ? cream : mint;
        p.line (u, v, hot ? 4.5f : 2.8f, color);
        auto span = length (v - u);
        if (span > 98.f) {
          auto middle = (u + v) * .5f;
          if (length (middle - gate) < 48)
            middle = u * .72f + v * .28f;
          if (length (middle - gate) > 42) {
            auto text = format ("%.4g m", meters_value (length (b - a)));
            auto width = p.bold.measure (text, TextStyle { .size = 14 }) + 16;
            p.box (
              middle.x () - width / 2, middle.z () - 11, width, 22, pine, 5);
            p.label (middle.x (),
                     middle.z () + 5,
                     text,
                     14,
                     cream,
                     true,
                     TextAlign::Center);
          }
        }
        if (hot) {
          auto q = map.screen (drawing.edge (i).closest (at));
          p.dot (q.x (), q.z (), 9, sun);
          if (!e.gate_selected ())
            p.label (
              q.x (), q.z () + 5, "+", 17, pine, true, TextAlign::Center);
        }
      }
      for (size_t i = 0; i < drawing.corners.size (); ++i) {
        auto q = map.screen (drawing.corners[i]);
        bool on = (!e.gate_selected () && i == e.selected) ||
                  over (OutlineHit::corner, i) ||
                  (e.gate_selected () && i == drawing.entrance);
        if (on)
          p.dot (q.x (), q.z (), 14, pine);
        if (on || drawing.corners.size () < 12) {
          p.dot (q.x (), q.z (), on ? 11.5f : 9.5f, on ? sun : cream);
          p.label (q.x (),
                   q.z () + 4.4f,
                   format ("%d", int (i) + 1),
                   13,
                   pine,
                   true,
                   TextAlign::Center);
        } else
          p.dot (q.x (), q.z (), 6, cream);
      }
      if (e.preview) {
        const auto start =
          map.screen (menu.revising ? menu.source->start_on (*e.preview)
                                    : e.preview->start);
        p.line (gate, start, 1.8f, cream);
        p.dot (start.x (), start.z (), 4, cream);
      }
      bool on = e.gate_selected () || over (OutlineHit::gate, drawing.entrance);
      p.dot (gate.x (), gate.z (), on ? 13 : 10, pine);
      p.dot (gate.x (), gate.z (), on ? 10 : 7, sun);
    }
  }

  void draw_outline (Paper& p, WelcomePage page, const Library& menu) {
    const auto& e = *menu.editor;
    auto x = page.x, y = page.y;
    p.label (x,
             y + 30,
             menu.revising ? "EDIT PLOT" : "NEW GARDEN",
             17,
             mint,
             true,
             TextAlign::Left,
             .16f);
    p.label (x, y + 81, "Draw boundary", 41, cream, true);
    p.label (x + 550, y + 67, "Start from", 15, sage, true);
    control (p, x + 644, y + 42, 124, "Rectangle", C::rectangle);
    control (p, x + 779, y + 42, 119, "L shape", C::notch);
    control (p, x + 909, y + 42, 131, "Cut corner", C::bevel);
    board (p, menu, page);
    inspector (p, e, x + 741, y + 107);
    p.box (x, y + 579, 1040, 1, sea);
    if (!e.error.empty ())
      p.label (x, y + 607, fit (p, e.error, 660, 16), 16, danger, true);
    else
      p.label (x,
               y + 607,
               "Drag a corner to move it. Click a side to add a corner.",
               16,
               cream);
    p.label (x,
             y + 634,
             "Move the gold dot to set the entrance. Tab edits a measurement.",
             15,
             sage);
    control (p, x + 722, y + 593, 126, "Cancel", C::cancel, false, 49);
    control (p, x + 861, y + 593, 179, "Use boundary", C::done, true, 49);
  }
}
