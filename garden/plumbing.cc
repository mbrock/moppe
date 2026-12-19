#include "plumbing.hh"

#include <algorithm>
#include <stdexcept>

namespace moppe::garden {
  std::string_view name (Station station, game::WaterService service) {
    switch (station) {
    case Station::gate:
      return "Gate";
    case Station::pin:
      return "Pin";
    case Station::street:
      return "Street main";
    case Station::store:
      return service.street_main ? "Container" : "Hose rack";
    case Station::nozzle:
      return "Garden hose";
    case Station::tap_a:
      return service.street_main ? "Bed tap" : "Tap A";
    case Station::tap_b:
      return service.street_main ? "Rear tap" : "Tap B";
    case Station::tap_c:
      return service.sink == 2 ? "Kitchen" : "Tap C";
    case Station::tap_d:
      return "Tap D";
    }
    return {};
  }

  Stations fixtures (const game::Waterworks& w, bool loose) {
    Stations result;
    if (w.installed ()) {
      if (w.service.street_main)
        result.push_back (Station::street);
      result.push_back (Station::store);
      for (unsigned i = 0; i < w.taps ().size (); ++i)
        result.push_back (tap_station (i));
      if (loose)
        result.push_back (Station::nozzle);
    }
    return result;
  }

  Stations departures (const game::Waterworks& w) {
    Stations points;
    points.push_back (Station::gate);
    if (w.service.sink)
      points.push_back (tap_station (*w.service.sink));
    if (w.service.street_main)
      points.push_back (Station::store);
    for (unsigned i = 0; i < w.taps ().size (); ++i)
      if (i != w.service.sink)
        points.push_back (tap_station (i));
    return points;
  }

  game::Waterworks installation (const Survey& site, const Plan& layout) {
    if (!site.local_plot ())
      return site.yard.water;
    if (!layout.valid_service (site))
      throw std::invalid_argument ("Check the hose length and number of taps.");
    std::array<game::SiteFrame, game::Waterworks::max_taps> posts;
    unsigned count = 0;
    // Keep existing post IDs stable when comparing alternatives.
    visit_obstacles (site, layout, [&] (const Proposal& item) {
      if (item.kind == Kind::post)
        posts.at (count++) = game::SiteFrame::at_height (item.outline ().frame,
                                                         site.level (item.at));
    });
    const auto hose =
      layout.hose > meters_t {} ? layout.hose : site.hose_length;
    return game::hose_posts (std::span (posts).first (count), hose);
  }

  bool same_installation (const game::Waterworks& a,
                          const game::Waterworks& b) {
    return a.service.hose_length == b.service.hose_length &&
           a.service.street_main == b.service.street_main &&
           a.service.sink == b.service.sink && a.rack.at == b.rack.at &&
           a.rack.forward == b.rack.forward &&
           std::ranges::equal (
             a.taps (),
             b.taps (),
             [] (const game::WaterTap& x, const game::WaterTap& y) {
               return x.base.at == y.base.at &&
                      x.base.forward == y.base.forward;
             });
  }

  std::optional<meters_t> nearest_tap (const game::Waterworks& w,
                                       plan_position_t at) {
    std::optional<meters_t> distance;
    for (unsigned i = 0; i < w.taps ().size (); ++i) {
      if (i == w.service.sink)
        continue;
      auto d = length (plan (w.taps ()[i].spout) - at);
      if (!distance || d < *distance)
        distance = d;
    }
    return distance;
  }
}
