#include <moppe/game/game.hh>
#include <moppe/game/pointing.hh>

namespace moppe::game {
  void MoppeGame::draw_pointer (render::Renderer& r,
                                const FrameCamera& camera) {
    using namespace pointing_detail;
    auto& p = m_point;
    auto& ui = m_heads_up;
    const auto& wheel = ui.wheel;
    if (wheel.reading ())
      return;
    const bool examining = wheel.sheet () && p.target.has_value ();
    const bool cursor =
      pointing () && p.hovering && !p.orbiting && !ui.using_gamepad;
    if (!examining && (!pointing () || (!cursor && p.path.empty () && !p.lead)))
      return;
    const Lens lens (camera, r);
    const bool riding = logic ().m_doing.way == Doing::Way::driving;
    const bool held = riding && p.pull.dragging;
    const bool parked_cursor =
      riding && (p.road || !p.path.empty ()) &&
      hypot (p.x - p.last_x, p.y - p.last_y) < 5.f * u::pt;
    const auto hit = examining                            ? p.target
                     : cursor && (!parked_cursor || held) ? point_target ()
                                                          : std::nullopt;
    auto& curves = ui.curves;
    curves.clear ();
    ui.text.clear ();
    ui.dl.clear ();
    constexpr DisplayColor cream (1.f, .957f, .754f);
    constexpr DisplayColor amber (1.f, .785f, .303f);
    constexpr DisplayColor shadow (.073f, .051f, .022f);
    const auto stroke = [&] (const auto& a,
                             const auto& b,
                             DisplayColor colour,
                             points_t width,
                             opacity_t alpha) {
      curves.add_line (points_value (a.first),
                       points_value (a.second),
                       points_value (b.first),
                       points_value (b.second),
                       points_value (width) * .5f,
                       colour,
                       opacity_value (alpha),
                       {},
                       0,
                       0,
                       0,
                       shadow,
                       opacity_value (alpha) * .62f,
                       .78f);
    };
    const auto ground = world_ground ();
    // Flat on the hillside at the destination, above the ground only
    // by the width of the chalk. The stroke itself is at display scale.
    const auto ring = [&] (position_t at, meters_t radius, bool gold) {
      constexpr int sides = 32;
      auto prev = lens.project (at);
      for (int i = 0; i <= sides; ++i) {
        const auto a = 6.2831853f * i / sides;
        const auto pt = plan (at) + plan_displacement (radius * std::cos (a),
                                                       radius * std::sin (a));
        const auto next = lens.project (ground.on_ground (pt));
        if (prev && next && i && i % 8)
          stroke (*prev,
                  *next,
                  gold ? amber : cream,
                  (gold ? 1.74f : 1.12f) * u::pt,
                  (gold ? 1.f : .86f) * opacity[one]);
        prev = next;
      }
    };
    const auto arrows =
      [&] (plan_position_t tip, plan_direction_t way, opacity_t alpha) {
        const auto& d = plan_value (way);
        const auto wing = plan_unit_direction (Vec2 (-d.z (), d.x ()));
        // Two little chevrons in perspective, each foot on the actual
        // tread. Only the line weight and the glint live in display points.
        for (int i = 0; i < 2; ++i) {
          const auto apex = tip - along (way, i * .86f * u::m);
          const auto centre = apex - along (way, .54f * u::m);
          if (const auto point = lens.project (ground.on_ground (apex))) {
            for (int side : { -1, 1 }) {
              const auto corner = centre + along (wing, side * .56f * u::m);
              if (const auto arm = lens.project (ground.on_ground (corner)))
                stroke (*arm,
                        *point,
                        i ? amber : cream,
                        (i ? 1.65f : 2.2f) * u::pt,
                        alpha);
            }
          }
        }
      };
    if (p.lead) {
      const auto& lane = *p.lead;
      if (length (lane.aim - lane.centre) > 1.9f * u::m) {
        const auto way = direction_of (lane.aim - lane.centre);
        arrows (lane.aim, way, .86f * opacity[one]);
      }
    }
    if (riding && !p.path.empty ()) {
      // The moving dots reveal the first bend of the planned route, so
      // sweeping past a tree lets the rider see which side was chosen.
      const auto start = plan (session ().subject_position ());
      auto from = start;
      const auto phase = fmod (p.age, .58f * u::s) / (.58f * u::s);
      meters_t carry = (.8f + scalar_value (phase)) * u::m;
      for (auto it = p.path.rbegin (); it != p.path.rend (); ++it) {
        const auto to = plan (*it);
        const auto v = to - from;
        const auto length_on_ground = length (v);
        if (length_on_ground < .01f * u::m)
          continue;
        const auto direction = direction_of (v);
        for (; carry < length_on_ground; carry += 1.f * u::m) {
          const auto pt = from + along (direction, carry);
          if (length (pt - start) < 1.8f * u::m ||
              length (pt - plan (p.path.front ())) < .87f * u::m)
            continue;
          if (const auto dot = lens.project (ground.on_ground (pt))) {
            const auto tail = pt - along (direction, .094f * u::m);
            if (const auto a = lens.project (ground.on_ground (tail)))
              stroke (*a,
                      *dot,
                      amber,
                      1.95f * u::pt,
                      (p.pull.dragging ? .82f : .52f) * opacity[one]);
          }
        }
        carry -= length_on_ground;
        from = to;
      }
    }
    if (held && hit) {
      // Keep the handle under the cursor between route updates. Pale
      // means the ground is still being checked or cannot be reached.
      ring (hit->at, .62f * u::m, !p.path.empty () && !p.search.pending ());
    } else if (p.search.pending () && p.target) {
      ring (p.target->at, .36f * u::m, false);
    } else if (!p.path.empty ()) {
      ring (p.path.front (), p.fast ? .64f * u::m : .46f * u::m, true);
      constexpr auto pulse = .38f * u::s;
      const auto age = p.age - p.last_click;
      if (age < pulse)
        ring (p.path.front (), .2f * u::m + age * (2.8f * u::m / u::s), true);
    }
    if (!examining && m_scan.pick (p.x, p.y)) {
      if (!curves.empty ())
        r.draw_hud_curves (curves);
      return;
    }
    if (hit && hit->item) {
      const auto& item = *hit->item;
      const auto at = examining ? p.subject : anchor_of (hit->at, item);
      if (const auto pt = lens.project (at)) {
        const auto name = name_of (item);
        auto room = 2.f * lens.cx;
        if (examining && lens.cx > lens.cy) {
          const auto dial = wheel.layout (lens.cx * 2.f, lens.cy * 2.f);
          room = dial.x - 1.05f * dial.radius;
        }
        const auto box = ui.hud.callout (
          pt->first, pt->second, room, 2.f * lens.cy, name, "", examining);
        ui.hud.draw_callout (
          curves, ui.text, box, name, "", amber, 1.f * opacity[one]);
      }
    } else if (hit && !held) {
      const auto road =
        riding ? ground.generated.road_surface ().nearest (plan (hit->at))
               : terrain::RoadSample {};
      if (RoadRide::selectable (road) &&
          ground.generated.road_surface ().link (road)) {
        const auto here = plan (session ().subject_position ());
        const auto& net = ground.generated.roads ();
        const auto line = RoadRide::choose (net,
                                            ground.generated.road_surface (),
                                            ground.period (),
                                            here,
                                            session ().subject_heading (),
                                            plan (hit->at));
        if (line) {
          const auto entry = line->entry (net, ground.period (), here);
          const auto way = line->forward ? road.direction : -road.direction;
          arrows (entry + along (way, .66f * u::m), way, 1.f * opacity[one]);
          if (const auto pt = lens.project (hit->at)) {
            const auto name = road.bridge ? "Cross bridge" : "Follow road";
            const auto box = ui.hud.callout (pt->first,
                                             pt->second,
                                             2.f * lens.cx,
                                             2.f * lens.cy,
                                             name,
                                             "",
                                             false);
            ui.hud.draw_callout (
              curves, ui.text, box, name, "", cream, 1.f * opacity[one]);
          }
        }
      } else {
        ring (hit->at, .277f * u::m, false);
      }
    }
    if (!curves.empty ())
      r.draw_hud_curves (curves);
    if (!ui.text.empty ()) {
      r.draw_hud_text (ui.text);
      r.draw_hud (ui.dl);
    }
  }
}
