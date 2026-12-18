#include "paper.hh"
#include "scene.hh"

namespace moppe::garden::panel {
  namespace {
    constexpr DisplayColor dusk (.047f, .103f, .125f);
    constexpr DisplayColor built (.70f, .625f, .76f);
    constexpr DisplayColor green (.29f, .67f, .49f);
    constexpr const char* months[] = {
      "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };

    DisplayColor colour (Block b) {
      switch (b) {
      case Block::night:
        return dusk;
      case Block::clear:
        return sun;
      case Block::trunk:
      case Block::leaves:
        return green;
      case Block::proposal:
        return danger;
      case Block::building:
        return water_blue;
      default:
        return built;
      }
    }

    std::string hm (hours_t h) {
      auto minutes = int (std::lround (60 * h.numerical_value_in (si::hour)));
      return format ("%d:%02d", minutes / 60, minutes % 60);
    }

    std::string duration (hours_t h) {
      auto minutes = int (std::lround (60 * h.numerical_value_in (si::hour)));
      if (minutes % 60 == 0)
        return format ("%d h", minutes / 60);
      if (minutes < 60)
        return format ("%d min", minutes);
      return format ("%dh %02dm", minutes / 60, minutes % 60);
    }

    // One segment per uninterrupted spell rather than 96 separate boxes.
    void band (Paper& p,
               const LightDay& day,
               float x,
               float y,
               float width,
               float height) {
      float step = width / day.sky.size ();
      for (std::size_t i = 0, end; i < day.sky.size (); i = end) {
        end = i + 1;
        while (end < day.sky.size () && day.sky[end] == day.sky[i])
          ++end;
        p.box (x + step * i, y, (end - i) * step, height, colour (day.sky[i]));
      }
    }
  }

  void sun_key (Paper& p,
                float x,
                float y,
                const SunMap* map,
                bool change,
                std::string reference,
                bool compact) {
    constexpr float width = 222;
    p.panel (x, y, width, compact ? 81 : change ? 204 : 164);
    p.label (x + 14,
             y + 25,
             !map     ? "Updating..."
             : change ? "Change (h)"
                      : "Sun hours",
             15,
             cream,
             true);
    p.button (x + 120,
              y + 8,
              90,
              change ? "Hours" : "Change",
              A::difference,
              change,
              0,
              25);
    for (int i = 0; i < 96; ++i) {
      auto u = i / 95.f;
      p.box (x + 15 + i * 2,
             y + 40,
             2.2f,
             13,
             change ? change_colour ((8.f * u - 4.f) * si::hour)
                    : sun_colour (12.f * u * si::hour));
    }
    for (int i = 0; i <= 4; ++i)
      p.label (x + 18 + i * 46,
               y + 72,
               change ? (i == 2 ? "0" : format ("%+d", 2 * i - 4))
                      : format ("%d", i * 3),
               13,
               cream,
               false,
               TextAlign::Center);
    if (compact)
      return;
    if (change) {
      // Keep short names visible without clipping arbitrary UTF-8 titles.
      auto line = "From " + reference;
      float size = 14;
      while (size > 11 &&
             p.bold.measure (line, TextStyle { .size = size }) > 194)
        --size;
      if (p.bold.measure (line, TextStyle { .size = size }) > 194)
        line = "From prior layout";
      p.label (x + 14, y + 96, line, size, sage, true);
    } else {
      p.label (x + 14, y + 96, "0.5 m grid   /   15 min", 14, sage);
    }
    auto row = [&] (float dy,
                    const char* text,
                    square_meters_t area,
                    DisplayColor colour) {
      p.label (x + 14, y + dy, text, 14, cream);
      p.label (x + 207,
               y + dy,
               format ("%.2f sq m", scalar_value (area / (u::m * u::m))),
               14,
               colour,
               true,
               TextAlign::Right);
    };
    if (map) {
      if (change) {
        row (116, "Lost 1 h+", map->area.lost, water_blue);
        row (136, "Gained 1 h+", map->area.gained, sun);
      }
      row (change ? 156 : 116, "6 h or more", map->area.six_hours, mint);
    }
    p.button (x + 13,
              y + (change ? 166 : 126),
              196,
              "Export CSV",
              A::export_csv,
              false,
              0,
              28);
  }

  void sun_panel (Paper& p,
                  const Frame& frame,
                  const View& view,
                  const LightStudy& study,
                  const std::string& previous,
                  float width,
                  float top) {
    const float wide = previous.empty () ? 365 : 418;
    constexpr float height = 490;
    const float x = width - wide - 18;
    const float y = top - height - 12;
    const float left = x + 17, right = x + wide - 17;
    const float start = x + 57, span = 240;
    const auto date = std::chrono::year_month_day (view.day);
    const auto current = unsigned (date.month ());
    const float time = view.hour.numerical_value_in (si::hour);
    const int tick = std::clamp (int (4 * time), 0, 95);

    if (auto q = frame.screen (study.sensor)) {
      float cx = q->x () / p.scale, cy = q->z () / p.scale;
      if (cx > 0 && cx < width && cy > 80 && cy < top) {
        p.dot (cx, cy, 10, pine);
        p.dot (cx, cy, 7, cream);
        p.dot (cx, cy, 5, pine);
        p.dot (cx, cy, 3, sun);
      }
    }

    p.panel (x, y, wide, height);
    p.label (left,
             y + 25,
             study.bed ? "BED SOIL   /   +15 CM" : "SOIL   /   +15 CM",
             13,
             mint,
             true,
             TextAlign::Left,
             .035f);
    p.label (right - 37,
             y + 25,
             format ("%d %s %d",
                     int (unsigned (date.day ())),
                     months[current - 1],
                     int (date.year ())),
             14,
             sage,
             false,
             TextAlign::Right);
    p.button (right - 23, y + 9, 27, "×", A::deselect, false, 0, 24);

    p.label (
      left, y + 56, duration (study.today.direct ()) + " sun", 23, sun, true);
    p.label (right,
             y + 55,
             name (study.today.sky[tick]),
             14,
             cream,
             true,
             TextAlign::Right);
    band (p, study.today, left, y + 68, right - left, 14);
    p.hit (left, y + 62, right - left, 25, A::time);
    p.box (left + time * (right - left) / 24 - 1, y + 65, 2, 20, cream);
    if (study.bed) {
      p.label (left, y + 104, "9 points across this bed", 14, sage);
      p.label (right,
               y + 104,
               hm (study.bed->least) + " to " + hm (study.bed->most) + " h",
               15,
               cream,
               true,
               TextAlign::Right);
    } else {
      p.label (left, y + 104, "With buildings", 14, sage);
      p.label (left + 107, y + 104, hm (study.with_city), 15, cream, true);
      p.label (left + 181, y + 104, "Without", 14, sage);
      p.label (right,
               y + 104,
               hm (study.without_city),
               15,
               cream,
               true,
               TextAlign::Right);
    }
    p.box (left, y + 115, right - left, 1, sea);
    p.label (left, y + 136, "21st each month", 15, cream, true);
    std::string tip = "Drag along a row for time";

    for (int i = 0; i <= 24; i += 6)
      p.label (start + i * span / 24,
               y + 155,
               format ("%02d", i),
               12.5f,
               sage,
               false,
               TextAlign::Center);
    const float total = x + 348;
    p.label (total, y + 155, "Sun", 12.5f, sage, false, TextAlign::Right);
    if (study.change)
      p.label (right, y + 155, "Change", 12.5f, sage, false, TextAlign::Right);
    auto difference = [&] (hours_t value, float pos) {
      auto zero = hours_t {};
      auto caption = value == zero  ? "0:00"
                     : value > zero ? "+" + hm (value)
                                    : "-" + hm (-value);
      p.label (right,
               pos,
               caption,
               14,
               value == zero  ? sage
               : value > zero ? mint
                              : danger,
               value != zero,
               TextAlign::Right);
    };

    for (int i = 0; i < 12; ++i) {
      const auto& day = study.months[i];
      const float row = y + 160 + i * 18;
      p.hit (left - 6, row, start - left + 6, 18, A::study_month, i + 1);
      p.hit (
        start + span, row, right - start - span + 6, 18, A::study_month, i + 1);
      p.hit (start, row, span, 18, A::study_time, i + 1);
      const bool hover = p.mx / p.scale > left - 6 &&
                         p.mx / p.scale < right + 6 && p.my / p.scale >= row &&
                         p.my / p.scale < row + 18;
      const bool active = current == unsigned (i + 1);
      if (hover && p.buttons.back ().contains (p.mx, p.my)) {
        int n = std::clamp (int (96 * (p.mx / p.scale - start) / span), 0, 95);
        tip =
          hm ((n + .5f) * step_time) + "   " + std::string (name (day.sky[n]));
      }
      if (active || hover)
        p.box (left - 7, row, right - left + 14, 18, hover ? sea : tint, 4);
      p.label (left, row + 13, months[i], 14, active ? sun : cream, active);
      band (p, day, start, row + 3, span, 12);
      p.label (total,
               row + 13,
               hm (day.direct ()),
               14,
               active ? sun : cream,
               active,
               TextAlign::Right);
      if (study.change)
        difference (study.change->months[i], row + 13);
    }
    p.label (right, y + 136, tip, 13, sage, false, TextAlign::Right);
    p.box (start + span * time / 24 - .75f, y + 161, 1.5f, 214, cream, 0, .9f);
    auto key = [&] (float dx, DisplayColor c, std::string_view text) {
      p.dot (left + dx + 4, y + 391, 4, c);
      p.label (left + dx + 14, y + 395, text, 13);
    };
    key (0, sun, "Sun");
    key (52, green, "Trees");
    key (113, water_blue, "Buildings");
    key (202, built, "Yard");
    key (262, danger, "Plan");
    p.box (left, y + 404, right - left, 1, sea);
    auto loss = study.without_city - study.with_city;
    p.label (left, y + 423, "Sun lost to nearby buildings", 14, sage);
    p.label (
      right, y + 423, duration (loss), 16, water_blue, true, TextAlign::Right);
    float step = (right - left + 6) / 3;
    float buttons = y + (previous.empty () ? 439 : 430);
    p.button (
      left, buttons, step - 6, "Buildings", A::city, view.visibility.buildings);
    p.button (left + step,
              buttons,
              step - 6,
              "My plan",
              A::plan_visible,
              view.visibility.proposed);
    p.button (left + step * 2,
              buttons,
              step - 6,
              "Leaves",
              A::foliage,
              view.visibility.foliage);
    if (study.change) {
      auto label = "Change from " + previous;
      if (p.bold.measure (label, TextStyle { .size = 14 }) > 314)
        label = "Change from previous layout";
      p.label (left, y + 479, label, 14, cream, true);
      difference (study.change->today, y + 479);
    }
  }
}
