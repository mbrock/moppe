#include <moppe/game/navigator.hh>

#include <moppe/environment.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/heads_up.hh>
#include <moppe/game/map_vectors_ink.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/platform/input.hh>
#include <moppe/render/panels.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace moppe::game {
  namespace navigation {
    using namespace mp_units;
    using Hit = Navigator::Hit;
    using render::TextAlign;

    constexpr auto pin_title = "Pinned spot";
    constexpr auto smallest_span = 115.f * u::m;

    points_t chart_unit (ChartBox glass) {
      return std::clamp (
               scalar_value (glass.width () / (265.f * u::pt)), .76f, 1.19f) *
             u::pt;
    }

    auto corners (ChartBox box) {
      return render::CurveClip::rect (points_value (box.left),
                                      points_value (box.top),
                                      points_value (box.right),
                                      points_value (box.bottom));
    }

    MapViewTransform camera (ChartBox glass,
                             plan_position_t center,
                             plan_extent_t period,
                             meters_t span,
                             radians_t heading,
                             proportion_t tilt,
                             proportion_t anchor) {
      const auto dx = std::sin (radians_value (heading));
      const auto dz = -std::cos (radians_value (heading));
      const auto scale = glass.width () / span;
      MapViewTransform view { .center = center,
                              .period = period,
                              .span_x = span,
                              .span_z = glass.height () / scale,
                              .screen_cx = glass.x (),
                              .screen_cy =
                                glass.top + glass.height () *
                                              anchor.numerical_value_in (one),
                              .right_x = -dz * scale,
                              .right_z = dx * scale,
                              .down_x = -dx * scale,
                              .down_z = -dz * scale,
                              .scale = scale,
                              .clip = corners (glass),
                              .navigator = true };
      view.tilt (tilt.numerical_value_in (one) * .74f *
                 inclination[si::radian]);
      return view;
    }
  }

  void Navigator::clear_controls () {
    m_pace = {};
    m_maximize = m_collapse = m_follow = m_choose = m_dismiss = m_bearing = {};
    m_presented.reset ();
  }

  void Navigator::hide () {
    m_grab.reset ();
    clear_controls ();
    m_visible = m_atlas = false;
    m_bounds = m_glass = {};
    m_board.reset ();
    m_caption.reset ();
    m_page.reset ();
  }

  void Navigator::follow () {
    m_grab.reset ();
    m_center.reset ();
    m_span = {};
  }

  void Navigator::locate (plan_position_t pin) {
    m_grab.reset ();
    m_span = m_view.span_x;
    m_center = pin;
  }

  void
  Navigator::scroll (points_t x, points_t y, platform::wheel_travel_t ticks) {
    if (!m_expanded || !m_visible || !m_glass.contains (x, y))
      return;
    const auto factor = platform::wheel_zoom (ticks, .84f * scale_factor[one]);
    if (factor == 1.f * scale_factor[one])
      return;
    const auto limit = x_of (m_view.period);
    // Several wheel ticks can arrive before the next painted frame.
    const auto start = m_grab ? m_span : m_view.span_x;
    m_span = std::clamp (start * factor.numerical_value_in (one),
                         std::min (limit, navigation::smallest_span),
                         limit);
    m_grab = Grab { m_view.pick (x, y), x, y };
    m_center = m_view.center;
  }

  void Navigator::drag (points_t x, points_t y, points_t dx, points_t dy) {
    if (!m_expanded || !m_visible || !std::isfinite (points_value (x - dx)) ||
        !std::isfinite (points_value (y - dy)))
      return;
    const auto sx = std::clamp (x, m_glass.left, m_glass.right);
    const auto sy = std::clamp (y, m_glass.top, m_glass.bottom);
    if (!m_grab) {
      m_span = m_view.span_x;
      m_center = m_view.center;
      m_grab = Grab { m_view.pick (sx - dx, sy - dy), sx, sy };
    } else {
      m_grab->x = sx;
      m_grab->y = sy;
    }
  }

  Navigator::Hit Navigator::hit (points_t x, points_t y) const {
    if (m_pace.contains (x, y))
      return Hit::pace;
    if (m_collapse.contains (x, y))
      return Hit::collapse;
    if (m_maximize.contains (x, y))
      return Hit::maximize;
    if (m_follow.contains (x, y))
      return Hit::center;
    if (m_choose.contains (x, y))
      return m_board ? Hit::depart : Hit::accept;
    if (m_dismiss.contains (x, y))
      return Hit::dismiss;
    if (m_atlas && m_bounds.contains (x, y))
      return Hit::frame;
    if (!m_visible || !m_bounds.contains (x, y))
      return Hit::outside;
    if (!m_expanded && !m_board)
      return Hit::expand;
    if (m_expanded && !m_board && m_bearing.contains (x, y))
      return Hit::locate;
    if (m_glass.contains (x, y) && !m_board)
      return Hit::ground;
    return Hit::frame;
  }

  std::optional<Navigator::Pick>
  Navigator::pick (const MapSheet& sheet, points_t x, points_t y) const {
    const auto& c = m_view.clip.v;
    if (m_view.scale <= decltype (m_view.scale) {} || x < c[0] * u::pt ||
        y < c[1] * u::pt || x > c[2] * u::pt || y > c[3] * u::pt)
      return {};
    if (sheet.waypoint ()) {
      const auto p = m_view.project (*sheet.waypoint ());
      if (hypot (x - p.x, y - p.y) <= 9.f * u::pt)
        return Pick { *sheet.waypoint (), {}, true };
    }
    if (const auto* label = targets.find (x, y))
      return Pick { label->at.point_for (
                      terrain::world_plan_origin, m_view.center, m_view.period),
                    label->name };
    return Pick { m_view.pick (x, y), {} };
  }

  bool Navigator::offers (const Sheet& page, int choice) const {
    return page && m_page.lock () == page && m_index == choice && m_board &&
           page->preview (choice) == m_board;
  }

  bool Navigator::frame (const Frame& f, plan_extent_t period) {
    using namespace navigation;
    const auto w = f.width, h = f.height;
    const auto board = f.page ? f.page->preview (f.choice) : nullptr;
    const auto limit = std::min (x_of (period), z_of (period));
    if (w < 170.f * u::pt || h < 190.f * u::pt || limit <= meters_t {} ||
        (f.page && !board)) {
      hide ();
      return false;
    }
    const auto dt = std::clamp (f.dt, seconds_t {}, .10f * u::s);
    const auto ease =
      smoothing_alpha (12.f / u::s, dt).numerical_value_in (one);
    const bool starting = !m_visible && !m_atlas;
    const auto opening = f.expanded || board;
    if (opening)
      m_unfold += (1.f * proportion[one] - m_unfold) * ease;
    else {
      m_unfold *= 1.f - ease;
      follow ();
    }
    if (!f.driving && !opening && m_unfold < .02f * proportion[one]) {
      hide ();
      return false;
    }
    const auto t = m_unfold.numerical_value_in (one);
    m_visible = true;
    m_expanded = f.expanded;
    m_atlas = false;
    // A sign's text belongs to a posted route and a question (the
    // same road reads differently on foot). A pin can be a live walk.
    if (!board || board != m_board || m_page.lock () != f.page)
      m_caption.reset ();
    m_page = f.page;
    m_index = f.choice;
    const auto had_board = bool (m_board);
    m_board = board;
    clear_controls ();

    // The corner grows inward. Keep the centre of the road clear,
    // including on small laptops and beside the touch controls.
    const auto pad = std::clamp (.025f * h, 8.f * u::pt, 22.f * u::pt);
    const auto small = std::min ({ .30f * w, .39f * h, 235.f * u::pt });
    const auto big = std::min ({ .39f * w, .65f * h, 480.f * u::pt });
    const auto portrait = h > w;
    const auto large = portrait ? std::min (w - 2 * pad, .48f * h) : big;
    const auto width = small + t * (large - small);
    const auto height = (.73f + .11f * t) * width;
    const auto bottom = f.touch ? pad + height + 12.f * u::pt : h - pad;
    const auto left = f.diagnostics && !f.touch ? w - width - pad : pad;
    m_bounds = { left, bottom - height, left + width, bottom };
    if (board) {
      const auto width = portrait
                           ? std::min (.89f * w, .64f * h)
                           : std::min ({ .407f * w, .73f * h, 512.f * u::pt });
      const auto height = portrait ? std::min (.31f * h, .78f * width)
                                   : std::min (.81f * h, .97f * width);
      const auto cx = portrait ? .5f * w : .248f * w;
      const auto floor = portrait ? .972f * h : .50f * h + .5f * height;
      m_bounds = { cx - .5f * width, floor - height, cx + .5f * width, floor };
    }
    const auto frame =
      m_bounds.width () < 220.f * u::pt ? 3.f * u::pt : 4.f * u::pt;
    m_glass = m_bounds.inset (frame);
    if (board || (draft && f.expanded))
      m_glass.bottom -=
        std::clamp (.25f * m_glass.height (), 45.f * u::pt, 76.f * u::pt);
    if (m_glass.width () < 50.f * u::pt || m_glass.height () < 40.f * u::pt) {
      hide ();
      return false;
    }

    const auto pace = smoothstep (1.f, 22.f, speed_value (f.speed));
    const auto ordinary = (f.driving ? 165.f + 112.f * pace : 315.f) * u::m;
    auto span = ordinary + (895.f * u::m - ordinary) * t;
    auto center = f.here;
    const auto aim = plan_value (f.ahead);
    const auto course =
      f.driving ? std::atan2 (aim.x (), -aim.z ()) * u::rad : radians_t {};
    if (!m_center || board) {
      const auto yaw = board ? radians_t {} : course;
      const auto delta = std::remainder (radians_value (yaw - m_yaw),
                                         2.f * std::numbers::pi_v<float>);
      m_yaw =
        starting || board || had_board ? yaw : m_yaw + delta * ease * u::rad;
    }
    if (m_center) {
      center = *m_center;
      span = m_span;
    }
    // At village scale a 50 m path can hide entirely beneath the
    // player and the pin. Fit it like a posted road until a hand takes
    // over the map, keeping the on-foot view free to pan and zoom.
    const auto walk = f.expanded && draft && !m_center ? draft->walk : nullptr;
    const auto& preview = board ? board : walk;
    if (preview && !preview->line.points.empty ()) {
      const auto& line = preview->line.points;
      auto box = preview->bounds ();
      box.include (terrain::nearest_image (f.here, line.front (), period));
      box.include (
        terrain::nearest_image (preview->place, line.back (), period));
      const auto aspect = scalar_value (m_glass.width () / m_glass.height ());
      const auto target = box.middle ();
      span = std::max ({ board ? 215.f * u::m : 145.f * u::m,
                         1.28f * (box.right - box.left),
                         1.42f * aspect * (box.bottom - box.top) });
      // Open on the junction, then fit the chosen road. Interpolate
      // scale in octaves, so a change from 300 m to 15 km stays legible.
      const bool moving =
        had_board || (!board && !starting && m_view.span_x > meters_t {});
      const auto before = moving ? m_view.center : f.here;
      const auto distance = terrain::torus_offset (before, target, period);
      center = before + distance * ease;
      const auto start = moving ? m_view.span_x : ordinary;
      span = start * std::pow (scalar_value (span / start), ease);
    }
    span = std::clamp (span, std::min (limit, smallest_span), limit);
    const auto tilt =
      board ? 0.f
            : (f.driving ? 1.f : .53f) * (1.f - .38f * t) *
                (1.f - smoothstep (900.f, 3100.f, meters_value (span)));
    const auto anchor = !board && f.driving ? .705f - .135f * t : .5f;
    m_view = camera (m_glass,
                     center,
                     period,
                     span,
                     m_yaw,
                     tilt * proportion[one],
                     anchor * proportion[one]);
    // Place the anchor on the new survey plane first. This centres
    // the next relief patch correctly even across large scale changes.
    if (board)
      m_grab.reset ();
    if (m_grab) {
      m_view.center_on (m_grab->at, m_grab->x, m_grab->y);
      m_center = m_view.center;
      if (m_view.focus <= meters_t {})
        m_grab.reset ();
    }
    return true;
  }

  void Navigator::relief (const HudWorld& w) {
    if (m_view.focus <= meters_t {})
      return;
    m_relief.update (w.world.surface (),
                     w.world.water_view (),
                     w.ground.world.water_level,
                     m_view.center,
                     m_view.reach (),
                     m_view.period);
    m_view.relief = m_relief.patch;
    if (m_grab) {
      m_view.center_on (m_grab->at, m_grab->x, m_grab->y);
      m_center = m_view.center;
      m_grab.reset ();
    } else {
      m_view.origin_level = m_relief.patch->level (m_view.center);
    }
  }

  namespace navigation {
    constexpr DisplayColor tar { .045f, .117f, .137f };
    constexpr DisplayColor night { .014f, .054f, .061f };
    constexpr DisplayColor sea { .085f, .216f, .222f };
    constexpr DisplayColor gold { 1.f, .728f, .294f };
    constexpr DisplayColor brass { .887f, .716f, .437f };
    constexpr DisplayColor paper { 1.f, .979f, .898f };
    constexpr DisplayColor pale { .81f, .876f, .82f };
    constexpr DisplayColor red { .857f, .233f, .134f };

    std::string distance (meters_t d) {
      char buffer[48];
      const auto m = meters_value (d);
      if (m >= 1000.f)
        std::snprintf (buffer, sizeof buffer, "%.1f km", m / 1000.f);
      else
        std::snprintf (buffer, sizeof buffer, "%d m", int (std::lround (m)));
      return buffer;
    }

    // Only the surveyed forks in a chosen journey get a direction.
    // The warm stripe itself handles ordinary bends and free cruising.
    struct TurnBadge {
      ChartBox box;
      PostedRoute::Turn turn;
      meters_t distance;
      std::string_view name;
      terrain::PlaceKind kind;
      bool icons;
    };
    std::optional<TurnBadge> turn_badge (ChartBox glass,
                                         const Navigator::Frame& f) {
      if (!f.ride || !f.ride->joined ||
          f.ride_state != Navigator::RideState::normal)
        return {};
      const auto read = f.ride->readout ();
      if (!read || !read->fork)
        return {};
      const auto& fork = *read->fork;
      constexpr auto announce = 500.f * u::m;
      const auto cue = read->offer (fork.at, fork.distance, announce);
      if (!cue)
        return {};
      using Kind = terrain::PlaceKind;
      auto kind = Kind::Waypoint;
      std::string_view name;
      if (f.survey && fork.exit && fork.exit->place) {
        const auto i = *fork.exit->place;
        const auto& world = f.survey->world;
        const auto& places = world.roads ().places;
        name = f.survey->place_names[i];
        if (i >= places.size ())
          kind = world.route_graph ().places[i - places.size ()].kind;
        else {
          using Road = terrain::RoadPlace::Kind;
          switch (places[i].kind) {
          case Road::Trailhead:
            kind = Kind::Trailhead;
            break;
          case Road::Sanctuary:
            kind = Kind::Sanctuary;
            break;
          case Road::Landing:
            kind = Kind::Harbor;
            break;
          case Road::LakeOutlet:
            kind = Kind::LakeOutlet;
            break;
          }
        }
      }
      const auto pt =
        std::clamp (
          scalar_value (glass.width () / (223.f * u::pt)), .83f, 1.16f) *
        u::pt;
      const bool icons =
        glass.width () < 150.f * pt || environment ("MOPPE_GUIDANCE_ICONS");
      const auto width =
        icons ? 78.f * pt : std::min (glass.width (), 218.f * pt);
      const auto top = f.touch ? glass.bottom + 10.f * u::pt
                               : glass.top - 10.f * u::pt - 44.f * pt;
      const auto x = glass.x () - width / 2.f;
      return TurnBadge { { x, top, x + width, top + 44.f * pt },
                         fork.turn,
                         cue->ahead,
                         name,
                         kind,
                         icons };
    }

    void draw_turn (render::CurveList& curves, const TurnBadge& turn) {
      const auto& box = turn.box;
      const auto unit = points_value (box.height ()) / 26.f;
      const auto x = points_value (box.left);
      const auto y = points_value (box.y ());
      curves.add_line (x + 13.f * unit,
                       y,
                       points_value (box.right) - 13.f * unit,
                       y,
                       13.f * unit,
                       tar,
                       .97f,
                       {},
                       0,
                       0,
                       0,
                       brass,
                       .83f,
                       .8f * unit);
      const auto sign = turn.turn == PostedRoute::Turn::left ? -1.f : 1.f;
      const auto u = [&] (float d) { return x + (14.f + d * sign) * unit; };
      const auto v = [&] (float d) { return y + d * unit; };
      const auto weight = 1.56f * unit;
      if (turn.turn == PostedRoute::Turn::straight) {
        curves.add_line (u (0), v (6), u (0), v (-6), weight, gold, 1.f);
        for (int side : { -1, 1 })
          curves.add_line (
            u (0), v (-6), u (side * 4), v (-2), weight, gold, 1.f);
        return;
      }
      curves.add_quadratic (u (-4),
                            v (6),
                            u (-4),
                            v (-3),
                            u (1),
                            v (-3),
                            weight,
                            weight,
                            gold,
                            1.f);
      curves.add_line (u (1), v (-3), u (6), v (-3), weight, gold, 1.f);
      for (int side : { -1, 1 })
        curves.add_line (
          u (6), v (-3), u (2), v (-3 + side * 4), weight, gold, 1.f);
    }

    // The dot is geographical. If the destination is beyond the glass,
    // a tapered red notch on the rim points towards it instead.
    MapPixel inside_rim (ChartBox safe, MapPixel player, MapPixel pin) {
      const auto dx = pin.x - player.x, dy = pin.y - player.y;
      auto t = 1.f;
      const auto meet = [&] (points_t distance, points_t axis) {
        if (abs (axis) > .01f * u::pt)
          t = std::min (t, scalar_value (distance / axis));
      };
      meet ((dx < points_t {} ? safe.left : safe.right) - player.x, dx);
      meet ((dy < points_t {} ? safe.top : safe.bottom) - player.y, dy);
      auto x = std::clamp (player.x + t * dx, safe.left, safe.right);
      auto y = std::clamp (player.y + t * dy, safe.top, safe.bottom);
      return { x, y };
    }

    // A rim mark may adjoin the compass or another button. Try the
    // closest free spot beside any of them, without moving into the next.
    std::optional<MapPixel> clear_rim (ChartBox safe,
                                       MapPixel at,
                                       std::span<const ChartBox> occupied,
                                       points_t radius) {
      std::optional<MapPixel> best;
      auto nearest = safe.width () + safe.height ();
      auto try_at = [&] (points_t x, points_t y) {
        if (!safe.contains (x, y))
          return;
        const auto gap = hypot (x - at.x, y - at.y);
        if (gap >= nearest)
          return;
        for (const auto& box : occupied)
          if (box.inset (-radius).contains (x, y))
            return;
        nearest = gap;
        best = MapPixel { x, y };
      };
      try_at (at.x, at.y);
      if (!best)
        for (const auto& box : occupied) {
          const auto out = box.inset (-radius - 1.f * u::pt);
          try_at (at.x, out.top);
          try_at (at.x, out.bottom);
          try_at (out.left, at.y);
          try_at (out.right, at.y);
        }
      return best;
    }

    ChartBox bearing (render::CurveList& curves,
                      ChartBox glass,
                      MapPixel player,
                      MapPixel pin,
                      points_t pt,
                      int controls,
                      bool caption) {
      auto safe = glass.inset (9.f * pt);
      if (caption)
        safe.bottom -= 22.f * pt;
      if (safe.height () <= 0.f * u::pt)
        return {};
      if (!safe.contains (player.x, player.y))
        player = { safe.x (), safe.y () };
      const auto dx = pin.x - player.x, dy = pin.y - player.y;
      const auto range = hypot (dx, dy);
      if (range < 13.f * pt)
        return {};
      auto pixel = inside_rim (safe, player, pin);
      auto x = pixel.x, y = pixel.y;
      // Dodge the compass and controls. Only this direction cue
      // can move, never the pin itself.
      if (x < glass.left + 38.f * pt && y < glass.top + 38.f * pt)
        y = glass.top + 39.f * pt;
      if (controls && x > glass.right - 38.f * pt &&
          y < glass.top + (7.f + 31.f * controls) * pt)
        x = glass.right - 39.f * pt;
      if (hypot (x - player.x, y - player.y) < 15.f * pt)
        x = player.x + (dx < points_t {} ? -16.f : 16.f) * pt;
      if (!safe.contains (x, y))
        return {};
      const auto unit = points_value (pt);
      const auto fx = scalar_value (dx / range) * unit;
      const auto fy = scalar_value (dy / range) * unit;
      const auto cx = points_value (x), cy = points_value (y);
      for (int side : { -1, 1 })
        curves.add_quadratic (cx - 3.2f * fx - side * 6.f * fy,
                              cy - 3.2f * fy + side * 6.f * fx,
                              cx + 2.6f * fx - side * 2.2f * fy,
                              cy + 2.6f * fy + side * 2.2f * fx,
                              cx + 3.2f * fx,
                              cy + 3.2f * fy,
                              .86f * unit,
                              2.5f * unit,
                              red,
                              1.f,
                              corners (glass),
                              0,
                              0,
                              0,
                              paper,
                              1.f,
                              1.65f * unit);
      return ChartBox::around (x, y, 10.f * pt);
    }

    // Display-point primitives. Use a single fan around the edge so
    // translucent enamel never darkens where two pieces join.
    struct Pen {
      render::DrawList& dl;
      void vertex (points_t x, points_t y) const {
        dl.vertex (points_value (x), points_value (y));
      }
      void line (points_t x,
                 points_t y,
                 points_t a,
                 points_t b,
                 points_t width,
                 DisplayColor col) const {
        dl.color (col);
        dl.line (points_value (x),
                 points_value (y),
                 points_value (a),
                 points_value (b),
                 points_value (width));
      }
      void pill (ChartBox box,
                 points_t radius,
                 DisplayColor col,
                 opacity_t alpha = 1.f * opacity[one]) const {
        dl.color (col, alpha.numerical_value_in (one));
        render::ui::rounded (dl, box, radius);
      }
      void disk (points_t x,
                 points_t y,
                 points_t r,
                 DisplayColor col,
                 opacity_t alpha = 1.f * opacity[one]) const {
        dl.color (col, alpha.numerical_value_in (one));
        render::ui::disc (dl, x, y, r);
      }
      void frame (ChartBox bounds) const {
        auto shadow = bounds;
        shadow.top += 4.f * u::pt;
        shadow.bottom += 4.f * u::pt;
        for (int i = 6; i > 0; --i)
          pill (shadow.inset (-1.6f * i * u::pt),
                (6.f + i) * u::pt,
                night,
                .066f * opacity[one]);
        pill (bounds.inset (-1.1f * u::pt),
              6.3f * u::pt,
              night,
              .86f * opacity[one]);
        pill (bounds, 5.f * u::pt, brass, .94f * opacity[one]);
        pill (bounds.inset (.8f * u::pt), 4.6f * u::pt, tar);
      }

      void arrow (points_t x,
                  points_t y,
                  points_t r,
                  radians_t yaw,
                  DisplayColor fill,
                  DisplayColor edge) const {
        const auto sn = std::sin (radians_value (yaw));
        const auto cs = std::cos (radians_value (yaw));
        const auto shape = [&] (points_t a, DisplayColor c) {
          const auto v = [&] (float u, float w) {
            vertex (x + a * (u * cs - w * sn), y + a * (w * cs + u * sn));
          };
          dl.color (c);
          dl.begin (render::Prim::Triangles);
          for (int side : { -1, 1 }) {
            v (0.f, -1.03f);
            v (.68f * side, .71f);
            v (0.f, .42f);
          }
          dl.end ();
        };
        shape (r + 3.1f * u::pt, edge);
        shape (r, fill);
      }

      void corners (ChartBox b, bool inward) const {
        pill (b, 5.f * u::pt, tar, .94f * opacity[one]);
        for (int s : { -1, 1 }) {
          const auto d = s * (inward ? 2.f : 6.f) * u::pt;
          const auto length = s * (inward ? 5.f : -5.f) * u::pt;
          const auto x = b.x () + d, y = b.y () - d;
          line (x, y, x + length, y, 1.8f * u::pt, paper);
          line (x, y - .85f * u::pt, x, y - length, 1.8f * u::pt, paper);
        }
      }
    };

    struct Type {
      render::TextList& text;
      const render::Font& font;
      render::TextStyle style (points_t size, DisplayColor c) const {
        return render::ui::make_style (size, c);
      }
      points_t width (std::string_view word, points_t size) const {
        return font.measure (word, style (size, paper)) * u::pt;
      }
      void label (points_t x,
                  points_t y,
                  std::string_view word,
                  points_t size,
                  DisplayColor c,
                  points_t limit,
                  TextAlign align = TextAlign::Center) const {
        if (word.empty () || limit <= points_t {})
          return;
        auto s = style (size, c);
        const auto length = font.measure (word, s);
        if (length > points_value (limit))
          s.size *= points_value (limit) / length;
        font.draw (text,
                   points_value (x),
                   points_value (y) + .5f * font.cap_height (s.size),
                   word,
                   s,
                   align);
      }
    };
  }

  void Navigator::backdrop (render::DrawList& dl, const MapSheet& sheet) const {
    const render::ui::Overlay overlay (dl);
    navigation::Pen { dl }.frame (m_bounds);
    sheet.draw_ground (dl, m_view);
  }

  void Navigator::ink (render::CurveList& curves,
                       const MapSheet& sheet,
                       const Frame& frame,
                       MapPen& pen) {
    const auto route = m_board ? m_board
                       : draft && draft->vehicle && m_expanded
                         ? draft->plan.route
                       : frame.ride && frame.ride->route ? frame.ride->route
                                                         : sheet.route ();
    if (route)
      pen.route (curves, m_view, *route);
    if (frame.lead && !m_board && (!draft || !m_expanded) && !route) {
      const auto& lane = frame.lead->guide;
      std::array<map_vec::ScreenPt, RoadGuide::capacity> path;
      auto points = std::span (path).first (lane.count);
      for (std::size_t i = 0; i < lane.count; ++i) {
        const auto p = m_view.project (lane.at[i]);
        points[i] = { p.x, p.y, 1.95f * u::pt };
      }
      if (points.size () > 1) {
        map_vec::emit_spline_curves (curves,
                                     points,
                                     false,
                                     navigation::tar,
                                     .94f * opacity[one],
                                     m_view.clip,
                                     1.13f * u::pt);
        map_vec::emit_spline_curves (curves,
                                     points,
                                     false,
                                     navigation::gold,
                                     1.f * opacity[one],
                                     m_view.clip);
      }
    }
    const auto caption = !m_board && (!draft || !m_expanded);
    const auto turn =
      caption ? navigation::turn_badge (m_glass, frame) : std::nullopt;
    const auto pinned = m_board               ? std::optional { m_board->place }
                        : draft && m_expanded ? std::optional { draft->at }
                                              : sheet.waypoint ();
    m_bearing = {};
    if (pinned) {
      using namespace navigation;
      const auto pin = m_view.project (*pinned);
      const auto pt = chart_unit (m_glass);
      if (m_glass.contains (pin.x, pin.y)) {
        const auto x = points_value (pin.x), y = points_value (pin.y);
        const auto u = points_value (pt);
        // Keep the tip on the survey coordinate, even as the rider
        // turns. The red head folds down to a dot at the top edge.
        const auto b =
          std::max (points_value (m_glass.top) + 1.5f * u, y - 5.f * u);
        curves.add_line (x, y, x, b, 1.3f * u, tar, 1.f, m_view.clip);
        curves.add_line (x,
                         b,
                         x,
                         b,
                         6.f * u,
                         red,
                         1.f,
                         m_view.clip,
                         0,
                         0,
                         0,
                         paper,
                         1.f,
                         1.55f * u);
        curves.add_line (x, b, x, b, 2.f * u, paper, 1.f, m_view.clip);
      } else {
        const auto rows = m_board ? 0 : m_center ? 3 : frame.expanded ? 2 : 1;
        m_bearing = bearing (
          curves, m_glass, m_view.project (frame.here), pin, pt, rows, caption);
      }
    }
    if (turn)
      navigation::draw_turn (curves, *turn);
  }

  void Navigator::actions (render::DrawList& dl,
                           render::TextList& text,
                           const render::Font& font,
                           ChartBox space,
                           plan_position_t here,
                           const PostedRoute* board,
                           bool riding) {
    using namespace navigation;
    const auto walk = !board && draft && draft->walk;
    const auto* route = board   ? board
                        : walk  ? draft->walk.get ()
                        : draft ? draft->plan.route.get ()
                                : nullptr;
    if (!board && !draft)
      return;
    if (!board)
      m_presented = draft;
    Pen pen { dl };
    Type type { text, font };
    const auto pt =
      std::clamp (std::min (scalar_value (space.height () / (64.f * u::pt)),
                            scalar_value (space.width () / (265.f * u::pt))),
                  .65f,
                  1.22f) *
      u::pt;
    const auto can_ride = riding && route && route->rideable ();
    if (!m_caption) {
      const auto response = !board && can_ride &&
                            draft->vehicle == Machine::fire_truck &&
                            draft->name == MapSheet::Mark::wildfire_name;
      auto title = response               ? std::string ("Drive to the fire")
                   : walk                 ? route->walk_label ()
                   : can_ride             ? route->ride_label ()
                   : board                ? "Mark " + board->name + " on map"
                   : draft->name.empty () ? pin_title
                                          : draft->name;
      auto detail = [&] () -> std::string {
        if (walk) {
          const auto entry = route->join_trail (here, m_view.period);
          return distance (entry ? entry->remaining : route->distance) +
                 " on foot";
        }
        if (!board && !riding)
          return "Get on a bike or in a car to ride";
        if (!board && !route)
          return draft->plan.explanation ();
        if (!riding)
          return route->rideable () ? "On foot  /  Get on a bike to ride"
                                    : route->length_label () + " on foot";
        if (!route->rideable ())
          return route->surface () + "  /  No connecting road";
        if (response)
          return distance (route->distance) + " by road  /  " +
                 distance (route->walk) + " to the fire";
        return route->length_label () + "  /  " + route->last_stretch ();
      }();
      m_caption.emplace (std::move (title), std::move (detail));
    }
    const auto& [title, detail] = *m_caption;
    const auto action = board || can_ride || walk;
    const auto edge = space.right - (board ? 0.f : 34.f) * pt;
    const auto width = edge - space.left;
    type.label (space.left + .5f * width,
                space.top + 11.5f * pt,
                detail,
                11.8f * pt,
                pale,
                width - 10.f * pt);
    ChartBox button { space.left + 3.f * pt,
                      space.top + 22.f * pt,
                      edge - 3.f * pt,
                      space.bottom - 3.f * pt };
    if (action) {
      // The whole caption belongs to this route. Keep the adjacent
      // dismiss button separate even on a short phone screen.
      m_choose =
        platform::touch_controls ()
          ? ChartBox { button.left, space.top, button.right, space.bottom }
          : button;
      pen.pill (button, 4.f * pt, can_ride || walk ? gold : paper);
      const auto x = button.right - 15.f * pt, y = button.y ();
      for (int sign : { -1, 1 })
        pen.line (
          x - 2.f * pt, y + sign * 5.f * pt, x + 3.f * pt, y, 2.f * pt, tar);
      type.label (button.x () - 3.f * pt,
                  y,
                  title,
                  15.2f * pt,
                  tar,
                  button.width () - 39.f * pt);
    } else {
      type.label (button.x (),
                  button.y (),
                  title,
                  14.f * pt,
                  paper,
                  button.width () - 8.f * pt);
    }
    if (!board) {
      m_dismiss =
        ChartBox::around (space.right - 16.f * pt, space.y (), 15.f * pt);
      pen.pill (m_dismiss, 4.f * pt, sea);
      for (const int s : { -1, 1 }) {
        const auto x = m_dismiss.x (), y = m_dismiss.y ();
        pen.line (x - 5.f * pt,
                  y - s * 5.f * pt,
                  x + 5.f * pt,
                  y + s * 5.f * pt,
                  1.4f * pt,
                  paper);
      }
    }
  }

  void Navigator::atlas (render::DrawList& dl,
                         render::TextList& text,
                         const render::Font& font,
                         const MapViewTransform& view,
                         plan_position_t here,
                         bool searching) {
    using namespace navigation;
    hide ();
    m_atlas = true;
    if (searching)
      return;
    const render::ui::Overlay overlay (dl);
    m_view = view;
    const auto& c = view.clip.v;
    const auto left = c[0] * u::pt, top = c[1] * u::pt;
    const auto right = c[2] * u::pt, bottom = c[3] * u::pt;
    m_collapse =
      ChartBox::around (left + 19.f * u::pt, top + 19.f * u::pt, 14.f * u::pt);
    Pen pen { dl };
    pen.corners (m_collapse, true);
    if (draft) {
      // Slip the ticket beside the map whenever there is room. On
      // narrow screens keep it inside, opposite the selected pin.
      const bool beside = left >= 253.f * u::pt;
      const auto width = beside
                           ? std::min (318.f * u::pt, left - 54.f * u::pt)
                           : std::min (318.f * u::pt, .94f * (right - left));
      const auto h = std::clamp (.22f * width, 48.f * u::pt, 70.f * u::pt);
      const auto x =
        beside ? right + 36.f * u::pt : view.screen_cx - .5f * width;
      const auto y = beside ? .5f * (top + bottom - h)
                     : view.project (draft->at).y >= bottom - h - 28.f * u::pt
                       ? top + 39.f * u::pt
                       : bottom - h - 12.f * u::pt;
      m_bounds = { x, y, x + width, y + h };
      pen.frame (m_bounds);
      actions (dl,
               text,
               font,
               m_bounds.inset (3.f * u::pt),
               here,
               nullptr,
               draft->vehicle.has_value ());
    }
  }

  void Navigator::overlay (render::DrawList& dl,
                           render::TextList& text,
                           const render::Font& font,
                           const MapSheet& sheet,
                           const Frame& f,
                           std::span<const MapSheet::Mark> marks) {
    using namespace navigation;
    const render::ui::Overlay overlay (dl);
    Pen pen { dl };
    Type type { text, font };
    const auto g = m_glass;
    const auto small = g.width () < 220.f * u::pt;
    const auto pt = chart_unit (g);
    const auto player = m_view.project (f.here);
    const auto pinned = m_board               ? std::optional { m_board->place }
                        : draft && m_expanded ? std::optional { draft->at }
                                              : sheet.waypoint ();
    const auto pin =
      pinned ? std::optional { m_view.project (*pinned) } : std::nullopt;
    // Rider, bearing or pin, north, and three controls. Up to
    // five names or badges, including those without room for a label.
    constexpr int max_names = 5;
    std::array<ChartBox, 6 + max_names + 1> occupied;
    std::size_t placed = 0;
    const auto occupy = [&] (ChartBox box) { occupied.at (placed++) = box; };
    occupy (ChartBox::around (player.x, player.y, 13.f * pt));
    if (m_bearing.width () > points_t {})
      occupy (m_bearing);
    else if (pin)
      occupy (ChartBox::around (pin->x, pin->y, 12.f * pt));
    const auto turn =
      !m_board && (!draft || !m_expanded) ? turn_badge (g, f) : std::nullopt;
    if (turn) {
      const auto& box = turn->box;
      const auto unit = box.height () / 44.f;
      const auto x = box.right - 21.f * unit, y = box.y ();
      pen.disk (x, y, 12.f * unit, paper);
      using Kind = terrain::PlaceKind;
      auto kind = turn->kind;
      if (kind == Kind::Beach || kind == Kind::LakeOutlet)
        kind = Kind::Waterfall;
      if (kind == Kind::Summit || kind == Kind::Sanctuary) {
        for (int side : { -1, 1 })
          pen.line (x,
                    y - 7.f * unit,
                    x + side * 7.f * unit,
                    y + 5.f * unit,
                    2.f * unit,
                    tar);
        pen.line (x - 7.f * unit,
                  y + 5.f * unit,
                  x + 7.f * unit,
                  y + 5.f * unit,
                  2.f * unit,
                  tar);
      } else if (kind == Kind::Waypoint) {
        pen.disk (x, y, 7.f * unit, red);
        pen.disk (x, y, 3.f * unit, paper);
      } else {
        render::DrawList::Object icon (dl);
        dl.translate (points_value (x), points_value (y), 0.f);
        dl.scale (points_value (unit) * 2.2f * scale_factor[one]);
        draw_place_symbol (dl, kind, {}, {}, 1.f * opacity[one]);
      }
      if (!turn->icons) {
        using Turn = PostedRoute::Turn;
        const auto way = turn->turn == Turn::straight ? "straight"
                         : turn->turn == Turn::left   ? "left"
                                                      : "right";
        auto instruction =
          turn->distance < 7.f * u::m
            ? "Now"
            : distance (std::round (meters_value (turn->distance) / 5.f) *
                        (5.f * u::m));
        instruction += std::string (", ") + way;
        const auto named = !turn->name.empty ();
        if (named)
          instruction += " toward";
        const auto left = box.left + 43.f * unit;
        const auto width = x - 16.f * unit - left;
        type.label (left,
                    named ? y - 9.f * unit : y,
                    instruction,
                    (named ? 12.f : 15.f) * unit,
                    gold,
                    width,
                    TextAlign::Left);
        type.label (left,
                    y + 7.f * unit,
                    turn->name,
                    17.f * unit,
                    paper,
                    width,
                    TextAlign::Left);
      }
    }

    // North turns with the paper. Keep it separate from the rider's
    // chevron, which indicates the actual heading even during an orbit.
    const auto x = g.left + 17.f * pt, y = g.top + 17.f * pt;
    pen.disk (x, y, 13.f * pt, tar, .94f * opacity[one]);
    const auto theta = -m_yaw;
    const auto xn = std::sin (radians_value (theta));
    const auto yn = -std::cos (radians_value (theta));
    pen.arrow (
      x + 3.4f * pt * xn, y + 3.4f * pt * yn, 5.9f * pt, theta, red, tar);
    type.label (
      x - 5.7f * pt * xn, y - 5.7f * pt * yn, "N", 8.6f * pt, paper, 12.f * pt);
    occupy (ChartBox::around (x, y, 16.f * pt));

    if (!m_board) {
      const auto r = f.touch && f.expanded ? 21.f * u::pt : 13.f * pt;
      const auto inset = r + 4.f * pt;
      const auto corner = ChartBox::around (g.right - inset, g.top + inset, r);
      if (f.expanded) {
        m_maximize = corner;
        pen.corners (corner, false);
        m_collapse = ChartBox::around (corner.x (), corner.bottom + inset, r);
        pen.pill (m_collapse, 5.f * pt, tar, .94f * opacity[one]);
        pen.line (m_collapse.x () - 6.f * pt,
                  m_collapse.y (),
                  m_collapse.x () + 6.f * pt,
                  m_collapse.y (),
                  2.f * pt,
                  paper);
        if (m_center) {
          m_follow =
            ChartBox::around (corner.x (), m_collapse.bottom + inset, r);
          pen.pill (m_follow, 5.f * pt, tar, .94f * opacity[one]);
          pen.arrow (m_follow.x (), m_follow.y (), 6.7f * pt, {}, gold, tar);
          occupy (m_follow);
        }
        occupy (m_collapse);
      } else {
        pen.pill (corner, 5.f * pt, tar, .92f * opacity[one]);
        pen.line (corner.x () - 6.f * pt,
                  y,
                  corner.x () + 6.f * pt,
                  y,
                  1.6f * pt,
                  paper);
        pen.line (corner.x (),
                  y - 6.f * pt,
                  corner.x (),
                  y + 6.f * pt,
                  1.6f * pt,
                  paper);
      }
      occupy (corner);
    }

    // Give named places a short, outline-backed line of their own.
    // Nearby companions always survive the fleet filter.
    targets.visible.clear ();
    int n = 0;
    const auto fire_unit =
      f.expanded && f.touch ? std::max (pt, 1.12f * u::pt) : pt;
    auto safe = g.inset (18.f * fire_unit);
    safe.bottom -= 20.f * pt;
    bool rim_fire = false;
    for (const auto& m : marks) {
      using Kind = MapSheet::Mark::Kind;
      auto p = m_view.project (
        plan_position (terrain::x_of (terrain::plan (m.position)),
                       terrain::z_of (terrain::plan (m.position))));
      const bool fire = m.kind == Kind::Wildfire;
      const bool rim =
        fire && m.keep_bearing && !m_board && !safe.contains (p.x, p.y);
      const auto original = p;
      if (rim) {
        if (rim_fire || safe.width () <= points_t {} ||
            safe.height () <= points_t {})
          continue;
        // A position on the edge is only a way to select the distant tree.
        // Leave the real coordinates in the target, including across a seam.
        const auto origin = safe.contains (player.x, player.y)
                              ? player
                              : MapPixel { safe.x (), safe.y () };
        p = inside_rim (safe, origin, p);
        const auto avoid =
          clear_rim (safe,
                     p,
                     std::span (occupied).first (placed),
                     f.touch && f.expanded ? 21.f * u::pt : 11.f * pt);
        if (!avoid)
          continue;
        p = *avoid;
      } else if (!g.inset (6.f * pt).contains (p.x, p.y))
        continue;
      if (m.kind == Kind::Companion) {
        pen.disk (p.x, p.y, 5.f * pt, tar);
        pen.disk (p.x, p.y, 3.8f * pt, m.colour);
      }
      if ((!m.named () && m.kind != Kind::RoutePlace) || !m.name || !*m.name ||
          n >= (small ? 1 : max_names) ||
          (m.max_span > meters_t {} && m.max_span < m_view.span_x))
        continue;
      const auto hut = m.badge ();
      const auto touch = hut && f.touch && f.expanded;
      const auto anchor = p;
      // The short walk fits under a thumb at the usual map scale. Lift
      // the badge clear of the walker, keeping the lead on the building.
      if (hut && f.expanded && !m_board && !rim &&
          (!pin || hypot (p.x - pin->x, p.y - pin->y) > 14.f * pt)) {
        const auto dx = p.x - player.x, dy = p.y - player.y;
        const auto gap = std::max (abs (dx), abs (dy));
        const auto room = touch ? 34.f * u::pt : 22.f * pt;
        if (gap > pt && gap < room) {
          p.x = player.x + dx * scalar_value (room / gap);
          p.y = player.y + dy * scalar_value (room / gap);
        }
      }
      const auto unit = touch ? std::max (pt, 1.12f * u::pt) : pt;
      const auto size = 10.9f * unit;
      const auto width = type.width (m.name, size);
      const auto pad = (hut ? 11.5f : 5.2f) * unit;
      const auto left = rim ? p.x > g.x () : hut && p.x < player.x;
      const auto ax = left ? p.x - width - pad : p.x + pad;
      if (p.y < g.top + 10.f * unit || p.y > g.bottom - 33.f * pt)
        continue;
      const auto radius = (hut ? 8.5f : 3.f) * unit;
      const auto fits = [&] (ChartBox box) {
        return box.left >= g.left && box.right < g.right &&
               std::ranges::none_of (
                 std::span (occupied).first (placed),
                 [&] (const auto& b) { return b.overlaps (box); });
      };
      ChartBox label { left ? ax - 4.f * pt : p.x - radius,
                       p.y - 8.f * unit,
                       left ? p.x + radius : ax + width + 4.f * pt,
                       p.y + 8.f * unit };
      const auto named = fits (label);
      if (!named) {
        label = ChartBox::around (p.x, p.y, radius);
        if (!hut || !fits (label))
          continue;
      }
      occupy (label);
      ++n;
      const auto hit =
        touch ? label.inset (label.height () * .5f - 21.f * u::pt) : label;
      targets.add (m, { hit.left, hit.top, hit.right, hit.bottom });
      if (hut) {
        if (hypot (anchor.x - p.x, anchor.y - p.y) > radius) {
          pen.line (anchor.x, anchor.y, p.x, p.y, 3.4f * unit, paper);
          pen.line (anchor.x, anchor.y, p.x, p.y, 1.5f * unit, m.colour);
          pen.disk (anchor.x, anchor.y, 2.f * unit, m.colour);
        }
        if (rim) {
          rim_fire = true;
          const auto dx = original.x - p.x, dy = original.y - p.y;
          const auto span = hypot (dx, dy);
          if (span > .1f * unit)
            pen.arrow (p.x + 10.f * unit * scalar_value (dx / span),
                       p.y + 10.f * unit * scalar_value (dy / span),
                       4.f * unit,
                       std::atan2 (points_value (dx), -points_value (dy)) *
                         u::rad,
                       m.colour,
                       paper);
        }
        MapSheet::site_symbol (
          pen.dl, m.kind, p.x, p.y, fire ? 1.21f * unit : unit, m.colour);
      } else {
        pen.disk (p.x, p.y, 3.3f * pt, paper);
        pen.disk (p.x, p.y, 2.1f * pt, tar);
      }
      if (!named)
        continue;
      for (const auto d : { -1, 1 }) {
        type.label (
          ax + d * .8f * pt, p.y, m.name, size, paper, width, TextAlign::Left);
        type.label (
          ax, p.y + d * .8f * pt, m.name, size, paper, width, TextAlign::Left);
      }
      type.label (ax, p.y, m.name, size, tar, width, TextAlign::Left);
    }
    if (g.inset (9.f * pt).contains (player.x, player.y)) {
      const auto angle =
        std::atan2 (plan_value (f.ahead).x (), -plan_value (f.ahead).z ()) *
          u::rad -
        m_yaw;
      pen.disk (player.x, player.y, 13.f * pt, tar, .17f * opacity[one]);
      pen.arrow (player.x, player.y, 10.f * pt, angle, tar, paper);
      pen.arrow (player.x, player.y, 6.f * pt, angle, gold, tar);
    }
    // A compact readout, anchored to the edge of the glass.
    const auto* active = f.ride ? f.ride->route.get () : nullptr;
    const auto pace = f.driving && f.survey && !m_board && !f.expanded
                        ? f.survey->pace
                        : std::nullopt;
    std::string caption;
    if (!m_board && (!draft || !m_expanded)) {
      if (f.ride_state == RideState::waiting)
        caption = "Giving way";
      else if (f.ride_state == RideState::turning)
        caption = "Turning around";
      else if (f.ride_state == RideState::blocked)
        caption = "No clear route";
      else if (f.ride_state == RideState::searching)
        caption = "Finding a way";
      else if (!f.expanded && f.ride && f.ride->pass == RoadRide::Pass::out)
        caption = "Passing";
      else if (!f.expanded && f.ride &&
               f.ride->pass == RoadRide::Pass::returning)
        caption = "Merging back";
      else if (!f.expanded && f.lead && f.lead->following)
        caption = "Following traffic";
      else if (active) {
        caption = active->name.empty () ? pin_title : active->name;
        if (const auto read = f.ride->readout ()) {
          const auto metres = meters_value (read->remaining);
          const auto left = metres > 45.f ? std::round (metres / 10.f) * 10.f
                                          : std::round (metres);
          caption += "   " + distance (left * u::m);
        }
      } else if (f.expanded)
        caption = f.driving ? "Choose a destination"
                  : f.touch ? "Tap to place a pin"
                            : "Click to place a pin";
      else if (pace)
        caption = ride_style (*pace).name;
      else if (f.ride)
        caption = "Following road";
      else if (draft && draft->walk)
        caption = (f.touch ? "" : "M   ") + draft->name + " on foot";
      else if (draft && draft->plan.route)
        caption = (f.touch ? "" : "M   ") + draft->plan.route->ride_label ();
      else if (draft && draft->plan.status == DrivePlan::already_here)
        caption = draft->name.empty () ? "At the pin" : "At " + draft->name;
      else if (f.driving)
        caption = f.touch ? "Map" : "M   Map";
    }
    if (!caption.empty ()) {
      const auto size = std::max (10.4f * u::pt, 11.8f * pt);
      const auto badge = pace ? 26.f * pt : points_t {};
      const auto width = std::min (
        g.width () - 16.f * pt, type.width (caption, size) + 22.f * pt + badge);
      ChartBox strip { g.x () - .5f * width,
                       g.bottom - (pace ? 30.f : 24.f) * pt,
                       g.x () + .5f * width,
                       g.bottom - 4.f * pt };
      pen.pill (strip, 9.f * pt, tar, .93f * opacity[one]);
      if (pace) {
        m_pace = strip.inset (f.touch ? -9.f * u::pt : -3.f * pt);
        const auto y = strip.y ();
        const auto x = strip.left + 15.f * pt;
        pen.disk (x, y, 10.f * pt, gold);
        const int last = static_cast<int> (*pace);
        for (int i = 0; i <= last; ++i) {
          const auto bar = x + (i - last * .5f) * 4.f * pt;
          pen.line (bar - 2.f * pt, y - 4.f * pt, bar + pt, y, 2.f * pt, tar);
          pen.line (bar + pt, y, bar - 2.f * pt, y + 4.f * pt, 2.f * pt, tar);
        }
        strip.left += badge;
      }
      type.label (strip.x (),
                  strip.y (),
                  caption,
                  size,
                  paper,
                  strip.width () - 11.f * pt);
    }
    if (m_board || (draft && f.expanded)) {
      const ChartBox area {
        g.left, g.bottom, g.right, m_bounds.bottom - 2.f * pt
      };
      actions (dl,
               text,
               font,
               area,
               f.here,
               m_board.get (),
               m_board ? f.page->riding : f.driving);
    }
  }
}
