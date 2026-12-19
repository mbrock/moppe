#include "layouts.hh"
#include "paper.hh"
#include "sketch.hh"

namespace moppe::garden::panel {
  namespace {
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
               bool previous,
               bool group) {
      const bool ok = entry.preview.has_value ();
      p.hit (x, y, 278, 147, ok ? A::layout_open : A::none, index);
      bool over = p.buttons.back ().contains (p.mx, p.my);
      if (active)
        p.box (x - 2, y - 2, 282, 151, sun, 12);
      p.box (x, y, 278, 147, over && ok ? sea : tint, 11);
      p.label (x + 15,
               y + 26,
               group           ? (entry.example ? "STARTER" : "SAVED")
               : active        ? "OPEN"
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
        p.label (x + 15,
                 y + 114,
                 group ? "Cannot read group" : "Cannot read this layout",
                 14,
                 danger);
        return;
      }
      const auto& plan = *entry.preview;
      const int count = int (plan.items.size ());
      p.label (x + 171,
               y + 26,
               count ? format ("%d %s",
                               count,
                               group        ? (count == 1 ? "item" : "items")
                               : count == 1 ? "change"
                                            : "changes")
                     : "Existing",
               12.5f,
               sage,
               false,
               TextAlign::Right);
      p.box (x + 187, y + 14, 77, 119, pine, 8);
      const ScreenRect area {
        (x + 195) * u::pt, (y + 22.5f) * u::pt, 61.f * u::pt, 102.f * u::pt
      };
      if (group) {
        auto bounds = plan.bounds ();
        p.label (x + 15,
                 y + 93,
                 format ("%.2f × %.2f m",
                         meters_value (bounds.width ()),
                         meters_value (bounds.depth ())),
                 13,
                 sage);
        auto pad = plan_displacement (.10f * u::m, .10f * u::m);
        Sketch ({ bounds.lo - pad, bounds.hi + pad }, area)
          .features (p, s, plan, Sketch::Style::group);
      } else
        sketch (p, s, plan, area);
      if (!active)
        p.box (x + 12, y + 98, 149, 34, sea, 8);
      p.button (x + 14,
                y + 100,
                145,
                group           ? "Place"
                : active        ? "Continue"
                : entry.example ? "Use a copy"
                                : "Open",
                A::layout_open,
                active,
                index);
    }
  }

  void layout_switch (Paper& p, const Layouts& layouts, float x) {
    const bool compare = !layouts.previous ().empty ();
    p.panel (x, 18, 296, 60);
    p.button (x + 8, 29, 82, "Layouts", A::layouts, false, 0, 38);
    if (layouts.unsaved ())
      p.label (x + 101, 53, "UNSAVED", 14, danger, true);
    else
      title_lines (
        p, x + 101, 53, layouts.title (), compare ? 119 : 182, 14.5f, 18);
    if (compare)
      p.button (x + 229, 29, 58, "A / B", A::layout_swap, false, 0, 38);
  }

  void layout_tag (Paper& p, const Layouts& layouts, float right, float width) {
    p.label (34,
             37,
             layouts.unsaved () ? "UNSAVED"
                                : fit (p, layouts.title (), width - 32, 13),
             13,
             layouts.unsaved () ? danger : mint,
             true);
    if (!layouts.previous ().empty ()) {
      p.panel (right + 9, 18, 68, 52);
      p.button (right + 16, 26, 54, "A / B", A::layout_swap, false, 0, 36);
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
    const bool groups = menu.groups ();
    if (menu.typing ()) {
      float x = width * .5f - 262, y = height * .5f - 136;
      bool copy = menu.page == LayoutMenu::Page::copy;
      p.panel (x, y, 524, 272);
      p.label (x + 25,
               y + 46,
               groups ? "Save this group"
               : copy ? "Save a separate copy"
                      : "Start with the existing site",
               26,
               cream,
               true);
      p.label (x + 25,
               y + 78,
               groups ? "Keep the spacing and names for use in other designs."
                      : "Give this layout a name or keep the suggestion.",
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
                groups ? "Save group"
                : copy ? "Save and open"
                       : "Create layout",
                A::layout_create,
                true,
                0,
                40);
      return;
    }
    const float x = width * .5f - 458, y = height * .5f - 254;
    p.panel (x, y, 916, 508);
    p.label (x + 27,
             y + 48,
             groups          ? "Groups"
             : menu.projects ? "Layouts"
                             : "Garden layouts",
             28,
             cream,
             true);
    if (groups) {
      p.label (x + 28,
               y + 78,
               "Place a copy in this design. Each item stays editable.",
               16,
               sage);
      if (menu.choices.empty ()) {
        p.label (x + 458,
                 y + 240,
                 "No groups saved yet",
                 24,
                 cream,
                 true,
                 TextAlign::Center);
        p.label (x + 458,
                 y + 278,
                 "Select a few items in Plan and choose Save group.",
                 17,
                 sage,
                 false,
                 TextAlign::Center);
      }
    } else {
      if (menu.projects && !menu.printing && !layouts.unsaved ())
        p.button (
          x + 193, y + 25, 134, "All gardens", A::projects, false, 0, 39);
#ifdef __EMSCRIPTEN__
      p.label (x + 28, y + 83, "Changes stay in this browser.", 16, sage);
      p.button (x + 567, y + 69, 150, "Download layout", A::layout_download);
#else
      p.label (
        x + 28, y + 83, "Keep the camera and date when you switch.", 16, sage);
#endif
      if (!layouts.unsaved ())
        p.button (x + 726, y + 69, 162, "Import layout", A::layout_import);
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
      p.button (
        x + 650, y + 25, 151, "Save a copy", A::layout_copy, true, 0, 39);
    }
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
            entry.file == layouts.previous (),
            groups);
    }
    p.box (x + 26, y + 433, 861, 1, sea);
    if (!menu.error.empty ())
      p.label (x + 27, y + 475, fit (p, menu.error, 546, 15), 15, danger);
    else if (groups)
      p.label (x + 27,
               y + 475,
               "R turns a group. Escape cancels placement.",
               15,
               mint);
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
