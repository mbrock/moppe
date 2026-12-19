#include "sketch.hh"
#include "paper.hh"

#include <moppe/shared/map_grid.hh>

namespace moppe::garden::panel {
  namespace {
    Vec2 pixel (game::MapPixel q) {
      return { points_value (q.x), points_value (q.y) };
    }
  }

  Vec2 Sketch::screen (plan_position_t p) const {
    return pixel (view.project (p));
  }

  int Sketch::grid (Paper& p) const {
    // Align graduations to the upper left of the local drawing.
    auto local = view;
    local.center = plan_position (view.span_x / 2, view.span_z / 2);
    int pitch = 1;
    for (auto n : { 1, 2, 5, 10, 20 }) {
      pitch = n;
      if (view.scale * (n * u::m) >= 16.f * u::pt)
        break;
    }
    game::map_grid::each_line (
      local,
      pitch * u::m,
      [&] (bool, int index, meters_t, const auto& line, const auto&) {
        if (index >= 0)
          p.line (pixel (line.a), pixel (line.b), 1, sage, .24f);
      });
    return pitch;
  }

  void Sketch::features (Paper& p,
                         const Survey& s,
                         const Plan& plan,
                         Style style) const {
    const bool guide = style == Style::guide;
    const bool detailed = style != Style::thumbnail;
    const auto alpha = guide ? .56f : 1.f;
    auto visible = [&] (plan_position_t at) {
      const auto q = view.project (at);
      return view.inside_clip (q.x, q.y);
    };
    auto stroke = [&] (const Proposal& a, bool fixed) {
      const auto corners = a.outline ().corners ();
      if (!std::ranges::all_of (corners, visible))
        return;
      auto colour = a.kind == Kind::bench
                      ? (style == Style::group ? sage : pine)
                    : a.woody ()             ? sea
                    : fixed                  ? sage
                    : a.kind == Kind::bed    ? sun
                    : a.kind == Kind::meadow ? danger
                    : a.kind == Kind::barrel ? water_blue
                    : a.roofed ()            ? cream
                                             : mint;
      auto q = screen (a.at);
      if (a.round ()) {
        auto r =
          detailed
            ? std::clamp (points_value (a.width * view.scale) / 2, 3.f, 14.f)
            : 3.f;
        p.box (q.x () - r, q.z () - r, 2 * r, 2 * r, colour, r, alpha);
        if (a.woody () && detailed)
          p.dot (q.x (), q.z (), 2, mint);
      } else {
        const bool across = a.width >= a.depth;
        auto end = [&] (float d) {
          return screen (a.point (across ? d : 0, across ? 0 : d));
        };
        auto depth = points_value (view.scale * (across ? a.depth : a.width));
        p.line (end (-.5f), end (.5f), std::max (depth, 3.f), colour, alpha);
        if (a.roofed () && a.rise > meters_t {})
          p.line (screen (a.point (-.5f, 0)),
                  screen (a.point (.5f, 0)),
                  1.2f,
                  pine,
                  .48f);
      }
    };
    if (style == Style::group) {
      for (bool paving : { true, false })
        for (const auto& a : plan.items)
          if (a.walkable () == paving)
            stroke (a, false);
      return;
    }
    if (style == Style::annotated || guide) {
      for (const auto& solid : s.fittings) {
        const auto [a, b] = solid.axis;
        if (visible (a) && visible (b))
          p.line (screen (a),
                  screen (b),
                  std::max (1.f, points_value (view.scale * solid.depth)),
                  sage,
                  .65f * alpha);
      }
    }
    for (const auto& a : s.hardscape)
      if (a.walkable ())
        stroke (a, true);
    for (const auto& a : plan.items)
      if (a.walkable ())
        stroke (a, false);
    auto building = [&] (const Building& house) {
      auto point = [&] (int i, int j) {
        return moppe::plan (house.frame.world (
          displacement (i * house.width / 2, {}, j * house.depth / 2)));
      };
      bool inside = true;
      for (int i : { -1, 1 })
        for (int j : { -1, 1 })
          inside &= visible (point (i, j));
      if (inside) {
        auto a = screen (point (-1, 0)), b = screen (point (1, 0));
        p.line (a, b, points_value (house.depth * view.scale), sage, alpha);
        p.line (a, b, 1.2f, pine, .48f);
      }
    };
    for (const auto& house : s.buildings)
      building (house);
    for (const auto& roof : s.catchments)
      building (roof);
    for (const auto& tree : s.trees) {
      auto foot = moppe::plan (tree.foot);
      if (!tree.local || !s.parcel.contains (foot) || !visible (foot))
        continue;
      auto q = screen (foot);
      auto r =
        detailed
          ? std::clamp (points_value (view.scale * tree.east_radius), 3.f, 18.f)
          : 2.4f;
      p.dot (q.x (), q.z (), r, sea);
      if (detailed)
        p.dot (q.x (), q.z (), 2.4f, mint);
    }
    for (const auto& a : s.hardscape)
      if (!a.walkable ())
        stroke (a, true);
    for (const auto& a : plan.items)
      if (!a.walkable ())
        stroke (a, false);
  }

  void sketch (Paper& p,
               const Survey& s,
               const Plan& plan,
               render::ScreenRect area,
               Sketch::Style style,
               std::span<const Contour> relief) {
    if (s.parcel.empty ())
      return;
    const auto bounds = s.parcel.bounds ();
    const bool annotated = style == Sketch::Style::annotated;
    Sketch map (bounds, area);
    if (annotated) {
      auto lo = map.screen (bounds.lo), hi = map.screen (bounds.hi);
      map.grid (p);
      for (const auto& line : relief)
        p.line (map.screen (line.a),
                map.screen (line.b),
                line.major ? 1.1f : .8f,
                mint,
                line.major ? .46f : .23f);
      p.label (points_value (map.view.screen_cx),
               lo.z () - 18,
               format ("%.4g m", meters_value (bounds.width ())),
               15,
               cream,
               true,
               TextAlign::Center);
      p.label (hi.x () + 12,
               points_value (map.view.screen_cy) + 5,
               format ("%.4g m", meters_value (bounds.depth ())),
               15,
               cream,
               true);
    }
    map.features (p, s, plan, style);
    for (auto edge : s.parcel.outline ())
      p.line (map.screen (edge.a),
              map.screen (edge.b),
              annotated ? 2.8f : 1.4f,
              annotated ? mint : sage);
    auto gate = map.screen (s.parcel.gate ());
    p.dot (gate.x (), gate.z (), annotated ? 6.f : 2.5f, sun);
    if (annotated) {
      auto start = map.screen (s.spawn ());
      p.dot (start.x (), start.z (), 3, cream);
    }
  }
}
