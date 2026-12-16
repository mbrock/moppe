#include <moppe/game/heads_up.hh>
#include <moppe/game/map_vectors_ink.hh>
#include <moppe/game/world_loading.hh>
#include <moppe/platform/platform.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>

namespace moppe::game {
  namespace {
    // Project the same exaggerated triangles the relief pass draws.
    // Roads are sparse and already thinned in model metres. Keep the
    // lettering and hairline casings in native display points.
    void road_plate (render::CurveList& ink,
                     render::TextList& text,
                     const Hud& hud,
                     const LoadingStatus& loading,
                     points_t width,
                     points_t height,
                     points_t unit,
                     points_t bottom) {
      if (!loading.roads || loading.ink <= opacity_t {} || !loading.view.side)
        return;
      const auto& view = loading.view;
      const auto& roads = *loading.roads;
      const auto lens = render::survey_axes (
        view.target (), view.bearing, view.tilt, view.distance);
      const points_t focal =
        .5f * height / std::tan (.5f * view.fov.numerical_value_in (u::rad));
      const auto extent = plan_extent (view.width, view.width);
      using Point = std::pair<points_t, points_t>;
      const auto on_plate = [&] (plan_position_t p) -> std::optional<Point> {
        const auto d = position_value (at_height (p, view.elevation (p))) -
                       position_value (lens.eye);
        const auto depth = dot (d, direction_value (lens.forward));
        if (depth <= 2.f)
          return {};
        return Point {
          .5f * width + focal * (dot (d, direction_value (lens.right)) / depth),
          .5f * height - focal * (dot (d, direction_value (lens.up)) / depth)
        };
      };
      const auto alpha = opacity_value (loading.ink);
      const DisplayColor dark (.071f, .103f, .106f);
      const DisplayColor ivory (1.f, .95f, .76f);
      const DisplayColor amber (1.f, .745f, .33f);
      // Paint all the casings first, so joins and crossings are open.
      render::CurveList fills;
      std::vector<map_vec::ScreenPt> run;
      for (const auto& road : roads.lines) {
        const auto flush = [&] {
          if (run.size () >= 2) {
            auto pts =
              map_vec::decimate_screen_polyline (run, false, 2.4f * unit);
            map_vec::smooth_screen_polyline (pts, false, 1);
            map_vec::emit_spline_curves (
              ink, pts, false, dark, .60f * loading.ink, {}, .6f * unit);
            map_vec::emit_spline_curves (fills,
                                         pts,
                                         false,
                                         road.main ? amber : ivory,
                                         (road.main ? .99f : .89f) *
                                           loading.ink,
                                         {});
          }
          run.clear ();
        };
        const points_t stroke = (road.main ? .84f : .49f) * unit;
        std::optional<Point> previous;
        plan_position_t last {};
        for (const auto& p : road.points) {
          const auto here = terrain::nearest_image (p, view.centre, extent);
          const auto point = on_plate (here);
          if (point && previous &&
              abs (x_of (here - last)) <= .5f * view.width &&
              abs (z_of (here - last)) <= .5f * view.width) {
            const auto [x, y] = *previous;
            const auto [u, v] = *point;
            const auto margin = 3.f * unit;
            if (std::min (x, u) <= width + margin &&
                std::max (x, u) >= -margin &&
                std::min (y, v) <= height + margin &&
                std::max (y, v) >= -margin) {
              if (run.empty ())
                run.push_back ({ x, y, stroke });
              run.push_back ({ u, v, stroke });
            } else
              flush ();
          } else
            flush ();
          previous = point;
          last = here;
        }
        flush ();
      }
      ink.append (fills);

      if (!roads.home || !hud.font ())
        return;
      const auto centre = on_plate (*roads.home);
      if (!centre)
        return;
      const auto [x, y] = *centre;
      render::TextStyle style {
        .size = points_value (std::max (11.f * u::pt, 14.5f * unit)),
        .red = 1.f,
        .green = .98f,
        .blue = .87f,
        .alpha = alpha,
        .tracking = .045f,
      };
      const auto span = .5f * hud.font ()->measure (roads.name, style) * u::pt;
      if (x < span + 8.f * unit || x > width - span - 8.f * unit ||
          y < 46.f * unit || y > bottom - 14.f * unit)
        return;
      // A survey nail and the name on the road signs in the game.
      const auto line = [&] (points_t a,
                             points_t b,
                             points_t c,
                             points_t d,
                             points_t radius,
                             DisplayColor color) {
        ink.add_line (points_value (x + a),
                      points_value (y + b),
                      points_value (x + c),
                      points_value (y + d),
                      points_value (radius),
                      color,
                      alpha,
                      {},
                      0,
                      0,
                      0,
                      dark,
                      .69f * alpha,
                      points_value (.94f * unit));
      };
      line ({}, -19.f * unit, {}, {}, .95f * unit, ivory);
      line (-.01f * unit, {}, .01f * unit, {}, 5.1f * unit, ivory);
      line (-.01f * unit,
            {},
            .01f * unit,
            {},
            3.f * unit,
            DisplayColor (.92f, .25f, .095f));
      // A dark stroke behind the letters keeps fine lines from running
      // through them, even as the lens orbits across the roads.
      const auto baseline = y - 25.f * unit;
      const auto size = style.size * u::pt;
      const auto mid = points_value (baseline - .34f * size);
      ink.add_line (points_value (x - span),
                    mid,
                    points_value (x + span),
                    mid,
                    points_value (.72f * size),
                    dark,
                    .87f * alpha,
                    {},
                    0,
                    0,
                    0,
                    amber,
                    .66f * alpha,
                    points_value (.67f * unit));
      hud.draw_shaded (
        text, x, baseline, roads.name, style, render::TextAlign::Center);
    }

    // Place north just as the survey lens projects it at the centre
    // of the map, including the foreshortening of a pitched view.
    void compass (render::CurveList& ink,
                  points_t cx,
                  points_t cy,
                  points_t unit,
                  const render::Survey& view,
                  std::optional<proportion_t> progress) {
      const auto bearing = view.bearing.numerical_value_in (u::rad);
      const auto tilt = view.tilt.numerical_value_in (u::rad);
      const auto north = view.side
                           ? libm::atan2 (-std::sin (bearing),
                                          std::cos (bearing) * std::sin (tilt))
                           : radians_t {};
      const DisplayColor paper (1.f, .964f, .86f);
      const DisplayColor gold (1.f, .804f, .47f);
      const DisplayColor red (.98f, .34f, .15f);
      const DisplayColor navy (.029f, .106f, .129f);
      const auto stroke = [&] (radians_t a,
                               points_t from,
                               points_t to,
                               points_t start,
                               points_t end,
                               DisplayColor color,
                               opacity_t alpha) {
        const auto x = libm::sin (a), y = -libm::cos (a);
        const auto mid = .5f * (from + to);
        ink.add_quadratic (points_value (cx + from * x),
                           points_value (cy + from * y),
                           points_value (cx + mid * x),
                           points_value (cy + mid * y),
                           points_value (cx + to * x),
                           points_value (cy + to * y),
                           points_value (start),
                           points_value (end),
                           color,
                           opacity_value (alpha));
      };
      constexpr auto solid = 1.f * opacity[one];
      constexpr auto tau = 2.f * std::numbers::pi_v<float> * u::rad;
      for (int i = 0; i < 60; ++i) {
        const auto major = i % 5 == 0;
        const auto lit =
          progress && i < 60 * progress->numerical_value_in (one);
        const auto radius = (major ? .69f : .45f) * unit;
        stroke (i * tau / 60.f,
                (major ? 24.f : 26.4f) * unit,
                29.f * unit,
                radius,
                radius,
                lit ? paper : gold,
                (lit || major ? 1.f : .53f) * solid);
      }
      for (int i = 0; i < 8; ++i)
        stroke (north + tau * i / 8.f,
                {},
                (i % 2 ? 10.f : 18.f) * unit,
                2.12f * unit,
                .26f * unit,
                gold,
                .88f * solid);
      stroke (north, {}, -20.f * unit, 3.9f * unit, .35f * unit, paper, solid);
      stroke (north, {}, 22.f * unit, 4.f * unit, .42f * unit, red, solid);
      stroke (
        north, -.08f * unit, .08f * unit, 4.f * unit, 4.f * unit, navy, solid);
      stroke (north,
              -.08f * unit,
              .08f * unit,
              1.86f * unit,
              1.86f * unit,
              gold,
              solid);
    }
  }

  void HeadsUp::draw_survey (render::Renderer& renderer,
                             const LoadingStatus& loading) {
    const auto& view = loading.view;
    dl.clear ();
    text.clear ();
    curves.clear ();
    render::DrawState state;
    state.depth_test = state.depth_write = state.cull = false;
    state.blend = true;
    dl.state (state);
    dl.lit (false);
    dl.fogged (false);
    const auto w = float (renderer.width_pts ()) * u::pt;
    const auto h = float (renderer.height_pts ()) * u::pt;
    const auto safe = platform::safe_insets ();
    const auto width = w - safe.left - safe.right;
    const auto height = h - safe.top - safe.bottom;
    const auto g = std::clamp (
      std::min (width / 795.f, height / 462.f), .66f * u::pt, 1.85f * u::pt);
    const auto margin = std::min (34.f * g, .053f * width);
    const auto base = h - safe.bottom - margin - 28.f * g;
    const auto shade =
      [&] (points_t a, points_t b, opacity_t from, opacity_t to) {
        dl.begin (render::Prim::Quads);
        dl.color (.015f, .053f, .069f, opacity_value (from));
        dl.vertex (0.f, points_value (a));
        dl.vertex (points_value (w), points_value (a));
        dl.color (.015f, .053f, .069f, opacity_value (to));
        dl.vertex (points_value (w), points_value (b));
        dl.vertex (0.f, points_value (b));
        dl.end ();
      };
    const auto horizon = base - 34.f * g;
    road_plate (curves, text, hud, loading, w, h, g, horizon);
    renderer.draw_hud_curves (curves);
    curves.clear ();
    const auto dark = .71f * opacity[one];
    shade (base - 155.f * g, horizon, {}, dark);
    shade (horizon, h, dark, .91f * opacity[one]);

    const auto left = safe.left + margin + 78.f * g;
    const auto right = w - safe.right - margin;
    const auto space = right - left;
    const auto line = [&] (points_t y,
                           std::string words,
                           points_t size,
                           bool gold,
                           opacity_t alpha) {
      if (!hud.font () || words.empty () || space <= points_t {})
        return;
      render::TextStyle style {
        .size = points_value (size),
        .red = gold ? 1.f : .98f,
        .green = gold ? .808f : .965f,
        .blue = gold ? .49f : .879f,
        .alpha = opacity_value (alpha),
        .tracking = gold ? .157f : .01f,
        .tabular_figures = true,
      };
      const auto width = hud.font ()->measure (words, style) * u::pt;
      if (width > space)
        style.size *= scalar_value (space / width);
      hud.draw_shaded (text, left, y, words, style);
    };
    constexpr auto opaque = 1.f * opacity[one];
    const auto little = space < 469.f * g;
    const auto sketch =
      loading.image && loading.image->source == SurveyMap::Source::sketch;
    std::ostringstream imprint;
    imprint << "MOPPE    /    ";
    if (loading.image)
      imprint << meters_value (loading.image->period) / 1000.f
              << " km    /    ";
    imprint << "SEED " << loading.seed;
    if (sketch && !little)
      imprint << "    /    COAST SKETCH";
    line (base - 17.5f * g,
          imprint.str (),
          std::max (9.f * u::pt, 9.75f * g),
          true,
          opaque);
    line (base + 8.5f * g, loading.title, 24.2f * g, false, opaque);
    std::string note = loading.detail;
    if (loading.progress)
      note = std::to_string (std::lround (
               loading.progress->numerical_value_in (one) * 100.f)) +
             "%   " + note;
    line (base + 27.f * g,
          note,
          std::max (10.f * u::pt, 12.6f * g),
          false,
          .82f * opaque);
    compass (
      curves, safe.left + margin + 30.f * g, base, g, view, loading.progress);

    renderer.draw_hud_text (text);
    renderer.draw_hud (dl);
    renderer.draw_hud_curves (curves);
  }
}
