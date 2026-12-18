#include "panel.hh"
#include "scene.hh"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace moppe::garden {
  namespace {
    using namespace render;
    using A = Action;
    constexpr DisplayColor pine (.065f, .156f, .147f);
    constexpr DisplayColor tint (.127f, .242f, .212f);
    constexpr DisplayColor sea (.202f, .337f, .299f);
    constexpr DisplayColor cream (.98f, .965f, .874f);
    constexpr DisplayColor sage (.70f, .793f, .708f);
    constexpr DisplayColor sun (.993f, .788f, .387f);
    constexpr DisplayColor mint (.587f, .879f, .683f);
    constexpr DisplayColor danger (.989f, .58f, .451f);

    float top_of_editor (float height) {
      return height - 106 - 160 - 261;
    }

    template <class... Args>
    std::string format (const char* fmt, Args... args) {
      char buffer[168];
      std::snprintf (buffer, sizeof buffer, fmt, args...);
      return buffer;
    }

    std::string clock_text (hours_t hour) {
      int m =
        int (std::lround (hour.numerical_value_in (si::hour) * 60)) % 1440;
      return format ("%02d:%02d", m / 60, m % 60);
    }

    struct Paper {
      const Font& regular;
      const Font& bold;
      DrawList& dl;
      TextList& text;
      std::vector<Button>& buttons;
      float scale, mx, my;

      void box (float x,
                float y,
                float w,
                float h,
                DisplayColor color,
                float round = 0,
                float opacity = 1) {
        dl.color (color, opacity);
        if (round < .01f) {
          dl.begin (Prim::Quads);
          dl.vertex (x, y);
          dl.vertex (x + w, y);
          dl.vertex (x + w, y + h);
          dl.vertex (x, y + h);
          dl.end ();
          return;
        }
        const float r = std::min ({ round, w / 2, h / 2 });
        dl.begin (Prim::TriangleFan);
        dl.vertex (x + .5f * w, y + .5f * h);
        for (int j = 0; j < 4; ++j) {
          float cx = x + ((j == 0 || j == 3) ? w - r : r);
          float cy = y + ((j == 0 || j == 1) ? h - r : r);
          for (int i = 0; i <= 5; ++i) {
            float a = (5 * j + i) * std::numbers::pi_v<float> / 10;
            dl.vertex (cx + r * std::cos (a), cy + r * std::sin (a));
          }
        }
        dl.vertex (x + w, y + h - r);
        dl.end ();
      }

      void label (float x,
                  float y,
                  std::string_view value,
                  float size,
                  DisplayColor color = cream,
                  bool strong = false,
                  TextAlign align = TextAlign::Left,
                  float tracking = 0) {
        TextStyle style;
        style.size = size * scale;
        style.red = color.red;
        style.green = color.green;
        style.blue = color.blue;
        style.tracking = tracking;
        (strong ? bold : regular)
          .draw (text, x * scale, y * scale, value, style, align);
      }

      void hit (float x, float y, float w, float h, Action a, int arg = 0) {
        buttons.push_back (
          { x * scale, y * scale, w * scale, h * scale, a, arg });
      }

      void panel (float x, float y, float w, float h) {
        box (x, y + 3, w, h, { .02f, .06f, .05f }, 13, .23f);
        box (x, y, w, h, pine, 13, .96f);
        hit (x, y, w, h, A::none);
      }

      void button (float x,
                   float y,
                   float w,
                   std::string_view value,
                   Action a,
                   bool active = false,
                   int arg = 0,
                   float h = 30) {
        hit (x, y, w, h, a, arg);
        bool over = buttons.back ().contains (mx, my);
        box (x, y, w, h, active ? sun : over ? sea : tint, 7);
        label (x + w * .5f,
               y + h * .5f + 4.65f,
               value,
               14,
               active           ? pine
               : a == A::remove ? danger
                                : cream,
               true,
               TextAlign::Center);
      }

      void dot (float x, float y, float r, DisplayColor color) {
        box (x - r, y - r, r * 2, r * 2, color, r);
      }

      void compass (float x, float y, degrees_t yaw, degrees_t bearing) {
        auto pin = [&] (degrees_t angle, float radius) {
          float a = radians_in (radians_t (angle));
          return Vec2 (x + radius * std::sin (a), y - radius * std::cos (a));
        };
        auto tip = pin (-yaw, 17), mid = pin (-yaw, -10),
             l = pin (-yaw - 90.f * u::deg, 4),
             r = pin (-yaw + 90.f * u::deg, 4);
        dot (x, y, 24, tint);
        dl.begin (Prim::Triangles);
        dl.color (cream);
        dl.vertex (tip.x (), tip.z ());
        dl.vertex (l.x (), l.z ());
        dl.vertex (r.x (), r.z ());
        dl.color (sea);
        dl.vertex (mid.x (), mid.z ());
        dl.vertex (l.x (), l.z ());
        dl.vertex (r.x (), r.z ());
        dl.end ();
        auto s = pin (bearing - yaw, 20);
        dot (s.x (), s.z (), 4.3f, sun);
      }
    };
  }

  bool Button::contains (float px, float py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
  }

  float Button::fraction (float px) const {
    return std::clamp ((px - x) / w, 0.f, 1.f);
  }

  void Panel::load (Renderer& r) {
    m_font = Font::load (r, "fonts/Geomini-Regular.ttf");
    m_bold = Font::load (r, "fonts/Geomini-SemiBold.ttf");
  }

  std::optional<Button> Panel::button (float x, float y) const {
    for (auto it = m_buttons.rbegin (); it != m_buttons.rend (); ++it)
      if (it->contains (x, y))
        return *it;
    return {};
  }

  void Panel::draw (Renderer& r,
                    const Survey& s,
                    const Frame& frame,
                    const View& view,
                    const game::SkyReading& sky,
                    const Plan& plan,
                    const Inspect& inspect,
                    const Shade& world,
                    const Shade& proposals,
                    float mx,
                    float my,
                    bool studying) {
    using namespace render;
    const auto scale =
      std::min ({ 1.15f, frame.width / 1140.f, frame.height / 704.f });
    const auto w = frame.width / scale, h = frame.height / scale;
    m_ink.clear ();
    m_text.clear ();
    m_buttons.clear ();
    m_ink.state ().blend = true;
    m_ink.state ().cull = false;
    m_ink.state ().depth_test = false;
    m_ink.state ().depth_write = false;
    m_ink.scale (scale, scale, 1);
    Paper p { *m_font, *m_bold, m_ink, m_text, m_buttons, scale, mx, my };
    auto deg = [] (degrees_t d) { return d.numerical_value_in (u::deg); };
    auto hours = [] (hours_t t) { return t.numerical_value_in (si::hour); };
    const bool scan = view.mode == Mode::scan;
    const bool walking = view.on_foot ();
    const bool high = view.mode == Mode::district;
    const bool heat = view.layer == Layer::sun;
    const bool photo =
      view.layer == Layer::aerial || view.layer == Layer::drone;
    const auto alt = altitude (sky.sun), bearing = azimuth (s, sky.sun);
    auto tag = [&] (float x, float y, std::string_view item) {
      p.label (x, y, item, 11.6f, sage, true, TextAlign::Left, .085f);
    };
    std::vector<Button> labels;
    auto mark = [&] (plan_position_t at,
                     std::string_view title,
                     DisplayColor color,
                     float height,
                     float dx) {
      auto q = frame.screen (s.on_ground (at, height * u::m));
      if (!q)
        return;
      auto x = q->x () / scale, y = q->z () / scale;
      if (x < 251 || x > w - 206 || y < 102 || y > h - 129)
        return;
      float wid = m_font->measure (title, TextStyle { .size = 13.4f }) + 19;
      float start = dx >= 0 ? x + 7 : x - 7 - wid;
      for (const auto& other : labels)
        if (start < other.x + other.w + 2 && start + wid > other.x - 2 &&
            std::abs (y - other.y) < 25.f)
          return;
      if (start < 244 || start + wid > w - 24)
        return;
      labels.push_back ({ start, y, wid, 23, A::none, 0 });
      p.dot (x, y, 4.8f, pine);
      p.dot (x, y, 3.2f, color);
      p.box (start, y - 11.5f, wid, 23, pine, 6, .86f);
      p.label (start + 9, y + 4.3f, title, 13.4f, cream);
    };
    if (view.labels && !scan && !walking && !heat) {
      if (high) {
        for (auto& m : s.landmarks)
          mark (m.at, m.name, mint, 1, 1);
        mark (s.gate, s.name, sun, 1, 1);
        mark (plan_position (31, -76), "Ivana kapi", mint, 2, 1);
        mark (plan_position (-24, 45), "Kalna iela", cream, .4f, -1);
      } else {
        for (std::size_t i = 0; i < s.marks.size (); ++i) {
          if (i == 4 || i == 5 || i == 10)
            continue;
          auto& m = s.marks[i];
          mark (m.at,
                m.name,
                sun,
                photo ? .2f : 1.2f,
                x_of (m.at) < 1.f * u::m ? -1 : 1);
        }
      }
    }
    if (view.visibility.proposed && !scan && !walking)
      for (auto& a : plan.items)
        mark (a.at,
              a.label.empty ()
                ? a.crop == Crop::soil ? name (a.kind) : name (a.crop)
                : std::string_view (a.label),
              mint,
              meters_value (a.height) + .13f,
              1);

    if (walking) {
      p.panel (18, 18, 215, 60);
      p.compass (49, 48, view.heading + s.convergence, bearing);
      p.label (84, 45, s.name, 20, cream, true);
      p.label (84, 64, format ("Rīga    /    sun %.0f°", deg (alt)), 13, sage);
      const auto x = w - 429;
      p.panel (x, 18, 411, 48);
      p.button (
        x + 7, 25, 82, "Garden", A::garden, view.mode == Mode::garden, 0, 34);
      p.button (
        x + 93, 25, 88, "Eye level", A::walk, view.mode == Mode::walk, 0, 34);
      p.button (x + 185, 25, 70, "Plan", A::plan, false, 0, 34);
      p.button (x + 259, 25, 104, "Sun hours", A::heat, heat, 0, 34);
      p.button (x + 367, 25, 37, "?", A::help, view.help, 0, 34);
      if (heat) {
        p.panel (18, 90, 215, 82);
        tag (33, 113, studying ? "UPDATING  /  HOURS" : "DIRECT SUN  /  HOURS");
        for (int i = 0; i < 93; ++i)
          p.box (33 + i * 2,
                 125,
                 2.2f,
                 13,
                 sun_colour ((i / 92.f) * 12.f * si::hour));
        for (int i = 0; i <= 4; ++i)
          p.label (34 + i * 45,
                   158,
                   format ("%d", i * 3),
                   13,
                   cream,
                   false,
                   TextAlign::Center);
      }
    } else {
      p.panel (18, 18, 222, 64);
      tag (35, 40, "DĀRZS     /     RĪGA");
      p.label (34, 66, s.name, 24, cream, true);
      float nav = .5f * w - 247;
      p.panel (nav, 18, 494, 52);
      for (int i = 0; i < 6; ++i) {
        constexpr std::string_view modes[] { "Garden",    "Plan",     "Orbit",
                                             "Eye level", "District", "Scan" };
        constexpr A actions[] { A::garden, A::plan,     A::orbit,
                                A::walk,   A::district, A::scan };
        p.button (nav + 8 + 80 * i,
                  26,
                  77,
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
        tag (34, 118, "POLYCAM    /    ARCHIVE");
        p.label (34, 145, s.scan_date, 20, cream, true);
        p.label (34, 171, "Before the playhouse", 15);
        p.label (34, 194, "Old toilet position", 15);
      } else {
        p.panel (18, 94, 222, 207);
        tag (34, 117, "VIEW");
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
        pair (
          3, "Grid", A::grid, view.grid, "Lift roofs", A::cut, view.cutaway);
        pair (4,
              "Measure",
              A::measure,
              inspect.measuring,
              "My plan",
              A::plan_visible,
              view.visibility.proposed);

        p.panel (18, 311, 222, 232);
        tag (34, 335, "ADD TO PLAN");
        for (int i = 0; i < int (std::size (kinds)); ++i)
          p.button (29 + 102 * (i % 2),
                    346 + 34 * (i / 2),
                    98,
                    name (kinds[i]),
                    A::plant,
                    inspect.planting == kinds[i],
                    i);
        p.button (131, 448, 98, "Clear tool", A::deselect);
        p.box (30, 489, 197, 1, sea);
        p.button (29, 501, 98, "Undo", A::back);
        p.button (131, 501, 98, "Redo", A::forward);
        if (heat) {
          auto x = w - 233;
          const bool compact = inspect.selected && top_of_editor (h) < 246;
          p.panel (x, 94, 215, compact ? 78 : 142);
          tag (x + 15, 119, "DIRECT SUN    /    HOURS");
          for (int i = 0; i < 93; ++i)
            p.box (x + 15 + i * 2,
                   131,
                   2.2f,
                   13,
                   sun_colour ((i / 92.f) * 12.f * si::hour));
          for (int i = 0; i <= 4; ++i)
            p.label (x + 16 + i * 45,
                     164,
                     format ("%d", i * 3),
                     13,
                     cream,
                     false,
                     TextAlign::Center);
          if (!compact) {
            p.label (x + 15,
                     183,
                     studying ? "Updating..." : "0.5 m grid   /   15 min",
                     13,
                     sage);
            p.button (x + 13, 194, 189, "Export CSV", A::export_csv);
          }
        }
        if (photo) {
          float x = w - 233;
          p.panel (x, 94, 215, 90);
          tag (x + 14, 117, "PHOTO REFERENCE");
          p.label (x + 14,
                   145,
                   view.layer == Layer::drone ? "DJI 2025 + margins"
                                              : "Rīga 2022",
                   16,
                   cream,
                   true);
          p.label (x + 14, 168, "P   Cycle layers", 13, sage);
        }
      }
    }

    const float top = h - (walking ? 76 : 106);
    using namespace std::chrono;
    auto date = year_month_day (view.day);
    auto begin = sys_days (date.year () / January / 1);
    const auto date_fraction =
      (view.day - begin).count () / (date.year ().is_leap () ? 365.f : 364.f);
    constexpr const char* months[] = {
      "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    if (walking) {
      const float x = w / 2 - 361;
      p.panel (x, top, 722, 58);
      p.button (x + 9,
                top + 10,
                82,
                view.playing ? "Pause" : "Play sun",
                A::run_clock,
                view.playing,
                0,
                38);
      p.label (x + 107,
               top + 34,
               format ("%u %s",
                       unsigned (date.day ()),
                       months[unsigned (date.month ()) - 1]),
               17,
               cream,
               true);
      p.box (x + 175, top + 27, 128, 4, sea);
      for (int i = 0; i < 12; ++i)
        p.box (x + 175 + i * 10.67f, top + 24, 1, 10, sea);
      p.dot (x + 175 + date_fraction * 128, top + 29, 6, mint);
      p.hit (x + 175, top + 5, 128, 48, A::date);
      p.label (x + 325, top + 35, clock_text (view.hour), 20, sun, true);
      const auto start = x + 399;
      p.box (start, top + 27, 226, 4, sea);
      for (int i = 0; i < 96; ++i) {
        auto a = altitude (sky_at (s, view.day, (i + .5f) * step_time).sun);
        if (deg (a) > 0) {
          float height = 3 + deg (a) * .195f;
          p.box (start + 226 * i / 96,
                 top + 31 - height,
                 2.5f,
                 height,
                 mix_display (sea, sun, .75f * blend_weight[one]));
        }
      }
      p.dot (start + 226.f * hours (view.hour) / 24, top + 29, 6.5f, sun);
      p.hit (start, top + 4, 226, 49, A::time);
      p.button (x + 642, top + 10, 70, "Undo", A::back, false, 0, 38);
    } else {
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
                       months[unsigned (date.month ()) - 1],
                       int (date.year ())),
               21,
               cream,
               true);
      p.label (
        first + span, top + 26, "Season", 14, sage, false, TextAlign::Right);
      p.box (first, top + 47, span, 3, sea);
      for (int month = 1; month <= 12; ++month) {
        auto x =
          first + ((sys_days (date.year () / month / 1) - begin).count () /
                   (date.year ().is_leap () ? 365.f : 364.f)) *
                    span;
        p.label (x, top + 71, months[month - 1], 12.5f, sage);
      }
      p.dot (first + date_fraction * span, top + 48, 6.7f, mint);
      p.hit (first, top + 33, span, 45, A::date);
      p.label (noon, top + 27, clock_text (view.hour), 23, sun, true);
      p.label (noon + 76, top + 26, "Rīga time", 14, sage);
      p.label (noon + reach,
               top + 26,
               view.visibility.foliage ? "In leaf" : "Bare branches",
               14,
               sage,
               false,
               TextAlign::Right);
      p.box (noon, top + 46, reach, 4, sea);
      for (int j = 0; j < 96; ++j) {
        const auto a =
          altitude (sky_at (s, view.day, (j + .5f) * step_time).sun);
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

    if (inspect.at && !scan && !inspect.menu &&
        (!walking || inspect.pinned || inspect.measuring ||
         (heat && !inspect.moving_to))) {
      auto at = *inspect.at;
      if (auto q = frame.screen (s.on_ground (at, sensor_height))) {
        float cx = q->x () / scale, cy = q->z () / scale;
        if (cx > 253 && cx < w - 253 && cy > 80 && cy < top) {
          p.dot (cx, cy, 7.8f, pine);
          p.dot (cx, cy, 5.2f, cream);
          p.dot (cx, cy, 2.7f, pine);
        }
      }
      const auto x = w - 260;
      const auto y = top - 160;
      auto rise = sensor_height;
      const bool selected = inspect.selected.has_value ();
      std::optional<Shade> others;
      if (selected) {
        const auto& item = plan.items[*inspect.selected];
        rise += item.height;
        others = plan.shadows (s, *inspect.selected);
      }
      const auto sensor =
        selected ? s.on_ground (at, rise)
                 : sensor_at (s, world, at, view.visibility, &proposals);
      auto hit = world.first (sensor, sky.sun, view.visibility);
      const auto& proposal = others ? *others : proposals;
      auto proposed = proposal.first (sensor, sky.sun, view.visibility);
      if (proposed.kind == Block::proposal &&
          (hit.kind == Block::clear || proposed.distance < hit.distance))
        hit = proposed;
      const auto day = SunDay (s, view.day);
      const auto exposure = day.at (world, sensor, view.visibility, &proposal);
      p.panel (x, y, 242, 148);
      tag (
        x + 15, y + 23, selected ? "PLANTING   /   TOP" : "SOIL   /   +15 CM");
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
      p.label (
        x + 15,
        y + 103,
        format ("Ground    %.2f m LAS", meters_value (s.level (at) + s.datum)),
        14,
        sage);
      if (selected) {
        const auto base = day.at (world, sensor, view.visibility);
        p.label (x + 15,
                 y + 129,
                 format ("Other proposals    %+.2f h", hours (exposure - base)),
                 13.5f,
                 mint,
                 true);
      } else if (inspect.start) {
        auto dz = s.level (at) - s.level (*inspect.start);
        auto dist = length (at - *inspect.start);
        float slope =
          100.f * meters_value (dz) / std::max (.01f, meters_value (dist));
        p.label (x + 15,
                 y + 129,
                 format ("%.2f m   %+.2f m   %+.1f%%",
                         meters_value (dist),
                         meters_value (dz),
                         slope),
                 14,
                 mint,
                 true);
      } else {
        p.label (
          x + 15,
          y + 129,
          format ("E %.1f    N %.1f",
                  s.east.numerical_value_in (u::m) + meters_value (x_of (at)),
                  s.north.numerical_value_in (u::m) - meters_value (z_of (at))),
          13.5f,
          sage);
      }
      if (selected) {
        auto& item = plan.items[*inspect.selected];
        const float u = w - 260, v = top_of_editor (h);
        p.panel (u, v, 242, 250);
        tag (u + 14, v + 22, item.existing ? "EXISTING BED" : "EDIT PLANTING");
        p.button (u + 199, v + 8, 30, "×", A::deselect, false, 0, 25);
        auto title = item.label.empty () ? std::string (item.crop == Crop::soil
                                                          ? name (item.kind)
                                                          : name (item.crop))
                                         : item.label;
        if (inspect.editing)
          title = item.label + "|";
        float size = 17;
        while (size > 10 &&
               m_bold->measure (title, TextStyle { .size = size }) > 153)
          --size;
        p.label (u + 14, v + 54, title, size, cream, true);
        p.button (u + 170, v + 35, 59, "Name", A::rename, false, 0, 25);
        const auto dimension = [&] (int j,
                                    std::string_view key,
                                    std::string value,
                                    A action) {
          float yy = v + 68 + 33 * j;
          p.label (u + 14, yy + 19, key, 14, sage);
          p.label (u + 143, yy + 19, value, 15, cream, true, TextAlign::Right);
          p.button (u + 155, yy, 34, "−", action, false, -1, 28);
          p.button (u + 194, yy, 34, "+", action, false, 1, 28);
        };
        bool round = item.kind == Kind::shrub || item.kind == Kind::fruit ||
                     item.kind == Kind::barrel;
        if (item.existing) {
          p.label (u + 14, v + 89, "Surveyed position", 14, sage);
          p.label (u + 14,
                   v + 118,
                   format ("%.2f m", meters_value (item.width)) + " × " +
                     format ("%.2f m", meters_value (item.depth)),
                   17,
                   cream,
                   true);
          p.label (u + 14, v + 153, "Changing the crop keeps", 14, sage);
          p.label (u + 14, v + 174, "the original bed in place.", 14, sage);
        } else {
          dimension (0,
                     round ? "Spread" : "Width",
                     format ("%.2f m", meters_value (item.width)),
                     A::width);
          if (!round)
            dimension (1,
                       "Depth",
                       format ("%.2f m", meters_value (item.depth)),
                       A::depth);
          dimension (round ? 1 : 2,
                     "Height",
                     format ("%.2f m", meters_value (item.height)),
                     A::height);
          if (!round)
            dimension (
              3, "Rotate", format ("%.0f°", deg (item.angle)), A::turn);
          else
            p.label (u + 15, v + 166, "Drag to move", 14, sage);
        }
        bool bed = item.kind == Kind::bed;
        p.button (u + 13,
                  v + 207,
                  103,
                  bed ? "Plant crop" : "Duplicate",
                  bed ? A::sow_menu : A::copy,
                  bed);
        p.button (u + 121,
                  v + 207,
                  108,
                  item.existing ? "Clear crop" : "Remove",
                  A::remove);
      }
    }

    auto note = [&] (std::string value) {
      float size = m_font->measure (value, TextStyle { .size = 15 }) + 34;
      float left = .5f * (w - size);
      p.box (left, top - 47, size, 34, pine, 12, .94f);
      p.label (w / 2, top - 24, value, 15, cream, false, TextAlign::Center);
    };
    if (inspect.until > view.elapsed)
      note (inspect.message);
    else if (inspect.planting)
      note ("Click inside the boundary to place a " +
            std::string (name (*inspect.planting)));
    else if (inspect.measuring)
      note (inspect.start ? "Click the end point" : "Click the first point");
    else if (scan)
      note ("Drag to orbit   /   Scroll to zoom   /   Esc to return");
    else if (walking && !inspect.pinned && !inspect.moving_to &&
             view.elapsed < 11.f * u::s)
      note ("Click to walk     /     Right-click to plant     /     Drag to "
            "look around");
    else if (photo)
      note ("Historical image   /   Shadows are baked into the photograph");

    if (inspect.menu && inspect.at) {
      auto raw = *inspect.menu / scale;
      constexpr float width = 266.f, height = 374.f;
      const auto x = std::clamp (
        raw.x () + 14 + width < w - 12 ? raw.x () + 14 : raw.x () - width - 14,
        12.f,
        w - width - 12);
      const auto y = std::clamp (raw.z () - 79, 84.f, top - height - 12);
      const auto at = *inspect.at;
      auto selected = view.visibility.proposed ? plan.find (at) : std::nullopt;
      const auto* bed = world.bed_at (at);
      const auto* item = selected ? &plan.items[*selected] : nullptr;
      const auto sow = bed || (item && item->kind == Kind::bed);
      const auto rise =
        sensor_height + (selected ? plan.items[*selected].height : meters_t {});
      const auto sensor =
        selected ? s.on_ground (at, rise)
                 : sensor_at (s, world, at, view.visibility, &proposals);
      auto total =
        SunDay (s, view.day).at (world, sensor, view.visibility, &proposals);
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
      p.button (x + 135, y + 67, 118, "Inspect sun", A::inspect);
      p.box (x + 15, y + 110, 236, 1, sea);
      if (sow) {
        const auto current = item ? item->crop : Crop::soil;
        tag (x + 17, y + 133, "PLANT THIS BED");
        for (int i = 1; i < int (std::size (crops)); ++i) {
          const auto left = x + 12 + 123 * ((i - 1) % 2);
          const auto up = y + 145 + 47 * ((i - 1) / 2);
          p.button (
            left, up, 118, name (crops[i]), A::sow, current == crops[i], i, 41);
        }
        p.button (x + 12,
                  y + 239,
                  118,
                  "Bare soil",
                  A::sow,
                  current == Crop::soil,
                  0,
                  41);
        if (selected)
          p.button (x + 135, y + 239, 118, "Edit bed", A::edit, false, 0, 41);
        p.label (x + 17,
                 y + 311,
                 walking ? "Walk over and plant" : "Preview a mature crop",
                 15,
                 mint,
                 true);
        p.label (x + 17,
                 y + 336,
                 bed ? "Keeps the original bed"
                     : "Use Undo to try another crop",
                 14,
                 sage);
      } else if (s.contains (at)) {
        tag (x + 17, y + 133, "PLANT OR BUILD");
        constexpr std::string_view verbs[] { "Build a bed",  "Plant berries",
                                             "Plant a tree", "Lay a path",
                                             "Compost bin",  "Water butt",
                                             "Plant a hedge" };
        for (int i = 0; i < 7; ++i) {
          auto left = x + 12 + 123 * (i % 2), up = y + 144 + 40 * (i / 2);
          p.button (left,
                    up,
                    118,
                    verbs[i],
                    A::place,
                    inspect.preview && inspect.preview->kind == kinds[i],
                    i,
                    35);
        }
        p.button (
          x + 135, y + 264, 118, "Measure", A::start_ruler, false, 0, 35);
        if (selected)
          p.button (
            x + 12, y + 316, 241, "Edit this planting", A::edit, true, 0, 42);
        else {
          p.label (x + 17,
                   y + 333,
                   inspect.preview && !inspect.preview_fits
                     ? "Choose a clear footprint"
                   : walking ? "Pick an action to walk over"
                             : "Place in the plan",
                   14,
                   inspect.preview_fits ? mint : danger,
                   true);
          p.label (x + 17, y + 353, "Esc cancels the action", 13, sage);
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
      float x = w * .5f - 242, y = h * .5f - 230;
      p.panel (x, y, 484, 451);
      p.label (x + 23, y + 41, "Working in the garden", 24, cream, true);
      p.button (x + 385, y + 16, 80, "Close", A::close);
      int i = 0;
      auto row = [&] (const char* key, const char* text) {
        float yy = y + 83 + i++ * 29;
        p.label (x + 23, yy, key, 14.5f, sun, true);
        p.label (x + 174, yy, text, 14.5f);
      };
      row ("J    /    6    /    7", "Plan or garden, follow, change avatar");
      row ("1   2   3   4   5", "Plan, orbit, eye level, district, scan");
      row ("Drag  /  scroll", "Pan plan, turn camera, zoom at pointer");
      row ("Right click", "Plant here, measure, or inspect light");
      row ("W A S D    Shift", "Move, hold Shift for extra speed");
      row ("Click   /   Esc", "Walk or select, then clear");
      row ("Left   /   Right", "15 minutes, Shift for an hour");
      row ("Up   /   Down", "One day, Shift for 30 days");
      row ("Space   H   E", "Animate sun, sun map, export CSV");
      row ("P   T   L", "Photos, hide trees, change leaf cover");
      row ("M   B   R", "Measure, add bed, turn item or camera");
      row ("Q   Y   Backspace", "Undo, redo, remove selection");
      row ("Tab   F5   I", "Hide panel, save picture, help");
      p.label (
        x + 23, y + 443, "Clear sky only. Tree sizes are estimates.", 14, mint);
    }
    if (inspect.show_pointer) {
      const auto x = mx / scale, y = my / scale;
      float t = std::clamp (
        seconds_value (inspect.pulse_until - view.elapsed) / .42f, 0.f, 1.f);
      if (t > 0) {
        float size = 16 + 32 * (1 - t);
        p.box (x - size / 2, y - size / 2, size, size, sun, size / 2, t * .6f);
      }
      p.dot (x, y, 6, pine);
      p.dot (x, y, 4, cream);
    }
    r.draw_hud_text (m_text);
    r.draw_hud (m_ink);
  }
}
