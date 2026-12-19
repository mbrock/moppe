#include "welcome.hh"
#include "library.hh"

namespace moppe::garden {
  using namespace panel;

  void panel::entry (Paper& p,
                     float x,
                     float y,
                     float width,
                     std::string_view label,
                     std::string_view value,
                     bool active,
                     bool replace,
                     Action action,
                     int argument) {
    p.hit (x, y - 16, width, 64, action, argument);
    auto over = p.buttons.back ().contains (p.mx, p.my);
    p.label (x + 1, y, label, 15, active ? sun : sage, true);
    p.box (x, y + 9, width, 40, active ? sun : over ? sea : tint, 7);
    if (active && !replace)
      p.box (x + 2, y + 11, width - 4, 36, pine, 6);
    const auto color = active && replace ? pine : cream;
    TextStyle style { .size = 19 };
    // Keep the sign and whole degrees of a precise map coordinate
    // visible along with its fractional part.
    while (style.size > 12 && p.bold.measure (value, style) > width - 32)
      style.size -= 1;
    const auto line = p.bold.visible_tail (value, style, (width - 32) * u::pt);
    p.label (x + 13, y + 35, line, style.size, color, true);
    if (active && !replace)
      p.box (x + 15 + p.bold.measure (line, style), y + 18, 2, 22, sun);
  }

  namespace {
    void field (
      Paper& p, const Library& menu, int index, float x, float y, float width) {
      auto [label, member] = menu.fields[index];
      const auto& value = menu.draft.*member;
      if (menu.revising && index == 0)
        label = "Name on plans";
      if (!menu.enabled (index)) {
        p.label (x + 1, y, label, 15, sage, true);
        p.label (x + 1, y + 35, "No fence", 17, sage);
        return;
      }
      if (menu.draft.shape) {
        if (member == &PlotForm::width)
          label = "Grid width   /   m";
        if (member == &PlotForm::depth)
          label = "Grid depth   /   m";
      }
      entry (p,
             x,
             y,
             width,
             label,
             value,
             menu.field == index,
             menu.replace,
             A::project_field,
             index);
    }

    void form (Paper& p, const Library& menu, float x, float y) {
      field (p, menu, 0, x, y, 492);
      for (int i = 0; i < 3; ++i) {
        field (p, menu, 1 + i, x + i * 169, y + 79, 154);
        field (p, menu, 4 + i, x + i * 169, y + 158, 154);
        if (!menu.surveyed () || i == 0)
          field (p, menu, 7 + i, x + i * 169, y + 263, 154);
      }
      if (menu.surveyed ()) {
        p.label (x + 170, y + 263, "Terrain survey", 15, sage, true);
        p.label (
          x + 170,
          y + 298,
          fit (p, menu.draft.revision, menu.can_switch () ? 212 : 310, 18),
          18,
          cream,
          true);
        if (menu.can_switch ())
          p.button (
            x + 392, y + 272, 100, "Next", A::project_survey, false, 0, 40);
      }
      p.label (
        x + 1,
        y + 230,
        "South and west are negative. Use riga, stockholm or hours from UTC.",
        14,
        sage);
      if (menu.can_switch () && !menu.surveyed ())
        p.button (x + 1,
                  y + 318,
                  223,
                  "Preview terrain survey",
                  A::project_survey,
                  false,
                  0,
                  33);
      else
        p.label (x + 1,
                 y + 335,
                 menu.can_switch ()
                   ? "Preview another survey with Next. Save plot applies it."
                 : menu.surveyed ()
                   ? "Changing the outline keeps the survey in place."
                   : "Grid bearing runs clockwise from true north. Positive "
                     "slopes rise.",
                 14,
                 sage);
      p.label (x + 1, y + 371, "Entrance", 15, sage, true);
      if (menu.draft.shape) {
        auto n = int (menu.draft.shape->corners.size ());
        p.button (x,
                  y + 381,
                  306,
                  format ("Edit outline    /    %d corners", n),
                  A::project_shape,
                  false,
                  0,
                  37);
      } else {
        constexpr std::string_view sides[] { "South", "West", "North", "East" };
        for (int i = 0; i < 4; ++i)
          p.button (x + i * 78,
                    y + 381,
                    72,
                    sides[i],
                    A::project_gate,
                    int (menu.draft.gate) == i,
                    i,
                    37);
      }
      p.label (x + 326, y + 371, "Boundary", 15, sage, true);
      p.button (x + 326,
                y + 381,
                80,
                "Open",
                A::project_fence,
                !menu.draft.fenced,
                0,
                37);
      p.button (x + 412,
                y + 381,
                80,
                "Rails",
                A::project_fence,
                menu.draft.fenced,
                1,
                37);
    }

    void copy_form (Paper& p, const Library& menu, float x, float y) {
      field (p, menu, 0, x, y, 492);
      const auto& plans = menu.source->designs;
      const auto& chosen = plans[menu.design];
      p.label (x, y + 97, "Opening layout", 15, sage, true);
      p.box (x, y + 112, 492, 115, tint, 11, .38f);
      p.label (
        x + 18, y + 151, fit (p, chosen.title, 423, 24), 24, cream, true);
      p.label (x + 18,
               y + 190,
               format ("Layout %d of %zu", menu.design + 1, plans.size ()),
               17,
               mint,
               true);
      if (plans.size () > 1) {
        p.button (
          x + 253, y + 171, 114, "Previous", A::project_design, false, -1, 38);
        p.button (
          x + 377, y + 171, 98, "Next", A::project_design, false, 1, 38);
      }
      p.label (x, y + 280, "Your own copy", 22, cream, true);
      p.label (x,
               y + 313,
               "The land, existing features and all layouts come with it.",
               17,
               sage);
      p.label (x,
               y + 341,
               "You can change them without affecting the original.",
               17,
               sage);
      p.label (x,
               y + 394,
               "In Plan, use Edit site to move existing features.",
               16,
               mint,
               true);
    }

    void folders (Paper& p, const Library& menu, float x, float y) {
      const auto count = int (menu.list.size ());
      p.label (x,
               y,
               format ("%d saved %s", count, count == 1 ? "garden" : "gardens"),
               16,
               sage,
               true);
      if (!count) {
        p.label (
          x, y + 65, "Start with the size of your plot.", 23, cream, true);
        p.label (x,
                 y + 101,
                 "You can make several layouts on the same land.",
                 17,
                 sage);
        return;
      }
      for (int i = 0; i < menu.page_size && i + menu.first () < count; ++i) {
        auto row = i + menu.first ();
        const auto& item = menu.list[row];
        auto top = y + 15 + i * 52.f;
        const auto active = menu.selected == row;
        p.hit (x, top, 492, 46, A::project_select, row);
        const auto over = p.buttons.back ().contains (p.mx, p.my);
        p.box (x, top, 492, 46, active ? sun : over ? sea : tint, 8);
        p.label (x + 15,
                 top + 29,
                 fit (p, item.folder (), 344, 18),
                 18,
                 active ? pine : cream,
                 true);
        p.label (x + 473,
                 top + 28,
                 item.detached   ? "Study"
                 : item.measured ? "Survey"
                                 : "Local plot",
                 14,
                 active ? pine : sage,
                 true,
                 TextAlign::Right);
      }
      if (count > menu.page_size) {
        if (menu.first ())
          p.button (x, y + 390, 105, "Previous", A::project_page, false, -1);
        p.label (x + 246,
                 y + 410,
                 format ("%d / %d",
                         menu.first () / menu.page_size + 1,
                         (count - 1) / menu.page_size + 1),
                 16,
                 cream,
                 true,
                 TextAlign::Center);
        if (menu.first () + menu.page_size < count)
          p.button (x + 387, y + 390, 105, "Next", A::project_page, false, 1);
      }
    }

    void property (Paper& p, const Library& menu, float x, float y) {
      p.box (x, y, 494, 454, tint, 16);
      if (!menu.preview) {
        bool measured = menu.selected >= 0 && !menu.in_form () &&
                        menu.list[menu.selected].detached;
        p.label (x + 247,
                 y + 224,
                 measured ? "Measured property" : "Plot preview",
                 25,
                 cream,
                 true,
                 TextAlign::Center);
        p.label (x + 247,
                 y + 258,
                 measured          ? "Open the study or make an editable copy."
                 : menu.in_form () ? "Check the fields to see your plot."
                                   : "Choose a garden or create a new one.",
                 16,
                 sage,
                 false,
                 TextAlign::Center);
        return;
      }
      const auto& s = *menu.preview;
      p.label (x + 23, y + 41, fit (p, s.name, 323, 23), 23, cream, true);
      auto area = s.parcel.area ().numerical_value_in (u::m2);
      // Geomini has no superscript two. Set it above the metre.
      p.label (x + 459,
               y + 41,
               format ("%.5g m", area),
               20,
               mint,
               true,
               TextAlign::Right);
      p.label (x + 460, y + 33, "2", 12, mint, true);
      p.box (x + 22, y + 61, 450, 1, sea);
      if (!s.source.note.empty ())
        p.label (x + 23, y + 392, fit (p, s.source.note, 446, 14), 14, sun);
      sketch (
        p,
        s,
        menu.layout,
        { (x + 55) * u::pt, (y + 108) * u::pt, 338.f * u::pt, 268.f * u::pt },
        Sketch::Style::annotated,
        menu.relief);
      // A grid bearing of +10° puts true north ten degrees to the left.
      auto angle = radians_in (radians_t (s.convergence));
      Vec2 north (-std::sin (angle), -std::cos (angle));
      Vec2 axis (x + 452, y + 106);
      p.line (axis, axis + north * 16.f, 2.f, mint);
      p.dot (axis.x (), axis.z (), 3, mint);
      auto n = axis + north * 25.f;
      p.label (n.x (), n.z () + 4, "N", 13, cream, true, TextAlign::Center);
      p.box (x + 22, y + 401, 450, 1, sea);
      p.dot (x + 31, y + 427, 5, sun);
      p.label (x + 44, y + 432, "Gate", 15, cream);
      p.dot (x + 110, y + 427, 3, cream);
      p.label (x + 122, y + 432, "Start", 15, cream);
      std::string detail;
      if (menu.surveyed ()) {
        detail =
          format ("Start   %.2f ", meters_value (s.elevation (s.start))) +
          s.source.level_unit ();
      } else if (menu.in_form () && !menu.copying ()) {
        auto [lo, hi] = std::ranges::minmax (
          s.parcel.corners (), {}, [&] (auto q) { return s.level (q); });
        auto rise = meters_value (s.level (hi) - s.level (lo));
        detail = rise < .005f ? "Level ground"
                              : format ("%.2f m elevation change", rise);
      } else {
        const auto count = menu.layout.items.size ();
        detail =
          count == 1 ? "1 proposal" : std::to_string (count) + " proposals";
      }
      p.label (x + 470,
               y + 432,
               fit (p, detail, 275, 14),
               14,
               sage,
               false,
               TextAlign::Right);
    }
  }

  void Panel::welcome (Renderer& r,
                       const Library& menu,
                       int width,
                       int height,
                       points_t mx,
                       points_t my) {
    const WelcomePage page (width, height);
    auto [scale, w, h, x, y] = page;
    auto p = paper (scale, mx, my);
    p.box (0, 0, w, h, pine);
    if (menu.editor) {
      draw_outline (p, page, menu);
      return finish (r, p);
    }
    const auto in_form = menu.in_form ();
    p.label (x, y + 30, "DĀRZS", 17, mint, true, TextAlign::Left, .16f);
    p.label (x,
             y + 81,
             menu.revising     ? "Edit plot"
             : menu.copying () ? "Copy garden"
             : in_form         ? "New garden"
                               : "Your gardens",
             41,
             cream,
             true);
    if (menu.copying ())
      p.button (
        x + 679, y + 41, 177, "Blank garden", A::project_new, false, 0, 42);
    else if (!menu.revising)
      p.button (x + 493,
                y + 41,
                174,
                "Try an example",
                A::project_sample,
                false,
                0,
                42);
    if (!in_form && menu.preview)
      p.button (
        x + 321, y + 41, 158, "Edit plot", A::project_edit, false, 0, 42);
    if (!in_form && (menu.preview || (menu.selected >= 0 &&
                                      menu.list[menu.selected].detached))) {
      p.button (
        x + 679, y + 41, 177, "Make a copy", A::project_copy, false, 0, 42);
    }
    if (in_form && !menu.source && !menu.draft.shape)
      p.button (
        x + 679, y + 41, 177, "Draw boundary", A::project_shape, false, 0, 42);
    p.button (x + 869,
              y + 41,
              171,
              in_form ? "Your gardens" : "+   New garden",
              in_form ? A::projects : A::project_new,
              !in_form,
              0,
              42);
    if (menu.copying ())
      copy_form (p, menu, x, y + 127);
    else if (in_form)
      form (p, menu, x, y + 127);
    else
      folders (p, menu, x, y + 127);
    property (p, menu, x + 546, y + 107);
    p.box (x, y + 579, 1040, 1, sea);
    if (!menu.error.empty ())
      p.label (x, y + 609, fit (p, menu.error, 786, 16), 16, danger, true);
    else
      p.label (
        x,
        y + 609,
        menu.revising
          ? "Updates every layout. Objects stay in place. Escape cancels."
        : menu.copying () ? "Tab previews layouts. Enter creates the copy."
        : in_form ? "Tab moves between fields. Enter creates the garden."
                  : "Use the arrow keys to browse. Enter opens a garden. "
                    "F5 refreshes the list.",
        16,
        cream);
    auto folder =
      menu.revising ? menu.source->site.directory.parent_path () : menu.root;
    p.label (x, y + 633, fit (p, folder.string (), 806, 14), 14, sage);
    if (in_form || menu.selected >= 0)
      p.button (x + 840,
                y + 593,
                200,
                menu.revising     ? "Save plot"
                : menu.copying () ? "Create copy"
                : in_form         ? "Create garden"
                                  : "Open garden",
                A::project_open,
                true,
                0,
                49);
    finish (r, p);
  }
}
