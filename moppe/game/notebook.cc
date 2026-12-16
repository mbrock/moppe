// NXT lays the page out in continuous character and line measures.
// Slug measures and paints those very runs at the drawable resolution.
#include <moppe/game/hud.hh>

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
      ui::Measure measure (const ui::Context& context, ui::Width w) const {
        return ui::space ({}, 1.61 * ln).measure (context, w);
      }
      void paint (const ui::Context& ctx) const {
        target = ctx.clip;
        ctx.fill (focused ? gold : Rgba8 (33, 61, 65));
        const auto style = ui::fg (focused ? ink : vellum);
        ui::padding (ui::Insets::symmetric (1.1 * ch, .31 * ln),
                     ui::row (.55 * ch,
                              ui::grow_width (ui::text (name, style)),
                              ui::text (focused ? ">" : "", style)))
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

  void Hud::draw_sheet (render::DrawList& dl,
                        render::TextList& text,
                        render::CurveList& curves,
                        points_t w,
                        points_t h,
                        const ActionWheel& wheel) {
    m_buttons.clear ();
    m_page.reset ();
    if (!m_font || !wheel.reading () || w <= points_t {} || h <= points_t {})
      return;
    m_page = wheel.sheet ();
    const auto& sheet = *wheel.sheet ();
    std::vector<ui::Rect> targets (sheet.options.size ());
    std::vector<ButtonRow> buttons;
    for (int i = 0; i < int (targets.size ()); ++i)
      buttons.push_back (
        { sheet.options[i].label, i == wheel.index (), targets[i] });

    SlugMetrics metrics (*m_font);
    ui::Rect plate {};
    const auto letter = sheet.letter.has_value ();
    const auto accent = letter ? rust : gold;
    const auto header = ui::column (
      .13 * ln,
      ui::text (sheet.section, ui::fg (accent) | ui::faint),
      ui::text (sheet.title, ui::fg (letter ? ink : vellum) | ui::bold));
    const auto words = ui::text (sheet.copy, ui::fg (letter ? ink : cream));
    constexpr auto width = 34.8 * ch;
    const auto paint = [&] (const auto& message) {
      const auto body = ui::column (
        .43 * ln,
        ui::row (.31 * ch,
                 ui::grow_width (header),
                 Plate { plate, letter || sheet.plate.has_value () }),
        message,
        ui::text (sheet.detail, ui::fg (accent) | ui::faint),
        ui::space ({}, .03 * ln),
        ui::column (.153 * ln, std::move (buttons)));
      const auto layout = ui::border (
        metal,
        ui::padding (ui::Insets::symmetric (1.93 * ch, .96 * ln), body),
        .088 * ch);
      ui::Frame scratch;
      ui::Context context { metrics, scratch, {}, {}, {} };
      const auto height = layout.measure (context, width).height.min;
      return ui::paint (layout, metrics, { width, height });
    };
    const auto frame =
      sheet.reply.empty ()
        ? paint (words)
        : paint (ui::column (.28 * ln,
                             words,
                             ui::text ("YOUR REPLY", ui::fg (rust) | ui::faint),
                             ui::text (sheet.reply, ui::fg (ink))));
    const auto height = frame.size.h;
    const bool pack = sheet.form == ActionSheet::Form::pack;
    const bool portrait = h > w;
    const auto available = (portrait ? .89f : pack ? .53f : .45f) * w;
    const auto scale =
      std::min ({ 1.27f,
                  scalar_value (available / (float (width.count ()) * cell)),
                  scalar_value ((.871f * h) / (float (height.count ()) * line)),
                  scalar_value (h / (493.f * u::pt)) });
    Paper page { {}, {}, scale * scale_factor[one] };
    const auto cx = (pack || portrait ? .5f : .706f) * w;
    const auto cy = (!pack && portrait ? .37f : .49f) * h;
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
    if (letter && !plate.empty ()) {
      const auto [l, t, right, b] = page.edges (plate);
      postmark (curves,
                *sheet.letter,
                .5f * (l + right),
                .5f * (t + b),
                .92f * std::min (right - l, b - t),
                full,
                true);
    } else if (sheet.plate && m_guide && !plate.empty ()) {
      const auto [l, t, r, b] = page.edges (plate);
      FieldGuide::draw (
        dl, *m_guide, *sheet.plate, .5f * (l + r), .5f * (t + b), r - l, full);
    }
    for (const auto& target : targets)
      m_buttons.push_back (page.edges (target));
    dl.state (render::DrawState ());
    dl.lit (true);
    dl.fogged (true);
    dl.color (1, 1, 1, 1);
  }

  bool Hud::sheet_point (ActionWheel& wheel,
                         points_t x,
                         points_t y,
                         bool tap) const {
    if (!wheel.reading () || wheel.sheet () != m_page.lock ())
      return false;
    for (int i = 0; i < int (m_buttons.size ()); ++i) {
      const auto [l, t, r, b] = m_buttons[i];
      if (x >= l && x < r && y >= t && y < b) {
        wheel.controller (false);
        wheel.advance (i - wheel.index ());
        return tap;
      }
    }
    return false;
  }
}
