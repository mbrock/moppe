#include <moppe/game/game.hh>
#include <moppe/game/pointing.hh>

namespace moppe::game {
  void MoppeGame::draw_pointer (render::Renderer& r,
                                const FrameCamera& camera,
                                points_t margin) {
    using namespace pointing_detail;
    auto& p = m_point;
    auto& ui = m_heads_up;
    const auto& wheel = ui.wheel;
    if (wheel.reading () || p.from_dial)
      return;
    const bool examining = wheel.sheet () && p.target.has_value ();
    const bool cursor =
      pointing () && p.hovering && !p.orbiting && !ui.using_gamepad;
    const auto& line = logic ().m_fishing.line;
    const bool bite =
      !examining && line.phase == Line::Phase::biting && !line.from_boat;
    if (!examining &&
        (!pointing () || (!cursor && !bite && p.path.empty () && !p.lead)))
      return;
    const Lens lens (camera, r);
    const bool riding = logic ().m_doing.way == Doing::Way::driving;
    const bool held = riding && p.pull.dragging;
    const bool parked_cursor =
      riding && (p.road || !p.path.empty ()) &&
      hypot (p.x - p.last_x, p.y - p.last_y) < 5.f * u::pt;
    const auto prompt = cursor ? pointed_prompt () : std::nullopt;
    const auto hit = examining ? p.target
                     : cursor && !prompt && (!parked_cursor || held)
                       ? point_target ()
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
    const auto marked = hit && hit->in_hand && !hit->in_hand->refused
                          ? ui.prompt_hit ()
                          : std::nullopt;
    if ((prompt && prompt->action) || marked) {
      const auto& box = prompt ? prompt->box : marked->box;
      const auto y = box[3] - 1.f * u::pt;
      stroke (std::pair { box[0] + 7.f * u::pt, y },
              std::pair { box[2] - 7.f * u::pt, y },
              amber,
              1.33f * u::pt,
              .91f * opacity[one]);
    }
    const auto ground = world_ground ();
    // Flat on the hillside at the destination, above the ground only
    // by the width of the chalk. The stroke itself is at display scale.
    const auto ring =
      [&] (position_t at, meters_t radius, bool gold, bool level = false) {
        constexpr int sides = 32;
        auto prev = lens.project (at);
        for (int i = 0; i <= sides; ++i) {
          const auto a = 6.2831853f * i / sides;
          const auto pt = plan (at) + plan_displacement (radius * std::cos (a),
                                                         radius * std::sin (a));
          const auto next = lens.project (level ? at_height (pt, y_of (at))
                                                : ground.on_ground (pt));
          if (prev && next && i && i % 8)
            stroke (*prev,
                    *next,
                    gold ? amber : cream,
                    (gold ? 1.74f : 1.12f) * u::pt,
                    (gold ? 1.f : .86f) * opacity[one]);
          prev = next;
        }
      };
    // The string ends on the ground, while the little brass pin stands
    // above it in display points. It stays pickable in a wide view even
    // when the entire tyre track is narrower than a pixel.
    const auto footing = [&] (position_t at) {
      const auto range =
        quantity_cast<isq::displacement> (at - camera.position).magnitude ();
      return std::clamp (scalar_value (8.f * u::pt / lens.focal) * range,
                         .58f * u::m,
                         1.65f * u::m);
    };
    const auto pin = [&] (position_t at, bool live) {
      const auto button = lens.project (at);
      if (!button)
        return;
      const auto [x, y] = *button;
      const auto ink = live ? amber : cream;
      const auto alpha = (live ? 1.f : .78f) * opacity[one];
      const auto centre = y - 11.5f * u::pt;
      const auto top = std::pair { x, centre - 4.5f * u::pt };
      const auto left = std::pair { x - 3.6f * u::pt, centre };
      const auto bottom = std::pair { x, centre + 4.5f * u::pt };
      const auto right = std::pair { x + 3.6f * u::pt, centre };
      stroke (bottom, *button, ink, 1.3f * u::pt, alpha);
      stroke (bottom, left, ink, 1.65f * u::pt, alpha);
      stroke (bottom, right, ink, 1.65f * u::pt, alpha);
      stroke (right, top, cream, 1.65f * u::pt, alpha);
      stroke (left, top, cream, 1.65f * u::pt, alpha);
      if (live)
        stroke (std::pair { x, centre - 1.1f * u::pt },
                std::pair { x, centre + 1.1f * u::pt },
                amber,
                2.8f * u::pt,
                alpha);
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
    const auto tip = held && hit;
    const auto confirmed =
      !p.path.empty () && !p.search.pending () &&
      (!tip || gap (p.path.front (), hit->at) < 2.f * u::m);
    if (riding && (!p.path.empty () || (tip && p.search.pending ()))) {
      // The moving dots reveal the first bend of the planned route, so
      // sweeping past a tree lets the rider see which side was chosen.
      const auto start = plan (session ().subject_position ());
      auto from = start;
      const auto phase = fmod (p.age, .58f * u::s) / (.58f * u::s);
      meters_t carry = (.8f + scalar_value (phase)) * u::m;
      // The last segment follows the live tip. A thin pale string
      // denotes a provisional direction while the sweep is being tested.
      const auto end = tip ? hit->at : p.path.front ();
      const auto rest = footing (end) + .3f * u::m;
      for (auto i = std::max<std::size_t> (1, p.path.size ()); i > 0; --i) {
        const auto to = plan (i == 1 ? end : p.path[i - 1]);
        const bool testing = i == 1 && tip && !confirmed;
        const auto v = to - from;
        const auto length_on_ground = length (v);
        if (length_on_ground < .01f * u::m)
          continue;
        const auto direction = direction_of (v);
        for (; carry < length_on_ground; carry += 1.f * u::m) {
          const auto pt = from + along (direction, carry);
          if (length (pt - start) < 1.8f * u::m ||
              length (pt - plan (end)) < rest)
            continue;
          if (const auto dot = lens.project (ground.on_ground (pt))) {
            const auto tail = pt - along (direction, .094f * u::m);
            if (const auto a = lens.project (ground.on_ground (tail)))
              stroke (*a,
                      *dot,
                      testing ? cream : amber,
                      (testing ? 1.28f : 1.95f) * u::pt,
                      (testing ? .6f
                       : held  ? .82f
                               : .52f) *
                        opacity[one]);
          }
        }
        carry -= length_on_ground;
        from = to;
      }
    }
    if (held && hit) {
      // Keep the handle under the cursor between route updates. Pale
      // means the ground is still being checked or cannot be reached.
      ring (hit->at, footing (hit->at), confirmed);
      pin (hit->at, confirmed);
    } else if (p.search.pending () && p.target) {
      ring (p.target->at, .36f * u::m, false);
    } else if (!p.path.empty ()) {
      ring (p.path.front (),
            riding ? footing (p.path.front ()) : (p.fast ? .64f : .46f) * u::m,
            true);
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
    if (bite) {
      // The float has dipped. Two ripples, on the water plane, show
      // where to strike even against dark water in a wide view.
      const auto age = seconds_between (logic ().m_total_time, line.since);
      const auto phase = scalar_value (fmod (age, .7f * u::s) / (.7f * u::s));
      ring (line.bobber, (.39f + .38f * phase) * u::m, false, true);
      ring (line.bobber, (.29f - .09f * phase) * u::m, true, true);
    }
    if (hit && hit->in_hand) {
      if (marked && !bite && hit->in_hand->verb != Affordance::Verb::cook) {
        using V = Affordance::Verb;
        ring (hit->at,
              (hit->in_hand->verb == V::tend_line ? .29f : .38f) * u::m,
              true,
              true);
      }
    } else if (hit && hit->item) {
      const auto& item = *hit->item;
      if (std::holds_alternative<FishingSpot> (item)) {
        ring (hit->at, .24f * u::m, true, true);
        ring (hit->at, .43f * u::m, false, true);
      }
      const auto at = examining ? p.subject : anchor_of (hit->at, item);
      if (const auto pt = lens.project (at)) {
        const auto name = name_of (item);
        auto room = 2.f * lens.cx;
        if (examining && lens.cx > lens.cy) {
          const auto dial = wheel.layout (lens.cx * 2.f, lens.cy * 2.f);
          room = dial.x - 1.05f * dial.radius;
        }
        const auto box = ui.hud.callout (pt->first,
                                         pt->second,
                                         room,
                                         2.f * lens.cy,
                                         name,
                                         "",
                                         examining,
                                         margin);
        ui.hud.draw_callout (
          curves, ui.text, box, name, "", amber, 1.f * opacity[one]);
      }
    } else if (hit && !held && !bite) {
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
                                             false,
                                             margin);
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
