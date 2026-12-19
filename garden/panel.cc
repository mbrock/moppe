#include "panel.hh"
#include "digger.hh"
#include "layouts.hh"
#include "paper.hh"
#include "person.hh"
#include "scene.hh"
#include "soil.hh"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace moppe::garden {
  using namespace panel;
  namespace {
    void tool_grid (Paper& p,
                    const View& view,
                    const Inspect& inspect,
                    float x,
                    float y,
                    bool menu) {
      const auto width = menu ? 118 : 98;
      const auto height = menu ? 35 : 29;
      const auto step = menu ? 123 : 102;
      const auto row = menu ? 40 : 34;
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
      group (Collection::grow, 0, "Grow");
      group (Collection::build, 1, "Build");
      const auto& active = menu ? inspect.preview : inspect.placing;
      int i = 0;
      for (auto k : tools (view.collection)) {
        const auto& t = tool (k);
        p.button (x + step * (i % 2),
                  y + row * (1 + i / 2),
                  width,
                  menu ? t.verb : t.name,
                  menu ? A::place : A::choose_tool,
                  active && active->kind == k,
                  int (k),
                  height);
        ++i;
      }
    }

    float top_of_editor (float height) {
      return height - 106 - 160 - 261;
    }

    std::string covering_text (const Proposal& a) {
      return std::string (name (a.mulch.material)) +
             format ("   %.0f cm   /   %.1f L",
                     meters_value (a.mulch.thickness) * 100,
                     scalar_value (a.mulch_volume () / Watering::litre));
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
        for (int cm : { 2, 5, 8 }) {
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

    void footprint (Paper& p,
                    const Survey& s,
                    const Frame& frame,
                    const Proposal& item,
                    bool valid) {
      const auto colour = valid ? mint : danger;
      const int count = item.round () ? 32 : 4;
      std::array<Vec2, 32> corners;
      for (int i = 0; i < count; ++i) {
        const float angle = 2 * std::numbers::pi_v<float> * i / count;
        auto at =
          item.round ()
            ? item.point (.5f * std::cos (angle), .5f * std::sin (angle))
            : item.point (i == 0 || i == 3 ? -.5f : .5f, i < 2 ? -.5f : .5f);
        if (!s.ground.back ().sample (at))
          return;
        auto q = frame.screen (s.on_ground (at, .12f * u::m));
        if (!q)
          return;
        corners[i] = *q / p.scale;
      }
      p.dl.color (colour, .44f);
      p.dl.begin (Prim::TriangleFan);
      for (int i = 0; i < count; ++i)
        p.dl.vertex (corners[i].x (), corners[i].z ());
      p.dl.end ();
      for (int i = 0; i < count; ++i) {
        auto a = corners[i], b = corners[(i + 1) % count];
        p.line (a, b, 4, pine);
        p.line (a, b, 2.2f, colour);
      }
      if (count == 4)
        for (int i = 0; i < 4; ++i) {
          p.dot (corners[i].x (), corners[i].z (), 3.6f, pine);
          p.dot (corners[i].x (), corners[i].z (), 2.4f, colour);
        }
    }

    void route_panel (Paper& p, const View& view, const Inspect& i, bool taps) {
      p.panel (18, 94, 237, 476);
      p.label (33, 122, "Walking routes", 20, cream, true);
      p.button (214, 103, 30, "×", A::routes, false, 0, 27);
      p.label (33, 151, "START FROM", 12, sage, true);
      p.button (153,
                131,
                90,
                view.visibility.proposed ? "Hide plan" : "Show plan",
                A::plan_visible,
                false,
                0,
                25);
      const auto from = view.departure.from;
      constexpr From stations[] {
        From::gate, From::kitchen, From::container, From::beds, From::bench
      };
      for (int j = 0; j < int (std::size (stations)); ++j) {
        auto station = stations[j];
        if (!taps && station != From::gate)
          continue;
        p.button (30 + (j % 2) * 109,
                  161 + 35 * (j / 2),
                  104,
                  name (station),
                  A::departure,
                  from == station,
                  int (station));
      }
      p.button (139,
                231,
                104,
                from == From::pin ? "Pinned start" : "My position",
                A::departure,
                from == From::pin,
                int (From::pin));
      p.label (33, 283, "Right-click to start elsewhere", 14, sage);
      p.box (32, 297, 209, 1, sea);
      p.label (33, 321, "ONE WAY   /   METRES", 12, sage, true);
      for (int k = 0; k < 100; ++k)
        p.box (34 + 2.05f * k, 330, 2.2f, 11, route_colour ((.6f * k) * u::m));
      for (int k = 0; k <= 6; ++k)
        p.label (37 + 32.7f * k,
                 359,
                 format ("%d", k * 10),
                 13,
                 cream,
                 false,
                 TextAlign::Center);
      if (i.trip) {
        const auto& t = *i.trip;
        p.label (
          33, 394, format ("%.1f m", meters_value (t.distance)), 24, sun, true);
        p.label (240,
                 393,
                 t.edge ? "to edge" : "to point",
                 14,
                 cream,
                 false,
                 TextAlign::Right);
        p.label (
          33, 418, format ("%.2f m uphill", meters_value (t.climb)), 15, sage);
        if (view.departure.hose ()) {
          auto longer = t.distance > game::Irrigation::hose_length;
          p.label (33,
                   443,
                   longer ? "Walk exceeds hose length"
                          : "Walk within hose length",
                   14,
                   longer ? danger : water_blue,
                   true);
        } else
          p.label (33,
                   443,
                   i.pinned ? "Esc to release the point"
                            : "Click in Plan to pin this point",
                   14,
                   mint);
      } else {
        p.label (33,
                 395,
                 !i.source ? "Start blocked"
                 : i.at    ? "No route here"
                           : "Choose a destination",
                 18,
                 sun,
                 true);
        p.label (33, 421, "Point at soil or a bed.", 15);
        p.label (33, 443, "Click in Plan to compare trips.", 14, mint);
      }
      p.box (32, 457, 209, 1, sea);
      p.button (30, 468, 32, "−", A::visits, false, -1);
      p.label (
        136,
        488,
        format ("%d round trip%s", view.visits, view.visits == 1 ? "" : "s"),
        15,
        cream,
        true,
        TextAlign::Center);
      p.button (210, 468, 32, "+", A::visits, false, 1);
      if (i.trip)
        p.label (136,
                 525,
                 format ("%.1f m total",
                         meters_value (i.trip->distance) * 2 * view.visits),
                 19,
                 mint,
                 true,
                 TextAlign::Center);
      p.label (136,
               551,
               "Estimate   /   25 cm grid",
               13,
               sage,
               false,
               TextAlign::Center);
    }

    std::string clock_text (hours_t hour) {
      int m =
        int (std::lround (hour.numerical_value_in (si::hour) * 60)) % 1440;
      return format ("%02d:%02d", m / 60, m % 60);
    }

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

  Paper Panel::paper (float scale, float mx, float my) {
    m_ink.clear ();
    m_text.clear ();
    m_buttons.clear ();
    m_ink.state ().blend = true;
    m_ink.state ().cull = false;
    m_ink.state ().depth_test = false;
    m_ink.state ().depth_write = false;
    m_ink.scale (scale, scale, 1);
    return { *m_font, *m_bold, m_ink, m_text, m_buttons, scale, mx, my };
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
                    float mx,
                    float my,
                    const SunMap* map,
                    const Shade* previous) {
    using namespace render;
    const auto scale =
      std::min ({ 1.15f, frame.width / 1140.f, frame.height / 704.f });
    const auto w = frame.width / scale, h = frame.height / scale;
    auto p = paper (scale, mx, my);
    auto finish = [&] {
      if (inspect.show_pointer) {
        const auto x = mx / scale, y = my / scale;
        const float t = std::clamp (
          seconds_value (inspect.pulse_until - view.elapsed) / .42f, 0.f, 1.f);
        if (t > 0) {
          float size = 16 + 32 * (1 - t);
          p.box (
            x - size / 2, y - size / 2, size, size, sun, size / 2, t * .6f);
        }
        p.dot (x, y, 6, pine);
        p.dot (x, y, 4, cream);
      }
      r.draw_hud_text (m_text);
      r.draw_hud (m_ink);
    };
    if (menu.visible ()) {
      layout_panel (p, s, layouts, menu, w, h);
      return finish ();
    }
    if (digger.mounted ()) {
      digger.controls (p, w, h);
      return finish ();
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
    const bool plumbed = s.yard.water.installed () && !scan && !high;
    const bool water = view.water && plumbed;
    const bool heat = view.layer == Layer::sun;
    const auto reference = previous && !layouts.previous ().empty ()
                             ? layouts.other_title ()
                           : previous ? std::string ("Survey")
                                      : std::string {};
    const bool routes = view.layer == Layer::routes;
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
    if (view.mode == Mode::plan && inspect.preview)
      footprint (p, s, frame, *inspect.preview, inspect.conflict.empty ());
    if (water && !walking)
      water_map (p, s, frame, person, w, h);
    if (routes && inspect.source && !walking)
      mark (*inspect.source, name (view.departure.from), sun, .24f, -1);
    const auto* collector = inspect.collector (view, plan);
    if (!inspect.preview && view.labels && !scan && !walking && !heat &&
        !water && !routes && !inspect.ruling () && !collector) {
      if (high) {
        for (auto& m : s.landmarks)
          mark (m.at, m.name, mint, 1, 1);
        mark (s.gate, s.name, sun, 1, 1);
        if (!s.local_plot ()) {
          mark (plan_position (31, -76), "Ivana kapi", mint, 2, 1);
          mark (plan_position (-24, 45), "Kalna iela", cream, .4f, -1);
        }
      } else {
        for (std::size_t i = 0; i < s.marks.size (); ++i) {
          if (!s.local_plot () && (i == 4 || i == 5 || i == 10))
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
    if (!inspect.preview && view.labels && view.visibility.proposed && !scan &&
        !walking && !water && !routes && !inspect.ruling () && !collector)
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
      layout_switch (p, layouts);
      p.compass (49, 48, view.heading + s.convergence, bearing);
      p.label (84, 45, fit (p, s.name, 139, 20), 20, cream, true);
      p.label (84,
               64,
               format (view.mature_crops ? "Full crops   /   sun %.0f°"
                                         : "Season   /   sun %.0f°",
                       deg (alt)),
               13,
               sage);
      const auto x = w - 429;
      if (plumbed) {
        p.panel (x - 160, 18, 571, 48);
        p.button (x - 153, 25, 76, "Routes", A::routes, routes, 0, 34);
        p.button (x - 73, 25, 76, "Water", A::water, water, 0, 34);
      } else
        p.panel (x, 18, 411, 48);
      p.button (
        x + 7, 25, 82, "Garden", A::garden, view.mode == Mode::garden, 0, 34);
      p.button (
        x + 93, 25, 88, "Eye level", A::walk, view.mode == Mode::walk, 0, 34);
      p.button (x + 185, 25, 70, "Plan", A::plan, false, 0, 34);
      p.button (x + 259, 25, 104, "Sun hours", A::heat, heat, 0, 34);
      p.button (x + 367, 25, 37, "?", A::help, view.help, 0, 34);
      if (heat && !water)
        sun_key (p, 18, 90, map, view.difference, reference, false);
    } else {
      const float header = plumbed ? 294 : 222;
      p.panel (18, 18, header, 64);
      p.label (34, 66, fit (p, s.name, 121, 21), 21, cream, true);
      if (plumbed)
        p.button (168, 43, 62, "Water", A::water, water, 0, 33);
      p.button (
        plumbed ? 234 : 161, 43, 70, "Layouts", A::layouts, false, 0, 33);
      const int count = s.local_plot () ? 4 : s.scan_date.empty () ? 5 : 6;
      const float nav_width = 14 + 80 * count;
      float nav = .5f * (w - nav_width);
      layout_tag (p, layouts, nav, header);
      p.panel (nav, 18, nav_width, 52);
      for (int i = 0; i < count; ++i) {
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
      } else if (!water && !routes) {
        p.panel (18, 94, 222, 207);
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
        if (s.local_plot ())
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
        if (s.local_plot ())
          p.button (29, 230, 200, "Grid", A::grid, view.grid);
        else
          pair (
            3, "Grid", A::grid, view.grid, "Lift roofs", A::cut, view.cutaway);
        pair (4,
              "Measure",
              A::measure,
              inspect.ruling (),
              "My plan",
              A::plan_visible,
              view.visibility.proposed);

        if (heat && inspect.light) {
          sun_key (p, 18, 311, map, view.difference, reference, false);
        } else {
          p.panel (18, 311, 222, 264);
          if (inspect.placing)
            p.button (29, 316, 98, "Clear tool", A::deselect, false, 0, 25);
          else
            tag (34, 335, "ADD TO PLAN");
          p.button (134, 316, 95, "Snap 25 cm", A::snap, view.snap, 0, 25);
          tool_grid (p, view, inspect, 29, 346, false);
          p.box (30, 523, 197, 1, sea);
          p.button (29, 534, 98, "Undo", A::back);
          p.button (131, 534, 98, "Redo", A::forward);
          if (heat)
            sun_key (p,
                     w - 240,
                     94,
                     map,
                     view.difference,
                     reference,
                     inspect.selected && top_of_editor (h) < 306);
        }
        if (photo && !inspect.light) {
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

    if (water)
      water_panel (p, person, walking);
    if (routes)
      route_panel (p, view, inspect, plumbed);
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
        auto a = altitude (day.rays[i]);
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
        p.label (x, top + 71, months[month - 1], 12.5f, sage);
      }
      p.dot (first + date_fraction * span, top + 48, 6.7f, mint);
      p.hit (first, top + 33, span, 45, A::date);
      p.label (noon, top + 27, clock_text (view.hour), 23, sun, true);
      p.label (noon + 76,
               top + 26,
               s.clock.fixed_offset ? "Local time" : "Rīga time",
               14,
               sage);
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
      rain_panel (
        p, s, frame, view, world, plan, *collector, inspect.editing, w, top);
    else if (inspect.ruling () && !scan)
      section_panel (p, s, frame, inspect, w, top);
    else if (inspect.light && !scan)
      sun_panel (p, frame, view, *inspect.light, reference, w, top);
    else if (inspect.at && !scan && !inspect.menu &&
             (!walking || inspect.pinned || (heat && !inspect.moving_to))) {
      auto at = *inspect.at;
      const auto* selected =
        inspect.selected ? &plan.items[*inspect.selected] : nullptr;
      const bool above = !view.difference && selected &&
                         selected->kind != Kind::bed && !selected->walkable ();
      const auto sensor =
        above ? s.on_ground (at, sensor_height + selected->height)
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
      if (above && m_except != inspect.selected) {
        m_others = plan.shadows (s, *inspect.selected);
        m_except = inspect.selected;
      }
      auto hit = world.first (sensor, sky.sun, view.visibility);
      const auto& proposal = above ? *m_others : proposals;
      auto proposed = proposal.first (sensor, sky.sun, view.visibility);
      if (proposed.kind == Block::proposal &&
          (hit.kind == Block::clear || proposed.distance < hit.distance))
        hit = proposed;
      const auto exposure = day.at (world, sensor, view.visibility, &proposal);
      p.panel (x, y, 242, 148);
      auto bed = view.visibility.proposed ? proposals.bed_at (at) : nullptr;
      if (!bed)
        bed = world.bed_at (at);
      tag (x + 15,
           y + 23,
           above ? "PLANTING   /   TOP"
           : bed ? "BED SOIL   /   +15 CM"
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
      p.label (
        x + 15,
        y + 103,
        format (s.local_plot () ? "Ground    %.2f m" : "Ground    %.2f m LAS",
                meters_value (s.level (at) + s.datum)),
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
                 format ("Other proposals    %+.2f h", hours (exposure - base)),
                 13.5f,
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
        tag (u + 14,
             v + 22,
             item.existing ? "EXISTING BED"
             : item.cover ()
               ? format ("SOWN    /    %.1f sq m",
                         scalar_value (item.width * item.depth / (u::m * u::m)))
               : "EDIT ITEM");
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
          const bool compact = item.roofed ();
          float yy = v + 67 + (compact ? 27 : 33) * j;
          p.label (u + 14, yy + 19, key, 14, sage);
          p.label (u + 143, yy + 19, value, 15, cream, true, TextAlign::Right);
          p.button (u + 155, yy, 34, "−", action, false, -1, compact ? 24 : 28);
          p.button (u + 194, yy, 34, "+", action, false, 1, compact ? 24 : 28);
        };
        bool round = item.round ();
        if (item.kind == Kind::bed && !item.existing)
          p.button (u + 119, v + 8, 74, "Copy", A::copy, false, 0, 25);
        if (item.existing) {
          p.label (u + 14, v + 89, "Surveyed position", 14, sage);
          p.label (u + 14,
                   v + 118,
                   format ("%.2f m", meters_value (item.width)) + " × " +
                     format ("%.2f m", meters_value (item.depth)),
                   17,
                   cream,
                   true);
          if (item.mulch.present ())
            p.label (u + 14, v + 153, covering_text (item), 15, mint, true);
          else
            p.label (u + 14, v + 153, "No mulch planned", 14, sage);
          p.label (u + 14, v + 174, "The original bed stays put.", 14, sage);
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
                     item.roofed () ? "Eaves" : "Height",
                     format ("%.2f m", meters_value (item.height)),
                     A::height);
          if (item.roofed ())
            dimension (3,
                       "Roof rise",
                       format ("%.2f m", meters_value (item.rise)),
                       A::rise);
          if (!round)
            dimension (item.roofed () ? 4 : 3,
                       "Rotate",
                       format ("%.0f°", deg (item.angle)),
                       A::turn);
          else
            p.label (u + 15, v + 166, "Drag to move", 14, sage);
        }
        bool bed = item.kind == Kind::bed;
        p.button (u + 13,
                  v + 207,
                  103,
                  bed ? "Tend bed" : "Duplicate",
                  bed ? A::sow_menu : A::copy,
                  bed);
        p.button (u + 121,
                  v + 207,
                  108,
                  item.existing ? "Clear bed" : "Remove",
                  A::remove);
      }
    }

    auto note = [&] (std::string value) {
      float size = m_font->measure (value, TextStyle { .size = 15 }) + 34;
      float left = .5f * (w - size);
      p.box (left, top - 47, size, 34, pine, 12, .94f);
      p.label (w / 2, top - 24, value, 15, cream, false, TextAlign::Center);
    };
    if (digger.approaching () ||
        (digger.available (view, inspect, person) && digger.nearby (person) &&
         !person.nearby () && inspect.until <= view.elapsed))
      digger.controls (p, w, h);
    else if (!inspect.menu && !inspect.conflict.empty ())
      note (std::string (inspect.conflict));
    else if (!inspect.menu && inspect.preview) {
      auto& item = *inspect.preview;
      auto hint = format ("%.2f × %.2f m     %.0f°",
                          meters_value (item.width),
                          meters_value (item.depth),
                          deg (item.angle));
      if (inspect.selected) {
        auto delta = length (item.at - plan.items[*inspect.selected].at);
        hint +=
          format ("     Move %.2f m     Esc cancels", meters_value (delta));
      } else if (!item.round ())
        hint += view.mode == Mode::plan
                  ? "     Drag to size     R 90°     Shift R 5°"
                  : "     R 90°     Shift R 5°";
      note (hint);
    } else if (inspect.until > view.elapsed)
      note (inspect.message);
    else if (!inspect.fixture.empty () && !person.water ().spraying)
      note (inspect.fixture);
    else if (auto t = person.chore ())
      note ("Walking to " + std::string (name (t->station)));
    else if (walking && person.water ().gesture)
      note (game::irrigation::hint (person.water ()));
    else if (walking && person.water ().armed ()) {
      auto help = game::irrigation::hint (person.water ());
      if (person.water ().supply_open &&
          person.water ().tap_open[*person.water ().fitting])
        help += person.water ().spraying ? "    /    Spraying"
                                         : "    /    Hold to spray";
      note (help);
    } else if (walking && person.nearby () && !inspect.menu &&
               !inspect.measuring && !inspect.placing && !person.busy ())
      note ("F    " + std::string (person.nearby ()->label ()));
    else if (walking && person.water ().carrying ())
      note (game::irrigation::hint (person.water ()));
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
    else if (walking && !inspect.pinned && !inspect.moving_to &&
             view.elapsed < 11.f * u::s)
      note ("Click to walk     /     Right-click to plant     /     Drag to "
            "look around");
    else if (photo)
      note ("Historical image   /   Shadows are baked into the photograph");

    if (inspect.menu && inspect.at) {
      auto raw = *inspect.menu / scale;
      constexpr float width = 266.f;
      const auto at = *inspect.at;
      auto selected = view.visibility.proposed ? plan.find (at) : std::nullopt;
      const auto* bed = world.bed_at (at);
      const auto* item = selected ? &plan.items[*selected] : nullptr;
      const auto sow = bed || (item && item->kind == Kind::bed);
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
      if (routes && s.contains (at))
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
        p.button (x + 12,
                  y + 239,
                  118,
                  covered ? "No crop" : "Bare soil",
                  A::sow,
                  current == Crop::soil,
                  0,
                  41);
        if (selected)
          p.button (x + 135, y + 239, 118, "Edit bed", A::edit, false, 0, 41);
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
                 walking ? "Walk over to tend this bed"
                         : "Crop and cover are separate",
                 14,
                 sage);
      } else if (s.contains (at)) {
        tag (x + 17, y + 135, "ADD TO PLAN");
        p.button (
          x + 135, y + 116, 118, "Measure", A::start_ruler, false, 0, 25);
        tool_grid (p, view, inspect, x + 12, y + 146, true);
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
      if (s.local_plot ())
        row ("1   2   3", "Plan, orbit, eye level");
      else
        row ("1   2   3   4   5", "Plan, orbit, eye level, district, scan");
      row ("Drag  /  scroll", "Draw or pan, right drag to pan, scroll to zoom");
      row ("Right click   /   Z", "Garden actions, walking routes");
      if (s.yard.water.installed ()) {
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
      row ("Click   /   Esc", "Walk or select, then clear");
      row ("Left   /   Right", "15 minutes, Shift for an hour");
      row ("Up   /   Down", "One day, Shift for 30 days");
      row ("Space   H   E", "Animate sun, sun map, export CSV");
      if (s.local_plot ())
        row ("T   L", "Hide trees, change leaf cover");
      else
        row ("P   T   L", "Photos, hide trees, change leaf cover");
      row ("Shift C", "Switch seasonal or full-grown crops");
      row ("M   B   R", "Ground profile, add bed, turn item or camera");
      row ("Q   Y   Backspace", "Undo, redo, remove selection");
      row ("Tab   F5   I", "Hide panel, save picture, help");
      p.label (x + 23,
               y + 506 + extra,
               "Shift L   Layouts     Shift J   Swap     Shift H   Sun change",
               14,
               mint);
    }
    finish ();
  }
}
