#include "paper.hh"

#include "levels.hh"

namespace moppe::garden::panel {
  void section_panel (Paper& p,
                      const Survey& s,
                      const Frame& frame,
                      const Inspect& i,
                      float width,
                      float top) {
    constexpr float w = 324;
    const auto x = width - w - 18;
    const auto l = x + 16, r = x + w - 16;
    auto badge =
      [&] (plan_position_t at, std::string_view text, DisplayColor color) {
        auto q = frame.screen (s.on_ground (at, .21f * u::m));
        if (!q)
          return;
        const auto cx = q->x () / p.scale, cy = q->z () / p.scale;
        if (cx < 247 || cx > x - 14 || cy < 92 || cy > top - 8)
          return;
        p.dot (cx, cy, 5, pine);
        p.dot (cx, cy, 3, color);
        p.line ({ cx, cy - 2 }, { cx, cy - 16 }, 2, color);
        p.dot (cx, cy - 22, 11, pine);
        p.label (cx, cy - 17, text, 14, color, true, TextAlign::Center);
      };
    if (i.start)
      badge (*i.start, "A", sun);
    if (i.at && (!i.start || length (*i.at - *i.start) > .20f * u::m))
      badge (*i.at, i.start ? "B" : "A", i.start ? water_blue : sun);
    const auto now = i.section_point ();
    if (now) {
      if (auto q = frame.screen (s.on_ground (*now, .19f * u::m))) {
        const auto cx = q->x () / p.scale, cy = q->z () / p.scale;
        if (cx > 247 && cx < x - 6 && cy > 92 && cy < top - 8) {
          p.dot (cx, cy, 7, pine);
          p.dot (cx, cy, 4.5f, cream);
        }
      }
    }

    const bool ready =
      i.start && i.at && length (*i.at - *i.start) >= .01f * u::m;
    const auto h = ready ? 294.f : 104.f;
    const auto y = top - h - 14;
    p.panel (x, y, w, h);
    p.label (
      l, y + 24, "GROUND LEVELS", 12.5f, mint, true, TextAlign::Left, .07f);
    p.button (r - 132, y + 8, 99, "25 cm lines", A::contours, i.levels, 0, 24);
    p.button (r - 26, y + 8, 26, "×", A::deselect, false, 0, 24);
    if (!ready) {
      const auto pin = i.at ? i.at : i.start;
      p.label (l,
               y + 59,
               i.start ? "Choose end point B" : "Choose start point A",
               18,
               cream,
               true);
      if (pin)
        p.label (l,
                 y + 86,
                 format ("Ground    %.2f ", meters_value (s.elevation (*pin))) +
                   s.source.level_unit (),
                 15,
                 sun,
                 true);
      else
        p.label (
          l, y + 86, "Click two points to see the ground profile.", 14, sage);
      return;
    }
    const auto a = *i.start, b = *i.at;
    const auto study = section (s, a, b);
    auto value =
      [&] (float u, std::string_view key, std::string v, DisplayColor colour) {
        p.label (u, y + 54, key, 13, sage);
        p.label (u, y + 78, v, 20, colour, true);
      };
    value (l, "Across", format ("%.2f m", meters_value (study.run)), cream);
    value (l + 110,
           study.rise < meters_t {} ? "Fall" : "Rise",
           format ("%.2f m", std::abs (meters_value (study.rise))),
           water_blue);
    value (l + 214,
           "Grade",
           format ("%+.1f%%", 100.f * study.slope.numerical_value_in (one)),
           sun);
    const auto t = y + 108, bottom = t + 76;
    p.label (
      l,
      t - 8,
      format ("A    %.2f m", meters_value (study.points.front ().elevation)),
      13.5f,
      sun,
      true);
    p.label (
      r,
      t - 8,
      format ("B    %.2f m", meters_value (study.points.back ().elevation)),
      13.5f,
      water_blue,
      true,
      TextAlign::Right);
    p.label ((r + l) / 2,
             t - 8,
             now           ? "Drag along"
             : s.planar () ? "Local"
                           : s.source.vertical,
             12,
             sage,
             false,
             TextAlign::Center);
    p.box (l, t, r - l, bottom - t, { .027f, .084f, .09f }, 4);
    // Keep tiny differences on nearly flat beds in proportion to the
    // smallest indicated contour step.
    const auto span = std::max (contour_step, study.high - study.low);
    const auto centre = (study.high + study.low) * .5f;
    const auto height = [&] (meters_t v) {
      return (bottom + t) / 2 -
             (bottom - t - 14) * scalar_value ((v - centre) / span);
    };
    auto vertex = [&] (Section::Point pt) {
      return Vec2 (l + (r - l) * scalar_value (pt.offset / study.run),
                   height (pt.elevation));
    };
    const auto stride =
      std::max (1, int (std::ceil (scalar_value (span / (8 * contour_step)))));
    const auto step = stride * contour_step;
    int first = int (std::ceil (scalar_value ((centre - span / 2) / step)));
    for (auto h0 = step * first; h0 <= centre + span / 2; h0 += step)
      p.box (l, height (h0), r - l, 1, sea, 0, .62f);
    auto prev = vertex (study.points.front ());
    for (const auto& pt : study.points) {
      const auto v = vertex (pt);
      p.dl.color (mint, .22f);
      p.dl.begin (Prim::Quads);
      p.dl.vertex (prev.x (), prev.z ());
      p.dl.vertex (v.x (), v.z ());
      p.dl.vertex (v.x (), bottom);
      p.dl.vertex (prev.x (), bottom);
      p.dl.end ();
      p.line (prev, v, 2.1f, mint);
      prev = v;
    }
    p.dot (l, height (study.points.front ().elevation), 3.7f, sun);
    p.dot (r, height (study.points.back ().elevation), 3.7f, water_blue);
    p.label (l,
             bottom + 20,
             format ("%.2f – %.2f ",
                     meters_value (study.low),
                     meters_value (study.high)) +
               s.source.level_unit (),
             13.5f,
             sage);
    p.label (r,
             bottom + 20,
             format ("3D   %.2f m", meters_value (study.surface)),
             13.5f,
             sage,
             false,
             TextAlign::Right);
    if (now) {
      auto f = i.station.numerical_value_in (one);
      const auto h0 = s.elevation (*now);
      const auto row = height (h0);
      float u = l + (r - l) * f;
      p.box (u - .7f, t, 1.4f, bottom - t, cream, 0, .7f);
      p.dot (u, row, 5.3f, pine);
      p.dot (u, row, 3.8f, cream);
      p.hit (l, t - 5, r - l, bottom - t + 10, A::sample_section);
      p.label (l,
               bottom + 49,
               format ("%.2f m from A", meters_value (study.run * f)),
               15,
               cream,
               true);
      p.label (r,
               bottom + 49,
               format ("%.2f ", meters_value (h0)) + s.source.level_unit (),
               15,
               mint,
               true,
               TextAlign::Right);
      p.button (l, y + 251, 75, "Reverse", A::reverse_section);
      p.button (l + 80, y + 251, 61, "Again", A::measure);
      p.button (l + 146, y + 251, 87, "Walk here", A::walk_section);
      p.button (l + 238, y + 251, 54, "CSV", A::save_section);
    } else {
      p.label (l, bottom + 52, "Click B to pin this section.", 15, cream, true);
      p.label (
        l, bottom + 80, "Drag along the graph to find a spot.", 14, sage);
    }
  }
}
