// NXT lays the page out in continuous character and line measures.
// Slug measures and paints those very runs at the drawable resolution.
#include <moppe/game/directions.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/map_vectors_ink.hh>

#include <algorithm>
#include <cmath>
#include <utility>
#include <variant>

#include <nxtui/ui.hpp>

namespace moppe::game {
  namespace {
    namespace ui = nxtui::ui;
    using nxtui::Emphasis;
    using nxtui::Rgba8;
    using ui::ch;
    using ui::ln;

    constexpr Rgba8 vellum (255, 232, 183);
    constexpr Rgba8 cream (230, 233, 215);
    constexpr Rgba8 gold (245, 188, 94);
    constexpr Rgba8 metal (173, 132, 72);
    constexpr Rgba8 ink (23, 45, 50);
    constexpr Rgba8 rust (137, 56, 23);
    constexpr Rgba8 linen (249, 235, 201);

    DisplayColor tint (Rgba8 color) {
      return { color.r () / 255.f, color.g () / 255.f, color.b () / 255.f };
    }

    struct Run : ui::ShapedText {
      std::vector<std::string> lines;
      render::TextStyle style;
      ui::Height line;
    };

    // NXT sees the font at a fixed design size. Scale the completed page,
    // including the click targets, uniformly to fit the safe area.
    constexpr auto em = 16.f * u::pt;
    constexpr auto cell = .59f * em;
    constexpr auto line = 1.32f * em;

    class SlugMetrics : public ui::TextMetrics {
    public:
      explicit SlugMetrics (const render::Font& font) : m_font (font) {}

      std::shared_ptr<const ui::ShapedText> shape (std::string_view text,
                                                   ui::Width wrap,
                                                   Emphasis emphasis) override {
        auto run = std::make_shared<Run> ();
        if (text.empty ())
          return run;
        const bool heading = nxtui::has_emphasis (emphasis, Emphasis::bold);
        const bool tag = nxtui::has_emphasis (emphasis, Emphasis::faint);
        run->style.size = points_value (em) * (heading ? 1.69f
                                               : tag   ? .748f
                                                       : 1.f);
        run->style.tracking = tag ? .104f : 0.f;
        run->line = (heading ? 1.57 : tag ? .82 : 1.) * ln;
        const auto measure = [&] (std::string_view words) {
          return ui::Width { m_font.measure (words, run->style) /
                             points_value (cell) };
        };
        // Retain original UTF-8 bytes and kerning across each drawn line.
        while (!text.empty ()) {
          auto count = text.size ();
          while (measure (text.substr (0, count)) > wrap) {
            const auto space = text.rfind (' ', count - 1);
            if (!space || space == std::string_view::npos)
              break;
            count = space;
          }
          const auto words = text.substr (0, count);
          run->size.w = std::max (run->size.w, measure (words));
          run->lines.emplace_back (words);
          run->size.h += run->line;
          text.remove_prefix (count);
          while (!text.empty () && text.front () == ' ')
            text.remove_prefix (1);
        }
        return run;
      }

    private:
      const render::Font& m_font;
    };

    // A row records its actual clip while painting, just as a presentation
    // records its object. No second stack of button geometry in the input code.
    struct ButtonRow {
      std::string name;
      bool focused;
      ui::Rect& target;
      const PostedRoute* board;
      bool illustrated;
      bool roomy;
      ui::Measure measure (const ui::Context& context, ui::Width w) const {
        return ui::space ({}, (board || roomy ? 2.06 : 1.61) * ln)
          .measure (context, w);
      }
      void paint (const ui::Context& ctx) const {
        target = ctx.clip;
        ctx.fill (focused ? gold : Rgba8 (33, 61, 65));
        const auto style = ui::fg (focused ? ink : vellum);
        if (board) {
          const auto detail = board->compass () + "   /   " + board->surface ();
          ui::padding (
            ui::Insets::symmetric (.88 * ch, .11 * ln),
            ui::row (.56 * ch,
                     ui::space (2.54 * ch, {}),
                     ui::grow_width (
                       ui::column (.006 * ln,
                                   ui::text (name, style),
                                   ui::text (detail, style | ui::faint))),
                     ui::padding (ui::Insets::symmetric ({}, .41 * ln),
                                  ui::text (board->length_label (), style))))
            .paint (ctx);
          return;
        }
        ui::padding (
          ui::Insets::symmetric ((illustrated ? 3.5 : 1.1) * ch,
                                 (roomy ? .53 : .31) * ln),
          ui::row (.55 * ch,
                   ui::grow_width (ui::text (name, style)),
                   ui::text (focused && !illustrated ? ">" : "", style)))
          .paint (ctx);
      }
    };

    struct Plate {
      ui::Rect& rect;
      bool present;
      ui::Measure measure (const ui::Context& ctx, ui::Width w) const {
        return present ? ui::space (9.1 * ch, 3.35 * ln).measure (ctx, w)
                       : ui::Measure {};
      }
      void paint (const ui::Context& ctx) const {
        rect = ctx.clip;
      }
    };

    // The heading is north-up, as on the unfolded map. The rose holds
    // the actual way, with an ivory pin here and a red one at the end.
    struct Compass {
      render::CurveList& curves;
      points_t x, y, unit;

      void stroke (points_t ax,
                   points_t ay,
                   points_t bx,
                   points_t by,
                   points_t wa,
                   points_t wb,
                   Rgba8 colour) const {
        curves.add_quadratic (points_value (x + ax),
                              points_value (y + ay),
                              points_value (x + (ax + bx) * .5f),
                              points_value (y + (ay + by) * .5f),
                              points_value (x + bx),
                              points_value (y + by),
                              points_value (wa),
                              points_value (wb),
                              tint (colour),
                              1.f);
      }

      void needle (const PostedRoute& route, bool selected) const {
        const auto v = plan_value (route.bearing);
        const auto head = selected ? ink : route.rideable () ? gold : cream;
        const auto tail = selected ? rust : metal;
        const auto dx = v.x () * unit, dy = v.z () * unit;
        stroke (-dx, -dy, -9 * dx, -9 * dy, 3 * unit, .56f * unit, tail);
        stroke ({}, {}, 10 * dx, 10 * dy, 3.8f * unit, .52f * unit, head);
      }

      void trace (const PostedRoute* route,
                  bool paper,
                  std::span<map_vec::ScreenPt> run) const {
        const auto red = paper ? rust : Rgba8 (255, 113, 63);
        const auto track = paper ? ink : gold;
        const auto rim = tint (paper ? rust : metal);
        for (int i = 0; i != 40; ++i) {
          const auto a = i * .157079633f;
          const auto b = a + .157079633f;
          const auto r = i % 10 == 0 ? 25.f : i % 5 == 0 ? 27.f : 29.f;
          const auto x0 = std::sin (a), y0 = -std::cos (a);
          const auto x1 = std::sin (b), y1 = -std::cos (b);
          stroke (r * x0 * unit,
                  r * y0 * unit,
                  31 * x0 * unit,
                  31 * y0 * unit,
                  (i == 0 ? 2.65f : .52f) * unit,
                  .54f * unit,
                  i == 0  ? red
                  : paper ? metal
                          : gold);
          if (i % 5)
            curves.add_quadratic (points_value (x + 32 * x0 * unit),
                                  points_value (y + 32 * y0 * unit),
                                  points_value (x + 16.1f * (x0 + x1) * unit),
                                  points_value (y + 16.1f * (y0 + y1) * unit),
                                  points_value (x + 32 * x1 * unit),
                                  points_value (y + 32 * y1 * unit),
                                  points_value (.56f * unit),
                                  points_value (.56f * unit),
                                  rim,
                                  .92f);
        }
        if (!route || route->line.points.size () < 2)
          return;
        const auto& road = route->line.points;
        const auto [left, right, top, bottom] = route->bounds ();
        const auto span =
          std::max (1.f * u::m, hypot (right - left, bottom - top));
        const auto factor = 41.5f * unit / span;
        const auto cx = (left + right) * .5f;
        const auto cz = (top + bottom) * .5f;
        for (std::size_t i = 0; i < road.size (); ++i)
          run[i] = { x + (x_of (road[i]) - cx) * factor,
                     y + (z_of (road[i]) - cz) * factor,
                     1.15f * unit };
        const auto path =
          map_vec::decimate_screen_polyline (run, false, 1.05f * unit);
        map_vec::emit_spline_curves (
          curves, path, false, tint (track), 1.f * opacity[one], {});
        const auto pin = [&] (const auto& at, Rgba8 color) {
          const auto lx = at.x - x - .14f * unit;
          const auto rx = at.x - x + .14f * unit;
          const auto h = at.y - y;
          stroke (lx, h, rx, h, 3.7f * unit, 3.7f * unit, paper ? vellum : ink);
          stroke (lx, h, rx, h, 2.75f * unit, 2.75f * unit, color);
        };
        pin (path.front (), paper ? ink : cream);
        pin (path.back (), red);
      }
    };

    struct Paper {
      points_t x, y;
      scale_factor_t scale;
      points_t across (ui::Width w) const {
        return cell * (float (w.count ()) * scale.numerical_value_in (one));
      }
      points_t down (ui::Height h) const {
        return line * (float (h.count ()) * scale.numerical_value_in (one));
      }
      HudBox edges (const ui::Rect& r) const {
        return { x + across (r.origin.x),
                 y + down (r.origin.y),
                 x + across (r.origin.x + r.size.w),
                 y + down (r.origin.y + r.size.h) };
      }
    };
  }

  // Typeset the live question once at design size. The shaped lines
  // own their text, so closing the page cannot keep a question alive.
  // Read the hit boxes from the last actual fit to the drawable.
  struct Hud::Notebook {
    Notebook (const render::Font& font,
              const ActionWheel& wheel,
              bool compact,
              bool has_plate);

    std::weak_ptr<const ActionSheet> source;
    int focus;
    bool compact;
    bool roomy;
    ui::Frame frame;
    ui::Rect plate {};
    std::vector<ui::Rect> targets;
    HudBox bounds;
    std::vector<HudBox> buttons;
    std::vector<map_vec::ScreenPt> run;
  };

  void Hud::CloseNotebook::operator() (Notebook* page) const noexcept {
    delete page;
  }

  Hud::Notebook::Notebook (const render::Font& font,
                           const ActionWheel& wheel,
                           bool small,
                           bool has_plate)
      : source (wheel.sheet ()), focus (wheel.index ()), compact (small),
        targets (wheel.sheet ()->options.size ()), buttons (targets.size ()) {
    const auto& sheet = *wheel.sheet ();
    if (const auto sketch = sheet.preview (focus))
      run.resize (sketch->line.points.size ());
    std::vector<ButtonRow> rows;
    rows.reserve (targets.size ());
    const auto letter = sheet.letter.has_value ();
    // Short activity pages can spend the spare space on finger-sized rows.
    roomy = sheet.form == ActionSheet::Form::notes && !letter &&
            targets.size () <= 4 && !sheet.preview (focus);
    for (int i = 0; i < int (targets.size ()); ++i)
      rows.push_back ({ sheet.options[i].label,
                        i == wheel.index (),
                        targets[i],
                        sheet.options[i].board.get (),
                        sheet.options[i].icon.kind != WheelAction::row,
                        roomy });
    SlugMetrics metrics (font);
    const auto accent = letter ? rust : gold;
    const auto header = ui::column (
      .13 * ln,
      ui::text (sheet.section, ui::fg (accent) | ui::faint),
      ui::text (sheet.title, ui::fg (letter ? ink : vellum) | ui::bold));
    const auto words = ui::text (sheet.copy, ui::fg (letter ? ink : cream));
    constexpr auto width = 34.8 * ch;
    const auto paint = [&] (const auto& message) {
      const auto body = ui::column (
        (compact ? .16 : .43) * ln,
        ui::row (.31 * ch, ui::grow_width (header), Plate { plate, has_plate }),
        message,
        ui::text (sheet.detail, ui::fg (accent) | ui::faint),
        ui::space ({}, .03 * ln),
        ui::column (.153 * ln, std::move (rows)));
      const auto layout = ui::border (
        metal,
        ui::padding (
          ui::Insets::symmetric (1.93 * ch, (compact ? .56 : .96) * ln), body),
        .088 * ch);
      ui::Frame scratch;
      ui::Context context { metrics, scratch, {}, {}, {} };
      const auto height = layout.measure (context, width).height.min;
      return ui::paint (layout, metrics, { width, height });
    };
    frame =
      sheet.reply.empty ()
        ? paint (words)
        : paint (ui::column (.28 * ln,
                             words,
                             ui::text ("YOUR REPLY", ui::fg (rust) | ui::faint),
                             ui::text (sheet.reply, ui::fg (ink))));
  }

  void Hud::draw_sheet (render::DrawList& dl,
                        render::TextList& text,
                        render::CurveList& curves,
                        points_t w,
                        points_t h,
                        const ActionWheel& wheel) {
    if (!m_font || !wheel.reading () || w <= points_t {} || h <= points_t {}) {
      m_page.reset ();
      return;
    }
    const auto& sheet = *wheel.sheet ();
    const auto sketch = sheet.preview (wheel.index ());
    const bool post =
      !sheet.options.empty () && sheet.options.front ().board != nullptr;
    const bool pack = sheet.form == ActionSheet::Form::pack;
    const bool portrait = h > w;
    // The portrait close-up puts the fingerpost at 67% of frame height.
    // Leave the boards in view while paging through the routes. Reclaim
    // empty copy lines before reducing the size of the type and tap areas.
    const bool above_sign = portrait && !pack && (post || sketch);
    const auto letter = sheet.letter.has_value ();
    const bool compact = (above_sign && post) || (letter && h < 560.f * u::pt);
    if (!m_page || wheel.sheet () != m_page->source.lock () ||
        m_page->focus != wheel.index () || m_page->compact != compact)
      m_page.reset (
        new Notebook (*m_font,
                      wheel,
                      compact,
                      letter || sheet.plate.has_value () || post || sketch));
    const auto& frame = m_page->frame;
    const auto& plate = m_page->plate;
    const auto& targets = m_page->targets;
    const auto width = frame.size.w;
    const auto height = frame.size.h;
    const auto available = (portrait ? .89f : pack ? .53f : .45f) * w;
    const auto room = (above_sign ? .54f : .871f) * h;
    const auto design_height = (m_page->roomy ? 384.f : 493.f) * u::pt;
    const auto scale =
      std::min ({ 1.27f,
                  scalar_value (available / (float (width.count ()) * cell)),
                  scalar_value (room / (float (height.count ()) * line)),
                  scalar_value (h / design_height) });
    Paper page { {}, {}, scale * scale_factor[one] };
    const auto cx = (pack || portrait ? .5f : .706f) * w;
    const auto cy = (above_sign ? .324f : !pack && portrait ? .37f : .49f) * h;
    const auto extent = page.down (height);
    page.x = cx - .5f * page.across (width);
    page.y = std::max (.054f * h, cy - .5f * extent);

    render::DrawState state;
    state.blend = true;
    state.depth_test = state.depth_write = state.cull = false;
    dl.state (state);
    dl.lit (false);
    dl.fogged (false);
    const auto fill = [&] (points_t left,
                           points_t top,
                           points_t right,
                           points_t bottom,
                           Rgba8 color,
                           opacity_t alpha) {
      dl.color (tint (color), opacity_value (alpha));
      dl.vertex (points_value (left), points_value (top));
      dl.vertex (points_value (right), points_value (top));
      dl.vertex (points_value (right), points_value (bottom));
      dl.vertex (points_value (left), points_value (bottom));
    };
    constexpr auto full = 1.f * opacity[one];
    dl.begin (render::Prim::Quads);
    const auto [x0, y0, x1, y1] = page.edges ({ {}, frame.size });
    if (pack)
      fill ({}, {}, w, h, Rgba8 (3, 15, 20), .38f * full);
    // Burnished edge, spine, and a soft lifted shadow.
    const auto pt = scale * u::pt;
    for (int i = 12; i > 0; --i) {
      const auto d = 2.f * i * pt;
      fill (x0 - d,
            y0 - d + 8.f * pt,
            x1 + d,
            y1 + d + 8.f * pt,
            Rgba8 (7, 12, 14),
            .068f * full);
    }
    const auto margin = 5.f * pt;
    m_page->bounds = { x0 - margin, y0 - margin, x1 + margin, y1 + margin };
    fill (x0 - margin,
          y0 - margin,
          x1 + margin,
          y1 + margin,
          Rgba8 (17, 33, 37),
          .96f * full);
    fill (
      x0 - margin, y0 - margin, x0 - 3.f * pt, y1 + margin, gold, .7f * full);
    if (letter) {
      fill (x0, y0, x1, y1, linen, full);
      const auto fold = y0 + (y1 - y0) * .34f;
      fill (x0, fold - 1.65f * pt, x1, fold, metal, .095f * full);
      fill (x0, fold, x1, fold + 1.2f * pt, Rgba8 (255, 255, 245), .5f * full);
    } else
      fill (x0, y0, x1, y1, ink, .91f * full);
    for (const auto& op : frame.operations) {
      if (const auto* box = std::get_if<ui::FillRect> (&op)) {
        const auto [l, t, r, b] = page.edges (box->clip);
        fill (l, t, r, b, box->color, full);
      } else if (const auto* edge = std::get_if<ui::StrokeRect> (&op)) {
        const auto [l, t, r, b] = page.edges (edge->rect);
        const auto d = page.across (edge->thickness);
        fill (l, t, r, t + d, edge->color, full);
        fill (l, b - d, r, b, edge->color, full);
        fill (l, t, l + d, b, edge->color, full);
        fill (r - d, t, r, b, edge->color, full);
      } else if (const auto* run = std::get_if<ui::GlyphRun> (&op)) {
        const auto& shaped = static_cast<const Run&> (*run->text);
        auto style = shaped.style;
        style.size *= scale;
        const auto colour = tint (run->color);
        style.red = colour.red;
        style.green = colour.green;
        style.blue = colour.blue;
        const auto x = page.x + page.across (run->origin.x);
        auto y = page.y + page.down (run->origin.y) +
                 .5f * (page.down (shaped.line) +
                        m_font->cap_height (style.size) * u::pt);
        for (const auto& words : shaped.lines) {
          m_font->draw (text, points_value (x), points_value (y), words, style);
          y += page.down (shaped.line);
        }
      }
    }
    dl.end ();
    if (letter && !sketch && !plate.empty ()) {
      const auto [l, t, right, b] = page.edges (plate);
      postmark (curves,
                *sheet.letter,
                .5f * (l + right),
                .5f * (t + b),
                .92f * std::min (right - l, b - t),
                full,
                true);
    } else if ((post || sketch) && !plate.empty ()) {
      const auto [l, t, r, b] = page.edges (plate);
      Compass { curves, .5f * (l + r), .5f * (t + b), (b - t) / 69.f }.trace (
        sketch.get (), letter, m_page->run);
    } else if (sheet.plate && m_guide && !plate.empty ()) {
      const auto [l, t, r, b] = page.edges (plate);
      FieldGuide::draw (
        dl, *m_guide, *sheet.plate, .5f * (l + r), .5f * (t + b), r - l, full);
    }
    for (int i = 0; i < int (targets.size ()); ++i) {
      auto bounds = page.edges (targets[i]);
      m_page->buttons[i] = bounds;
      if (const auto& board = sheet.options[i].board) {
        const auto [l, t, r, b] = bounds;
        Compass { curves, l + 19.5f * pt, .5f * (t + b), pt }.needle (
          *board, i == wheel.index ());
      } else if (sheet.options[i].icon.kind != WheelAction::row) {
        const auto [l, t, r, b] = bounds;
        draw_action (text,
                     sheet.options[i].icon,
                     l + 17.f * pt,
                     .5f * (t + b),
                     21.f * pt,
                     tint (i == wheel.index () ? ink : vellum));
      }
    }
    dl.state (render::DrawState ());
    dl.lit (true);
    dl.fogged (true);
    dl.color (1, 1, 1, 1);
  }

  ActionWheel::Hit
  Hud::sheet_hit (const ActionWheel& wheel, points_t x, points_t y) const {
    if (!m_page || !wheel.reading () ||
        wheel.sheet () != m_page->source.lock ())
      return {};
    for (int i = 0; i < int (m_page->buttons.size ()); ++i) {
      const auto [l, t, r, b] = m_page->buttons[i];
      if (x >= l && x < r && y >= t && y < b)
        return { ActionWheel::Hit::option, i };
    }
    if (!m_page->bounds.contains (x, y))
      return { ActionWheel::Hit::outside };
    return {};
  }
}
