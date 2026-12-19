#include "schedule.hh"

#include <algorithm>

namespace moppe::garden {
  Schedule::Schedule (const Survey& s,
                      const Shade& world,
                      const Plan& layout,
                      const game::Waterworks& w,
                      plan_position_t pin)
      : origin (s.parcel.gate ()),
        other (w.service.street_main ? Station::tap_b : Station::tap_a) {
    for (const auto& item : layout.items)
      rows.push_back (
        { item, std::to_string (rows.size () + 1), false, {}, {} });
    int i = 0;
    for (const auto& b : world.beds ()) {
      ++i;
      if (std::ranges::none_of (layout.items, [&] (const Proposal& a) {
            return a.existing && a.contains (plan (b.soil));
          }))
        rows.push_back ({ Proposal::measured (s, b),
                          "B" + std::to_string (i),
                          true,
                          {},
                          {} });
    }

    Access grid;
    grid.layout (s, layout);
    grid.measure (origin);
    for (auto& row : rows)
      row.gate = grid.distance (row.p);
    if (!w.installed ())
      return;

    if (w.service.sink) {
      origin = Start { tap_station (*w.service.sink) }.point (s, w);
      grid.measure (origin);
    }
    to_pin = grid.to (pin, s, layout, world);
    to_tap = grid.to (Start { other }.point (s, w), s, layout, world);
    grid.measure_taps (s, w);
    for (auto& row : rows)
      row.tap = grid.distance (row.p);
    reach = grid.beds (s, world.beds (), layout);
    reach.assess (w.service);
  }
}
