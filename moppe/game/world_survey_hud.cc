#include <moppe/game/heads_up.hh>
#include <moppe/game/world_loading.hh>
#include <moppe/platform/platform.hh>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>

namespace moppe::game {
  namespace {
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
