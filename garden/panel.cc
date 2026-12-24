#include "panel.hh"
#include "digger.hh"
#include "layouts.hh"
#include "paper.hh"
#include "person.hh"
#include "scene.hh"
#include "soil.hh"

#include <moppe/platform/input.hh>
#include <moppe/shared/wheel_face.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace moppe::garden {
  using namespace panel;
  namespace {
    void site_title (Paper& p,
                     std::string_view name,
                     float x,
                     float y,
                     float width,
                     float size) {
      auto measured = p.bold.measure (name, { .size = size });
      if (measured > width)
        size = std::max (15.f, size * (width - 1.f) / measured);
      p.label (x, y, fit (p, name, width, size), size, cream, true);
    }

    void tool_grid (Paper& p,
                    const Survey& s,
                    const View& view,
                    const Inspect& inspect,
                    float x,
                    float y,
                    bool menu) {
      const auto width = menu ? 118 : 98;
      const bool compact =
        s.managed () &&
        (view.editing_site || view.collection == Collection::build);
      const auto step = menu ? 123 : 102;
      const auto row = menu ? (compact ? 33 : 40)
                       : view.editing_site && s.accepts_posts () ? 25
                       : compact                                 ? 28
                                                                 : 34;
      const auto height = row - (compact ? 3 : 5);
      auto group =
        [&] (Collection collection, int column, std::string_view title) {
          p.button (x + step * column,
                    y,
                    width,
                    title,
                    A::collection,
                    view.collection == collection,
                    int (collection),
                    height);
        };
      const auto& active = menu ? inspect.preview : inspect.placing;
      auto show = [&] (const auto& items, int first) {
        const bool groups = !menu && view.mode == Mode::plan && compact;
        int i = 0;
        for (auto k : items) {
          if (k == Kind::post && !s.accepts_posts ())
            continue;
          const auto& t = tool (k);
          p.button (x + step * (i % 2),
                    y + row * (first + i / 2),
                    k == Kind::post && !groups && !view.editing_site
                      ? width + step
                      : width,
                    menu ? t.verb : t.name,
                    menu ? A::place : A::choose_tool,
                    active && active->kind == k,
                    int (k),
                    height);
          ++i;
        }
        if (groups)
          p.button (i % 2 ? x + step : x,
                    y + row * (first + i / 2),
                    i % 2 ? width : width + step,
                    "Groups",
                    A::groups,
                    false,
                    0,
                    height);
      };
      if (view.editing_site)
        return show (property_tools, 0);
      group (Collection::grow, 0, "Grow");
      group (Collection::build, 1, "Build");
      show (tools (view.collection), 1);
    }

    void site_actions (Paper& p, float x, float y, bool compact = false) {
      const auto shift = compact ? 61 : 0;
      p.panel (x, y, 357 - shift, 64);
      p.label (
        x + 16, y + 27, compact ? "Site" : "Existing site", 19, cream, true);
      p.label (x + 16, y + 48, "All layouts", 14, mint);
      p.button (
        x + 157 - shift, y + 13, 81, "Discard", A::site_discard, false, 0, 38);
      p.button (
        x + 245 - shift, y + 13, 101, "Save site", A::site_apply, true, 0, 38);
    }

    float top_of_editor (float height) {
      return height - 106 - 160 - 261;
    }

    void mulch_controls (Paper& p,
                         float x,
                         float y,
                         const Plan& plan,
                         Proposal bed,
                         const Mulch& change) {
      p.label (x + 16, y + 134, "SOIL COVER", 12, sage, true);
      const auto prior = bed.mulch.material == change.material
                           ? bed.mulch_volume ()
                           : cubic_meters_t {};
      bed.mulch = change;
      for (int i = 0; i < 3; ++i) {
        int arg = (i + 1) % 3;
        p.button (x + 12 + i * 82,
                  y + 145,
                  77,
                  name (coverings[arg]),
                  A::mulch_type,
                  change.material == coverings[arg],
                  arg,
                  35);
      }
      if (change.present ()) {
        int col = 0;
        for (int cm : mulch_depths_cm) {
          p.button (x + 12 + col++ * 82,
                    y + 187,
                    77,
                    format ("%d cm", cm),
                    A::mulch_depth,
                    std::round (meters_value (change.thickness) * 100) == cm,
                    cm,
                    35);
        }
        p.label (x + 16, y + 249, covering_text (bed), 18, sun, true);
        auto total =
          plan.required (change.material) - prior + bed.mulch_volume ();
        p.label (x + 16,
                 y + 273,
                 format ("%.2f sq m inside boards",
                         scalar_value (bed.soil_area () / (u::m * u::m))),
                 14,
                 sage);
        p.label (x + 16,
                 y + 297,
                 format ("%.1f L", scalar_value (total / Watering::litre)) +
                   " in the whole layout",
                 15,
                 mint,
                 true);
      } else {
        p.label (x + 16, y + 230, "Take off the mulch.", 17, sun, true);
        p.label (x + 16, y + 257, "Keep the bed and its crop.", 15, sage);
      }
      p.button (x + 12, y + 319, 80, "Back", A::mulch_menu, false, 0, 40);
      p.button (x + 98,
                y + 319,
                155,
                change.present () ? "Spread mulch" : "Remove mulch",
                A::mulch_apply,
                true,
                0,
                40);
    }

    std::string clock_text (hours_t hour) {
      int m =
        int (std::lround (hour.numerical_value_in (si::hour) * 60)) % 1440;
      return format ("%02d:%02d", m / 60, m % 60);
    }

    void calendar_sliders (Paper& p, const View& view, float x, float y) {
      using namespace std::chrono;
      const auto year = year_month_day (view.day).year ();
      const auto days = (view.day - sys_days (year / January / 1)).count ();
      for (auto action : { A::date, A::time }) {
        const bool annual = action == A::date;
        const auto fraction =
          annual ? days / (year.is_leap () ? 365.f : 364.f)
                 : view.hour.numerical_value_in (si::hour) / 24.f;
        p.box (x, y - 2, 256, 4, sea);
        p.dot (x + 256 * fraction, y, 8, annual ? mint : sun);
        p.hit (x, y - 22, 256, 44, action);
        y += 45;
      }
    }

  }

  namespace {
    using render::OutlineContour;
    using render::OutlinePoint;
    using shared::Pen;
    std::vector<OutlineContour> garden_outline (Icon kind) {
      std::vector<OutlineContour> outlines;
      const auto add = [&] (std::initializer_list<OutlinePoint> points) {
        Pen pen (*points.begin ());
        for (auto p = points.begin () + 1; p != points.end (); ++p)
          pen.line (*p);
        outlines.push_back (pen.close ());
      };
      switch (kind) {
      case Icon::chair:
        return shared::outline (shared::Icon::chair);
      case Icon::pack:
        return shared::outline (shared::Icon::pack);
      case Icon::inspect:
        return shared::outline (shared::Icon::inspect);
      case Icon::approach:
        return shared::outline (shared::Icon::approach);
      case Icon::controls:
        return shared::outline (shared::Icon::controls);
      case Icon::steering:
      case Icon::timepiece: {
        for (float radius : { 11.f, 8.5f }) {
          Pen rim ({ radius, 0 });
          rim.arc (0, 0, radius, {}, (radius > 10 ? -360.f : 360.f) * u::deg);
          outlines.push_back (rim.close ());
        }
        if (kind == Icon::steering)
          add ({ { -9, 2 },
                 { 9, 2 },
                 { 9, 0 },
                 { 3, -2 },
                 { 1, -9 },
                 { -1, -9 },
                 { -3, -2 },
                 { -9, 0 } });
        else
          add ({ { -1, 6 },
                 { 1, 6 },
                 { 1, 0 },
                 { 6, -2 },
                 { 5, -4 },
                 { -1, -1 } });
        break;
      }
      case Icon::back:
        return shared::outline (shared::Icon::back);
      case Icon::ladder:
        return shared::outline (shared::Icon::ladder);
      case Icon::door:
        return shared::outline (shared::Icon::door);
      case Icon::log:
        return shared::outline (shared::Icon::log);
      case Icon::house:
        add ({ { -12, 1 },
               { 0, 11 },
               { 12, 1 },
               { 9, 1 },
               { 9, -10 },
               { 2, -10 },
               { 2, -2 },
               { -2, -2 },
               { -2, -10 },
               { -9, -10 },
               { -9, 1 } });
        break;
      case Icon::sprout: {
        Pen plant ({ -1, -11 });
        plant.line ({ -1, -2 });
        plant.bend ({ -11, -1 }, { -11, 6 });
        plant.bend ({ -3, 6 }, { 0, 0 });
        plant.bend ({ 2, 10 }, { 11, 11 });
        plant.bend ({ 11, 2 }, { 1, 0 });
        plant.line ({ 1, -11 });
        outlines.push_back (plant.close ());
        break;
      }
      case Icon::spade:
        add ({ { -11, -3 }, { -3, -11 }, { 3, -5 }, { -5, 3 } });
        add ({ { -1, 1 }, { 1, -1 }, { 8, 6 }, { 6, 8 } });
        add ({ { 4, 10 }, { 6, 12 }, { 12, 6 }, { 10, 4 } });
        break;
      case Icon::tree:
        add ({ { 0, 12 },
               { -7, 3 },
               { -4, 3 },
               { -10, -5 },
               { -1.6f, -5 },
               { -1.6f, -11 },
               { 1.6f, -11 },
               { 1.6f, -5 },
               { 10, -5 },
               { 4, 3 },
               { 7, 3 } });
        break;
      case Icon::drop: {
        Pen drop ({ 0, 12 });
        drop.bend ({ -8, 1 }, { -8, -3 });
        drop.bend ({ -8, -11 }, { 0, -11 });
        drop.bend ({ 8, -11 }, { 8, -3 });
        drop.bend ({ 8, 1 }, { 0, 12 });
        outlines.push_back (drop.close ());
        break;
      }
      }
      return outlines;
    }
  }

  void Panel::wheel (Renderer& r,
                     const Frame& f,
                     const shared::ActionWheel& w,
                     const Inspect& inspect,
                     std::span<const WheelChoice> choices) {
    auto p = paper (1, {}, {});
    const auto layout = w.layout (f.width, f.height);
    if (inspect.pinned) {
      const auto at = *inspect.menu;
      // Two choices form a capsule. Aim at its nearest round section.
      const points_t radius =
        layout.radius *
        (layout.paired () ? layout.ratio.numerical_value_in (one) : 1.f);
      const points_t run = layout.radius - radius;
      const points_t x = display_points (at.x ()), y = display_points (at.z ());
      const points_t dx = std::clamp (x, layout.x - run, layout.x + run) - x;
      const points_t dy = layout.y - y;
      const points_t distance = hypot (dx, dy);
      if (distance > radius) {
        const auto reach = 1.f - scalar_value (radius / distance);
        const Vec2 edge (points_value (x + dx * reach),
                         points_value (y + dy * reach));
        p.line (at, edge, 4, pine, .8f);
        p.line (at, edge, 2, sun);
      }
      p.dot (at.x (), at.z (), 7, pine);
      p.dot (at.x (), at.z (), 4.5f, sun);
      if (!inspect.fixture.empty ()) {
        auto room = dx > radius ? layout.x - layout.radius
                                : f.width - layout.x - layout.radius;
        const auto label =
          fit (p,
               inspect.fixture,
               std::clamp (points_value (room) - 34, 190.f, 320.f),
               15);
        const points_t width = display_points (
          m_bold->measure (label, TextStyle { .size = 15 }) + 22);
        const auto margin = 6.f * u::pt;
        points_t left = x - width / 2;
        if (dx > radius)
          left = std::min (left, layout.x - layout.radius - width - margin);
        if (dx < -radius)
          left = std::max (left, layout.x + layout.radius + margin);
        left = std::clamp (
          left, margin, std::max (margin, f.width - width - margin));
        const bool above = y > 50.f * u::pt &&
                           (dy >= points_t {} || y + 50.f * u::pt > f.height);
        const points_t top = y + (above ? -44.f : 14.f) * u::pt;
        p.box (points_value (left),
               points_value (top),
               points_value (width),
               30,
               pine,
               10,
               .95f);
        p.label (points_value (left) + 11,
                 points_value (top) + 20,
                 label,
                 15,
                 cream,
                 true);
      }
    }
    const shared::WheelFace face { w, layout, *m_font, m_shapes, m_text, true };
    const auto radius = layout.radius;
    for (int i = 0; i < w.count (); ++i) {
      const auto& choice = choices[i];
      const auto& label = choice.caption.empty () || layout.paired ()
                            ? choice.label
                            : choice.caption;
      face.wedge (i,
                  m_icons[int (choice.icon)],
                  p.display (p.action_label (label, choice.action)),
                  radius * .007f);
    }
    if (!layout.paired ()) {
      const auto& choice = choices[w.index ()];
      face.centre (p.display (p.action_label (choice.label, choice.action)),
                   std::min (21.f * u::pt, .166f * radius),
                   .795f * radius);
    }
    r.draw_hud_dial (layout);
    // The renderer batches Slug text until the next overlay pass.
    r.draw_hud_text (m_text);
    r.draw_hud (m_ink);
  }

  void Panel::load (Renderer& r) {
    m_font = Font::load (r, "fonts/Geomini-Regular.ttf");
    render::SlugAtlasBuilder builder;
    for (unsigned i = 0; i < m_icons.size (); ++i)
      m_icons[i] = builder.add (garden_outline (static_cast<Icon> (i)));
    m_shapes = r.create_glyph_set (builder.data ());
    m_bold = Font::load (r, "fonts/Geomini-SemiBold.ttf");
  }

  std::optional<Button> Panel::button (points_t x, points_t y) const {
    for (auto it = m_buttons.rbegin (); it != m_buttons.rend (); ++it)
      if (it->contains (x, y))
        return *it;
    return {};
  }

  Paper Panel::paper (float scale, points_t mx, points_t my) {
    m_ink.clear ();
    m_text.clear ();
    m_buttons.clear ();
    m_ink.scale (scale, scale, 1);
    return { *m_font, *m_bold, m_ink, m_text,   m_buttons,
             scale,   mx,      my,    m_swedish };
  }

  void Panel::finish (render::Renderer& r, panel::Paper& p) {
    if (m_cursor && m_cursor->x >= points_t {} && m_cursor->y >= points_t {}) {
      const auto x = points_value (m_cursor->x) / p.scale;
      const auto y = points_value (m_cursor->y) / p.scale;
      const float t = 1.f - seconds_value (m_cursor->since_press) / .42f;
      if (t > 0) {
        const float size = 16 + 32 * (1 - t);
        p.box (x - size / 2, y - size / 2, size, size, sun, size / 2, t * .6f);
      }
      p.dot (x, y, 6, pine);
      p.dot (x, y, 4, cream);
    }
    r.draw_hud_text (m_text);
    r.draw_hud (m_ink);
  }

  void Panel::toast (Renderer& r, const Frame& frame, seconds_t time) {
    auto p = paper (1, {}, {});
    const auto w = points_value (frame.width), h = points_value (frame.height);
    const auto t = seconds_value (time);
    const auto bar = std::clamp (.083f * h, 27.f, 72.f);
    const DisplayColor ink { .035f, .075f, .065f };
    p.box (0, 0, w, bar, ink);
    p.box (0, h - bar, w, bar, ink);
    const auto line = t < 3.6f    ? "Marcel.  We have a tall-person emergency."
                      : t < 6.1f  ? "I was born for this."
                      : t < 7.8f  ? "Marcel, is that a SABRE?"
                      : t < 9.9f  ? "Voilà!"
                      : t < 11.6f ? "Skål!"
                                  : "God jul, Cecilia & Marcel!";
    const auto caption = p.display (line);
    const auto size = std::min (
      bar * .46f, (w - 32) / p.bold.measure (caption, { .size = 20 }) * 20);
    p.label (w / 2,
             h - bar / 2 + size * .34f,
             caption,
             size,
             t >= 11.6f ? sun : cream,
             true,
             TextAlign::Center);
    finish (r, p);
  }

  void Panel::draw (Renderer& r,
                    const Survey& s,
                    const Frame& frame,
                    const View& view,
                    const game::SkyReading& sky,
                    const Plan& plan,
                    const Inspect& inspect,
                    const Layouts& layouts,
                    const LayoutMenu& menu,
                    const Gardener& person,
                    const Digger& digger,
                    const Shade& world,
                    const Shade& proposals,
                    points_t mx,
                    points_t my,
                    const SunMap* map,
                    const Shade* previous) {
    using namespace render;
    const bool compact = view.on_foot () && !view.help && !view.editing_site &&
                         !menu.visible () && !inspect.tracing &&
                         !digger.mounted () && !inspect.pinned;
    const auto scale =
      compact || view.sun_card || view.calendar
        ? std::min ({ 1.15f,
                      points_value (frame.width) / 424.f,
                      points_value (frame.height) / 360.f })
        : panel_scale (frame.width, frame.height).numerical_value_in (one);
    const auto w = points_value (frame.width) / scale,
               h = points_value (frame.height) / scale;
    auto p = paper (scale, mx, my);
    if (inspect.tracing) {
      trace_panel (p, s, view, frame, inspect, w, h);
      return finish (r, p);
    }
    if (menu.visible ()) {
      layout_panel (p, s, layouts, menu, w, h);
      return finish (r, p);
    }
    if (digger.mounted ()) {
      digger.controls (p, w, h);
      return finish (r, p);
    }
    if (!m_day || view.day != m_date) {
      m_day.emplace (s, view.day);
      m_date = view.day;
    }
    const auto& day = *m_day;
    auto deg = [] (degrees_t d) { return d.numerical_value_in (u::deg); };
    auto hours = [] (hours_t t) { return t.numerical_value_in (si::hour); };
    const bool scan = view.mode == Mode::scan;
    const bool walking = view.on_foot ();
    const bool high = view.mode == Mode::district;
    const auto& supply = person.supply ();
    const bool plumbed = supply.installed () && !scan && !high;
    const bool water = view.water && plumbed;
    const bool heat = view.layer == Layer::sun;
    const auto reference = previous && !layouts.previous ().empty ()
                             ? layouts.other_title ()
                           : previous ? std::string ("Survey")
                                      : std::string {};
    const bool routes = view.routes ();
    const bool photo =
      view.layer == Layer::aerial || view.layer == Layer::drone;
    const auto alt = altitude (sky.sun), bearing = azimuth (s, sky.sun);
    if (view.calendar && walking && !view.riding) {
      const auto month = Season (view.day, s.latitude).month ();
      const auto quarter = (month + 9) % 12 / 3; // Spring starts in March.
      const int shift = s.latitude < degrees_t {} ? 6 : 0;
      const char* names[] = { "Spring", "Summer", "Autumn", "Winter" };
      const int months[] = { 4, 6, 10, 12 };
      p.hit (0, 0, w, h, A::calendar);
      p.panel (18, 18, 388, 210);
      p.button (30, 28, 46, "<", A::step_day, false, -1, 44);
      p.label (163, 57, iso (view.day), 21, cream, true, TextAlign::Center);
      p.button (250, 28, 46, ">", A::step_day, false, 1, 44);
      p.button (305, 28, 89, "Done", A::calendar, false, 0, 44);
      for (unsigned i = 0; i < 4; ++i) {
        p.button (30 + i * 93,
                  81,
                  85,
                  names[i],
                  A::study_month,
                  quarter == i,
                  (months[i] + shift - 1) % 12 + 1,
                  44);
      }
      p.label (32, 157, "Date", 16, mint, true);
      p.label (32, 202, clock_text (view.hour), 17, sun, true);
      calendar_sliders (p, view, 122, 151);
      return finish (r, p);
    }
    if (view.sun_card) {
      using namespace std::chrono;
      const auto date = year_month_day (view.day);
      const float left = w / 2 - 193;
      p.panel (left, 18, 386, 62);
      p.button (left + 9, 27, 82, "Tillbaka", A::garden, false, 0, 44);
      p.label (w / 2,
               55,
               map ? "Soltimmar" : "Beräknar…",
               19,
               cream,
               true,
               TextAlign::Center);
      p.button (left + 295, 27, 82, "Plan", A::plan, false, 0, 44);
      const auto y = h - 155;
      p.panel (left, y, 386, 137);
      const auto x = left + 112;
      for (int i = 0; i < 128; ++i)
        p.box (
          x + 2 * i, y + 14, 2.2f, 10, sun_colour (12.f * i / 127 * si::hour));
      for (int i = 0; i <= 4; ++i)
        p.label (x + 64 * i,
                 y + 41,
                 format ("%d", 3 * i),
                 14,
                 cream,
                 false,
                 TextAlign::Center);
      p.label (left + 16, y + 32, "Timmar", 15, cream, true);
      p.label (left + 16,
               y + 70,
               format ("%02u %s",
                       unsigned (date.day ()),
                       month_labels[unsigned (date.month ()) - 1]),
               17,
               cream,
               true);
      p.label (left + 16, y + 115, clock_text (view.hour), 17, sun, true);
      calendar_sliders (p, view, x, y + 64);
      std::string reading = "Tryck på marken för att mäta";
      if (inspect.at && inspect.pinned) {
        const auto sensor =
          sensor_at (s, world, *inspect.at, view.visibility, &proposals);
        if (auto q = frame.screen (sensor)) {
          p.dot (q->x () / scale, q->z () / scale, 8, pine);
          p.dot (q->x () / scale, q->z () / scale, 5, cream);
        }
        reading =
          format ("%.2f h direkt sol",
                  hours (day.at (world, sensor, view.visibility, &proposals)));
      }
      p.box (w / 2 - 126, y - 49, 252, 40, pine, 20, .93f);
      p.label (w / 2, y - 24, reading, 15, cream, false, TextAlign::Center);
      return finish (r, p);
    }
    auto tag = [&] (float x, float y, std::string_view item) {
      p.label (x, y, item, 11.6f, sage, true, TextAlign::Left, .085f);
    };
    if (view.mode == Mode::plan && view.visibility.proposed && !inspect.menu) {
      if (inspect.selection)
        selection_overlay (p, s, frame, plan, inspect);
      else if (inspect.arrangement)
        arrange_overlay (p, s, frame, *inspect.arrangement);
      else if (inspect.preview)
        item_outline (p,
                      s,
                      frame,
                      *inspect.preview,
                      inspect.conflict.empty () ? Outline::preview
                                                : Outline::blocked);
      else if (inspect.selected && !inspect.studying) {
        const auto& item = plan.items[*inspect.selected];
        if (!item.existing)
          item_outline (p, s, frame, item, Outline::selected);
      }
    }
    if (water && !walking)
      water_map (p, s, frame, person, w, h);
    const auto* collector = inspect.collector (view, plan);
    if (!walking && !water && !scan && !collector && !inspect.ruling () &&
        !inspect.preview && !inspect.arrangement && !inspect.selection)
      draw_names (p, m_labels, s, frame, view, plan, inspect, supply, w, h);

    if (walking && view.outings && !view.help && !water && !heat &&
        !view.editing_site) {
      if (view.riding) {
        if (inspect.until > view.elapsed) {
          p.box (w / 2 - 122, 24, 244, 40, pine, 16, .9f);
          p.label (
            w / 2, 50, inspect.message, 16, cream, false, TextAlign::Center);
        }
        return finish (r, p);
      }
      if (compact) {
        p.box (16, 18, 220, 50, pine, 25, .78f);
        p.compass (42, 43, view.heading + s.convergence, bearing);
        p.hit (16, 18, 52, 50, A::pack);
        p.button (68,
                  21,
                  153,
                  iso (view.day) + "   " + clock_text (view.hour),
                  A::calendar,
                  false,
                  0,
                  44);
      }
    } else if (walking) {
      p.panel (18, 18, 215, 60);
      if (view.editing_site)
        site_actions (p, 243, 18, plumbed);
      p.compass (49, 48, view.heading + s.convergence, bearing);
      site_title (p, s.name, 84, 45, 139, 20);
      if (compact)
        p.hit (18, 18, 215, 60, A::calendar);
      p.label (84,
               64,
               format (view.mature_crops ? "Full crops   /   sun %.0f°"
                                         : "Season   /   sun %.0f°",
                       deg (alt)),
               13,
               sage);
      p.panel (w - 168, 18, 150, 54);
      p.button (w - 161, 25, 90, "Plan", A::plan, false, 0, 40);
      p.button (w - 65, 25, 40, "?", A::help, view.help, 0, 40);
      if (heat && !water)
        sun_key (p, 18, 90, map, view.difference, reference, false);
    } else {
      const float header = s.managed () ? 347 : plumbed ? 294 : 222;
      if (view.editing_site)
        site_actions (p, 18, 18);
      else {
        p.panel (18, 18, header, 64);
        site_title (p,
                    s.name,
                    34,
                    66,
                    s.managed () ? 153.f : 121.f,
                    s.managed () ? 18.f : 21.f);
        if (plumbed && !s.managed ())
          p.button (168, 43, 62, "Water", A::water, water, 0, 33);
        p.button (s.managed () ? 194
                  : plumbed    ? 234
                               : 161,
                  43,
                  70,
                  "Layouts",
                  A::layouts,
                  false,
                  0,
                  33);
        if (s.managed ())
          p.button (271, 43, 83, "Edit site", A::site_edit, false, 0, 33);
      }
      const int count = s.planar () ? 4 : s.scan_date.empty () ? 5 : 6;
      const auto left = 28.f + (view.editing_site ? 357.f : header);
      const auto swap = !view.editing_site && !layouts.previous ().empty ();
      const auto right = w - 243.f - (swap ? 77.f : 0.f);
      const float step = std::min (80.f, (right - left - 14) / count);
      const float nav_width = 14 + step * count;
      float nav = std::clamp (
        .5f * (w - nav_width), left, std::max (left, right - nav_width));
      if (!view.editing_site)
        layout_tag (p, layouts, nav + nav_width, header);
      p.panel (nav, 18, nav_width, 52);
      for (int i = 0; i < count; ++i) {
        constexpr std::string_view modes[] { "Garden",    "Plan",     "Orbit",
                                             "Eye level", "District", "Scan" };
        constexpr A actions[] { A::garden, A::plan,     A::orbit,
                                A::walk,   A::district, A::scan };
        p.button (nav + 8 + step * i,
                  26,
                  step - 3,
                  modes[i],
                  actions[i],
                  (i + 5) % 6 == int (view.mode),
                  0,
                  36);
      }

      p.panel (w - 233, 18, 215, 64);
      const auto true_heading = view.heading + s.convergence;
      p.compass (w - 199, 50, true_heading, bearing);
      tag (w - 163, 40, "SUN   /   AZIMUTH");
      p.label (w - 163,
               65,
               format ("%.1f°    %.0f°", deg (alt), deg (bearing)),
               20,
               sun,
               true);

      if (scan) {
        p.panel (18, 94, 222, 124);
        tag (34,
             118,
             s.source.kalna ? "POLYCAM    /    ARCHIVE" : "REGISTERED SCAN");
        p.label (34, 145, s.scan_date, 20, cream, true);
        if (s.source.kalna) {
          p.label (34, 171, "Before the playhouse", 15);
          p.label (34, 194, "Old toilet position", 15);
        } else
          p.label (34, 171, fit (p, s.source.note, 190, 15), 15);
      } else if (!water && !routes) {
        p.panel (18, 94, 222, 207);
        if (plumbed && s.managed ())
          p.button (29, 98, 107, "Water", A::water, false, 0, 26);
        else
          tag (34, 117, "VIEW");
        if (!high)
          p.button (142, 98, 86, "Routes", A::routes, false, 0, 26);
        auto pair = [&] (int i,
                         const char* left,
                         A l,
                         bool la,
                         const char* right,
                         A a,
                         bool ra) {
          float y = 128 + 34 * i;
          p.button (29, y, 98, left, l, la);
          p.button (131, y, 98, right, a, ra);
        };
        if (!s.source.photographs ())
          p.button (29, 128, 200, "Sun hours", A::heat, heat);
        else
          pair (0, "Sun hours", A::heat, heat, "Photos", A::photos, photo);
        pair (1,
              "Hide trees",
              A::trees,
              view.hide_trees,
              "In leaf",
              A::foliage,
              view.visibility.foliage);
        pair (2,
              "Names",
              A::labels,
              view.labels,
              "Boundary",
              A::parcel,
              view.boundary);
        const bool roofs = s.source.can_lift_roofs ();
        if (s.managed () && view.mode == Mode::plan) {
          const auto span = roofs ? 62 : 98;
          if (roofs)
            p.button (161, 230, 68, "Roofs", A::cut, view.cutaway);
          p.button (29, 230, span, "Grid", A::grid, view.grid);
          p.button (33 + span,
                    230,
                    span,
                    "Image",
                    A::trace,
                    view.show_reference && view.layer == Layer::terrain,
                    int (TraceAction::edit));
        } else if (!roofs)
          p.button (29, 230, 200, "Grid", A::grid, view.grid);
        else
          pair (
            3, "Grid", A::grid, view.grid, "Lift roofs", A::cut, view.cutaway);
        pair (4,
              "Measure",
              A::measure,
              inspect.ruling (),
              view.editing_site ? "Features" : "My plan",
              A::plan_visible,
              view.visibility.proposed);

        if (heat && inspect.light) {
          sun_key (p, 18, 311, map, view.difference, reference, false);
        } else {
          p.panel (18, 311, 222, 264);
          if (inspect.placing)
            p.button (29, 316, 98, "Clear tool", A::deselect, false, 0, 25);
          else if (view.mode == Mode::plan)
            p.button (29,
                      316,
                      98,
                      "Select",
                      A::select,
                      bool (inspect.selection),
                      0,
                      25);
          else
            tag (34, 335, view.editing_site ? "ON SITE" : "ADD TO PLAN");
          p.button (134, 316, 95, "Snap 25 cm", A::snap, view.snap, 0, 25);
          tool_grid (p, s, view, inspect, 29, 346, false);
          p.box (30, 523, 197, 1, sea);
          p.button (29, 534, 98, "Undo", A::back);
          p.button (131, 534, 98, "Redo", A::forward);
          if (heat && !inspect.selection &&
              !(inspect.placing && view.mode == Mode::plan))
            sun_key (p,
                     w - 240,
                     94,
                     map,
                     view.difference,
                     reference,
                     inspect.selected && top_of_editor (h) < 306);
        }
        if (inspect.selection)
          selection_panel (p, plan, *inspect.selection, w - 260);
        else if (inspect.placing && view.mode == Mode::plan)
          arrange_panel (p, inspect, w - 260);
        else if (photo && !inspect.light) {
          float x = w - 233;
          p.panel (x, 94, 215, 90);
          tag (x + 14, 117, "PHOTO REFERENCE");
          p.label (x + 14,
                   145,
                   view.layer == Layer::drone
                     ? (s.source.kalna ? "DJI 2025 + margins" : "Drone survey")
                     : (s.source.kalna ? "Rīga 2022" : "Aerial survey"),
                   16,
                   cream,
                   true);
          p.label (x + 14, 168, "P   Cycle layers", 13, sage);
        }
      }
    }

    if (water)
      water_panel (p, person, walking);
    if (routes)
      route_panel (p, view, inspect, person);
    const float top = h - (walking ? (view.mode == Mode::walk ? 76 : 10) : 106);
    using namespace std::chrono;
    auto date = year_month_day (view.day);
    auto begin = sys_days (date.year () / January / 1);
    const auto date_fraction =
      (view.day - begin).count () / (date.year ().is_leap () ? 365.f : 364.f);
    if (view.mode == Mode::walk) {
      p.button (w / 2 - 60, top, 120, "Gardener", A::pack, false, 0, 44);
    } else if (!walking) {
      p.panel (18, top, w - 36, 88);
      p.button (30,
                top + 13,
                78,
                view.playing ? "Pause" : "Play sun",
                A::run_clock,
                view.playing,
                0,
                31);
      p.button (30, top + 49, 78, "Controls", A::help, view.help, 0, 27);
      const float first = 130, span = (w - 160) * .404f;
      const float noon = first + span + 38, reach = w - 41 - noon;
      p.label (first,
               top + 27,
               format ("%02u %s %04d",
                       unsigned (date.day ()),
                       month_labels[unsigned (date.month ()) - 1],
                       int (date.year ())),
               21,
               cream,
               true);
      p.button (first + span - 148,
                top + 8,
                148,
                view.mature_crops ? "Full-grown crops" : "Crops by month",
                A::mature_crops,
                view.mature_crops,
                0,
                25);
      p.box (first, top + 47, span, 3, sea);
      for (int month = 1; month <= 12; ++month) {
        auto x =
          first + ((sys_days (date.year () / month / 1) - begin).count () /
                   (date.year ().is_leap () ? 365.f : 364.f)) *
                    span;
        p.label (x, top + 71, month_labels[month - 1], 12.5f, sage);
      }
      p.dot (first + date_fraction * span, top + 48, 6.7f, mint);
      p.hit (first, top + 33, span, 45, A::date);
      p.label (noon, top + 27, clock_text (view.hour), 23, sun, true);
      p.label (noon + 76, top + 26, clock_label (s.clock), 14, sage);
      p.label (noon + reach,
               top + 26,
               view.visibility.foliage ? "In leaf" : "Bare branches",
               14,
               sage,
               false,
               TextAlign::Right);
      p.box (noon, top + 46, reach, 4, sea);
      for (int j = 0; j < 96; ++j) {
        const auto a = altitude (day.rays[j]);
        if (deg (a) > 0) {
          float height = 3 + deg (a) * .195f;
          p.box (noon + reach * j / 96,
                 top + 50 - height,
                 reach / 96 + .1f,
                 height,
                 mix_display (sea, sun, .75f * blend_weight[one]));
        }
      }
      for (int j = 0; j <= 24; j += 3)
        p.label (noon + reach * j / 24,
                 top + 71,
                 format ("%02d", j),
                 13,
                 sage,
                 false,
                 TextAlign::Center);
      p.dot (noon + reach * hours (view.hour) / 24, top + 47, 7, sun);
      p.hit (noon, top + 33, reach, 46, A::time);
    }

    if (collector)
      rain_panel (p, s, frame, view, world, plan, *collector, inspect, w, top);
    else if (inspect.ruling () && !scan)
      section_panel (p, s, frame, inspect, w, top);
    else if (inspect.light && !scan)
      sun_panel (p, frame, view, *inspect.light, reference, w, top);
    else if (inspect.at && !scan && !routes && !inspect.menu &&
             (!walking || inspect.pinned || (heat && !inspect.moving_to))) {
      auto at = *inspect.at;
      const auto* selected =
        inspect.selected ? &plan.items[*inspect.selected] : nullptr;
      const bool above = !view.difference && selected &&
                         selected->kind != Kind::bed && !selected->walkable ();
      const auto sensor =
        above ? selected->top_sensor (s)
              : sensor_at (s, world, at, view.visibility, &proposals);
      if (auto q = frame.screen (sensor)) {
        float cx = q->x () / scale, cy = q->z () / scale;
        if (cx > 253 && cx < w - 253 && cy > 80 && cy < top) {
          p.dot (cx, cy, 7.8f, pine);
          p.dot (cx, cy, 5.2f, cream);
          p.dot (cx, cy, 2.7f, pine);
        }
      }
      const auto x = w - 260;
      const auto y = top - 160;
      auto settings = view.visibility;
      if (above)
        settings.except = *inspect.selected;
      auto hit = world.first (sensor, sky.sun, settings);
      auto proposed = proposals.first (sensor, sky.sun, settings);
      if (proposed.kind == Block::proposal &&
          (hit.kind == Block::clear || proposed.distance < hit.distance))
        hit = proposed;
      const auto exposure = day.at (world, sensor, settings, &proposals);
      p.panel (x, y, 242, 148);
      auto bed = view.visibility.proposed ? proposals.bed_at (at) : nullptr;
      if (!bed)
        bed = world.bed_at (at);
      tag (x + 15,
           y + 23,
           above && selected->roofed () ? "ROOF   /   TOP"
           : above                      ? "ITEM   /   TOP"
           : bed                        ? "BED SOIL   /   +15 CM"
                                        : "SOIL   /   +15 CM");
      if (inspect.pinned && !routes && !water)
        p.button (x + 171, y + 6, 60, "Year", A::inspect, false, 0, 25);
      p.label (x + 15,
               y + 52,
               format ("%.2f h  direct sun", hours (exposure)),
               21,
               sun,
               true);
      p.label (x + 15, y + 77, name (hit.kind), 15, cream, true);
      if (hit.distance > 0.f * u::m)
        p.label (x + 224,
                 y + 77,
                 format ("%.1f m", meters_value (hit.distance)),
                 14,
                 sage,
                 false,
                 TextAlign::Right);
      p.label (x + 15,
               y + 103,
               format ("Ground    %.2f ", meters_value (s.elevation (at))) +
                 s.source.level_unit (),
               14,
               sage);
      if (water && bed) {
        auto volume = person.watering ().on (*bed);
        auto depth = volume / (bed->width * bed->depth);
        p.label (x + 15,
                 y + 129,
                 format ("%.2f L on bed    %.2f mm",
                         scalar_value (volume / Watering::litre),
                         scalar_value (depth / (.001f * u::m))),
                 14,
                 water_blue,
                 true);
      } else if (view.difference && previous) {
        const auto there = sensor_at (s, world, at, view.visibility, previous);
        const auto before = day.at (world, there, view.visibility, previous);
        const auto delta = exposure - before;
        p.label (x + 15,
                 y + 129,
                 format ("Change here    %+.2f h", hours (delta)),
                 14,
                 delta < hours_t {} ? water_blue : sun,
                 true);
      } else if (selected && selected->kind == Kind::bed &&
                 !selected->existing) {
        const auto fill = soil_fill (s, *selected);
        const bool buried = fill.shallowest < meters_t {};
        const auto text =
          buried ? format ("High side %.0f cm above soil",
                           -100.f * meters_value (fill.shallowest))
                 : format ("Fill ~%.0f L   /   %.0f to %.0f cm",
                           scalar_value (fill.volume / Watering::litre),
                           100.f * meters_value (fill.shallowest),
                           100.f * meters_value (fill.deepest));
        p.label (x + 15, y + 129, text, 13.5f, buried ? sun : mint, true);
      } else if (selected) {
        const auto base = day.at (world, sensor, view.visibility);
        p.label (x + 15,
                 y + 129,
                 format (view.editing_site ? "Other features    %+.2f h"
                                           : "Other proposals    %+.2f h",
                         hours (exposure - base)),
                 13.5f,
                 mint,
                 true);
      } else {
        auto [east, north] = s.coordinates (at);
        p.label (x + 15,
                 y + 129,
                 format ("E %.1f    N %.1f",
                         east.numerical_value_in (u::m),
                         north.numerical_value_in (u::m)),
                 13.5f,
                 sage);
      }
      if (selected)
        item_panel (
          p, *selected, inspect, w - 260, top_of_editor (h), view.editing_site);
    }

    auto note = [&] (std::string value) {
      if (compact)
        value = fit (p, value, w - 56, 15);
      else if (p.swedish)
        value = p.display (value);
      float size = m_font->measure (value, TextStyle { .size = 15 }) + 34;
      float left = .5f * (w - size);
      p.box (left, top - 47, size, 34, pine, 12, .94f);
      p.label (w / 2, top - 24, value, 15, cream, false, TextAlign::Center);
    };
    if (digger.approaching () ||
        (digger.available (view, inspect, person) && digger.nearby (person) &&
         !person.nearby () && inspect.until <= view.elapsed))
      digger.controls (p, w, h);
    else if (inspect.editing && inspect.until <= view.elapsed)
      note ("Type a value     Tab next     Enter save     Esc cancel");
    else if (!inspect.menu && !inspect.conflict.empty ())
      note (std::string (inspect.conflict));
    else if (inspect.arrangement) {
      auto& a = *inspect.arrangement;
      if (a.points ().empty ())
        note ("Click a start or drag between two points");
      else if (a.connected)
        note (a.closed ()  ? "Loop closed     Enter to finish"
              : a.ready () ? "Click another corner     Enter to finish"
                           : "Click the next corner     Backspace to undo");
      else if (a.ready ())
        note ("Back to change direction     Enter to place");
      else
        note (a.spacing ? "Click to set direction"
                        : "Click the end of the row");
    } else if (!inspect.menu && inspect.preview) {
      auto& item = *inspect.preview;
      auto hint = format ("%.2f × %.2f m     %.0f°",
                          meters_value (item.width),
                          meters_value (item.depth),
                          deg (item.angle));
      if (inspect.selected) {
        if (inspect.grip == Grip::move) {
          auto delta = length (item.at - plan.items[*inspect.selected].at);
          hint += format ("     Move %.2f m", meters_value (delta));
        }
        hint += "     Esc cancels";
      } else if (!item.round ())
        hint += view.mode == Mode::plan && !item.fixture ()
                  ? "     Drag to size     R 90°     Shift R 5°"
                  : "     R 90°     Shift R 5°";
      note (hint);
    } else if (inspect.until > view.elapsed)
      note (inspect.message);
    else if (inspect.selection) {
      if (inspect.selection->motion ())
        note ("Choose a spot     R 90°     Shift R 5°     Esc cancels");
      else if (!inspect.selection->indices ().empty ())
        note ("Drag to move     Click to add or remove     Esc to finish");
    } else if (!inspect.fixture.empty () && !person.water ().spraying)
      note (inspect.fixture);
    else if (auto t = person.chore ())
      note ("Walking to " + std::string (name (t->station, supply.service)));
    else if (walking && person.water ().gesture)
      note (game::irrigation::hint (person.water (), supply.service));
    else if (walking && person.water ().armed ()) {
      auto help = game::irrigation::hint (person.water (), supply.service);
      if (person.water ().supply_open &&
          person.water ().tap_open[*person.water ().fitting])
        help += person.water ().spraying ? "    /    Spraying"
                                         : "    /    Hold to spray";
      note (help);
    } else if (auto t = walking && !inspect.menu && !inspect.measuring &&
                            !inspect.placing && !person.busy ()
                          ? person.nearby ()
                          : std::nullopt)
      note ("F    " + std::string (t->label (supply.service)));
    else if (walking && person.water ().carrying ())
      note (game::irrigation::hint (person.water (), supply.service));
    else if (inspect.placing)
      note ("Click inside the boundary to place a " +
            std::string (name (inspect.placing->kind)));
    else if (inspect.measuring)
      note (inspect.start ? "Click the end point" : "Click the first point");
    else if (scan)
      note ("Drag to orbit   /   Scroll to zoom   /   Esc to return");
    else if (view.mode == Mode::orbit && !inspect.pinned && !photo &&
             view.distance < 15.f * u::m)
      note ("Shift + drag up or down to change viewing height");
    else if (walking && view.outings && !inspect.pinned && !inspect.moving_to &&
             view.elapsed < 11.f * u::s)
      note (person.indoors () ? "Tryck på klockan för att gå ut eller ändra tid"
                              : "Tryck på bilen för att köra");
    else if (walking && !inspect.pinned && !inspect.moving_to &&
             view.elapsed < 11.f * u::s)
      note (platform::touch_controls ()
              ? "Tap a bed or hose    /    Hold ground to plant"
              : "Click a bed or hose rack    /    Right-click ground to plant  "
                "  /    I for views");
    else if (photo)
      note ("Historical image   /   Shadows are baked into the photograph");

    if (inspect.menu && inspect.at) {
      auto raw = *inspect.menu / scale;
      constexpr float width = 266.f;
      const auto at = *inspect.at;
      auto selected = view.visibility.proposed ? plan.find (at) : std::nullopt;
      const auto* bed = world.bed_at (at);
      const auto* item = selected ? &plan.items[*selected] : nullptr;
      const auto sow =
        !view.editing_site && (bed || (item && item->kind == Kind::bed));
      const float height = sow ? 374.f : 414.f;
      const auto x = std::clamp (
        raw.x () + 14 + width < w - 12 ? raw.x () + 14 : raw.x () - width - 14,
        12.f,
        w - width - 12);
      const auto y = std::clamp (raw.z () - 79, 84.f, top - height - 12);
      // Inspect sun pins this map point. Use the same soil sensor here,
      // including when a planted box sits across sloping ground.
      const auto sensor = sensor_at (s, world, at, view.visibility, &proposals);
      auto total = day.at (world, sensor, view.visibility, &proposals);
      p.panel (x, y, width, height);
      tag (x + 17,
           y + 23,
           bed        ? "EXISTING BED"
           : sow      ? "RAISED BED"
           : selected ? "IN YOUR PLAN"
                      : "HERE IN THE GARDEN");
      p.button (x + 225, y + 9, 29, "×", A::deselect, false, 0, 25);
      p.label (x + 16,
               y + 54,
               format ("%.2f h  direct sun", hours (total)),
               20,
               sun,
               true);
      if (sow)
        p.button (x + 12, y + 67, 118, "Measure", A::start_ruler);
      else
        p.button (x + 12, y + 67, 118, "Walk here", A::walk_to);
      if (routes && s.parcel.contains (at))
        p.button (x + 135, y + 67, 118, "Start here", A::from_here);
      else
        p.button (x + 135, y + 67, 118, "Inspect sun", A::inspect);
      p.box (x + 15, y + 110, 236, 1, sea);
      if (sow && inspect.covering) {
        mulch_controls (p,
                        x,
                        y,
                        plan,
                        item && item->kind == Kind::bed
                          ? *item
                          : Proposal::measured (s, *bed),
                        *inspect.covering);
      } else if (sow) {
        const auto current = item ? item->crop : Crop::soil;
        const bool covered = item && item->mulch.present ();
        tag (x + 17, y + 133, "PLANT THIS BED");
        for (int i = 1; i < int (std::size (crops)); ++i) {
          const auto left = x + 12 + 123 * ((i - 1) % 2);
          const auto up = y + 145 + 47 * ((i - 1) / 2);
          p.button (
            left, up, 118, name (crops[i]), A::sow, current == crops[i], i, 41);
        }
        p.button (x + 135,
                  y + 239,
                  118,
                  covered ? "No crop" : "Bare soil",
                  A::sow,
                  current == Crop::soil,
                  0,
                  41);
        if (selected)
          p.button (x + 135, y + 331, 118, "Edit bed", A::edit, false, 0, 32);
        p.button (x + 12,
                  y + 287,
                  241,
                  covered ? covering_text (*item) : "Add mulch",
                  A::mulch_menu,
                  covered,
                  1,
                  38);
        p.label (x + 17,
                 y + 352,
                 selected  ? "Crop + cover"
                 : walking ? "Walk over to tend this bed"
                           : "Crop and cover are separate",
                 14,
                 sage);
      } else if (s.parcel.contains (at)) {
        tag (x + 17, y + 135, view.editing_site ? "ON SITE" : "ADD TO PLAN");
        p.button (
          x + 135, y + 116, 118, "Measure", A::start_ruler, false, 0, 25);
        tool_grid (p, s, view, inspect, x + 12, y + 146, true);
        if (selected)
          p.button (
            x + 12, y + 356, 241, "Edit this item", A::edit, true, 0, 42);
        else {
          p.label (x + 17,
                   y + 373,
                   inspect.preview && !inspect.conflict.empty ()
                     ? "Choose a clear footprint"
                   : inspect.preview && inspect.preview->kind == Kind::clover
                     ? "Low, walkable ground cover"
                   : inspect.preview && inspect.preview->kind == Kind::meadow
                     ? "Taller flowers for a quiet edge"
                   : walking ? "Pick an action to walk over"
                             : "Place in the plan",
                   14,
                   inspect.conflict.empty () ? mint : danger,
                   true);
          p.label (x + 17, y + 393, "Esc cancels the action", 13, sage);
        }
      } else {
        p.label (x + 16, y + 153, "Outside the parcel", 18, cream, true);
        p.label (x + 16, y + 180, "Choose a point in the garden", 14, sage);
        p.label (x + 16, y + 199, "to plant or build.", 14, sage);
        p.button (x + 12, y + 216, 241, "Measure from here", A::start_ruler);
        p.button (x + 12, y + 255, 241, "Open plan", A::plan);
      }
    }

    if (view.help) {
      const auto extra = s.places.contains ("digger") ? 27.f : 0.f;
      float x = w * .5f - 242, y = h * .5f - 260 - extra * .5f;
      p.panel (x, y, 484, 525 + extra);
      p.label (x + 23, y + 41, "Working in the garden", 24, cream, true);
      p.button (x + 385, y + 16, 80, "Close", A::close);
      int i = 0;
      auto row = [&] (const char* key, const char* text) {
        float yy = y + 80 + i++ * 27;
        p.label (x + 23, yy, key, 14.5f, sun, true);
        p.label (x + 174, yy, text, 14.5f);
      };
      row ("J    /    6    /    7", "Plan or garden, follow, change avatar");
      if (s.planar ())
        row ("1   2   3", "Plan, orbit, eye level");
      else if (s.scan_date.empty ())
        row ("1   2   3   4", "Plan, orbit, eye level, district");
      else
        row ("1   2   3   4   5", "Plan, orbit, eye level, district, scan");
      row ("Drag  /  scroll", "Draw or pan, right drag to pan, scroll to zoom");
      row ("Right click   /   Z", "Garden actions, walking routes");
      if (supply.installed ()) {
        row ("U   /   F   /   X", "Water panel, use fitting, put hose down");
        row ("Hold click or V", "Spray water, drag right button to look");
      } else {
        row ("Drag item", "Move a proposal in plan view");
        row ("Water butt", "Choose a roof and try a rain shower");
      }
      if (extra)
        row ("F near the digger",
             "Get on or off. Drag sand to scoop and pour.");
      row ("W A S D    Shift", "Move, hold Shift for extra speed");
      row ("Shift + drag", "Select a group in Plan. Esc clears it.");
      row ("Left   /   Right", "15 minutes, Shift for an hour");
      row ("Up   /   Down", "One day, Shift for 30 days");
      row ("Space   H   E", "Animate sun, sun map, export CSV");
      if (!s.source.photographs ())
        row ("P   T   L", "Plan image, hide trees, change leaf cover");
      else
        row ("P   T   L", "Photos, hide trees, change leaf cover");
      row ("Shift C", "Switch seasonal or full-grown crops");
      row ("M   B   R", "Ground profile, add bed, turn item or camera");
      row ("Q   Y   Backspace", "Undo, redo, remove selection");
      row ("Tab   F5   I",
           "Hide panel, save picture, pack on foot (Shift+I for help)");
      p.label (x + 23,
               y + 506 + extra,
               "Shift L   Layouts     Shift J   Swap     Shift H   Sun change",
               14,
               mint);
    }
    finish (r, p);
  }
}
