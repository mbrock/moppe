#include "paper.hh"
#include "person.hh"

namespace moppe::garden::panel {
  std::string_view water_verb (const Chore& task, game::WaterService service) {
    using Act = game::irrigation::Action;
    if (task.door)
      return task.opening ? "Open doors" : "Close doors";
    auto c = task.target.control;
    switch (c.action) {
    case Act::raise_lid:
      return "Lift cover";
    case Act::lower_lid:
      return "Close lid";
    case Act::supply_on:
      return "Turn on";
    case Act::supply_off:
      return "Shut off";
    case Act::take_coil:
      return "Take hose";
    case Act::stow:
      return "Hang hose";
    case Act::connect:
      return "Connect";
    case Act::disconnect:
      return "Unclip";
    case Act::tap_on:
      return c.tap == service.sink ? "Fill" : "Open tap";
    case Act::tap_off:
      return c.tap == service.sink ? "Stop" : "Close tap";
    case Act::put_down:
      return "Set down";
    case Act::pick_up:
      return "Pick up hose";
    case Act::wash:
      return "Wash";
    case Act::drain:
      return "Drain";
    case Act::plug:
      return "Plug";
    }
    return {};
  }

  namespace {
    using game::irrigation::Place;
    using u::m;

    std::string status (Station station, const Gardener& g) {
      const auto& w = g.water ();
      const auto& service = g.supply ().service;
      if (station == Station::street)
        return w.supply_open ? "ON" : "OFF";
      if (station == Station::store) {
        if (w.hose == Place::rack)
          return format ("%.0f m hose", meters_value (service.hose_length));
        if (!service.street_main)
          return "In use";
        return g.yard ().doors[game::yard::store].open ? "Open" : "Shut";
      }
      if (station == Station::nozzle) {
        if (!w.fitting)
          return w.carrying () ? "Coiled" : "Loose";
        return format ("%.1f m left",
                       meters_value (service.hose_length - w.paid_out));
      }
      const auto i = tap_index (station);
      if (i == service.sink)
        return format ("%.1f / 42 L",
                       scalar_value (w.water_in_tub / Watering::litre));
      if (w.fitting == i)
        return w.tap_open[i] ? "Hose on" : "Clipped";
      return w.tap_open[i] ? "Open" : "Shut";
    }
  }

  void hose_length_controls (Paper& p, float left, float y, meters_t length) {
    p.button (left + 12, y, 75, "Default", A::hose_length, false, 0, 25);
    p.button (left + 93, y, 33, "-", A::hose_length, false, -1, 25);
    p.label (left + 160,
             y + 18,
             format ("%.0f m", meters_value (length)),
             15,
             cream,
             true,
             TextAlign::Center);
    p.button (left + 194, y, 33, "+", A::hose_length, false, 1, 25);
  }

  void water_panel (Paper& p, const Gardener& person, bool walking) {
    auto tasks = person.task_buttons ();
    const auto& water = person.water ();
    const auto& log = person.watering ();
    const auto held = water.hose != Place::rack;
    constexpr float left = 18, y = 93, wide = 239;
    const auto& supply = person.supply ();
    const auto& service = supply.service;
    const bool posts = !service.street_main;
    const auto stations = fixtures (supply, held);
    const auto row = posts ? 53.f : 56.f;
    float top = y + (posts ? 87 : 72);
    const auto bottom = top + 28 + stations.size () * row;
    p.panel (left, y, wide, bottom - y + (walking ? 34 : 50));
    p.label (left + 15, y + 28, "Water", 21, cream, true);
    p.button (left + 80, y + 9, 71, "Reach", A::hose_reach, false, 0, 27);
    p.button (left + 157, y + 9, 70, "Close", A::water, false, 0, 27);
    if (posts && !held) {
      hose_length_controls (p, left, y + 42, service.hose_length);
    } else
      p.label (left + 15,
               y + (posts ? 56 : 49),
               "Choose a task to walk there",
               13,
               sage);
    for (auto station : stations) {
      p.label (left + 15, top, name (station, service), 14, cream, true);
      p.label (left + wide - 14,
               top,
               status (station, person),
               13,
               water_blue,
               false,
               TextAlign::Right);
      int count = std::ranges::count (tasks, station, &Chore::station);
      if (count) {
        const auto dx = (wide - 20) / count;
        float x = left + 12;
        for (auto& task : tasks) {
          if (task.station != station)
            continue;
          auto active =
            (person.chore () && task.id () == person.chore ()->id ()) ||
            (water.gesture && !task.door &&
             water.gesture->control == task.target.control);
          p.button (x,
                    top + 6,
                    dx - 4,
                    !task.door && task.target.control.action ==
                                    game::irrigation::Action::put_down
                      ? "Set down    X"
                      : water_verb (task, service),
                    A::use_fixture,
                    active,
                    task.id (),
                    28);
          x += dx;
        }
      } else {
        const auto text =
          station == Station::store
            ? (service.street_main && person.busy () ? "Moving doors..."
                                                     : "Return the loose hose")
            : "Picking up...";
        p.box (left + 12, top + 6, wide - 24, 28, tint, 7, .4f);
        p.label (left + wide * .5f,
                 top + 25,
                 text,
                 13,
                 sage,
                 false,
                 TextAlign::Center);
      }
      top += row;
    }
    p.box (left + 13, bottom - 35, wide - 26, 1, sea);
    p.label (left + 15, bottom - 16, "Landed this visit", 13, sage);
    p.label (left + wide - 14,
             bottom - 16,
             format ("%.2f L", scalar_value (log.landed / Watering::litre)),
             14,
             cream,
             true,
             TextAlign::Right);
    p.label (left + 15, bottom + 4, "On bed soil", 13, sage);
    p.label (left + wide - 14,
             bottom + 4,
             format ("%.2f L", scalar_value (log.in_beds / Watering::litre)),
             14,
             water_blue,
             true,
             TextAlign::Right);
    p.label (left + 15,
             bottom + 23,
             !walking         ? format ("%.0f m in a straight line",
                                meters_value (service.hose_length))
             : water.armed () ? "Hold click or V to spray"
                              : "J    Plan and hose reach",
             12.5f,
             mint,
             true);
    if (!walking)
      p.label (left + 15,
               bottom + 39,
               posts ? "Hose stored at tap A" : "Main and pipe route estimated",
               12.5f,
               sage);
  }

  // Draw only the diagram over the same site. Ground elevation, the
  // actual pipe centre lines and both fittings are shared with the mesh.
  void water_map (Paper& p,
                  const Survey& s,
                  const Frame& frame,
                  const Gardener& person,
                  float w,
                  float h) {
    const auto& supply = person.supply ();
    const auto taps = supply.taps ();
    const auto& service = supply.service;
    const auto& liquid = person.water ();
    const auto runs =
      service.street_main
        ? game::supply_lines (s.yard, [&] (auto at) { return s.level (at); })
        : game::SupplyLines {};
    auto line = [&] (position_t a,
                     position_t b,
                     float thick,
                     DisplayColor c,
                     float opacity) {
      auto x = frame.screen (a), y = frame.screen (b);
      if (x && y)
        p.line (*x / p.scale, *y / p.scale, thick, c, opacity);
    };
    for (unsigned i = 0; i < taps.size (); ++i) {
      if (i == service.sink)
        continue;
      const auto centre = plan (taps[i].spout);
      auto point = [&] (int j) -> std::optional<position_t> {
        const auto a = 2 * std::numbers::pi_v<float> * j / 168;
        auto at =
          centre + plan_displacement (service.hose_length * std::cos (a),
                                      service.hose_length * std::sin (a));
        if (!s.ground.back ().sample (at))
          return {};
        return s.on_ground (at);
      };
      for (int j = 0; j < 168; j += 2) {
        auto a = point (j), b = point (j + 1);
        if (!a || !b)
          continue;
        line (*a, *b, 4, pine, .55f);
        line (*a,
              *b,
              liquid.fitting == i ? 3 : 1.8f,
              i == 0 ? water_blue : mint,
              .94f);
      }
    }
    for (const auto& points : runs)
      for (std::size_t n = 1; n < points.size (); ++n) {
        line (points[n - 1], points[n], 5, pine, .9f);
        line (points[n - 1],
              points[n],
              2.7f,
              liquid.supply_open ? water_blue : sage,
              1);
      }
    for (auto& [cell, volume] : person.watering ().ground) {
      const auto position = Watering::centre (cell);
      if (!s.ground.back ().sample (position))
        continue;
      auto at = s.on_ground (position, .1f * m);
      if (auto q = frame.screen (at)) {
        auto mass = scalar_value (volume / Watering::litre);
        auto radius = std::clamp (
          .14f * points_value (frame.focal) /
            std::max (.25f, meters_value ((at - frame.eye).magnitude ())) /
            p.scale,
          1.4f,
          11.f);
        p.box (q->x () / p.scale - radius,
               q->z () / p.scale - radius,
               radius * 2,
               radius * 2,
               water_blue,
               radius,
               std::clamp (.3f + mass, .3f, .93f));
      }
    }
    // Offset neighbouring labels in opposite directions and keep pane
    // controls on top. Click the dots or choose an action from the list.
    auto pin = [&] (position_t at,
                    std::string_view title,
                    DisplayColor color,
                    int side,
                    int shift = 0) {
      if (auto q = frame.screen (at)) {
        auto x = q->x () / p.scale, y = q->z () / p.scale;
        if (x < 260 || x > w - 20 || y < 78 || y > h - 116)
          return;
        auto width = p.bold.measure (title, TextStyle { .size = 13.5f }) + 19;
        auto left = side > 0 ? x + 13 : x - width - 13;
        auto cy = y + shift;
        p.dot (x, y, 6.6f, pine);
        p.dot (x, y, 4.35f, color);
        if (left < 260 || left + width > w - 18)
          return;
        p.line ({ x, y }, { x + side * 14.f, cy }, 1.6f, color);
        p.box (left, cy - 12, width, 24, pine, 6, .94f);
        p.label (left + 9, cy + 4.4f, title, 13.5f, color, true);
      }
    };
    if (service.street_main)
      pin (supply.well.at, "Street main", water_blue, 1, -6);
    if (service.street_main || liquid.hose == Place::rack)
      pin (supply.rack.at, "Hose rack", cream, -1, 6);
    for (unsigned i = 0; i < taps.size (); ++i)
      pin (taps[i].spout,
           name (tap_station (i), service),
           service.sink == i ? cream
           : i == 0          ? water_blue
                             : mint,
           1,
           -8);
    if (liquid.hose != Place::rack)
      pin (liquid.grip.at, "Hose", sun, 1);
  }
}
