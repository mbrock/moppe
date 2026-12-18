#include "layouts.hh"
#include "paper.hh"

namespace moppe::garden::panel {
  namespace {
    std::string fit (Paper& p, std::string text, float width, float size) {
      auto fits = [&] (const std::string& value) {
        return p.bold.measure (value, TextStyle { .size = size }) <= width;
      };
      if (fits (text))
        return text;
      while (!text.empty () && !fits (text + "...")) {
        auto i = text.size () - 1;
        while (i && (static_cast<unsigned char> (text[i]) & 192) == 128)
          --i;
        text.resize (i);
      }
      return text + "...";
    }

    // Every thumbnail uses the same north-up extent and the actual parcel.
    void
    thumbnail (Paper& p, const Survey& s, const Plan& plan, float x, float y) {
      p.box (x, y, 77, 119, pine, 8);
      if (s.parcel.empty ())
        return;
      const auto ew =
        std::ranges::minmax (s.parcel, {}, [] (auto q) { return x_of (q); });
      const auto ns =
        std::ranges::minmax (s.parcel, {}, [] (auto q) { return z_of (q); });
      const auto width = x_of (ew.max) - x_of (ew.min);
      const auto depth = z_of (ns.max) - z_of (ns.min);
      const float scale = std::min (61 / std::max (.1f, meters_value (width)),
                                    102 / std::max (.1f, meters_value (depth)));
      auto map = [&] (plan_position_t q) {
        return Vec2 (
          x + 38.5f +
            scale * meters_value (x_of (q) - x_of (ew.min) - width * .5f),
          y + 59.5f +
            scale * meters_value (z_of (q) - z_of (ns.min) - depth * .5f));
      };
      auto last = map (s.parcel.back ());
      for (auto v : s.parcel) {
        auto q = map (v);
        p.line (last, q, 1.4f, sage);
        last = q;
      }
      for (auto& tree : s.trees)
        if (tree.local && s.contains (moppe::plan (tree.foot))) {
          auto q = map (moppe::plan (tree.foot));
          p.dot (q.x (), q.z (), 2.4f, sea);
        }
      auto gate = map (s.gate);
      p.dot (gate.x (), gate.z (), 2.5f, cream);
      for (auto& a : plan.items) {
        auto colour = a.kind == Kind::bed      ? sun
                      : a.kind == Kind::meadow ? danger
                      : a.kind == Kind::barrel ? water_blue
                                               : mint;
        auto q = map (a.at);
        if (a.kind == Kind::fruit || a.kind == Kind::shrub) {
          p.dot (q.x (), q.z (), 3, colour);
        } else {
          bool across = a.width >= a.depth;
          auto end = [&] (float d) {
            return map (a.point (across ? d : 0, across ? 0 : d));
          };
          float depth = scale * meters_value (across ? a.depth : a.width);
          p.line (end (-.5f), end (.5f), std::max (depth, 3.f), colour);
          p.dot (q.x (), q.z (), 2, colour);
        }
      }
    }

    void title_lines (Paper& p,
                      float x,
                      float y,
                      const std::string& value,
                      float width,
                      float size,
                      float spacing) {
      auto end = value.size ();
      while (p.bold.measure (value.substr (0, end),
                             TextStyle { .size = size }) > width) {
        auto split = value.rfind (' ', end - 1);
        if (split == std::string::npos || split == 0)
          break;
        end = split;
      }
      if (end == value.size ()) {
        p.label (x, y, fit (p, value, width, size), size, cream, true);
        return;
      }
      p.label (x,
               y - .5f * spacing,
               fit (p, value.substr (0, end), width, size),
               size,
               cream,
               true);
      p.label (x,
               y + .5f * spacing,
               fit (p, value.substr (end + 1), width, size),
               size,
               cream,
               true);
    }

    void card (Paper& p,
               const Survey& s,
               const LayoutFile& entry,
               float x,
               float y,
               int index,
               bool active,
               bool previous) {
      const bool ok = entry.preview.has_value ();
      p.hit (x, y, 278, 147, ok ? A::layout_open : A::none, index);
      bool over = p.buttons.back ().contains (p.mx, p.my);
      if (active)
        p.box (x - 2, y - 2, 282, 151, sun, 12);
      p.box (x, y, 278, 147, over && ok ? sea : tint, 11);
      p.label (x + 15,
               y + 26,
               active          ? "OPEN"
               : previous      ? "PREVIOUS"
               : entry.example ? "EXAMPLE"
                               : "SAVED",
               12.5f,
               active ? sun : mint,
               true,
               TextAlign::Left,
               .035f);
      title_lines (p, x + 15, y + 65, entry.title, 160, 17, 22);
      if (!ok) {
        p.label (x + 15, y + 114, "Cannot read this layout", 14, danger);
        return;
      }
      const auto& plan = *entry.preview;
      const int count = int (plan.items.size ());
      p.label (x + 171,
               y + 26,
               count
                 ? format ("%d %s", count, count == 1 ? "change" : "changes")
                 : "Existing",
               12.5f,
               sage,
               false,
               TextAlign::Right);
      thumbnail (p, s, plan, x + 187, y + 14);
      if (!active)
        p.box (x + 12, y + 98, 149, 34, sea, 8);
      p.button (x + 14,
                y + 100,
                145,
                active          ? "Continue"
                : entry.example ? "Use a copy"
                                : "Open",
                A::layout_open,
                active,
                index);
    }
  }

  void layout_switch (Paper& p, const Layouts& layouts) {
    const bool compare = !layouts.previous ().empty ();
    p.panel (243, 18, 296, 60);
    p.button (251, 29, 82, "Layouts", A::layouts, false, 0, 38);
    if (layouts.unsaved ())
      p.label (344, 53, "UNSAVED", 14, danger, true);
    else
      title_lines (
        p, 344, 53, layouts.title (), compare ? 119 : 182, 14.5f, 18);
    if (compare)
      p.button (472, 29, 58, "A / B", A::layout_swap, false, 0, 38);
  }

  void layout_tag (Paper& p, const Layouts& layouts, float nav, float width) {
    p.label (34,
             37,
             layouts.unsaved () ? "UNSAVED"
                                : fit (p, layouts.title (), width - 32, 13),
             13,
             layouts.unsaved () ? danger : mint,
             true);
    if (!layouts.previous ().empty ()) {
      p.panel (nav + 503, 18, 68, 52);
      p.button (nav + 510, 26, 54, "A / B", A::layout_swap, false, 0, 36);
    }
  }

  void layout_panel (Paper& p,
                     const Survey& s,
                     const Layouts& layouts,
                     const LayoutMenu& menu,
                     float width,
                     float height) {
    p.box (0, 0, width, height, pine, 0, .45f);
    p.hit (0, 0, width, height, A::layout_close);
    if (menu.typing ()) {
      float x = width * .5f - 262, y = height * .5f - 136;
      bool copy = menu.page == LayoutMenu::Page::copy;
      p.panel (x, y, 524, 272);
      p.label (x + 25,
               y + 46,
               copy ? "Save a separate copy" : "Start with the existing site",
               26,
               cream,
               true);
      p.label (x + 25,
               y + 78,
               "Give this layout a name or keep the suggestion.",
               16,
               sage);
      p.box (x + 25, y + 101, 474, 51, tint, 9);
      const auto& name = menu.input.empty () ? menu.suggestion : menu.input;
      p.label (x + 38,
               y + 133,
               fit (p, name, 442, 20),
               20,
               menu.input.empty () ? sage : cream,
               true);
      if (!menu.error.empty ())
        p.label (x + 25, y + 183, fit (p, menu.error, 470, 15), 15, danger);
      p.button (x + 25, y + 205, 115, "Back", A::layout_close, false, 0, 40);
      p.button (x + 308,
                y + 205,
                191,
                copy ? "Save and open" : "Create layout",
                A::layout_create,
                true,
                0,
                40);
      return;
    }
    const float x = width * .5f - 458, y = height * .5f - 254;
    p.panel (x, y, 916, 508);
    p.label (x + 27, y + 48, "Garden layouts", 28, cream, true);
    p.label (
      x + 28, y + 78, "Keep the camera and date when you switch.", 16, sage);
    p.button (x + 337,
              y + 25,
              154,
              menu.printing ? "Preparing..." : "Export PDFs",
              menu.printing ? A::none : A::layout_print,
              false,
              0,
              39);
    if (!layouts.unsaved ())
      p.button (
        x + 502, y + 25, 137, "New empty", A::layout_blank, false, 0, 39);
    p.button (x + 650, y + 25, 151, "Save a copy", A::layout_copy, true, 0, 39);
    p.button (x + 818, y + 25, 70, "Close", A::layout_close, false, 0, 39);
    int total = int (menu.choices.size ());
    for (int i = 0; i < menu.page_size && i + menu.first < total; ++i) {
      auto index = menu.first + i;
      const auto& entry = menu.choices[index];
      card (p,
            s,
            entry,
            x + 26 + 293 * (i % 3),
            y + 104 + 162 * (i / 3),
            index,
            entry.file == layouts.active (),
            entry.file == layouts.previous ());
    }
    p.box (x + 26, y + 433, 861, 1, sea);
    if (!menu.error.empty ())
      p.label (x + 27, y + 475, fit (p, menu.error, 546, 15), 15, danger);
    else if (!menu.notice.empty () || menu.printing)
      p.label (x + 27,
               y + 475,
               menu.printing
                 ? "Drawing the plan, sunlight and planting schedule..."
                 : fit (p, menu.notice, 574, 15),
               15,
               mint,
               true);
    else if (!layouts.previous ().empty ())
      p.button (x + 27,
                y + 450,
                366,
                "Shift J    /    Switch to " +
                  fit (p, layouts.other_title (), 178, 14),
                A::layout_swap,
                false,
                0,
                37);
    else
      p.label (
        x + 27, y + 475, "Examples open as new, independent copies.", 15, mint);
    if (total > menu.page_size) {
      if (menu.first)
        p.button (x + 624, y + 452, 79, "Back", A::layout_page, false, -1, 34);
      p.label (x + 755,
               y + 474,
               format ("%d / %d",
                       1 + menu.first / menu.page_size,
                       1 + (total - 1) / menu.page_size),
               15,
               cream,
               true,
               TextAlign::Center);
      if (menu.first + menu.page_size < total)
        p.button (x + 808, y + 452, 78, "Next", A::layout_page, false, 1, 34);
    }
  }
}
