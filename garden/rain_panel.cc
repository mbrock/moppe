#include "paper.hh"

#include "person.hh"

namespace moppe::garden::panel {
  void rain_panel (Paper& p,
                   const Survey& s,
                   const Frame& frame,
                   const View& view,
                   const Shade& world,
                   const Plan& layout,
                   const Proposal& barrel,
                   bool editing,
                   float width,
                   float top) {
    constexpr float w = 318.f, h = 491.f;
    const auto x = width - w - 18, y = top - h - 10;
    const auto l = x + 14, r = x + w - 14;
    const auto& rain = view.rain;
    auto c = catchment (s, barrel, rain, layout);
    const auto beds = watering_area (s, world, layout, rain.target);
    auto litres = [] (cubic_meters_t v) {
      return scalar_value (v / Watering::litre);
    };
    p.panel (x, y, w, h);
    p.label (l, y + 21, "RAIN TRIAL    /    ONE EMPTY BARREL", 12, mint, true);
    p.button (r - 27, y + 6, 27, "×", A::deselect, false, 0, 24);
    std::string title = editing                 ? barrel.label + "|"
                        : barrel.label.empty () ? "Water butt"
                                                : barrel.label;
    float size = 19;
    while (size > 9.5f &&
           p.bold.measure (title, TextStyle { .size = size }) > 215)
      size -= .5f;
    p.label (l, y + 49, title, size, cream, true);
    p.button (r - 61, y + 31, 61, "Name", A::rename, false, 0, 25);

    auto dimension =
      [&] (float v, const char* k, meters_t amount, Action action) {
        p.label (l, y + v + 19, k, 14, sage);
        p.label (r - 88,
                 y + v + 19,
                 format ("%.2f m", meters_value (amount)),
                 16,
                 cream,
                 true,
                 TextAlign::Right);
        p.button (r - 77, y + v, 36, "−", action, false, -1, 27);
        p.button (r - 36, y + v, 36, "+", action, false, 1, 27);
      };
    dimension (57, "Diameter", barrel.width, A::width);
    dimension (88, "Height", barrel.height, A::height);
    dimension (119, "Tap height", barrel.tap_height (), A::outlet);
    if (const auto roofs = roof_count (s, layout); roofs > 1) {
      auto next = rain.source + 1;
      std::string title = rain.source < 0 ? "Nearest / " : "";
      title += c.roof;
      if (p.bold.measure (title, TextStyle { .size = 15 }) > 160)
        title = rain.source < 0 ? "Nearest roof"
                                : "Roof " + std::to_string (rain.source + 1);
      p.button (l,
                y + 147,
                186,
                title + "  >",
                A::rain_source,
                false,
                next >= roofs ? -1 : next,
                24);
    } else
      p.label (l,
               y + 166,
               c.roof.empty ()       ? "No roof"
               : c.roof.size () > 22 ? "Roof"
                                     : c.roof,
               14,
               cream,
               true);
    p.label (r,
             y + 166,
             format ("%.2f sq m", scalar_value (c.area / u::m2)),
             14,
             mint,
             true,
             TextAlign::Right);
    p.button (l, y + 174, 142, "Whole roof", A::rain_roof, !rain.half, 0, 27);
    p.button (
      l + 148, y + 174, 142, "Half roof", A::rain_roof, rain.half, 1, 27);
    p.label (l, y + 228, "Rain", 14, sage);
    int index = 0;
    for (int mm : { 5, 10, 20, 40 }) {
      p.button (l + 55 + 60 * index++,
                y + 209,
                55,
                format ("%d mm", mm),
                A::rain_depth,
                mm == int (std::lround (1000 * meters_value (rain.rain))),
                mm,
                28);
    }
    p.label (l, y + 261, "Loss", 14, sage);
    index = 0;
    for (int loss : { 0, 20, 40 }) {
      const auto percent = 100.f * rain.efficiency.numerical_value_in (one);
      p.button (l + 55 + 80 * index++,
                y + 242,
                75,
                format ("%d%%", loss),
                A::rain_loss,
                loss == 100 - int (std::lround (percent)),
                loss,
                28);
    }

    auto stat = [&] (float v,
                     std::string_view key,
                     std::string text,
                     DisplayColor colour) {
      p.label (l, y + v, key, 14, sage);
      p.label (r, y + v, text, 15, colour, true, TextAlign::Right);
    };
    stat (289,
          "Stored / capacity",
          format ("%.1f / %.1f L", litres (c.retained), litres (c.capacity)),
          water_blue);
    const auto filled = scalar_value (c.retained / c.capacity);
    const auto tap = scalar_value (barrel.tap_height () / barrel.height) /
                     c.brim.numerical_value_in (one);
    p.box (l, y + 296, r - l, 13, sea, 4);
    p.box (l, y + 296, (r - l) * filled, 13, water_blue, 4);
    p.box (l,
           y + 296,
           (r - l) * std::min (tap, filled),
           13,
           { .22f, .52f, .59f },
           3);
    p.box (l + tap * (r - l) - 1, y + 293, 2, 19, cream);
    stat (
      332, "Above the tap", format ("%.1f L", litres (c.drawable)), water_blue);
    stat (355,
          "Overflow",
          format ("%.1f L", litres (c.overflow)),
          c.overflow > cubic_meters_t {} ? sun : cream);
    const auto chosen = beds.chosen ? rain.target : 0;
    if (beds.soil > square_meters_t {}) {
      std::string name_tag = format ("All %d beds", beds.count);
      std::string value =
        format ("%.1f mm", 1000 * meters_value (c.drawable / beds.soil));
      if (beds.chosen) {
        const auto& b = *beds.chosen;
        const auto study = gravity_limit (s, barrel, c, b);
        auto label = b.label.empty () ? std::string (name (b.crop)) : b.label;
        name_tag = format ("%d   %s", chosen, label.c_str ());
        if (p.bold.measure (name_tag, TextStyle { .size = 14 }) > 105.f)
          name_tag = format ("Bed %d", chosen);
        value = format ("%.1f L max", litres (study.limit));
      }
      const auto next = (chosen + 1) % (beds.count + 1);
      p.button (l,
                y + 364,
                27,
                "<",
                A::rain_target,
                false,
                chosen ? chosen - 1 : beds.count,
                26);
      p.button (
        l + 31, y + 364, 117, name_tag, A::rain_target, false, next, 26);
      p.button (l + 152, y + 364, 27, ">", A::rain_target, false, next, 26);
      p.label (r, y + 382, value, 15, mint, true, TextAlign::Right);
    } else
      stat (378, "No raised beds", "–", mint);
    if (c.roof.empty ()) {
      p.label (l, y + 413, "Add a building to model roof runoff.", 14, sage);
    } else if (beds.chosen) {
      const auto& b = *beds.chosen;
      const auto study = gravity_limit (s, barrel, c, b);
      const auto high = study.head > meters_t {};
      p.label (l,
               y + 411,
               format ("Water %.0f cm %s soil   /   %.1f m away",
                       std::abs (meters_value (study.head)) * 100,
                       high ? "above" : "below",
                       meters_value (study.run)),
               13.5f,
               high ? cream : sun);
      p.label (l,
               y + 431,
               c.fall > meters_t {}
                 ? "Gravity limit before hose or emitter losses."
                 : "Rim above roof. Assumes a filled barrel.",
               13.5f,
               sage);
      if (view.mode == Mode::plan) {
        auto a = frame.screen (c.rim);
        auto q = frame.screen (s.on_ground (b.at, b.height));
        if (a && q) {
          Vec2 start = *a * (1.f / p.scale), end = *q * (1.f / p.scale);
          if (end.x () > 247 && end.x () < x - 9 && end.z () > 89 &&
              end.z () < top - 6 && start.x () > 247 && start.x () < x - 9 &&
              start.z () > 89 && start.z () < top - 6) {
            p.line (start, end, 4, pine, .86f);
            p.line (start, end, 1.9f, high ? water_blue : sun);
            p.dot (end.x (), end.z (), 7, pine);
            p.dot (end.x (), end.z (), 4, high ? water_blue : sun);
          }
        }
      }
    } else {
      if (c.fall > meters_t {})
        p.label (l,
                 y + 411,
                 format ("Roof to rim    %.1f m across   /   %.2f m fall",
                         meters_value (c.run),
                         meters_value (c.fall)),
                 13.5f,
                 cream);
      else
        p.label (
          l, y + 411, "Rim too high for a gravity feed", 14, danger, true);
      p.label (
        l, y + 431, "Potential only. Check the gutter route.", 13.5f, sage);
    }
    p.button (l, y + 447, 91, "Focus", A::focus);
    p.button (l + 97, y + 447, 96, "Duplicate", A::copy);
    p.button (l + 199, y + 447, 91, "Remove", A::remove);
  }
}
