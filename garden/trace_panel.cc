#include "paper.hh"

namespace moppe::garden::panel {
  void trace_panel (Paper& p,
                    const Survey& s,
                    const View& view,
                    const Frame& frame,
                    const Inspect& inspect,
                    float width,
                    float height) {
    using T = TraceAction;
    const auto& edit = *inspect.tracing;
    const auto& ref = edit.draft;
    const auto x = width - 260;
    auto button = [&] (float left,
                       float y,
                       float w,
                       std::string_view text,
                       T command,
                       bool active = false) {
      p.button (left, y, w, text, A::trace, active, int (command));
    };
    auto note = [&] (std::string_view text) {
      auto size =
        std::min (width - 46.f, p.regular.measure (text, { .size = 15 }) + 44);
      p.box ((width - size) / 2, height - 70, size, 38, pine, 12, .95f);
      p.label (
        width / 2, height - 46, text, 15, cream, false, TextAlign::Center);
    };
    const bool picked = edit.matching ();
    if (picked) {
      auto point = [&] (plan_position_t q) {
        return frame.screen (s.on_ground (q));
      };
      if (!edit.on_image ())
        for (auto v : s.parcel.corners ())
          if (auto screen = point (v)) {
            auto a = *screen / p.scale;
            p.dot (a.x (), a.z (), 6, pine);
            p.dot (a.x (), a.z (), 4.5f, sun);
          }
      if (edit.next % 2)
        if (auto screen = point (edit.marks[edit.next - 1])) {
          auto a = *screen / p.scale;
          auto b = Vec2 (points_value (p.mx), points_value (p.my)) / p.scale;
          if (b.x () >= 0 && b.z () >= 0) {
            p.line (a, b, 3.5f, pine, .92f);
            p.line (a, b, 1.8f, cream);
          }
          p.dot (a.x (), a.z (), 11, pine);
          p.dot (a.x (), a.z (), 8.5f, sun);
          p.label (a.x (), a.z () + 4, "A", 12, pine, true, TextAlign::Center);
        }
    }

    p.panel (18, 18, 222, 64);
    p.label (34, 43, "PLAN   /   REFERENCE", 13, mint, true);
    p.label (34, 66, fit (p, s.name, 188, 18), 18, cream, true);

    if (edit.removing) {
      p.panel (x - 12, 18, 254, 184);
      p.label (x + 4, 55, "Remove image?", 20, cream, true);
      p.label (x + 4, 87, "All layouts lose this copy.", 15);
      p.label (x + 4, 108, "Your original file stays put.", 15);
      button (x, 146, 111, "Cancel", T::cancel);
      button (x + 117, 146, 111, "Remove", T::confirm);
    } else if (picked) {
      p.panel (x - 12, 18, 254, 228);
      p.label (x + 4,
               48,
               format ("ALIGN   /   %d OF 4", edit.next + 1),
               13,
               mint,
               true);
      p.label (x + 4,
               82,
               edit.on_image () ? "On the image" : "On the plot",
               22,
               cream,
               true);
      p.label (x + 4,
               112,
               edit.next % 2 ? "Choose the second point, B."
                             : "Choose the first point, A.",
               15);
      p.label (x + 4,
               143,
               edit.on_image () ? "Pick two spots you can find"
                                : "Repeat in the same order.",
               14,
               sage);
      p.label (x + 4,
               164,
               edit.on_image () ? "on the plot, far apart."
                                : "Gold dots snap to corners.",
               14,
               sage);
      button (x, 198, 111, "Back", T::back);
      button (x + 117, 198, 111, "Cancel", T::cancel);
    } else if (!ref.picture) {
      p.panel (x - 12, 18, 254, 262);
      p.label (x + 4, 55, "Trace an image", 21, cream, true);
      p.label (x + 4, 87, "Use a plan, an overhead", 15);
      p.label (x + 4, 108, "photo or a measured sketch.", 15);
      p.label (x + 4, 146, "Match two known points to", 14, sage);
      p.label (x + 4, 166, "set the scale and direction.", 14, sage);
      button (x, 192, 228, "Choose image", T::choose, true);
      button (x, 234, 228, "Cancel", T::cancel);
    } else {
      auto adjust =
        [&] (
          float y, std::string_view label, std::string value, T less, T more) {
          p.label (x + 4, y + 20, label, 15);
          button (x + 82, y, 29, "-", less);
          p.label (x + 155, y + 20, value, 14, cream, true, TextAlign::Center);
          button (x + 199, y, 29, "+", more);
        };
      const bool saved = view.reference == ref;
      p.panel (x - 12, 18, 254, saved ? 409 : 370);
      p.label (x + 4, 53, "Trace an image", 21, cream, true);
      p.label (x + 4, 80, "Drag the image to move it.", 14, sage);
      button (x, 96, 228, "Align two points", T::align);
      adjust (146,
              "Width",
              format ("%.2f m", meters_value (ref.width)),
              T::smaller,
              T::larger);
      adjust (182,
              "Angle",
              format ("%.1f°", ref.turn.numerical_value_in (u::deg)),
              T::turn_left,
              T::turn_right);
      adjust (218,
              "Opacity",
              format ("%.0f%%", ref.ink.numerical_value_in (one) * 100),
              T::dim,
              T::brighten);
      p.label (x + 4, 272, "Hold Shift for 1% or 5° steps.", 14, sage);
      button (x, 292, 111, "Choose file", T::choose);
      button (x + 117, 292, 111, "Fit to plot", T::fit);
      button (x, 341, 111, "Cancel", T::cancel);
      button (x + 117, 341, 111, "Save image", T::keep, true);
      if (saved) {
        button (x, 380, 111, view.show_reference ? "Hide" : "Show", T::toggle);
        button (x + 117, 380, 111, "Remove...", T::remove);
      }
    }
    if (inspect.until > view.elapsed)
      note (inspect.message);
    else if (!edit.removing && (picked || ref.picture))
      note ("Right-drag to pan     Scroll to zoom     Esc to cancel");
  }
}
