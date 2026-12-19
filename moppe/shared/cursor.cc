#include <moppe/gfx/signal.hh>
#include <moppe/shared/cursor.hh>

#include <cmath>

namespace moppe::game {
  void append_tap (render::CurveList& curves,
                   points_t x,
                   points_t y,
                   seconds_t age) {
    constexpr auto duration = .224f * u::s;
    if (age < seconds_t {} || age >= duration ||
        !std::isfinite (points_value (x)) || !std::isfinite (points_value (y)))
      return;
    const auto left = 1.f - scalar_value (age / duration);
    const auto radius = 15.f - 10.f * left * left;
    curves.add_ellipse (points_value (x),
                        points_value (y),
                        1.f,
                        0.f,
                        radius,
                        radius,
                        .54f + .29f * left,
                        { 1.f, .95f, .8f },
                        .85f * left,
                        { .03f, .08f, .08f },
                        .7f * left,
                        1.73f,
                        0.f,
                        -1.f,
                        0.f);
  }

  void append_cursor (render::CurveList& curves,
                      points_t x,
                      points_t y,
                      CursorCue cue,
                      seconds_t coasting) {
    const auto alpha = 1.f - smoothstep (1.7f, 2.45f, seconds_value (coasting));
    if (alpha <= 0.f)
      return;
    if (!std::isfinite (points_value (x)) || !std::isfinite (points_value (y)))
      return;
    constexpr DisplayColor pine (.029f, .103f, .115f);
    constexpr DisplayColor ivory (1.f, .979f, .862f);
    constexpr DisplayColor brass (.913f, .612f, .216f);
    constexpr DisplayColor honey (1.f, .718f, .189f);
    constexpr DisplayColor copper (.965f, .375f, .186f);
    const bool choose = cue == CursorCue::choose;
    const bool menu = cue == CursorCue::menu;
    const bool grip = cue == CursorCue::drag;
    const bool stop = cue == CursorCue::blocked;
    const DisplayColor light = stop ? copper : honey;

    // Work along a compass needle tilted 30 degrees from the vertical.
    // Only the two heels draw in under pressure. The hotspot never snaps
    // to the pixel grid, moves or changes shape with the camera.
    struct Point {
      points_t x, y;
    };
    const auto at = [=] (points_t side, points_t along) {
      return Point { x + .8660254f * side + .5f * along,
                     y - .5f * side + .8660254f * along };
    };
    const Point tip { x, y };
    const auto length = (menu ? 13.f : grip ? 16.f : 18.f) * u::pt;
    const auto spread = (menu ? 5.4f : grip ? 5.8f : 7.7f) * u::pt;
    const Point left = at (-spread, length), right = at (spread, length);

    // The fold is equidistant from each corner. Each half is therefore
    // one isosceles triangle, an exact linear taper with a butt end.
    // The dark rim covers the end plane and filters the entire silhouette.
    const auto fold = (length + spread * spread / length) * .5f;
    const Point hub = at ({}, fold);
    const auto face = [&] (Point heel, DisplayColor colour) {
      const auto mx = (x + heel.x) * .5f;
      const auto my = (y + heel.y) * .5f;
      curves.add_glow (points_value (hub.x),
                       points_value (hub.y),
                       points_value ((hub.x + mx) * .5f),
                       points_value ((hub.y + my) * .5f),
                       points_value (mx),
                       points_value (my),
                       .08f,
                       points_value (hypot (spread, length) * .5f),
                       colour,
                       alpha,
                       {},
                       0.f,
                       0.f,
                       {},
                       1.f,
                       1.f,
                       render::CurveList::Join::end);
    };
    face (left, ivory);
    face (right, menu ? ivory : stop || choose ? light : brass);
    const auto edge = [&] (Point a, Point b) {
      curves.add_glow (points_value (a.x),
                       points_value (a.y),
                       points_value ((a.x + b.x) * .5f),
                       points_value ((a.y + b.y) * .5f),
                       points_value (b.x),
                       points_value (b.y),
                       .7f,
                       .74f,
                       pine,
                       alpha,
                       menu ? pine : light,
                       alpha * (menu     ? .28f
                                : choose ? .42f
                                         : .23f),
                       menu     ? 1.75f
                       : choose ? 5.5f
                                : 3.8f);
    };
    edge (tip, left);
    edge (tip, right);
    edge (left, hub);
    edge (right, hub);
    if (menu)
      return;
    const auto glint = [&] (Point heel, DisplayColor colour) {
      const auto a = at ({}, 1.65f * u::pt);
      const auto end = at ({}, 4.f * u::pt);
      const auto bx = heel.x + .14f * (end.x - heel.x);
      const auto by = heel.y + .14f * (end.y - heel.y);
      curves.add_line (points_value (a.x),
                       points_value (a.y),
                       points_value (bx),
                       points_value (by),
                       .41f,
                       colour,
                       alpha);
    };
    glint (left, ivory);
    glint (right, stop ? copper : honey);
    curves.add_line (points_value (x),
                     points_value (y),
                     points_value (hub.x),
                     points_value (hub.y),
                     .34f,
                     ivory,
                     alpha);

    // The small enamel setting takes the action cue. Leave open ground
    // around the tip so that a fine target stays visible.
    const auto bead = at ({}, fold + (choose || stop ? 2.4f : 1.f) * u::pt);
    const auto bx = points_value (bead.x), by = points_value (bead.y);
    if (stop) {
      curves.add_line (bx,
                       by,
                       bx,
                       by,
                       3.1f,
                       copper,
                       alpha,
                       {},
                       0.f,
                       0.f,
                       0.f,
                       pine,
                       alpha,
                       1.f);
      curves.add_line (bx - 1.6f, by, bx + 1.6f, by, .64f, ivory, alpha);
    } else {
      curves.add_line (bx,
                       by,
                       bx,
                       by,
                       choose ? 2.1f : 1.3f,
                       choose || grip ? honey : ivory,
                       alpha,
                       {},
                       0.f,
                       0.f,
                       0.f,
                       pine,
                       alpha,
                       1.05f);
      if (choose)
        curves.add_line (bx - .53f,
                         by - .62f,
                         bx - .27f,
                         by - .46f,
                         .72f,
                         ivory,
                         .94f * alpha);
    }
  }
}
