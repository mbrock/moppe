#include "paper.hh"
#include "plumbing.hh"

namespace moppe::garden::panel {
  void draw_names (Paper& p,
                   LabelLayout& map,
                   const Survey& s,
                   const Frame& frame,
                   const View& view,
                   const Plan& plan,
                   const Inspect& inspect,
                   const game::Waterworks& supply,
                   float w,
                   float h) {
    using u::pt;
    const auto high = view.mode == Mode::district;
    const auto photo =
      view.layer == Layer::aerial || view.layer == Layer::drone;
    const auto side = inspect.selected || inspect.studying || photo ? 280 : 24;
    map.reset ({ (view.routes () ? 262 : 244) * pt,
                 92 * pt,
                 (w - side) * pt,
                 (h - 115) * pt });

    // All coordinates here are logical paper points, independent of
    // display density, world origin and the angle of the property.
    auto mark = [&] (plan_position_t at,
                     std::string_view title,
                     DisplayColor color,
                     meters_t rise) {
      if (title.empty ())
        return false;
      auto q = frame.screen (s.on_ground (at, rise));
      if (!q)
        return false;
      const auto x = q->x () / p.scale, y = q->z () / p.scale;
      auto pin = ScreenBounds::around (x * pt, y * pt, 5 * pt);
      if (!map.clear (pin, 1 * pt))
        return false;
      auto width = p.regular.measure (title, TextStyle { .size = 13.4f }) + 21;
      auto box =
        map.beside (x * pt, y * pt, 6 * pt, width * pt, 25 * pt, x < w * .5f);
      if (!box)
        return false;
      map.occupied.push_back (pin);
      map.occupied.push_back (*box);
      const auto start = points_value (box->left) + 1;
      const auto centre = points_value (box->y ());
      if (std::abs (centre - y) > 1)
        p.line ({ x, y },
                { std::clamp (x, start + 5, start + width - 7), centre },
                1.8f,
                pine,
                .92f);
      p.dot (x, y, 4.8f, pine);
      p.dot (x, y, 3.2f, color);
      p.box (start, centre - 11.5f, width - 2, 23, pine, 6, .86f);
      p.label (start + 9, centre + 4.3f, title, 13.4f, cream);
      return true;
    };
    if (view.layer == Layer::hose && inspect.reach) {
      for (unsigned tap = 0; tap < supply.taps ().size (); ++tap)
        if (tap != supply.service.sink)
          mark (moppe::plan (supply.taps ()[tap].spout),
                name (tap_station (tap), supply.service),
                sun,
                1.1f * u::m);
      for (auto& bed : inspect.reach->beds) {
        auto at = frame.screen (bed.soil);
        if (!at)
          continue;
        auto x = at->x () / p.scale, y = at->z () / p.scale;
        if (x < 260 || x > w - 24 || y < 90 || y > h - 120)
          continue;
        bool ok = bed.route && *bed.route <= supply.service.reach ();
        p.dot (x, y, 7.2f, pine);
        p.dot (x, y, 5.7f, !bed.route ? sage : ok ? mint : danger);
        p.box (x - 3.2f, y - .8f, 6.4f, 1.6f, pine);
        if (ok)
          p.box (x - .8f, y - 3.2f, 1.6f, 6.4f, pine);
      }
    } else if (view.routes () && inspect.source)
      mark (*inspect.source,
            name (view.departure.from, supply.service),
            sun,
            .24f * u::m);

    if (!view.labels || view.routes ())
      return;
    if (high) {
      mark (s.parcel.gate (), s.name, sun, 1 * u::m);
      for (auto& m : s.landmarks)
        mark (m.at, m.name, mint, 1 * u::m);
      return;
    }
    if (view.layer != Layer::sun)
      for (const auto& m : s.marks)
        mark (m.at, m.name, sun, (photo ? .2f : 1.2f) * u::m);
    if (!view.visibility.proposed)
      return;

    // Give names and crops priority over repeated symbols for paths,
    // fence sections and other anonymous pieces of the same kind.
    std::array<bool, catalog.size ()> seen {};
    for (bool named : { true, false })
      for (const auto& a : plan.items) {
        if (view.mode == Mode::plan && inspect.selected &&
            &plan.items[*inspect.selected] == &a)
          continue;
        if (named != (!a.label.empty () || a.crop != Crop::soil))
          continue;
        if (!named && seen[int (a.kind)])
          continue;
        auto text = !a.label.empty ()      ? std::string_view (a.label)
                    : a.crop == Crop::soil ? name (a.kind)
                                           : name (a.crop);
        if (mark (a.at, text, mint, a.height + a.rise + .13f * u::m))
          seen[int (a.kind)] = true;
      }
  }
}
