#include <moppe/game/game.hh>
#include <moppe/game/ground_marks.hh>
#include <moppe/game/pointing.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/panels.hh>

namespace moppe::game {
  namespace pointing_detail {
    // Match points by distance along the string, not waypoint index:
    // a replan can insert a bend or remove several in one tick.
    void preview_route (PointPlay& p, plan_position_t start, position_t end) {
      const auto count = std::max<std::size_t> (1, p.path.size ());
      const auto vertex = [&] (std::size_t i) {
        return i == 0 ? start : plan (i == count ? end : p.path[count - i]);
      };
      meters_t total {};
      for (std::size_t i = 1; i <= count; ++i)
        total += length (vertex (i) - vertex (i - 1));
      const auto step =
        std::min (total, LocalRoute::local_range) / p.preview.size ();
      constexpr auto response = 22.f / u::s;
      const auto alpha = p.preview_time
                           ? smoothing_alpha (response, p.age - *p.preview_time)
                               .numerical_value_in (one)
                           : 1.f;
      p.preview_time = p.age;
      std::size_t i = 1;
      meters_t along_path {};
      for (auto& point : p.preview) {
        along_path += step;
        while (i < count && along_path > length (vertex (i) - vertex (i - 1))) {
          along_path -= length (vertex (i) - vertex (i - 1));
          ++i;
        }
        const auto d = vertex (i) - vertex (i - 1);
        const auto at =
          vertex (i - 1) +
          d * std::min (1.f,
                        scalar_value (along_path /
                                      std::max (.001f * u::m, length (d))));
        point = point + (at - point) * alpha;
      }
    }

    position_t guide_point (const WorldGround& ground,
                            bool water,
                            plan_position_t at,
                            meters_t lift = {}) {
      return water ? terrain::at_elevation (at, ground.still_water (at) + lift)
                   : ground.on_ground (at, lift);
    }

    // Trace the driver's lane on the actual road crown or bridge deck.
    // Fit a continuous series of tapered strokes in display points.
    void lane_ribbon (render::CurveList& curves,
                      const Lens& lens,
                      const WorldGround& ground,
                      const MachineBody& body,
                      const RoadGuide& guide,
                      opacity_t strength,
                      bool hover,
                      seconds_t clock) {
      if (guide.count < 3)
        return;
      const auto eye = lens.camera.position;
      const auto helmet =
        lens.project (body.point (machine_kind (body.machine).view.eye));
      const auto range =
        std::max (1.f * u::m, (body.position - eye).magnitude ());
      const auto keep = std::clamp (
        lens.focal * scalar_value (RideStop::clearance (body.machine) / range),
        9.f * u::pt,
        68.f * u::pt);
      struct Mark {
        points_t x, y, width;
        opacity_t alpha;
      };
      std::array<Mark, RoadGuide::capacity> marks {};
      std::size_t count = 0;
      const auto beat = fmod (clock, 3.8f * u::s);
      const auto crest = (14.f * u::m / u::s) * beat - 8.f * u::m;
      for (std::size_t i = 0; i < guide.count; ++i) {
        const auto distance = float (i) * RoadGuide::stride;
        if (hover && distance > 32.f * u::m)
          break;
        const auto p = guide.at[i];
        const auto at =
          guide_point (ground,
                       machine_kind (body.machine).medium == Medium::water,
                       p,
                       .06f * u::m);
        const auto pt = lens.project (at);
        if (!pt || abs (pt->first - lens.cx) > 1.2f * lens.cx ||
            abs (pt->second - lens.cy) > 1.2f * lens.cy)
          break;
        const auto [x, y] = *pt;
        const auto reach = length (p - plan (body.position));
        auto fade = smoothstep (
          hover ? 1.8f : 3.5f, hover ? 5.f : 10.f, meters_value (reach));
        fade *= 1.f - smoothstep (hover ? 11.f : 29.f,
                                  hover ? 30.f : 68.f,
                                  meters_value (distance));
        if (helmet) {
          const auto gap = hypot (x - helmet->first, y - helmet->second);
          fade *= smoothstep (.72f, 1.25f, scalar_value (gap / keep));
        }
        // A projected stroke has no scene depth. Hide it past a crest
        // or a tree instead of drawing over the foreground.
        if (fade > .01f) {
          if (ground.trunks.cast_mover (eye, {}, {}, .09f * u::m, at - eye) <
              1.f * proportion[one])
            fade = 0.f;
          if (distance > 12.f * u::m)
            for (const auto t : { .58f, .84f }) {
              const auto along = plan (eye) + (p - plan (eye)) * t;
              const auto ray = y_of (eye) + (y_of (at) - y_of (eye)) * t;
              const auto gap = ray - y_of (ground.on_ground (along));
              fade *= smoothstep (-.1f, .12f, meters_value (gap));
            }
        }
        const auto span = (at - eye).magnitude ();
        const auto radius =
          std::clamp (lens.focal * scalar_value (.064f * u::m / span),
                      .42f * u::pt,
                      1.45f * u::pt);
        const auto light =
          1.f - smoothstep (0.f, 8.f, meters_value (abs (distance - crest)));
        fade *= .92f + .08f * light;
        marks[count++] = {
          x, y, radius * (.53f + .47f * fade + .24f * light), strength * fade
        };
      }
      // A warm band of light catches up with the steering mark every
      // few seconds. Interpolate the ends of adjoining spans so neither
      // the light nor the road's perspective reveals the sample spacing.
      using Join = render::CurveList::Join;
      constexpr DisplayColor core (1.f, .868f, .479f);
      constexpr DisplayColor gold (1.f, .575f, .082f);
      constexpr DisplayColor shade (.132f, .071f, .027f);
      if (count < 3)
        return;
      marks.front ().alpha = {};
      marks[count - 1].alpha = {};
      for (int layer = 0; layer < 2; ++layer) {
        for (std::size_t i = 1; i + 1 < count; ++i) {
          const auto& a = marks[i - 1];
          const auto& m = marks[i];
          const auto& b = marks[i + 1];
          const auto a0 = opacity_value ((a.alpha + m.alpha) * .5f);
          const auto a1 = opacity_value ((m.alpha + b.alpha) * .5f);
          if (std::max (a0, a1) < .01f)
            continue;
          const auto w0 = points_value ((a.width + m.width) * .5f);
          const auto w1 = points_value ((m.width + b.width) * .5f);
          const bool first = i == 1, last = i + 2 == count;
          const auto join = first && last ? Join::round
                            : first       ? Join::end
                            : last        ? Join::start
                                          : Join::both;
          const auto pen = layer ? 0.f : .53f;
          curves.add_glow (points_value ((a.x + m.x) * .5f),
                           points_value ((a.y + m.y) * .5f),
                           points_value (m.x),
                           points_value (m.y),
                           points_value ((m.x + b.x) * .5f),
                           points_value ((m.y + b.y) * .5f),
                           w0 + pen,
                           w1 + pen,
                           layer ? core : shade,
                           layer ? 1.f : .58f,
                           layer ? gold : shade,
                           layer ? .51f : .28f,
                           layer ? 5.2f : 2.4f,
                           {},
                           first ? 0.f : a0,
                           last ? 0.f : a1,
                           join);
        }
      }
    }

    // Trace the empty bed on the two trees. Fill the shallow trough
    // with translucent cloth, then resolve the hems and ropes as fine
    // curves at display resolution, even under a low scene budget.
    void hammock_ribbon (HeadsUp& ui,
                         const Lens& lens,
                         const HammockSite& site,
                         opacity_t strength) {
      const auto outline = hammock_outline (site);
      using Screen = std::pair<points_t, points_t>;
      using Row = std::array<Screen, 3>;
      std::array<Row, std::tuple_size_v<decltype (outline.cloth)>> cloth;
      for (std::size_t i = 0; i < cloth.size (); ++i)
        for (int j = 0; j < 3; ++j) {
          const auto pt = lens.project (outline.cloth[i][j]);
          if (!pt)
            return;
          cloth[i][j] = *pt;
        }
      constexpr DisplayColor gold (1.f, .751f, .294f);
      constexpr DisplayColor thread (1.f, .969f, .809f);
      constexpr DisplayColor shade (.103f, .076f, .031f);
      const auto alpha = opacity_value (strength);
      auto& dl = ui.dl;
      const render::ui::Overlay overlay (dl);
      for (int edge : { 0, 2 }) {
        dl.begin (render::Prim::TriangleStrip);
        for (const auto& row : cloth) {
          dl.color (gold, .68f * alpha);
          dl.vertex (points_value (row[edge].first),
                     points_value (row[edge].second));
          dl.color (DisplayColor (.94f, .326f, .106f), .47f * alpha);
          dl.vertex (points_value (row[1].first), points_value (row[1].second));
        }
        dl.end ();
      }
      // Fit each arc through its projected midpoint so the outline
      // follows the weave in perspective without a faceted silhouette.
      for (const int j : { 0, 1, 2 })
        for (std::size_t i = 0; i + 4 < cloth.size (); i += 4) {
          const auto [x, y] = cloth[i][j];
          const auto [mx, my] = cloth[i + 2][j];
          const auto [u, v] = cloth[i + 4][j];
          ui.curves.add_quadratic (points_value (x),
                                   points_value (y),
                                   points_value (2.f * mx - .5f * (x + u)),
                                   points_value (2.f * my - .5f * (y + v)),
                                   points_value (u),
                                   points_value (v),
                                   j == 1 ? .48f : .91f,
                                   j == 1 ? .48f : .91f,
                                   j == 1 ? gold : thread,
                                   alpha,
                                   {},
                                   0,
                                   0,
                                   0,
                                   shade,
                                   .48f * alpha,
                                   .76f);
        }
      for (int end : { 0, 1 }) {
        const auto knot = lens.project (outline.knots[end]);
        if (!knot)
          continue;
        const auto& eye = (end ? cloth.back () : cloth.front ())[1];
        ui.curves.add_line (points_value (knot->first),
                            points_value (knot->second),
                            points_value (eye.first),
                            points_value (eye.second),
                            1.f,
                            thread,
                            alpha,
                            {},
                            0,
                            0,
                            0,
                            shade,
                            .55f * alpha,
                            1.f);
      }
    }

    void hammock_band (HeadsUp& ui,
                       const Lens& lens,
                       const HammockSite& site,
                       int end,
                       bool tied) {
      const auto& at = site.strap[end];
      const auto pt = lens.project (at);
      if (!pt)
        return;
      const auto d =
        std::max (.25f * u::m, (at - lens.camera.position).magnitude ());
      const auto width = lens.focal * scalar_value (site.girth[end] / d);
      const auto [x, y] = *pt;
      const auto w =
        std::clamp (width + 2.f * u::pt, 8.f * u::pt, 40.f * u::pt);
      const auto ink = tied ? DisplayColor (1.f, .754f, .238f)
                            : DisplayColor (.613f, 1.f, .902f);
      const DisplayColor dark (.027f, .118f, .113f);
      // Two turns of webbing. The end rises where it wraps the bark.
      for (const auto dy : { -2.1f * u::pt, 2.1f * u::pt })
        ui.curves.add_quadratic (points_value (x - w),
                                 points_value (y - .7f * dy),
                                 points_value (x),
                                 points_value (y + dy + 3.f * u::pt),
                                 points_value (x + w),
                                 points_value (y + dy),
                                 1.3f,
                                 1.3f,
                                 ink,
                                 .97f,
                                 {},
                                 0,
                                 0,
                                 0,
                                 dark,
                                 .87f,
                                 1.3f);
    }
  }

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
    if (p.nozzle_down && logic ().m_riga.nozzle.spray) {
      // A quiet set of four ticks marks the aim point while the jet is
      // airborne. Hover labels and walking arrows resume on release.
      ui.curves.clear ();
      const auto ink = logic ().m_riga.water.spraying
                         ? DisplayColor (.49f, .959f, 1.f)
                         : DisplayColor (1.f, .687f, .381f);
      const auto x = points_value (p.x), y = points_value (p.y);
      for (int i = 0; i < 4; ++i) {
        const auto a = .5f * PI * i * u::rad;
        const auto dx = libm::cos (a), dy = libm::sin (a);
        ui.curves.add_line (x + 9 * dx,
                            y + 9 * dy,
                            x + 15 * dx,
                            y + 15 * dy,
                            2.4f,
                            DisplayColor (.058f, .115f, .123f),
                            .89f);
        ui.curves.add_line (
          x + 9 * dx, y + 9 * dy, x + 15 * dx, y + 15 * dy, 1.f, ink, .94f);
      }
      r.draw_hud_curves (ui.curves);
      return;
    }
    const auto& room = logic ().m_sauna;
    const auto going =
      m_places.sauna && room.destination && room.intent != SaunaIntent::none;
    const bool handling = room.busy () || room.intent != SaunaIntent::none;
    // A click can leave the pointer over an unrelated fixture after
    // the camera settles. Show its name only once the player moves there.
    const bool quiet = (handling || room.under_roof || room.seated) &&
                       !p.pull.dragging &&
                       hypot (p.x - p.tap_x, p.y - p.tap_y) < 3.f * u::pt &&
                       p.age - p.mouse_time > .315f * u::s;
    const bool cursor = pointing () && p.hovering && !p.orbiting &&
                        (p.pad || !ui.using_gamepad) &&
                        (p.pull.dragging || !ui.on_chart (p.x, p.y));
    const auto trees = m_interaction.trees ();
    const auto& line = logic ().m_fishing.line;
    const bool bite =
      !examining && line.phase == Line::Phase::biting && !line.from_boat;
    if (!examining && !going && !p.assisting &&
        (!pointing () || (!cursor && !trees && !bite && p.path.empty () &&
                          !p.lead && !p.paused && !p.finish)))
      return;
    const Lens lens (camera, r);
    const bool riding = logic ().m_doing.way == Doing::Way::driving;
    const bool water =
      riding && machine_kind (logic ().m_doing.machine).medium == Medium::water;
    const bool held = p.pull.dragging;
    const bool parked_cursor =
      riding && !p.stopping && (p.road || !p.path.empty ()) &&
      hypot (p.x - p.last_x, p.y - p.last_y) < 5.f * u::pt;
    const auto prompt =
      cursor && !trees && !held ? pointed_prompt () : std::nullopt;
    const auto grab = cursor && !examining && !trees && !prompt && !held
                        ? grab_target ()
                        : Carry {};
    auto hit = examining                               ? p.target
               : grab.load != Load::none || p.gripping ? std::nullopt
               : held                                  ? p.target
               : cursor && !quiet && !trees && !prompt && !parked_cursor
                 ? point_target ()
                 : std::nullopt;
    if (cursor && !held) {
      if ((hit && hit->in_hand && hit->in_hand->refused) ||
          (hit && hit->fixture && hit->fixture->refused) ||
          (hit && hit->ride != RideTap::go && p.age < p.exit_blocked_until))
        m_cursor_cue = CursorCue::blocked;
      else if ((hit && (hit->item || hit->in_hand || hit->fixture ||
                        hit->ride != RideTap::go)) ||
               (prompt &&
                (prompt->action || prompt->sauna_use || prompt->cable)))
        m_cursor_cue = CursorCue::choose;
    }
    auto& curves = ui.curves;
    curves.clear ();
    ui.text.clear ();
    ui.dl.clear ();
    constexpr DisplayColor cream (1.f, .957f, .754f);
    constexpr DisplayColor amber (1.f, .785f, .303f);
    constexpr DisplayColor shadow (.073f, .051f, .022f);
    if (p.pad && cursor && !trees && p.age < p.pad_hint && !scan_visible ()) {
      if (const auto* font = ui.hud.font ()) {
        render::TextStyle style;
        const auto label = riding
                             ? "A  Ride here     B  Back     LB / RB  Zoom"
                             : "A  Select     B  Back     X  Scan     Y  Pack";
        style.size = 16.f;
        const auto width = font->measure (label, style);
        if (width + 36.f < points_value (2.f * lens.cx)) {
          const auto y = margin + 28.f * u::pt;
          curves.add_line (points_value (lens.cx) - width * .5f,
                           points_value (y),
                           points_value (lens.cx) + width * .5f,
                           points_value (y),
                           15.f,
                           shadow,
                           .8f);
          ui.hud.draw_shaded (ui.text,
                              lens.cx,
                              y + 5.f * u::pt,
                              label,
                              style,
                              render::TextAlign::Center);
        }
      }
    }
    if (trees && !trees->partners.empty ()) {
      const auto selected =
        cursor ? pointed_partner (lens, p.x, p.y, *trees) : -1;
      // A quiet example remains visible while looking for a tree.
      // Only a highlighted band can commit a choice.
      const auto& tie = trees->partners[std::max (selected, 0)];
      const bool ready = selected >= 0;
      if (ready)
        m_cursor_cue = CursorCue::choose;
      hammock_ribbon (ui, lens, tie.site, (ready ? 1.f : .48f) * opacity[one]);
      hammock_band (ui, lens, tie.site, 1 - tie.end, true);
      for (const auto& other : trees->partners)
        hammock_band (ui, lens, other.site, other.end, ready && &other == &tie);

      const bool touch = platform::touch_controls ();
      std::string label = touch ? "Choose a second tree"
                                : "Choose a second tree   /   Esc to cancel";
      if (ready)
        label = (touch ? "Tap to hang   /   " : "Click to hang   /   ") +
                hammock_span_label (tie.site);
      if (const auto* font = ui.hud.font ()) {
        render::TextStyle style;
        const auto h = std::clamp (std::min (lens.cy * .051f, lens.cx * .079f),
                                   12.f * u::pt,
                                   18.f * u::pt);
        style.size = points_value (h);
        // Distant straps sit at the top of the frame. Leave that
        // space open and keep the prompt clear of the hands below.
        const auto y = 1.53f * lens.cy;
        const auto half = .5f * font->measure (label, style) * u::pt;
        curves.add_line (points_value (lens.cx - half),
                         points_value (y),
                         points_value (lens.cx + half),
                         points_value (y),
                         points_value (.97f * h),
                         DisplayColor (.029f, .093f, .101f),
                         .86f,
                         {},
                         0,
                         0,
                         0,
                         ready ? amber : cream,
                         .76f,
                         .9f);
        ui.hud.draw_shaded (ui.text,
                            lens.cx,
                            y + .34f * h,
                            label,
                            style,
                            render::TextAlign::Center);
      }
      r.draw_hud (ui.dl);
      ui.dl.clear ();
      r.draw_hud_curves (curves);
      r.draw_hud_text (ui.text);
      r.draw_hud (ui.dl);
      return;
    }
    if (p.target && p.target->item && (!p.path.empty () || p.search.pending ()))
      if (const auto* site = std::get_if<HammockSite> (&*p.target->item)) {
        hammock_ribbon (ui, lens, *site, .73f * opacity[one]);
        r.draw_hud (ui.dl);
        ui.dl.clear ();
      }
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
    if ((prompt && (prompt->action || prompt->sauna_use || prompt->cable)) ||
        marked) {
      const auto& box = prompt ? prompt->box : marked->box;
      const auto y = box.bottom - 1.f * u::pt;
      stroke (std::pair { box.left + 7.f * u::pt, y },
              std::pair { box.right - 7.f * u::pt, y },
              amber,
              1.33f * u::pt,
              .91f * opacity[one]);
    }
    const auto ground = world_ground ();
    // A small local plane through the hit follows the slope without
    // tracing terrain grid edges. Four centred readings smooth across
    // the tyre ruts. Fishing ripples always use the water plane.
    const auto ring = [&] (position_t at,
                           meters_t radius,
                           bool gold,
                           bool level = false,
                           opacity_t alpha = 1.f * opacity[one]) {
      const auto rise = [&] (plan_displacement_t step) {
        if (level)
          return meters_t {};
        const auto hi = y_of (ground.on_ground (plan (at) + step));
        const auto lo = y_of (ground.on_ground (plan (at) - step));
        return std::clamp ((hi - lo) * .5f, -.86f * radius, .86f * radius);
      };
      const auto dx = rise (plan_displacement (radius, {}));
      const auto dz = rise (plan_displacement ({}, radius));
      const auto shape = project_ring (
        lens, at, displacement (radius, dx, {}), displacement ({}, dz, radius));
      if (!shape || shape->major < 1.f * u::pt)
        return;
      const auto angle = shape->angle.numerical_value_in (u::rad);
      const auto ux = std::cos (angle), uy = std::sin (angle);
      const auto major = points_value (shape->major);
      const auto minor =
        std::min (major, std::max (1.15f, points_value (shape->minor)));
      const auto x = points_value (shape->x), y = points_value (shape->y);
      const auto phase = scalar_value (p.age / (1.f * u::s)) * 1.64f;
      const auto light_x = std::cos (phase), light_y = std::sin (phase);
      const auto fade = opacity_value (alpha);
      const auto width = gold ? .96f : .69f;
      constexpr DisplayColor fire (1.f, .557f, .103f);
      constexpr DisplayColor hot (1.f, .867f, .441f);
      // A sliver of dark under the core keeps the light legible on snow.
      curves.add_ellipse (x,
                          y,
                          ux,
                          uy,
                          major,
                          minor,
                          width + .61f,
                          shadow,
                          .55f * fade,
                          shadow,
                          .33f * fade,
                          2.3f,
                          light_x,
                          light_y,
                          0.f);
      curves.add_ellipse (x,
                          y,
                          ux,
                          uy,
                          major,
                          minor,
                          width,
                          gold ? hot : cream,
                          .98f * fade,
                          gold ? fire : amber,
                          (gold ? .59f : .41f) * fade,
                          gold ? 6.4f : 4.7f,
                          light_x,
                          light_y,
                          .86f * fade);
    };
    // Mark the point the hand is pulling towards. In a high view
    // keep the landing circle readable without changing what it hits.
    const auto footing = [&] (position_t at) {
      const auto range =
        quantity_cast<isq::displacement> (at - camera.position).magnitude ();
      return std::clamp (scalar_value (13.f * u::pt / lens.focal) * range,
                         .46f * u::m,
                         1.74f * u::m);
    };
    const auto pin = [&] (position_t at, bool live) {
      const auto button = lens.project (at);
      if (!button)
        return;
      const auto x = points_value (button->first);
      const auto y = points_value (button->second);
      const auto ink = live ? amber : cream;
      const auto alpha = live ? 1.f : .78f;
      // A suspended glass bead. The small highlight and tapered thread
      // share the cursor's fold, with a clear view of the point below.
      curves.add_glow (x,
                       y - 1.f,
                       x,
                       y - 6.f,
                       x,
                       y - 12.f,
                       .28f,
                       .87f,
                       cream,
                       alpha,
                       ink,
                       .6f * alpha,
                       3.5f);
      curves.add_glow (x,
                       y - 13.f,
                       x,
                       y - 13.f,
                       x,
                       y - 13.f,
                       3.8f,
                       3.8f,
                       shadow,
                       .92f,
                       ink,
                       .64f * alpha,
                       6.f);
      curves.add_line (x, y - 13.f, x, y - 13.f, 2.8f, ink, alpha);
      curves.add_line (x - .9f,
                       y - 13.9f,
                       x - .5f,
                       y - 14.2f,
                       1.03f,
                       DisplayColor (1.f, 1.f, .947f),
                       alpha);
    };
    const auto arrows =
      [&] (plan_position_t tip, plan_direction_t way, opacity_t alpha) {
        const auto& d = plan_value (way);
        const auto wing = plan_unit_direction (Vec2 (-d.z (), d.x ()));
        // Two swept chevrons. Each wing narrows at its tip and joins
        // the other along a common tangent above the road crown.
        for (int i = 0; i < 2; ++i) {
          const auto apex = tip - along (way, i * .87f * u::m);
          const auto centre = apex - along (way, .65f * u::m);
          const auto top = guide_point (ground, water, apex, .063f * u::m);
          const auto point = lens.project (top);
          if (!point ||
              ground.trunks.cast_mover (
                camera.position, {}, {}, .09f * u::m, top - camera.position) <
                1.f * proportion[one])
            continue;
          const auto [x, y] = *point;
          const auto across = along (wing, .22f * u::m);
          const auto mid = lens.project (
            offset (top, displacement (x_of (across), {}, z_of (across))));
          if (!mid)
            continue;
          const auto dx = mid->first - x;
          const auto dy = mid->second - y;
          if (hypot (dx, dy) < .17f * u::pt)
            continue;
          for (int layer = 0; layer < 2; ++layer) {
            for (float side : { -1.f, 1.f }) {
              const auto end = centre + along (wing, side * .69f * u::m);
              const auto a =
                lens.project (guide_point (ground, water, end, .06f * u::m));
              if (!a)
                continue;
              const auto pad = layer ? 0.f : .68f;
              using Join = render::CurveList::Join;
              const auto light = i ? amber : cream;
              // Opposite winding gives the two halves complementary
              // coverage even when the tip lands exactly on a pixel.
              const auto ax = points_value (a->first);
              const auto ay = points_value (a->second);
              const auto bx = points_value (x);
              const auto by = points_value (y);
              const auto end_w = .37f + pad;
              const auto tip_w = (i ? 1.18f : 1.52f) + pad;
              const bool left = side < 0.f;
              curves.add_glow (left ? ax : bx,
                               left ? ay : by,
                               points_value (x + side * dx),
                               points_value (y + side * dy),
                               left ? bx : ax,
                               left ? by : ay,
                               left ? end_w : tip_w,
                               left ? tip_w : end_w,
                               layer ? light : shadow,
                               opacity_value (alpha) * (layer ? 1.f : .76f),
                               layer ? amber : shadow,
                               opacity_value (alpha) * (layer ? .61f : .45f),
                               layer ? 4.7f : 2.4f,
                               {},
                               1.f,
                               1.f,
                               left ? Join::end : Join::start);
            }
          }
        }
      };
    // Keep the names steady above the road. Leaders end on the actual
    // arms, which can be only a few points apart across a distant fork.
    const auto chip = [&] (points_t x,
                           points_t room,
                           std::string title,
                           plan_position_t anchor,
                           meters_t station,
                           std::optional<PostedRoute::Exit> exit,
                           bool lit,
                           int side,
                           opacity_t alpha) {
      const auto* font = ui.hud.font ();
      if (!font)
        return;
      const auto unit =
        std::clamp (lens.cy / 300.f, .86f * u::pt, 1.22f * u::pt);
      render::TextStyle style { .size = points_value (15.f * unit),
                                .alpha = opacity_value (alpha),
                                .tabular_figures = true };
      title = font->ellipsize (
        title, style, std::max (room - 48.f * unit, points_t {}));
      const auto half =
        .5f * font->measure (title, style) * u::pt + 23.f * unit;
      const auto y = std::max (margin + 35.f * unit, .46f * lens.cy);
      const auto at = terrain::nearest_image (
        anchor, plan (camera.position), ground.period ());
      const auto foot = ground.on_ground (at);
      const auto point = lens.project (foot);
      using Box = render::ScreenBounds;
      const Box box { x - half, y - 18.f * unit, x + half, y + 18.f * unit };
      const auto mark =
        point ? Box::around (point->first, point->second, 15.f * unit) : Box {};
      auto& choice = p.choices.emplace_back (box, mark, station, exit, lit);
      const bool hot = cursor && choice.contains (p.x, p.y);
      if (hot) {
        hit.reset ();
        m_cursor_cue = CursorCue::choose;
      }
      constexpr DisplayColor mint (.45f, 1.f, .84f),
        slate (.035f, .107f, .124f);
      const auto ink = lit ? amber : exit ? cream : mint;
      const auto chevron = [&] (points_t cx, points_t cy, points_t size) {
        for (int wing : { -1, 1 })
          stroke (std::pair { cx + size * side * .56f,
                              cy - size * (side ? 0.f : .5f) },
                  std::pair { cx + size * (side ? -.5f * side : wing),
                              cy + size * (side ? wing : .5f) },
                  ink,
                  .48f * size,
                  alpha);
      };
      if (point) {
        stroke (std::pair { x, y }, *point, ink, 1.4f * unit, .72f * alpha);
        if (exit)
          chevron (point->first, point->second, 10.f * unit);
        else
          ring (foot, 1.8f * u::m, lit, false, alpha);
      }
      const auto a = std::pair { box.left + 17.f * unit, y };
      const auto b = std::pair { box.right - 17.f * unit, y };
      stroke (a, b, ink, (hot ? 38.f : lit ? 35.f : 33.f) * unit, alpha);
      stroke (a, b, lit ? shadow : slate, 31.f * unit, alpha);
      if (exit || lit)
        chevron (a.first, y, 6.5f * unit);
      else {
        render::DrawList::Object icon (ui.dl);
        ui.dl.translate (points_value (a.first), points_value (y), 0.f);
        ui.dl.scale (points_value (unit) * 2.6f * scale_factor[one]);
        const auto i = p.stops.front ().turnoff.place;
        using Kind = terrain::PlaceKind;
        auto kind = generated_world ().route_graph ().places[i].kind;
        if (kind == Kind::ViewBench) {
          ui.dl.color (mint, opacity_value (alpha));
          ui.dl.line (-3, -2, 3, -2, 1.3f);
          ui.dl.line (-4, 0, 4, 0, 1.f);
          for (int leg : { -2, 2 })
            ui.dl.line (leg, 0, leg, 2.5f, 1.f);
        } else {
          if (kind == Kind::LakeOutlet || kind == Kind::Beach)
            kind = Kind::Harbor;
          if (kind == Kind::Summit || kind == Kind::Meadow ||
              kind == Kind::Sanctuary)
            kind = Kind::Trailhead;
          draw_place_symbol (ui.dl, kind, {}, {}, alpha);
        }
      }
      ui.hud.draw_shaded (ui.text,
                          x + 9.f * unit,
                          y + 5.f * unit,
                          title,
                          style,
                          render::TextAlign::Center);
    };
    if (p.finish && p.finish->crossed) {
      const auto& finish = *p.finish;
      const auto elapsed = seconds_value (p.age - *finish.crossed);
      const auto at =
        terrain::nearest_image (finish.mark, camera.position, ground.period ());
      const auto wave = std::fmod (elapsed, 1.2f) / 1.2f;
      const auto light = (1.f - smoothstep (3.f, 4.f, elapsed)) * opacity[one];
      const bool water = machine_kind (p.mode.machine).medium == Medium::water;
      if ((water ? p.road.has_value () : !p.braking) || elapsed < 4.f) {
        if (!p.destination ())
          ring (at, 1.6f * u::m, true, water);
        ring (at,
              (1.6f + wave * 2.f) * u::m,
              true,
              water,
              (1.f - wave) * opacity[one]);
      }
      if (const auto* font = ui.hud.font (); font && elapsed < 4.f) {
        const auto unit =
          std::clamp (lens.cy / 280.f, .74f * u::pt, 1.5f * u::pt);
        const auto show = smoothstep (0.f, .22f, elapsed);
        const auto alpha = show * light;
        const auto y = std::max (margin + 36.f * unit, .38f * lens.cy) -
                       (1.f - show) * 10.f * unit;
        render::TextStyle style { .size = points_value (24.f * unit),
                                  .alpha = opacity_value (alpha) };
        const auto name = font->ellipsize (
          finish.name,
          style,
          std::max (points_t {}, 1.8f * lens.cx - 100.f * unit));
        const auto half =
          .5f * font->measure (name, style) * u::pt + 25.f * unit;
        const auto left = std::pair { lens.cx - half, y };
        const auto right = std::pair { lens.cx + half, y };
        constexpr DisplayColor pine (.025f, .16f, .15f);
        stroke (left, right, amber, 48.f * unit, alpha);
        stroke (left, right, pine, 44.f * unit, alpha);
        // The gold route dot opens into a tick on the second note.
        const auto beat = smoothstep (.1f, .31f, elapsed);
        const auto dot = [&] (int x, int z) {
          return std::pair { left.first + x * unit * beat,
                             y + z * unit * beat };
        };
        stroke (
          dot (-1, 0), dot (1, 0), amber, (9.f + 23.f * beat) * unit, alpha);
        stroke (dot (-8, 0), dot (-2, 6), pine, 4.f * unit, beat * alpha);
        stroke (dot (-2, 6), dot (9, -6), pine, 4.f * unit, beat * alpha);
        ui.hud.draw_shaded (ui.text,
                            lens.cx,
                            y + 8.f * unit,
                            name,
                            style,
                            render::TextAlign::Center);
        render::DrawList::Object icon (ui.dl);
        ui.dl.translate (points_value (right.first), points_value (y), 0.f);
        ui.dl.scale (points_value (unit) * 3.f * scale_factor[one]);
        draw_place_symbol (ui.dl,
                           water ? terrain::PlaceKind::Harbor : finish.kind,
                           {},
                           {},
                           alpha);
      }
    }
    if (p.paused && p.braking) {
      const auto& route = *p.paused->route;
      const auto at = p.paused->preview_lane (
        generated_world ().roads (), ground.period (), plan (camera.position));
      chip (lens.cx,
            1.8f * lens.cx,
            route.name.empty () ? "Resume ride" : "Resume to " + route.name,
            at.at[at.count - 1],
            {},
            {},
            true,
            0,
            1.f * opacity[one]);
    }
    if (p.lead) {
      const auto& lane = *p.lead;
      const auto aside = smoothstep (
        2.f, 8.f, session ().orbit_lower.numerical_value_in (u::deg));
      const auto strength = (1.f - .58f * aside) * opacity[one];
      lane_ribbon (curves,
                   lens,
                   ground,
                   session ().machine_body (p.mode.machine),
                   lane.guide,
                   .95f * strength,
                   false,
                   p.age);
      if (p.road && p.road->joined) {
        const auto read = p.road->readout ();
        const auto ask =
          read ? p.invitation (m_director, *read) : Invitation::none;
        if (water && read && read->fork) {
          const auto& fork = *read->fork;
          if (const auto cue =
                read->offer (fork.at, fork.distance, 48.f * u::m)) {
            const auto at =
              terrain::nearest_image (cue->at, lane.centre, ground.period ());
            ring (guide_point (ground, true, at),
                  1.6f * u::m,
                  true,
                  true,
                  .85f * strength);
          }
        } else if (ask == Invitation::junction) {
          const auto& fork = *read->fork;
          const auto& graph = m_signs.graph ();
          auto arms = exits (graph, generated_world ().roads (), fork);
          const auto way = [&] (PostedRoute::Exit arm) {
            const auto& edge = graph.edges[arm.edge];
            return arm.reverse ? edge.b_way : edge.a_way;
          };
          const auto right = plan (direction_value (lens.right));
          const auto across = [&] (PostedRoute::Exit arm) {
            return dot (plan_value (way (arm)), right);
          };
          std::ranges::sort (arms, {}, across);
          const auto pitch = std::min (
            205.f * u::pt,
            1.92f * lens.cx / float (std::max (arms.size (), std::size_t (1))));
          auto x = lens.cx - .5f * pitch * (float (arms.size ()) - 1.f);
          for (auto arm : arms) {
            const auto& edge = graph.edges[arm.edge];
            const auto at =
              (arm.reverse ? edge.leg.to : edge.leg.from) +
              along (way (arm), std::min (10.f * u::m, .6f * edge.length));
            const auto side = across (arm);
            chip (x,
                  pitch - 6.f * u::pt,
                  arm.place ? m_sign_names[*arm.place] : "Road",
                  at,
                  fork.distance,
                  arm,
                  arm == *fork.exit,
                  side < -.36f  ? -1
                  : side > .36f ? 1
                                : 0,
                  1.f * opacity[one]);
            x += pitch;
          }
        } else if (ask == Invitation::stop) {
          const auto& stop = p.stops.front ();
          const auto& turnoff = stop.turnoff;
          const auto ahead = turnoff.station - read->station;
          const auto title =
            m_route_place_names[turnoff.place] + "   " +
            std::to_string (int (std::ceil (meters_value (ahead) / 5)) * 5) +
            " m";
          const auto fade = smoothstep (0.f, 12.f, meters_value (ahead));
          chip (lens.cx,
                1.8f * lens.cx,
                title,
                stop.park,
                turnoff.station,
                {},
                false,
                0,
                fade * opacity[one]);
        }
      }
      if (lane.end > 1.9f * u::m) {
        // The steering target can hide under the roll bar at a low
        // angle. Slide the chevrons up the lane as the camera comes in.
        const auto zoom = session ().orbit_zoom.numerical_value_in (one);
        const auto tight = 1.f - smoothstep (.66f, .98f, zoom);
        const auto reach =
          std::max (6.f * u::m, length (lane.aim - lane.centre));
        const auto look = std::min (lane.end, reach + 6.f * u::m * tight);
        const auto tip = lane.ahead (look);
        const auto tangent = tip - lane.ahead (look - 1.5f * u::m);
        if (length (tangent) > .1f * u::m)
          arrows (tip, direction_of (tangent), .9f * strength);
      }
    }
    // A cabin route ends on the planks, sometimes a whole storey above
    // the heightfield. Mark only the leg the walker has committed to.
    if (going && !examining) {
      const auto from = session ().subject_position ();
      const auto end = terrain::nearest_image (
        m_places.sauna->world (*room.destination), from, ground.period ());
      const auto distance = length (plan (end) - plan (from));
      if (distance > .16f * u::m) {
        const auto alpha = smoothstep (.16f, .48f, meters_value (distance));
        const auto phase =
          scalar_value (fmod (p.age, .54f * u::s) / (.54f * u::s));
        const auto radius = (.135f + .022f * phase) * u::m;
        ring (end, radius, true, true, .84f * alpha * opacity[one]);
        const auto trail = end - from;
        const auto sample = [&] (meters_t behind) {
          return lens.project (end - trail * scalar_value (behind / distance));
        };
        // Distance measured back from the waypoint keeps the stepping
        // marks level when the walker brakes or turns in place.
        for (auto lag = (.55f - phase * .275f) * u::m;
             lag + .28f * u::m < distance;
             lag += .275f * u::m) {
          const auto tail = sample (lag + .044f * u::m);
          const auto front = sample (lag);
          if (!tail || !front)
            continue;
          const auto a = points_value (tail->first);
          const auto b = points_value (tail->second);
          const auto x = points_value (front->first);
          const auto y = points_value (front->second);
          const auto amount =
            smoothstep (.23f, .58f, meters_value (lag)) *
            smoothstep (.29f, .76f, meters_value (distance - lag));
          curves.add_glow (a,
                           b,
                           (a + x) * .5f,
                           (b + y) * .5f,
                           x,
                           y,
                           .74f,
                           1.32f,
                           cream,
                           .92f * amount,
                           amber,
                           .52f * amount,
                           3.8f);
        }
      }
    }
    if (held && p.lead && p.target)
      ring (p.target->at, .43f * u::m, true);
    const auto goal = p.destination ();
    const auto confirmed = !p.path.empty () && !p.search.pending ();
    const auto free_walk = p.target && !p.target->item && !p.target->fixture &&
                           !p.look_ahead && !room.under_roof;
    if ((riding || held || free_walk) && goal) {
      // The moving dots reveal the first bend of the planned route, so
      // sweeping past a tree lets the rider see which side was chosen.
      const auto start = plan (session ().subject_position ());
      auto from = start;
      const auto phase = fmod (p.age, .58f * u::s) / (.58f * u::s);
      meters_t carry = (.8f + scalar_value (phase)) * u::m;
      const auto end = confirmed ? p.path.front () : *goal;
      preview_route (p, start, end);
      const auto rest = footing (end) + .3f * u::m;
      const bool testing = !confirmed;
      for (const auto to : p.preview) {
        const auto v = to - from;
        const auto length_on_ground = length (v);
        if (length_on_ground < .01f * u::m)
          continue;
        const auto direction = direction_of (v);
        for (; carry < length_on_ground; carry += 1.f * u::m) {
          const auto pt = from + along (direction, carry);
          if (length (pt - start) < 1.8f * u::m ||
              length (pt - p.preview.back ()) < rest)
            continue;
          if (const auto dot = lens.project (ground.on_ground (pt))) {
            const auto tail = pt - along (direction, .094f * u::m);
            if (const auto a = lens.project (ground.on_ground (tail))) {
              const auto x0 = points_value (a->first);
              const auto y0 = points_value (a->second);
              const auto x1 = points_value (dot->first);
              const auto y1 = points_value (dot->second);
              const auto fade = testing ? .65f : held ? .96f : .81f;
              const auto ink = testing ? cream : amber;
              curves.add_glow (x0,
                               y0,
                               .5f * (x0 + x1),
                               .5f * (y0 + y1),
                               x1,
                               y1,
                               .84f,
                               1.79f,
                               shadow,
                               .58f * fade,
                               shadow,
                               .22f * fade,
                               1.6f);
              curves.add_glow (x0,
                               y0,
                               .5f * (x0 + x1),
                               .5f * (y0 + y1),
                               x1,
                               y1,
                               .31f,
                               testing ? .84f : 1.22f,
                               ink,
                               fade,
                               ink,
                               .51f * fade,
                               4.f);
            }
          }
        }
        carry -= length_on_ground;
        from = to;
      }
    } else
      p.preview_time.reset ();
    // A world-sized ring disappears on a distant hillside. Keep the
    // cursor and destination legible there, even between local legs.
    const auto mark_radius = [&] (position_t at, meters_t radius) {
      const auto range = (at - camera.position).magnitude ();
      return std::max (radius, scalar_value (6.f * u::pt / lens.focal) * range);
    };
    if (held && hit) {
      const auto at = p.preview_time && !room.under_roof
                        ? ground.on_ground (p.preview.back ())
                        : hit->at;
      ring (at, mark_radius (at, footing (at)), confirmed);
      pin (at, confirmed);
    } else if (goal && p.search.pending ()) {
      ring (*goal, mark_radius (*goal, .36f * u::m), false);
    } else if (goal) {
      const auto size =
        riding ? footing (*goal) : (p.fast ? .64f : .46f) * u::m;
      ring (*goal, mark_radius (*goal, size), true);
      constexpr auto pulse = .38f * u::s;
      const auto age = p.age - p.last_click;
      if (age < pulse) {
        const auto t = scalar_value (age / pulse);
        ring (*goal,
              .2f * u::m + age * (2.8f * u::m / u::s),
              true,
              false,
              (1.f - smoothstep (.42f, 1.f, t)) * opacity[one]);
      }
    }
    if (!examining && !held && !room.under_roof && m_scan.pick (p.x, p.y)) {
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
    const auto caption = [&] (points_t x,
                              points_t y,
                              points_t width,
                              const std::string& title,
                              DisplayColor ink) {
      const auto box = ui.hud.callout (
        x, y, width, 2.f * lens.cy, title, "", examining, margin);
      const auto gap = hypot (x - p.x, y - p.y);
      ui.hud.draw_callout (curves,
                           ui.text,
                           box,
                           title,
                           "",
                           { .ink = ink,
                             .alpha = 1.f * opacity[one],
                             .pin = !cursor || gap > .49f * box.em });
    };
    if (p.gripping || grab.load != Load::none) {
      m_cursor_cue = CursorCue::drag;
      caption (
        p.x,
        p.y,
        2.f * lens.cx,
        p.gripping && !session ().carry.peer
          ? (ui.adventure_button && ui.adventure_button->contains (p.x, p.y)
               ? "Pack"
             : platform::touch_controls () || p.pad ? "Drag to bag"
                                                    : "I · Pack")
        : p.gripping                  ? "Release to put down"
        : platform::touch_controls () ? "Hold to grab"
        : p.pad                       ? "Hold A to grab"
                                      : "Left + right to grab",
        amber);
    } else if (hit && hit->ride != RideTap::go) {
      // The stop affordance belongs under the pointer. The camera may
      // put the ground hit a long way behind the driver.
      const auto name = p.age < p.exit_blocked_until ? "No room to get out"
                        : hit->ride == RideTap::get_off
                          ? machine_kind (logic ().m_doing.machine).leave
                        : p.stopping || p.braking ? "Stopping"
                                                  : "Stop here";
      caption (p.x, p.y, 2.f * lens.cx, name, amber);
    } else if (hit && hit->fixture) {
      const auto& action = *hit->fixture;
      const auto label =
        action.verb == Affordance::Verb::cook
          ? (action.refused ? "Fire catching" : fry_label (logic ()))
          : riga::label (logic ().m_riga, action, logic ().m_total_time);
      caption (p.x, p.y, 2.f * lens.cx, label, amber);
    } else if (hit && hit->in_hand) {
      using V = Affordance::Verb;
      if (hit->in_hand->verb == V::visit_riga && logic ().m_riga.in_hot_room &&
          !hit->in_hand->refused)
        caption (p.x,
                 p.y,
                 2.f * lens.cx,
                 hit->in_hand->activity == RigaAction::refill ? "Refill bucket"
                                                              : "Throw water",
                 amber);
      // The sleeper and the pan are already framed in close-up. The
      // prompt underline gives feedback without drawing across either.
      if (marked && !bite && hit->in_hand->verb != V::cook &&
          hit->in_hand->verb != V::get_up) {
        ring (hit->at,
              (hit->in_hand->verb == V::tend_line ? .29f : .38f) * u::m,
              true,
              true);
      }
    } else if (hit && hit->item) {
      const auto& item = *hit->item;
      // Hovering the vehicle itself can miss its raised scan label.
      // Keep the hover name only when the scan left a bare diamond.
      const auto* machine = std::get_if<Machine> (&item);
      const auto* tag = machine ? m_scan.mark (*machine) : nullptr;
      if (std::holds_alternative<FishingSpot> (item) ||
          std::holds_alternative<Scoop> (item)) {
        ring (hit->at, .24f * u::m, true, true);
        ring (hit->at, .43f * u::m, false, true);
      }
      // The named hover gives way to the verb when its wheel opens.
      if (!wheel.open () && (!tag || !tag->named))
        if (const auto pt = lens.project (anchor_of (hit->at, item)))
          caption (pt->first, pt->second, 2.f * lens.cx, name_of (item), amber);
    } else if (hit && !held && !bite) {
      const auto road =
        riding && !water
          ? ground.generated.road_surface ().nearest (plan (hit->at))
          : terrain::RoadSample {};
      if (p.paused && p.braking && RoadRide::selectable (road)) {
        m_cursor_cue = CursorCue::choose;
        if (const auto pt = lens.project (hit->at))
          caption (pt->first, pt->second, 2.f * lens.cx, "Resume ride", amber);
      } else if (RoadRide::selectable (road) &&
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
          m_cursor_cue = CursorCue::choose;
          const auto same = p.lead && p.road && !p.road->route &&
                            p.road->road == line->road &&
                            p.road->forward == line->forward;
          if (!same) {
            // The lane already has a travelling pair at the steering
            // target. Only preview a second pair for another choice.
            const auto entry = line->entry (net, ground.period (), here);
            const auto way = line->forward ? road.direction : -road.direction;
            lane_ribbon (curves,
                         lens,
                         ground,
                         session ().machine_body (logic ().m_doing.machine),
                         line->preview_lane (net, ground.period (), here),
                         .98f * opacity[one],
                         true,
                         p.age);
            arrows (entry + along (way, .66f * u::m), way, 1.f * opacity[one]);
          }
          if (const auto pt = lens.project (hit->at)) {
            const auto name = road.bridge ? "Cross bridge" : "Follow road";
            caption (pt->first, pt->second, 2.f * lens.cx, name, cream);
          }
        }
      } else {
        // The confirmed mark is often under a stationary mouse after a
        // click. Let that single ring carry the arrival pulse.
        const auto target = goal ? lens.project (*goal) : std::nullopt;
        const auto range =
          quantity_cast<isq::displacement> (hit->at - camera.position)
            .magnitude ();
        const auto radius =
          std::clamp (scalar_value (12.6f * u::pt / lens.focal) * range,
                      .21f * u::m,
                      1.44f * u::m);
        const auto fade =
          target ? smoothstep (6.f,
                               25.f,
                               points_value (hypot (target->first - p.x,
                                                    target->second - p.y)))
                 : 1.f;
        if (fade > .01f)
          ring (hit->at,
                mark_radius (hit->at, radius),
                false,
                room.under_roof,
                fade * opacity[one]);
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
