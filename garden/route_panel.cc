#include "paper.hh"
#include "person.hh"
#include "study_layer.hh"

namespace moppe::garden::panel {
  namespace {
    void reach_panel (Paper& p,
                      const Inspect& i,
                      const Gardener& person,
                      bool proposed) {
      const auto& study = *i.reach;
      const auto& service = person.supply ().service;
      const auto usable = service.reach ();
      const bool adjustable =
        !service.street_main && proposed &&
        person.water ().hose == game::irrigation::Place::rack;
      p.panel (18, 94, 237, 476);
      p.label (33, 122, "Hose reach", 20, cream, true);
      p.button (214, 103, 30, "×", A::routes, false, 0, 27);
      p.button (30, 141, 103, "Water", A::water);
      p.button (
        139, 141, 104, proposed ? "Hide plan" : "Show plan", A::plan_visible);
      if (adjustable)
        hose_length_controls (p, 18, 183, service.hose_length);
      else {
        p.label (33,
                 202,
                 format ("%.0f m hose", meters_value (service.hose_length)),
                 16,
                 cream,
                 true);
        if (!service.street_main)
          p.label (241,
                   202,
                   proposed ? "In use" : "Site only",
                   14,
                   sage,
                   false,
                   TextAlign::Right);
      }
      p.box (32, 221, 209, 1, sea);
      if (study.beds.empty ()) {
        p.label (33, 250, "No raised beds", 19, cream, true);
        p.label (33, 276, "Check a future planting spot.", 14, sage);
      } else {
        p.label (33,
                 250,
                 format ("%zu of %zu beds in reach",
                         study.covered,
                         study.beds.size ()),
                 18,
                 cream,
                 true);
        auto fit = study.fitting_length ();
        if (fit && adjustable && *fit != service.hose_length)
          p.button (30,
                    261,
                    212,
                    format ("Fit %.0f m to all beds", meters_value (*fit)),
                    A::hose_fit,
                    true);
        else if (study.blocked)
          p.label (33,
                   277,
                   format ("%zu with no walking route", study.blocked),
                   14,
                   danger);
        else if (!fit)
          p.label (33, 277, "Try moving or adding a tap.", 14, danger);
        else
          p.label (
            33,
            277,
            format ("Farthest edge   %.1f m", meters_value (study.furthest)),
            14,
            mint);
      }
      auto key = [&] (float y, DisplayColor c, std::string_view text) {
        p.box (33, y - 11, 14, 14, c, 4);
        p.label (56, y, text, 14, cream);
      };
      key (317, supplied, format ("Within %.1f m", meters_value (usable)));
      key (341, too_far, "Hose too short");
      key (365, isolated, "No walking route");
      p.box (32, 380, 209, 1, sea);
      if (i.trip && i.trip->tap) {
        auto& t = *i.trip;
        auto spare = usable - t.distance;
        p.label (
          33, 411, format ("%.1f m", meters_value (t.distance)), 23, sun, true);
        p.label (241,
                 409,
                 name (tap_station (*t.tap), service),
                 15,
                 cream,
                 true,
                 TextAlign::Right);
        p.label (33,
                 436,
                 t.edge ? "To the nearest working edge" : "To this point",
                 14,
                 sage);
        p.label (
          33,
          461,
          format (spare < meters_t {} ? "Short by %.1f m" : "%.1f m spare",
                  meters_value (abs (spare))),
          16,
          spare < meters_t {} ? danger : mint,
          true);
      } else {
        p.label (33,
                 411,
                 !i.source ? "No usable tap"
                 : i.at    ? "No route here"
                           : "Check a spot",
                 19,
                 sun,
                 true);
        p.label (33, 438, "Point at a bed or the ground.", 14, sage);
        p.label (33, 461, "Click to keep the route.", 14, mint);
      }
      p.box (32, 479, 209, 1, sea);
      p.label (33, 501, "Shortest walk from any tap", 14, cream, true);
      p.label (33, 521, "on a 25 cm grid. Allow about", 14, sage);
      p.label (33, 541, "1 m for the tap and nozzle.", 14, sage);
    }
  }

  void route_panel (Paper& p,
                    const View& view,
                    const Inspect& i,
                    const Gardener& person) {
    if (view.layer == Layer::hose && i.reach)
      return reach_panel (p, i, person, view.visibility.proposed);
    const auto& w = person.supply ();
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
    const auto stations = departures (w);
    for (int j = 0; j < int (stations.size ()); ++j) {
      auto station = stations[j];
      p.button (30 + (j % 2) * 109,
                161 + 35 * (j / 2),
                104,
                name (station, w.service),
                A::departure,
                from == station,
                int (station));
    }
    p.button (30 + (stations.size () % 2) * 109,
              161 + 35 * (stations.size () / 2),
              104,
              from == Station::pin ? "Pinned start" : "My position",
              A::departure,
              from == Station::pin,
              int (Station::pin));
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
      if (view.departure.hose (w)) {
        auto longer = t.distance > w.service.reach ();
        p.label (33,
                 443,
                 longer ? "Walk exceeds usable hose"
                        : "Walk within usable hose",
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
    if (w.installed ())
      p.button (30, 535, 212, "Check hose reach", A::hose_reach, false, 0, 25);
    else
      p.label (136,
               551,
               "Estimate   /   25 cm grid",
               13,
               sage,
               false,
               TextAlign::Center);
  }
}
