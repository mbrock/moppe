#include <moppe/game/hud.hh>
#include <moppe/game/interaction.hh>
#include <moppe/game/pack_art.hh>
#include <moppe/game/vehicle_missions.hh>
#include <moppe/render/panels.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/wheel_face.hh>

#include <moppe/environment.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/play_season.hh>
#include <moppe/shared/tiled_texture.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace moppe {
  namespace game {
    using render::DrawList;
    using render::OutlineContour;
    using render::OutlinePoint;
    using render::SlugGlyph;
    using render::TextAlign;
    using render::TextStyle;

    namespace {
      constexpr float PI = 3.14159265f;

      int activity_picture (WheelAction::Kind kind) {
        switch (kind) {
        case WheelAction::cast_line:
          return wardrobe::rod;
        case WheelAction::skillet:
          return wardrobe::pan;
        case WheelAction::mushroom:
          return wardrobe::mushroom;
        case WheelAction::egg:
          return wardrobe::eggs;
        case WheelAction::hammock:
          return wardrobe::hammock;
        case WheelAction::canteen:
          return wardrobe::bottle;
        case WheelAction::flame:
          return wardrobe::matches;
        default:
          return -1;
        }
      }

      // Touch hosts use the keyboard bindings to identify their buttons.
#if defined(__APPLE__) && TARGET_OS_TV
      constexpr const char* deploy_key = "A";
      constexpr const char* mount_key = "B";
      constexpr const char* restart_key = "A";
      constexpr const char* ride_key = "Y";
      constexpr const char* dive_key = "LT";
      constexpr const char* hammock_key = "LB";
      constexpr const char* fire_key = "RB";
      constexpr const char* pogo_key = "LS";
#else
      constexpr const char* deploy_key = "E";
      constexpr const char* mount_key = "F";
      constexpr const char* restart_key = "R";
      constexpr const char* ride_key = "Space";
      constexpr const char* dive_key = "Shift";
      constexpr const char* hammock_key = "R";
      constexpr const char* fire_key = "T";
      constexpr const char* pogo_key = "B";
#endif

      // The gauge: a hairline arc of radius gauge_radius, open at the
      // bottom, with a notch riding it from zero at lower left to full
      // scale at lower right.
      constexpr points_t gauge_radius = 30.0f * u::pt;
      constexpr points_t gauge_margin = 30.0f * u::pt;
      // A host's own buttons (platform::offer_actions) have the lower
      // right corner, under the thumb; the gauge and the basket's tally
      // then stand this far in from it.
      constexpr points_t thumb_room = 92.0f * u::pt;
      constexpr radians_t gauge_start = (225.0f * PI / 180.0f) * u::rad;
      constexpr radians_t gauge_sweep = (270.0f * PI / 180.0f) * u::rad;
      constexpr kilometres_per_hour_t gauge_full_scale =
        160.0f * (u::km / u::h);
      constexpr int reserve_dashes = 12;

      // The off-white every element is set in, black, and white.
      constexpr DisplayColor ink (0.96f, 0.96f, 0.96f);
      constexpr DisplayColor black (0.0f, 0.0f, 0.0f);
      constexpr DisplayColor white (1.0f, 1.0f, 1.0f);

      // The chart: its radius as a share of the frame's shorter side,
      // within bounds, its margin, and the bezel's outer radius in units
      // of it.
      constexpr proportion_t chart_share = 0.115f * proportion[one];
      constexpr points_t chart_least = 54.0f * u::pt;
      constexpr points_t chart_most = 88.0f * u::pt;
      constexpr points_t chart_margin = 24.0f * u::pt;
      constexpr scale_factor_t chart_bezel = 1.20f * scale_factor[one];
      // The ground it shows round the subject: a walk's worth, widening
      // with speed, and wider still from the air.
      constexpr meters_t chart_reach_foot = 220.0f * u::m;
      constexpr meters_t chart_reach_fast = 600.0f * u::m;
      constexpr meters_t chart_reach_air = 800.0f * u::m;

      // Faded in and out, and how faint a thing is to be drawn at all.
      constexpr opacity_t opaque = 1.0f * opacity[one];
      constexpr opacity_t transparent = 0.0f * opacity[one];
      constexpr opacity_t unseen = 0.002f * opacity[one];

      // Sets a text style's colour (TextStyle is a boundary of floats).
      void tint (TextStyle& style, DisplayColor colour) {
        style.red = colour.red;
        style.green = colour.green;
        style.blue = colour.blue;
      }

      struct ChartPlacement {
        points_t radius, outer, x, y;
      };

      ChartPlacement chart_placement (points_t width,
                                      points_t height,
                                      bool aside,
                                      bool touch) {
        const points_t share =
          points_t (chart_share * std::min (width, height));
        const auto r = std::min ({ std::clamp (share, chart_least, chart_most),
                                   .16f * height,
                                   .115f * width });
        const points_t outer = quantity_cast<display_length> (chart_bezel * r);
        const bool compact = width < 670.f * u::pt;
        const auto margin = compact ? 15.f * u::pt : chart_margin;
        return { r,
                 outer,
                 aside && !touch ? width - margin - outer : margin + outer,
                 aside ? margin + outer + 16.f * u::pt
                       : height - margin - outer };
      }

      // Clamps a dimensionless reading (a proportion, an opacity) to 0..1.
      template <typename Q>
      Q clamp01 (Q value) {
        return std::clamp (
          value, Q (0.0f * Q::reference), Q (1.0f * Q::reference));
      }

      // Exponential approach, frame-rate independent: `rate` is the
      // fraction of the remaining distance closed per second's e-fold.
      template <typename Q>
      Q approach (Q value, Q target, damping_t rate, seconds_t dt) {
        return target + (value - target) *
                          std::exp ((-rate * dt).numerical_value_in (one));
      }

      // Smoothstep of a dimensionless reading clamped to 0..1.
      template <typename Q>
      Q ease (Q value) {
        const float t = clamp01 (value).numerical_value_in (one);
        return t * t * (3.0f - 2.0f * t) * Q::reference;
      }

      // How far a word said `age` ago shows: in over `rise`, held until
      // `hold`, and out over `fall`.
      opacity_t
      said (seconds_t age, seconds_t rise, seconds_t hold, seconds_t fall) {
        return clamp01 (opaque - (age - hold) / fall) * clamp01 (age / rise);
      }

      using shared::Pen;
      using shared::rounded_rect;

      OutlinePoint polar (float radius, radians_t angle) {
        return { radius * std::cos (radians_value (angle)),
                 radius * std::sin (radians_value (angle)) };
      }

      constexpr radians_t half_turn = PI * u::rad;
      constexpr radians_t full_turn = (2.0f * PI) * u::rad;

      // A stroke of half-width `half` along the circle of radius `radius`,
      // from angle `from` through `sweep`, with round caps.
      OutlineContour
      stroked_arc (float radius, float half, radians_t from, radians_t sweep) {
        const radians_t turn = sweep >= 0.0f * u::rad ? half_turn : -half_turn;
        const radians_t to = from + sweep;
        Pen pen (polar (radius + half, from));
        pen.arc (0, 0, radius + half, from, sweep);
        const OutlinePoint end = polar (radius, to);
        pen.arc (end.x, end.y, half, to, turn);
        pen.arc (0, 0, radius - half, to, -sweep);
        const OutlinePoint start = polar (radius, from);
        pen.arc (start.x, start.y, half, from + half_turn, turn);
        return pen.close ();
      }

      OutlineContour disc (float radius) {
        Pen pen ({ radius, 0.0f });
        pen.arc (0, 0, radius, 0.0f * u::rad, full_turn);
        return pen.close ();
      }

      // A circle wound counterclockwise, or clockwise for a hole.
      OutlineContour circle (float radius, bool clockwise) {
        Pen pen ({ radius, 0.0f });
        pen.arc (
          0, 0, radius, 0.0f * u::rad, clockwise ? -full_turn : full_turn);
        return pen.close ();
      }

      std::vector<OutlineContour> action_outline (WheelAction::Kind kind) {
        std::vector<OutlineContour> outlines;
        const auto add = [&] (std::initializer_list<OutlinePoint> points) {
          Pen pen (*points.begin ());
          for (auto p = points.begin () + 1; p != points.end (); ++p)
            pen.line (*p);
          outlines.push_back (pen.close ());
        };
        switch (kind) {
        case WheelAction::target:
          outlines = { circle (11, false),
                       circle (8.5f, true),
                       circle (6, false),
                       circle (4, true),
                       circle (2, false) };
          break;
        case WheelAction::football:
          outlines = { circle (11, false), circle (9.5f, true) };
          add ({ { 0, 5 }, { 5, 1 }, { 3, -4 }, { -3, -4 }, { -5, 1 } });
          for (int i = 0; i < 5; ++i) {
            const auto a = full_turn * i / 5;
            const auto x = libm::sin (a), y = libm::cos (a);
            add ({ { 10 * x - 3 * y, 10 * y + 3 * x },
                   { 10 * x + 3 * y, 10 * y - 3 * x },
                   { 7 * x, 7 * y } });
          }
          break;
        case WheelAction::toboggan:
          add ({ { -11, 6 },
                 { 8, 0 },
                 { 11, 2 },
                 { 12, -1 },
                 { 9, -4 },
                 { -11, 2 } });
          for (int i : { -1, 1 }) {
            Pen wheel ({ 6.f * i + 2.5f, -4.f - 2 * i });
            wheel.arc (6.f * i, -4.f - 2 * i, 2.5f, {}, full_turn);
            outlines.push_back (wheel.close ());
          }
          break;
        case WheelAction::bank:
          add ({ { -11, 9 },
                 { -5, 2 },
                 { 1, -2 },
                 { 11, -4 },
                 { 11, -8 },
                 { -11, -8 } });
          break;
        case WheelAction::jump_ramp:
          add ({ { -11, -7 },
                 { -11, -4 },
                 { 0, -2 },
                 { 11, 7 },
                 { 11, 3 },
                 { 2, -5 } });
          add ({ { 7, -2 }, { 10, 0 }, { 10, -8 }, { 7, -8 } });
          break;
        case WheelAction::raft:
          add ({ { -11, -2 }, { 11, -2 }, { 11, -6 }, { -11, -6 } });
          add ({ { -9, -2 }, { -9, 10 }, { 3, 7 }, { -6, 4 }, { -6, -2 } });
          add ({ { -11, -8 }, { 11, -8 }, { 11, -10 }, { -11, -10 } });
          break;
        case WheelAction::kiosk: {
          Pen scoop ({ 6, 4 });
          scoop.arc (0, 4, 6, {}, full_turn);
          outlines.push_back (scoop.close ());
          add ({ { -5, -3 }, { 5, -3 }, { 0, -12 } });
          break;
        }
        case WheelAction::queue:
          for (int i : { -7, 0, 7 }) {
            Pen head ({ i + 2.5f, 5 });
            head.arc (i, 5, 2.5f, {}, full_turn);
            outlines.push_back (head.close ());
            add ({ { i - 2.5f, 1 },
                   { i + 2.5f, 1 },
                   { i + 2.f, -8 },
                   { i - 2.f, -8 } });
          }
          break;
        case WheelAction::dispatch:
          add ({ { -10, -9 },
                 { 10, -9 },
                 { 10, -5 },
                 { 1, -5 },
                 { 8, 7 },
                 { 5, 9 },
                 { -3, -5 },
                 { -10, -5 } });
          break;
        case WheelAction::rides:
          return shared::outline (shared::Icon::steering);
        case WheelAction::chart:
          return shared::outline (shared::Icon::map);
        case WheelAction::phone:
          return shared::outline (shared::Icon::phone);
        case WheelAction::view:
          return shared::outline (shared::Icon::camera);
        case WheelAction::mail:
          return shared::outline (shared::Icon::mail);
        case WheelAction::sell:
          return shared::outline (shared::Icon::coin);
        case WheelAction::basket:
          return shared::outline (shared::Icon::basket);
        case WheelAction::scan:
          outlines = { circle (9, false),
                       circle (7, true),
                       circle (2.5f, false) };
          add ({ { 6, -1 }, { 12, -1 }, { 12, 1 }, { 6, 1 } });
          add ({ { -6, -1 }, { -12, -1 }, { -12, 1 }, { -6, 1 } });
          add ({ { -1, 6 }, { -1, 12 }, { 1, 12 }, { 1, 6 } });
          add ({ { -1, -6 }, { -1, -12 }, { 1, -12 }, { 1, -6 } });
          break;
        case WheelAction::leave:
          return shared::outline (shared::Icon::approach);
        case WheelAction::chair:
          return shared::outline (shared::Icon::chair);
        case WheelAction::pack:
          return shared::outline (shared::Icon::pack);
        case WheelAction::inspect:
          return shared::outline (shared::Icon::inspect);
        case WheelAction::approach:
          return shared::outline (shared::Icon::approach);
        case WheelAction::haul: {
          Pen rope ({ -1, 1.5f });
          rope.bend ({ -14, 14 }, { -14, 0 });
          rope.bend ({ -14, -14 }, { -1, -1.5f });
          rope.line ({ 6, -1.5f });
          rope.line ({ 6, -6 });
          rope.line ({ 14, 0 });
          rope.line ({ 6, 6 });
          rope.line ({ 6, 1.5f });
          outlines.push_back (rope.close ());
          Pen loop ({ -4, 0 });
          loop.bend ({ -11, -7 }, { -11, 0 });
          loop.bend ({ -11, 7 }, { -4, 0 });
          outlines.push_back (loop.close ());
          break;
        }
        case WheelAction::controls:
          return shared::outline (shared::Icon::controls);
        case WheelAction::undo:
        case WheelAction::back:
          return shared::outline (shared::Icon::back);
        case WheelAction::ladder:
          return shared::outline (shared::Icon::ladder);
        case WheelAction::door:
          return shared::outline (shared::Icon::door);
        case WheelAction::log:
          return shared::outline (shared::Icon::log);
        case WheelAction::mushroom: {
          Pen cap ({ -12, .5f });
          cap.bend ({ -10, 10 }, { 0, 10 });
          cap.bend ({ 10, 10 }, { 12, .5f });
          cap.bend ({ 6, -1.6f }, { -12, .5f });
          outlines.push_back (cap.close ());
          Pen stem ({ -2.35f, -1.5f });
          stem.line ({ 2.4f, -1.9f });
          stem.bend ({ 3, -4 }, { 4, -7 });
          stem.bend ({ 5, -12 }, { -1, -11 });
          stem.bend ({ -6, -10 }, { -3.4f, -5 });
          outlines.push_back (stem.close ());
          break;
        }
        case WheelAction::egg: {
          Pen shell ({ 0, 11 });
          shell.bend ({ 7, 10 }, { 8, -3 });
          shell.bend ({ 8, -11 }, { 0, -11 });
          shell.bend ({ -8, -11 }, { -8, -3 });
          shell.bend ({ -7, 10 }, { 0, 11 });
          outlines.push_back (shell.close ());
          break;
        }
        case WheelAction::cast_line: {
          // A striped cork, leaning against the current.
          add ({ { 1, 5 }, { 2.8f, 11 }, { 4.4f, 10.6f }, { 2.6f, 4.6f } });
          Pen cork ({ -4, 1 });
          cork.bend ({ -2, 8 }, { 2, 6 });
          cork.bend ({ 6, 5 }, { 4, -1.2f });
          cork.line ({ -4, 1 });
          outlines.push_back (cork.close ());
          Pen keel ({ -4, -.6f });
          keel.bend ({ -4, -5 }, { -2, -5.3f });
          keel.bend ({ 1, -6 }, { 3.5f, -2.6f });
          outlines.push_back (keel.close ());
          Pen wave ({ -13, -3 });
          wave.bend ({ -13, -8 }, { 0, -8 });
          wave.bend ({ 12, -8 }, { 13, -3 });
          wave.bend ({ 13, -9.8f }, { 0, -10 });
          wave.bend ({ -13, -10 }, { -13, -3 });
          outlines.push_back (wave.close ());
          break;
        }
        case WheelAction::canteen: {
          // A field flask with a drop cut out of its enamel.
          add ({ { -4.4f, 9.2f },
                 { -4.4f, 12.1f },
                 { 4.4f, 12.1f },
                 { 4.4f, 9.2f } });
          Pen flask ({ -3.4f, 7.8f });
          flask.line ({ 3.4f, 7.8f });
          flask.line ({ 3.4f, 6.1f });
          flask.bend ({ 8.6f, 5.2f }, { 8.6f, -.3f });
          flask.line ({ 8.6f, -6.5f });
          flask.bend ({ 8.6f, -11.2f }, { 4.f, -11.2f });
          flask.line ({ -4.f, -11.2f });
          flask.bend ({ -8.6f, -11.2f }, { -8.6f, -6.5f });
          flask.line ({ -8.6f, -.3f });
          flask.bend ({ -8.6f, 5.2f }, { -3.4f, 6.1f });
          outlines.push_back (flask.close ());
          Pen drop ({ 0, 3.9f });
          drop.bend ({ -4.1f, -1.7f }, { -4.1f, -3.8f });
          drop.bend ({ -4.1f, -7.7f }, { 0, -7.7f });
          drop.bend ({ 4.1f, -7.7f }, { 4.1f, -3.8f });
          drop.bend ({ 4.1f, -1.7f }, { 0, 3.9f });
          outlines.push_back (drop.close ());
          break;
        }
        case WheelAction::skillet: {
          Pen pan ({ -13, -1 });
          pan.line ({ 5, -1 });
          pan.line ({ 12, 3 });
          pan.line ({ 13, .8f });
          pan.line ({ 5, -3 });
          pan.bend ({ 4, -8 }, { 1, -8 });
          pan.line ({ -7, -8 });
          pan.bend ({ -11, -8 }, { -13, -1 });
          outlines.push_back (pan.close ());
          constexpr OutlinePoint tips[] { { -9.f, 9.5f },
                                          { -4.1f, 12.f },
                                          { 1.f, 10.25f } };
          for (const auto [x, h] : tips) {
            Pen steam ({ x, 1 });
            steam.bend ({ x - 3, .46f * h }, { x + .2f, h });
            steam.bend ({ x, .71f * h }, { x + 1, 5 });
            steam.bend ({ x + 2, 3 }, { x, 1 });
            outlines.push_back (steam.close ());
          }
          break;
        }
        case WheelAction::blanket:
        case WheelAction::quilt: {
          // The two bedding patterns match the wool in the room. Keep
          // stripes and stars distinct even with colour turned down.
          Pen pillow ({ -6, 6 });
          pillow.bend ({ -9, 12 }, { 0, 11 });
          pillow.bend ({ 9, 12 }, { 6, 6 });
          outlines.push_back (pillow.close ());
          outlines.push_back (rounded_rect (18, 9.3f, 1.8f, true));
          if (kind == WheelAction::blanket) {
            for (const auto x : { -3.7f, 3.7f })
              add (
                { { x - 1, -3 }, { x + 1, -3 }, { x + 1, 3 }, { x - 1, 3 } });
          } else {
            add ({ { 0, 3.37f },
                   { -1.32f, 1.13f },
                   { -4.1f, 0 },
                   { -1.32f, -1.13f },
                   { 0, -3.37f },
                   { 1.32f, -1.13f },
                   { 4.1f, 0 },
                   { 1.32f, 1.13f } });
          }
          add ({ { -9, -6.4f }, { 9, -6.4f }, { 9, -9.5f }, { -9, -9.5f } });
          break;
        }
        case WheelAction::rest: {
          Pen moon ({ 5, 11 });
          moon.bend ({ -6, 4 }, { 1, -3 });
          moon.bend ({ 5, -7 }, { 11, -3 });
          moon.bend ({ 8, -11 }, { 0, -11 });
          moon.bend ({ -11, -11 }, { -11, 0 });
          moon.bend ({ -11, 12 }, { 5, 11 });
          outlines.push_back (moon.close ());
          add ({ { 7, 9 },
                 { 8, 6 },
                 { 11, 5 },
                 { 8, 4 },
                 { 7, 1 },
                 { 6, 4 },
                 { 3, 5 },
                 { 6, 6 } });
          break;
        }
        case WheelAction::hammock: {
          Pen sling ({ -12.f, 6.f });
          sling.bend ({ 0.f, -8.7f }, { 12.f, 6.f });
          sling.bend ({ 0.f, -20.5f }, { -12.f, 6.f });
          outlines.push_back (sling.close ());
          for (const auto x : { -12.f, 12.f })
            add (
              { { x - 1, -8 }, { x + 1, -8 }, { x + 1, 10 }, { x - 1, 10 } });
          break;
        }
        case WheelAction::row:
          break;
        case WheelAction::skis: {
          // A pair seen from the side with upturned shovels and a pole.
          for (const auto dy : { -7.f, -.5f }) {
            Pen ski ({ -11, dy });
            ski.line ({ 8, dy });
            ski.bend ({ 12, dy }, { 12, dy + 4.4f });
            ski.bend ({ 10, dy + 2.25f }, { 7, dy + 2.25f });
            ski.line ({ 2, dy + 2.25f });
            ski.line ({ 2, dy + 4.f });
            ski.line ({ -4, dy + 4.f });
            ski.line ({ -4, dy + 2.25f });
            ski.line ({ -11, dy + 2.25f });
            outlines.push_back (ski.close ());
          }
          add ({ { -10, 6 }, { 9, 6 }, { 9, 7.3f }, { -10, 7.3f } });
          add ({ { -11, 5.4f }, { -6, 5.4f }, { -6, 8 }, { -11, 8 } });
          add ({ { 6, 4.7f }, { 7.4f, 4.7f }, { 7.4f, 8.7f }, { 6, 8.7f } });
          break;
        }
        case WheelAction::skates:
        case WheelAction::boots: {
          // A tall cuff, three lace notches and a rolled toe.
          Pen shoe ({ -8, 8 });
          shoe.line ({ -1, 7 });
          shoe.line ({ -1, 5.2f });
          shoe.line ({ -4.7f, 5.7f });
          shoe.line ({ -4, 4.7f });
          shoe.line ({ -.6f, 4.1f });
          shoe.line ({ 0, 2.8f });
          shoe.line ({ -3.4f, 3.4f });
          shoe.line ({ -2.7f, 2.35f });
          shoe.line ({ .7f, 1.65f });
          shoe.line ({ 1.8f, .4f });
          shoe.line ({ -1.5f, .8f });
          shoe.line ({ -.6f, -.3f });
          shoe.line ({ 3, -.65f });
          shoe.bend ({ 4, -1.45f }, { 7, -1.6f });
          shoe.bend ({ 10, -1.8f }, { 9.5f, -4.4f });
          shoe.line ({ 1.f, -4.4f });
          shoe.line ({ -4, -3.6f });
          shoe.line ({ -4, -4.3f });
          shoe.line ({ -8.7f, -4.3f });
          shoe.bend ({ -9, -2 }, { -8, .4f });
          outlines.push_back (shoe.close ());
          if (kind == WheelAction::skates) {
            add ({ { -7.5f, -4 },
                   { -5.3f, -4 },
                   { -5.5f, -7.2f },
                   { -7, -7.2f } });
            add ({ { 3, -4 }, { 6, -4 }, { 5, -7.1f }, { 3.5f, -7.1f } });
            Pen blade ({ -10.f, -6.8f });
            blade.line ({ 6.f, -6.8f });
            blade.bend ({ 9.f, -6.8f }, { 11.f, -4.5f });
            blade.bend ({ 10.4f, -8.35f }, { 5.f, -8.35f });
            blade.line ({ -8.25f, -8.35f });
            outlines.push_back (blade.close ());
          } else {
            add ({ { -9, -5 },
                   { 10, -5 },
                   { 10, -6.4f },
                   { 8, -7.2f },
                   { 6, -7.2f },
                   { 5.5f, -6.4f },
                   { 5, -7.2f },
                   { 2, -7.2f },
                   { 1.6f, -6.4f },
                   { 1, -7.2f },
                   { -1, -7.2f },
                   { -2, -6.3f },
                   { -4, -6.3f },
                   { -4, -7.2f },
                   { -9, -7.2f } });
          }
          break;
        }
        case WheelAction::weather: {
          Pen cloud ({ -7, -5 });
          cloud.bend ({ -16, -4 }, { -11, 3 });
          cloud.bend ({ -10, 5 }, { -6, 5 });
          cloud.bend ({ 0, 15 }, { 6, 4 });
          cloud.bend ({ 12, 5 }, { 12, -1 });
          cloud.bend ({ 12, -5 }, { 7, -5 });
          outlines.push_back (cloud.close ());
          break;
        }
        case WheelAction::season: {
          Pen leaf ({ -8, -6 });
          leaf.bend ({ -13, 6 }, { 10, 11 });
          leaf.bend ({ 12, -10 }, { -5, -8 });
          leaf.line ({ 5, 5 });
          outlines.push_back (leaf.close ());
          break;
        }
        case WheelAction::next_hour:
          return shared::outline (shared::Icon::timepiece);
        case WheelAction::pause:
        case WheelAction::freeze_time:
          return shared::outline (shared::Icon::pause);
        case WheelAction::town:
          add ({ { -11, 1 },
                 { 0, 11 },
                 { 11, 1 },
                 { 9, 1 },
                 { 9, -9 },
                 { 2, -9 },
                 { 2, -1 },
                 { -2, -1 },
                 { -2, -9 },
                 { -9, -9 },
                 { -9, 1 } });
          break;
        case WheelAction::places:
          outlines = { circle (9, false), circle (5, true) };
          add ({ { -5, -7 }, { 5, -7 }, { 0, -13 } });
          break;
        case WheelAction::grove:
        case WheelAction::forests:
          add ({ { 0, 11 },
                 { 7, 1 },
                 { 4, 1 },
                 { 10, -6 },
                 { 2, -6 },
                 { 2, -10 },
                 { -2, -10 },
                 { -2, -6 },
                 { -10, -6 },
                 { -4, 1 },
                 { -7, 1 } });
          break;
        case WheelAction::snow:
          for (int i = 0; i < 6; ++i) {
            const auto angle = i * full_turn / 6;
            Pen ray (polar (2, angle - .52f * u::rad));
            ray.line (polar (10, angle - .11f * u::rad));
            ray.line (polar (10, angle + .11f * u::rad));
            ray.line (polar (2, angle + .52f * u::rad));
            outlines.push_back (ray.close ());
          }
          break;
        case WheelAction::pond:
        case WheelAction::lakes: {
          Pen drop ({ 0, 11 });
          drop.bend ({ 15, -9 }, { 0, -9 });
          drop.bend ({ -15, -9 }, { 0, 11 });
          outlines.push_back (drop.close ());
          break;
        }
        case WheelAction::crater:
        case WheelAction::coast:
          add ({ { -10, 0 }, { -4, 6 }, { 0, 3 }, { 4, 8 }, { 10, 0 } });
          for (const auto y : { -4.f, -9.f })
            add ({ { -10, y }, { -10, y + 2 }, { 10, y + 2 }, { 10, y } });
          break;
        case WheelAction::layout_seed:
          for (const auto x : { -10.f, 1.f })
            for (const auto y : { -10.f, 1.f })
              add ({ { x, y }, { x, y + 9 }, { x + 9, y + 9 }, { x + 9, y } });
          break;
        case WheelAction::defaults:
          outlines.push_back (
            stroked_arc (8.f, 1.3f, 3.f * u::rad, 8.6f * u::rad));
          add ({ { -10, 3 }, { -8, 11 }, { -2, 4 } });
          break;
        case WheelAction::create_world:
        case WheelAction::run_time:
        case WheelAction::resume: {
          Pen play ({ -5.8f, -7.5f });
          play.line ({ -5.8f, 7.5f });
          play.bend ({ -5.8f, 9.5f }, { -4.1f, 8.5f });
          play.line ({ 8.6f, 1.1f });
          play.bend ({ 10.4f, 0 }, { 8.6f, -1.1f });
          play.line ({ -4.1f, -8.5f });
          play.bend ({ -5.8f, -9.5f }, { -5.8f, -7.5f });
          outlines.push_back (play.close ());
          break;
        }
        case WheelAction::quit:
          outlines.push_back (
            stroked_arc (7.6f, 1.38f, 2.08f * u::rad, 5.265f * u::rad));
          add (
            { { -1.42f, 9.5f }, { 1.42f, 9.5f }, { 1.42f, 0 }, { -1.42f, 0 } });
          break;
        case WheelAction::peak:
        case WheelAction::mountains:
        case WheelAction::customize:
        case WheelAction::new_world: {
          // Two summits, a snow line and a plus in open sky.
          add ({ { -12, -7 },
                 { -3, 7 },
                 { 6, -7 },
                 { 2, -7 },
                 { -3, 1.6f },
                 { -8, -7 } });
          add ({ { 4, -1.1f }, { 6, 1.7f }, { 12, -7 }, { 8.2f, -7 } });
          add ({ { -7, -7 },
                 { -4.3f, -3 },
                 { -2.6f, -4.3f },
                 { -1.2f, -3.4f },
                 { 1, -7 } });
          if (kind != WheelAction::new_world)
            break;
          add ({ { 5.3f, 10 },
                 { 7.5f, 10 },
                 { 7.5f, 7.5f },
                 { 10, 7.5f },
                 { 10, 5.3f },
                 { 7.5f, 5.3f },
                 { 7.5f, 2.8f },
                 { 5.3f, 2.8f },
                 { 5.3f, 5.3f },
                 { 2.8f, 5.3f },
                 { 2.8f, 7.5f },
                 { 5.3f, 7.5f } });
          break;
        }
        case WheelAction::pogo:
          add ({ { -6, 9 },
                 { 6, 9 },
                 { 6, 7.2f },
                 { 1, 7.2f },
                 { 1, 3.8f },
                 { -1, 3.8f },
                 { -1, 7.2f },
                 { -6, 7.2f } });
          for (int i = 0; i < 4; ++i) {
            const float y = 2.8f - 1.7f * i;
            add ({ { -2.3f, y },
                   { 2.3f, y + .9f },
                   { 2.3f, y - .2f },
                   { -2.3f, y - 1.1f } });
          }
          add ({ { -5.5f, -3.9f },
                 { 5.5f, -3.9f },
                 { 5.5f, -5.7f },
                 { 1, -5.7f },
                 { 1, -8.2f },
                 { 1.8f, -8.2f },
                 { 1.8f, -10 },
                 { -1.8f, -10 },
                 { -1.8f, -8.2f },
                 { -1, -8.2f },
                 { -1, -5.7f },
                 { -5.5f, -5.7f } });
          break;
        case WheelAction::fukusima: {
          // A pair of eighth notes over the river.
          add ({ { -5, -2 },
                 { -5, 9 },
                 { 9, 11 },
                 { 9, 0 },
                 { 7, 0 },
                 { 7, 6 },
                 { -3, 4.5f },
                 { -3, -2 } });
          for (int i : { 0, 1 }) {
            const auto x = 12.f * i - 7, y = 2.f * i - 3;
            Pen note ({ x - 4, y });
            note.bend ({ x - 3, y + 3 }, { x + 4, y + 2 });
            note.bend ({ x + 4, y - 3 }, { x, y - 3 });
            note.bend ({ x - 4, y - 3 }, { x - 4, y });
            outlines.push_back (note.close ());
          }
          Pen wave ({ -11, -9 });
          wave.bend ({ -6, -6 }, { 0, -8 });
          wave.bend ({ 6, -10 }, { 11, -7 });
          wave.line ({ 11, -9 });
          wave.bend ({ 6, -12 }, { 0, -10 });
          wave.bend ({ -6, -8 }, { -11, -11 });
          outlines.push_back (wave.close ());
          break;
        }
        case WheelAction::kalna: {
          // Two new leaves above a garden bed.
          Pen sprout ({ -1, -6 });
          sprout.bend ({ -1, -1 }, { -4, -1 });
          sprout.bend ({ -10, -1 }, { -11, 6 });
          sprout.bend ({ -3, 7 }, { 0, 0 });
          sprout.bend ({ 1, 10 }, { 11, 11 });
          sprout.bend ({ 10, 2 }, { 4, 1 });
          sprout.bend ({ 1, 0 }, { 1, -6 });
          outlines.push_back (sprout.close ());
          add ({ { -10, -7 }, { 10, -7 }, { 10, -10 }, { -10, -10 } });
          break;
        }
        case WheelAction::hola:
        case WheelAction::sauna: {
          // A pitched roof, two cedar planks and rising steam.
          add ({ { -12, .5f },
                 { -2, 8 },
                 { 8, .5f },
                 { 6, -.3f },
                 { -2, 5.4f },
                 { -10, -.3f } });
          add ({ { -10, -1.5f },
                 { -7.5f, -1.5f },
                 { -7.5f, -6.5f },
                 { -4.5f, -6.5f },
                 { -4.5f, .8f },
                 { .5f, .8f },
                 { .5f, -6.5f },
                 { 3.5f, -6.5f },
                 { 3.5f, -1.5f },
                 { 6, -1.5f },
                 { 6, -9 },
                 { -10, -9 } });
          for (const points_t offset : { 6.f * u::pt, 10.f * u::pt }) {
            const auto x = offset.numerical_value_in (u::pt);
            Pen curl ({ x, 3 });
            curl.bend ({ x - 4, 6 }, { x, 10 });
            curl.bend ({ x - .8f, 7.7f }, { x + .4f, 6 });
            curl.bend ({ x + 1.5f, 4.5f }, { x, 3 });
            outlines.push_back (curl.close ());
          }
          break;
        }
        case WheelAction::flame: {
          Pen flame ({ -1, 11 });
          flame.bend ({ 6, 6 }, { 4, 1 });
          flame.bend ({ 7, 2 }, { 7, 5 });
          flame.bend ({ 13, -7 }, { 1, -10 });
          flame.bend ({ 5, -5 }, { 0, -.5f });
          flame.bend ({ -5, -6 }, { -1, -10 });
          flame.bend ({ -12, -8 }, { -8, 3 });
          flame.bend ({ -7, .4f }, { -6, .2f });
          flame.bend ({ -.3f, 5 }, { -1, 11 });
          outlines.push_back (flame.close ());
          break;
        }
        case WheelAction::draft:
          for (const auto y : { 4.f, -1.f, -6.f }) {
            Pen wind ({ -11, y });
            wind.line ({ 5 + y * .5f, y });
            wind.bend ({ 10 + y * .5f, y }, { 7 + y * .5f, y + 3.8f });
            wind.bend ({ 14 + y * .5f, y - 2 }, { 5 + y * .5f, y - 2 });
            wind.line ({ -11, y });
            outlines.push_back (wind.close ());
          }
          break;
        case WheelAction::ladle: {
          Pen bowl ({ -12, 0 });
          bowl.line ({ -1, 0 });
          bowl.line ({ 10, 9 });
          bowl.bend ({ 12, 10 }, { 12, 7 });
          bowl.line ({ 1, -2 });
          bowl.bend ({ -6, -12 }, { -12, 0 });
          outlines.push_back (bowl.close ());
          Pen drop ({ 5, -1 });
          drop.bend ({ -.4f, -9 }, { 5, -9 });
          drop.bend ({ 10.4f, -9 }, { 5, -1 });
          outlines.push_back (drop.close ());
          break;
        }
        case WheelAction::radar_station:
          add ({ { -10, 7 }, { 7, -3 }, { 2, -5 }, { -4, -4 }, { -9, 1 } });
          add ({ { -3, -4 }, { -1, -4 }, { -1, -8 }, { -6, -8 } });
          add ({ { -2, 1 }, { 2, 8 }, { 4, 7 }, { 0, 0 } });
          break;
        case WheelAction::fire_station:
          add ({ { -11, 4 },
                 { 0, 9 },
                 { 11, 4 },
                 { 11, 1 },
                 { 0, 6 },
                 { -11, 1 } });
          add ({ { -10, 0 }, { -6, 0 }, { -6, -8 }, { -10, -8 } });
          add ({ { 6, 0 }, { 10, 0 }, { 10, -8 }, { 6, -8 } });
          add ({ { -2, 2 },
                 { 2, 2 },
                 { 2, -1 },
                 { 5, -1 },
                 { 5, -5 },
                 { 2, -5 },
                 { 2, -8 },
                 { -2, -8 },
                 { -2, -5 },
                 { -5, -5 },
                 { -5, -1 },
                 { -2, -1 } });
          break;
        case WheelAction::rally_start:
          add ({ { -9, 9 }, { -7, 9 }, { -7, -9 }, { -9, -9 } });
          add ({ { -7, 9 }, { -3, 9 }, { -3, 5 }, { -7, 5 } });
          add ({ { -3, 5 }, { 1, 5 }, { 1, 1 }, { -3, 1 } });
          add ({ { 1, 9 }, { 5, 9 }, { 5, 5 }, { 1, 5 } });
          add ({ { 5, 5 }, { 9, 5 }, { 9, 1 }, { 5, 1 } });
          break;
        case WheelAction::downhill_start:
          add ({ { -12, -8 }, { -3, 8 }, { 3, -1 }, { 7, 4 }, { 13, -8 } });
          break;
        case WheelAction::airfield:
          add ({ { -2, 7 },
                 { 0, 10 },
                 { 2, 7 },
                 { 2, 3 },
                 { 12, -1 },
                 { 12, -3 },
                 { 2, -1 },
                 { 2, -6 },
                 { 5, -8 },
                 { 5, -9 },
                 { 0, -8 },
                 { -5, -9 },
                 { -5, -8 },
                 { -2, -6 },
                 { -2, -1 },
                 { -12, -3 },
                 { -12, -1 },
                 { -2, 3 } });
          break;
        case WheelAction::cable_car:
          add ({ { -12, 7 }, { 12, 12 }, { 12, 10 }, { -12, 5 } });
          add ({ { -1, 8 }, { 1, 8 }, { 1, 4 }, { -1, 4 } });
          add ({ { -8, 4 }, { 8, 4 }, { 10, 1 }, { -10, 1 } });
          add ({ { -10, -4 }, { 10, -4 }, { 8, -9 }, { -8, -9 } });
          for (int i : { -9, 0, 9 }) {
            const auto x = static_cast<float> (i);
            add ({ { x - 1, 1 }, { x + 1, 1 }, { x + 1, -4 }, { x - 1, -4 } });
          }
          break;
        case WheelAction::station:
          add ({ { -10, 5 }, { 4, 5 }, { 9, 1 }, { -10, 1 } });
          add ({ { -10, -.5f },
                 { 10, -.5f },
                 { 12, -3 },
                 { 10, -4 },
                 { -10, -4 } });
          for (float x : { -9.f, -5.f, -1.f, 3.f })
            add ({ { x, 2 }, { x + 1.5f, 2 }, { x + 1.5f, -1 }, { x, -1 } });
          add ({ { -10, -5 }, { 9, -5 }, { 7, -7 }, { -8, -7 } });
          add ({ { -5, 6 }, { 2, 6 }, { 0, 7.5f }, { -4, 7.5f } });
          break;
        case WheelAction::ferry:
          add ({ { -11, -2 }, { 12, -2 }, { 8, -6 }, { -9, -6 } });
          add ({ { -9, -1 }, { -8, 2 }, { 6, 2 }, { 9, -1 } });
          add ({ { -6, 3 }, { -6, 5 }, { 4, 5 }, { 6, 3 } });
          add ({ { -4, 5 }, { -4, 8 }, { -2, 8 }, { -2, 5 } });
          break;
        default:
          break;
        }
        return outlines;
      }

      // Side-on silhouettes, 24 by 18 points. The bicycle's open diamond,
      // the motorbike's tank, the tractor's big rear wheel, and the
      // helicopter's rotor must read without words or colour.
      std::vector<OutlineContour> vehicle_outline (Machine vehicle) {
        std::vector<OutlineContour> outlines;
        const auto polygon = [&] (std::initializer_list<OutlinePoint> points) {
          Pen pen (*points.begin ());
          for (auto point = points.begin () + 1; point != points.end ();
               ++point)
            pen.line (*point);
          outlines.push_back (pen.close ());
        };
        const auto stroke = [&] (OutlinePoint a, OutlinePoint b, float width) {
          const float n = std::hypot (b.x - a.x, b.y - a.y);
          const float x = (b.y - a.y) * 0.5f * width / n;
          const float y = (a.x - b.x) * 0.5f * width / n;
          polygon ({ { a.x + x, a.y + y },
                     { b.x + x, b.y + y },
                     { b.x - x, b.y - y },
                     { a.x - x, a.y - y } });
        };
        const auto wheel = [&] (float x, float y, float radius, float width) {
          for (bool hole : { false, true }) {
            OutlineContour contour = circle (radius - (hole ? width : 0), hole);
            for (auto& curve : contour)
              for (OutlinePoint* p : { &curve.p1, &curve.p2, &curve.p3 }) {
                p->x += x;
                p->y += y;
              }
            outlines.push_back (std::move (contour));
          }
        };
        switch (vehicle) {
        case Machine::bike:
          wheel (-7, -4, 4, 1.5f);
          wheel (7, -4, 4, 1.5f);
          stroke ({ -7, -4 }, { -1, -2 }, 1.7f);
          stroke ({ 7, -4 }, { 3, 6 }, 1.8f);
          stroke ({ 1, 6 }, { 4, 6 }, 1.6f);
          // High beak, dipped seat and kicked-up racing tail.
          polygon ({ { 3, 3 }, { 8, 4 }, { 11, 3 }, { 4, 2 } });
          polygon ({ { -10, 5 },
                     { -3, 3 },
                     { 1, 4 },
                     { 4, 3 },
                     { 2, -2 },
                     { -2, -3 },
                     { -4, 1 } });
          break;
        case Machine::mountain_bike:
          wheel (-7, -4, 4, 1.3f);
          wheel (7, -4, 4, 1.3f);
          stroke ({ -7, -4 }, { -3, 3 }, 1.5f);
          stroke ({ -3, 3 }, { 0, -4 }, 1.5f);
          stroke ({ 0, -4 }, { -7, -4 }, 1.5f);
          stroke ({ -3, 3 }, { 4, 3 }, 1.5f);
          stroke ({ 4, 3 }, { 0, -4 }, 1.5f);
          stroke ({ 7, -4 }, { 3, 6 }, 1.5f);
          stroke ({ 3, 6 }, { 6, 6 }, 1.5f);
          stroke ({ -5, 5 }, { -1, 5 }, 1.8f);
          stroke ({ -3, 5 }, { -3, 3 }, 1.5f);
          break;
        case Machine::jeep:
          wheel (-7, -5, 3.2f, 1.8f);
          wheel (7, -5, 3.2f, 1.8f);
          polygon ({ { -11, -3 },
                     { 11, -3 },
                     { 11, 1 },
                     { 5, 2 },
                     { 3, 7 },
                     { -9, 7 },
                     { -9, 1 },
                     { -11, 1 } });
          // Windows wind against the body, leaving two clear openings.
          polygon ({ { -7, 2 }, { -7, 5 }, { -3, 5 }, { -3, 2 } });
          polygon ({ { -1, 2 }, { -1, 5 }, { 2, 5 }, { 3, 2 } });
          break;
        case Machine::caddy:
          wheel (-7, -5, 3, 1.6f);
          wheel (7, -5, 3, 1.6f);
          polygon ({ { -12, -3 },
                     { 12, -3 },
                     { 12, 0 },
                     { 8, 1 },
                     { 5, 6 },
                     { -1, 6 },
                     { -2, 0 },
                     { -12, 0 } });
          polygon ({ { 0, 1 }, { 1, 4 }, { 4, 4 }, { 6, 1 } });
          break;
        case Machine::tractor:
          wheel (-6, -3, 5.3f, 2.7f);
          wheel (8, -5, 3.2f, 1.8f);
          polygon ({ { -2, -3 },
                     { 10, -3 },
                     { 10, 2 },
                     { 0, 2 },
                     { -1, 0 },
                     { -3, 0 } });
          stroke ({ 6, 2 }, { 6, 7 }, 2);
          stroke ({ -5, 3 }, { -1, 3 }, 2);
          stroke ({ -1, 1 }, { 1, 5 }, 1.5f);
          stroke ({ -1, 5 }, { 3, 5 }, 1.5f);
          break;
        case Machine::helicopter:
          polygon ({ { -4, -2 },
                     { 7, -2 },
                     { 10, 0 },
                     { 8, 3 },
                     { 4, 5 },
                     { -2, 4 } });
          polygon ({ { 3, 0 }, { 3, 3 }, { 5, 3 }, { 7, 0 } });
          stroke ({ -3, 1 }, { -11, 3 }, 2);
          stroke ({ -11, 1 }, { -11, 6 }, 1.7f);
          stroke ({ 0, 4 }, { 0, 7 }, 1.5f);
          stroke ({ -10, 7 }, { 11, 7 }, 1.5f);
          stroke ({ -2, -2 }, { -3, -5 }, 1.5f);
          stroke ({ 5, -2 }, { 6, -5 }, 1.5f);
          stroke ({ -6, -5 }, { 10, -5 }, 1.7f);
          break;
        case Machine::long_john:
          // The big wheel behind, the box low between, the small wheel
          // ahead, and the saddle and bars over the back.
          wheel (-9, -3, 4, 1.3f);
          wheel (10, -4, 3, 1.2f);
          polygon ({ { -3, -6 }, { 7, -6 }, { 8, -1 }, { -3, -1 } });
          stroke ({ -9, -3 }, { -3, -3 }, 1.5f);
          stroke ({ -4, -3 }, { -7, 4 }, 1.5f);
          stroke ({ -10, 5 }, { -5, 5 }, 1.8f);
          stroke ({ -2, -1 }, { -2, 5 }, 1.5f);
          stroke ({ -3, 6 }, { 1, 6 }, 1.5f);
          stroke ({ 8, -1 }, { 10, -4 }, 1.4f);
          break;
        case Machine::boat:
          polygon ({ { -9, 0 }, { 12, 2 }, { 8, -5 }, { -6, -5 } });
          stroke ({ -9, 2 }, { 12, 4 }, 1.4f);
          polygon ({ { -7, 3 }, { -2, 3 }, { -2, 7 }, { -7, 7 } });
          stroke ({ -5, 4 }, { -11, -7 }, 1.4f);
          break;
        case Machine::snowmobile:
          polygon ({ { -10, 0 },
                     { 11, 1 },
                     { 5, 6 },
                     { 1, 6 },
                     { -1, 3 },
                     { -9, 3 } });
          stroke ({ -8, -2 }, { 1, -2 }, 4.0f);
          stroke ({ 6, 0 }, { 7, -4 }, 1.6f);
          stroke ({ 3, -4 }, { 12, -4 }, 1.6f);
          stroke ({ 12, -4 }, { 14, -2 }, 1.5f);
          break;
        case Machine::fire_truck:
          // Forward-control cab, rear tank box, roof ladder, and twin wheels.
          polygon ({ { -12, -1 },
                     { 12, -1 },
                     { 12, 7 },
                     { 5, 7 },
                     { 5, 8 },
                     { -12, 8 } });
          stroke ({ -11, 9.5f }, { 4, 9.5f }, 1.4f);
          stroke ({ 7, 8 }, { 10, 8 }, 1.6f);
          wheel (-7, -3.5f, 3.3f, 1.8f);
          wheel (7, -3.5f, 3.3f, 1.8f);
          break;
        case Machine::pickup:
          // Classic open-bed 4x4 pickup: bonnet, extended cab, open cargo bed,
          // roll bar behind the cab, and big all-terrain tyres.
          polygon ({ { -12, -1 },
                     { 12, -1 },
                     { 12, 3.5f },
                     { 5, 4 },
                     { 2.5f, 8.5f },
                     { -3, 8.5f },
                     { -3, 3.5f },
                     { -12, 3.5f } });
          stroke ({ -4.5f, 3.5f }, { -4.5f, 8.8f }, 1.4f);
          stroke ({ -4.5f, 8.2f }, { -8.5f, 3.5f }, 1.2f);
          wheel (-7, -3.2f, 3.4f, 1.8f);
          wheel (7, -3.2f, 3.4f, 1.8f);
          break;
        case Machine::harvester:
          // Nordic forest harvester: sloped rear engine hood, high panoramic
          // cab, arched hydraulic forestry crane & hanging head, massive tyres.
          polygon ({ { -11, -1 },
                     { 7, -1 },
                     { 7, 3 },
                     { 3, 9 },
                     { -3, 9 },
                     { -4, 4.5f },
                     { -11, 3.5f } });
          stroke ({ 4, 2.5f }, { 8.5f, 10.5f }, 1.8f);
          stroke ({ 8.5f, 10.5f }, { 13.5f, 6.5f }, 1.5f);
          stroke ({ 13.5f, 6.5f }, { 13.5f, 1.5f }, 2.2f);
          wheel (-6.5f, -3.4f, 4.0f, 2.0f);
          wheel (3.5f, -3.4f, 4.0f, 2.0f);
          break;
        case Machine::rally_car:
          // Wide-body Group B rally coupe: low sloped nose, rally light pod,
          // fastback roof, big rear wing spoiler, and gravel wheels.
          polygon ({ { -12, -1 },
                     { 12, -1 },
                     { 12, 2.5f },
                     { 5, 3.5f },
                     { 1, 7.2f },
                     { -5, 7.2f },
                     { -9, 3.8f },
                     { -12, 3.5f } });
          stroke ({ -11.5f, 3.5f }, { -12.5f, 7.5f }, 1.6f);
          stroke ({ -14, 7.5f }, { -10.5f, 7.5f }, 1.6f);
          stroke ({ 10.5f, 3.2f }, { 12.2f, 4.2f }, 1.5f);
          wheel (-7.2f, -2.8f, 3.1f, 1.7f);
          wheel (7.2f, -2.8f, 3.1f, 1.7f);
          break;
        case Machine::police_car:
          // A long estate: sloped bonnet, raked windshield, the roof run
          // straight back to an upright tailgate, and the light bar on top.
          polygon ({ { -12.5f, -1 },
                     { 12.5f, -1 },
                     { 12.5f, 2.6f },
                     { 5.5f, 3.6f },
                     { 2.5f, 7.0f },
                     { -11.5f, 7.0f },
                     { -12.5f, 4.0f } });
          stroke ({ -5.5f, 8.2f }, { -1.5f, 8.2f }, 1.8f);
          wheel (-7.6f, -2.8f, 3.1f, 1.7f);
          wheel (7.6f, -2.8f, 3.1f, 1.7f);
          break;
        case Machine::school_bus:
          stroke ({ -12, 0 }, { 12, 0 }, 4.f);
          stroke ({ -12, 8 }, { 12, 8 }, 2.f);
          for (int x = -12; x <= 12; x += 4)
            stroke ({ x * 1.f, 2 }, { x * 1.f, 8 }, 1.5f);
          wheel (-7.5f, -3.f, 3.4f, 1.8f);
          wheel (7.5f, -3.f, 3.4f, 1.8f);
          break;
        case Machine::crane_truck:
          // Cab and deck, the turntable's cabin, and the boom raised over
          // the cab with its hook.
          polygon ({ { -12, -1 },
                     { 12, -1 },
                     { 12, 6.4f },
                     { 6.5f, 6.4f },
                     { 6.5f, 1.6f },
                     { -12, 1.6f } });
          polygon ({ { -10, 1.6f }, { -4, 1.6f }, { -5, 6.0f }, { -10, 6 } });
          stroke ({ -9, 6.0f }, { 12, 12.5f }, 2.2f);
          stroke ({ 12, 12.5f }, { 12, 9.0f }, 1.2f);
          wheel (-7.5f, -3.0f, 3.4f, 1.8f);
          wheel (7.8f, -3.0f, 3.4f, 1.8f);
          break;
        case Machine::garbage_truck:
          // Forward cab + tall compactor box + sloped rear hopper.
          polygon ({ { -12, -1 },
                     { 12, -1 },
                     { 12, 8.2f },
                     { 5.5f, 8.2f },
                     { 5.5f, 9.2f },
                     { -9.5f, 9.2f },
                     { -13, 3.0f },
                     { -12, -1 } });
          wheel (-7.5f, -3.0f, 3.4f, 1.8f);
          wheel (7.8f, -3.0f, 3.4f, 1.8f);
          break;
        case Machine::timber_truck:
          // Logging cab + flatbed with vertical timber stakes & logs + rear
          // crane arm.
          polygon ({ { -12, -1 },
                     { 12, -1 },
                     { 12, 8.8f },
                     { 5.5f, 8.8f },
                     { 5.5f, 2.0f },
                     { -12, 2.0f } });
          stroke ({ -10, 2.0f }, { -10, 8.5f }, 1.6f);
          stroke ({ -4, 2.0f }, { -4, 8.5f }, 1.6f);
          stroke ({ 2, 2.0f }, { 2, 8.5f }, 1.6f);
          stroke ({ -10, 5.2f }, { 3, 5.2f }, 3.2f);
          wheel (-7.5f, -3.0f, 3.4f, 1.8f);
          wheel (7.8f, -3.0f, 3.4f, 1.8f);
          break;
        case Machine::plane:
          // High-wing bush propeller plane silhouette: fuselage, tailfin,
          // high wing, nose propeller, and tundra wheel.
          polygon ({ { -12, 0.5f },
                     { 11, 0.0f },
                     { 11, 3.4f },
                     { 3, 5.2f },
                     { -5, 4.0f },
                     { -12, 2.5f } });
          polygon (
            { { -12, 2.0f }, { -8, 2.0f }, { -11, 8.8f }, { -13, 8.8f } });
          stroke ({ -3, 5.8f }, { 8, 5.8f }, 2.2f);
          stroke ({ 12.2f, -4.0f }, { 12.2f, 7.0f }, 1.6f);
          wheel (3.5f, -3.5f, 2.8f, 1.4f);
          break;
        case Machine::monster_truck:
          // Tall lifted pickup cab riding on two giant oversized wheels!
          polygon ({ { -11, 2.0f },
                     { 11, 2.0f },
                     { 11, 6.2f },
                     { 5, 6.2f },
                     { 3.5f, 9.6f },
                     { -4.5f, 9.6f },
                     { -5.5f, 6.2f },
                     { -11, 6.2f } });
          wheel (-7.0f, -2.6f, 5.2f, 2.4f);
          wheel (7.0f, -2.6f, 5.2f, 2.4f);
          break;
        case Machine::ice_cream_truck:
          // Boxy ice cream van topped with a giant cone silhouette!
          polygon (
            { { -11, -1.0f }, { 11, -1.0f }, { 11, 6.2f }, { -11, 6.2f } });
          polygon ({ { -2.2f, 6.2f }, { 2.2f, 6.2f }, { 0.0f, 12.2f } });
          wheel (-6.8f, -3.0f, 3.2f, 1.6f);
          wheel (6.8f, -3.0f, 3.2f, 1.6f);
          break;
        case Machine::spaceship:
          polygon ({ { 0, 12 },
                     { 3, 5 },
                     { 12, -6 },
                     { 10, -8 },
                     { 3, -5 },
                     { 0, -7 },
                     { -3, -5 },
                     { -10, -8 },
                     { -12, -6 },
                     { -3, 5 } });
          break;
        case Machine::nasa_shuttle:
          // Iconic NASA Space Shuttle double-delta orbiter silhouette.
          polygon ({ { 0, 12.5f },
                     { 2.2f, 9.5f },
                     { 2.8f, 4.0f },
                     { 4.5f, 0.5f },
                     { 11.5f, -5.8f },
                     { 11.5f, -7.8f },
                     { 3.0f, -7.5f },
                     { 2.2f, -9.8f },
                     { -2.2f, -9.8f },
                     { -3.0f, -7.5f },
                     { -11.5f, -7.8f },
                     { -11.5f, -5.8f },
                     { -4.5f, 0.5f },
                     { -2.8f, 4.0f },
                     { -2.2f, 9.5f } });
          break;
        case Machine::jet_ski:
          // A short deep hull with a raked bow, the cowl rising to the
          // bars, and the saddle behind it.
          polygon ({ { -10, 0 }, { 11, 1 }, { 6, -5 }, { -8, -5 } });
          polygon ({ { -1, 1 }, { 8, 1 }, { 2, 6 }, { 0, 6 } });
          stroke ({ -9, 2.5f }, { -1, 2.5f }, 2.6f);
          stroke ({ 1, 6 }, { -1, 9 }, 1.5f);
          stroke ({ -3, 9 }, { 1, 9 }, 1.5f);
          break;
        }
        return outlines;
      }

      // A radial capsule from `inner` to `outer` along +x, `half` wide.
      OutlineContour capsule (float inner, float outer, float half) {
        Pen pen ({ inner, -half });
        pen.line ({ outer, -half });
        pen.arc (outer, 0, half, (-0.5f * PI) * u::rad, half_turn);
        pen.line ({ inner, half });
        pen.arc (inner, 0, half, (0.5f * PI) * u::rad, half_turn);
        return pen.close ();
      }

      // A corner of the chart's picture: where it falls on the screen and
      // where on the sheet, in periods of it (so that the integers are its
      // seams). Floats, as the DrawList's vertices and texture coordinates
      // they become are: the polygons below are cut and laid down at that
      // boundary.
      struct ChartCorner {
        float x, y, u, v;
      };

      struct ChartPolygon {
        std::array<ChartCorner, 12> corners;
        int count = 0;
      };

      // Splits a convex polygon where u (or v) crosses `seam`.
      void split_polygon (const ChartPolygon& whole,
                          bool along_u,
                          float seam,
                          ChartPolygon& below,
                          ChartPolygon& above) {
        below.count = above.count = 0;
        const auto append = [] (ChartPolygon& out, const ChartCorner& c) {
          if (out.count < static_cast<int> (out.corners.size ()))
            out.corners[out.count++] = c;
        };
        const auto key = [&] (const ChartCorner& c) {
          return along_u ? c.u : c.v;
        };
        for (int i = 0; i < whole.count; ++i) {
          const ChartCorner& a = whole.corners[i];
          const ChartCorner& b = whole.corners[(i + 1) % whole.count];
          const float ka = key (a) - seam, kb = key (b) - seam;
          if (ka <= 0.0f)
            append (below, a);
          if (ka >= 0.0f)
            append (above, a);
          if ((ka < 0.0f && kb > 0.0f) || (ka > 0.0f && kb < 0.0f)) {
            const float t = ka / (ka - kb);
            const ChartCorner cut { a.x + (b.x - a.x) * t,
                                    a.y + (b.y - a.y) * t,
                                    a.u + (b.u - a.u) * t,
                                    a.v + (b.v - a.v) * t };
            append (below, cut);
            append (above, cut);
          }
        }
      }

      // Lays a polygon of the picture down, cut at the sheet's seams so
      // that each piece samples one copy of it: the world repeats, but
      // the HUD's sampler clamps.
      void
      chart_polygon (DrawList& dl, const ChartPolygon& polygon, int depth = 0) {
        if (polygon.count < 3)
          return;
        for (int i = 0; i < polygon.count; ++i) {
          const ChartCorner& c = polygon.corners[i];
          if (!std::isfinite (c.x) || !std::isfinite (c.y) ||
              !std::isfinite (c.u) || !std::isfinite (c.v))
            return;
        }
        float low_u = polygon.corners[0].u, high_u = low_u;
        float low_v = polygon.corners[0].v, high_v = low_v;
        for (int i = 1; i < polygon.count; ++i) {
          low_u = std::min (low_u, polygon.corners[i].u);
          high_u = std::max (high_u, polygon.corners[i].u);
          low_v = std::min (low_v, polygon.corners[i].v);
          high_v = std::max (high_v, polygon.corners[i].v);
        }
        if (depth < 12) {
          ChartPolygon below, above;
          if (std::floor (low_u) + 1.0f < high_u) {
            split_polygon (
              polygon, true, std::floor (low_u) + 1.0f, below, above);
            chart_polygon (dl, below, depth + 1);
            chart_polygon (dl, above, depth + 1);
            return;
          }
          if (std::floor (low_v) + 1.0f < high_v) {
            split_polygon (
              polygon, false, std::floor (low_v) + 1.0f, below, above);
            chart_polygon (dl, below, depth + 1);
            chart_polygon (dl, above, depth + 1);
            return;
          }
        }
        const float tile_u = std::floor (0.5f * (low_u + high_u));
        const float tile_v = std::floor (0.5f * (low_v + high_v));
        for (int i = 1; i + 1 < polygon.count; ++i)
          for (const int k : { 0, i, i + 1 }) {
            const ChartCorner& c = polygon.corners[k];
            dl.uv (c.u - tile_u, c.v - tile_v);
            dl.vertex (c.x, c.y);
          }
      }

      degrees_t wrap_heading_degrees (degrees_t angle) {
        if (!std::isfinite (angle.numerical_value_in (u::deg)))
          return 0.0f * u::deg;
        const degrees_t wrapped =
          angle - 360.0f * u::deg *
                    std::floor (angle.numerical_value_in (u::deg) / 360.0f);
        const int whole = (static_cast<int> (std::lround (
                             wrapped.numerical_value_in (u::deg))) %
                             360 +
                           360) %
                          360;
        return static_cast<float> (whole) * u::deg;
      }

    }

    int VehicleWaymarks::select (std::span<HudState::Waymark> vehicles,
                                 points_t width,
                                 points_t height,
                                 bool scanning) {
      const std::uint64_t previous = m_focus;
      m_focus = 0;
      if (scanning) {
        // Even a garage full of vehicles should leave room for the
        // other things the ring found.
        std::ranges::sort (vehicles, {}, &HudState::Waymark::metres);
        return std::min (3, static_cast<int> (vehicles.size ()));
      }

      // Fade a machine in as the player looks towards it. Never call
      // attention to a parked machine behind them without a scan.
      const points_t radius = 0.30f * std::min (width, height);
      if (!(radius > 0.0f * u::pt))
        return 0;
      HudState::Waymark* best = nullptr;
      opacity_t best_score = transparent;
      for (auto& mark : vehicles) {
        if (!mark.in_view)
          continue;
        const points_t off =
          libm::hypot (mark.x - 0.5f * width, mark.y - 0.5f * height);
        mark.alpha *=
          0.66f * ease ((radius - off) / radius).numerical_value_in (one);
        if (!(mark.alpha > unseen))
          continue;
        // A small preference for the current vehicle keeps the icon
        // steady as the camera bobs between two neighbouring cars.
        const opacity_t score =
          mark.alpha * (mark.who == previous ? 1.18f : 1.0f);
        if (!best || score > best_score ||
            (score == best_score && mark.metres < best->metres)) {
          best = &mark;
          best_score = score;
        }
      }
      if (!best)
        return 0;
      m_focus = best->who;
      vehicles.front () = *best;
      return 1;
    }

    opacity_t HudState::Chart::Pin::visibility (points_t distance,
                                                points_t rim) const {
      if (keep_bearing)
        return opaque;
      if (!(rim > 0.0f * u::pt))
        return transparent;
      return ease ((rim - distance) / (0.16f * rim)).numerical_value_in (one) *
             opacity[one];
    }

    std::vector<unsigned>
    group_waymarks (std::span<const HudState::Waymark> marks,
                    const std::function<HudBox (unsigned)>& box,
                    std::span<const std::uint64_t> before) {
      std::vector<unsigned> groups;
      for (unsigned i = 0; i < marks.size () && i < 32; ++i)
        if (marks[i].alpha > unseen)
          groups.push_back (1u << i);
      const auto who = [&] (unsigned group) {
        std::uint64_t members = 0;
        for (unsigned i = 0; i < marks.size () && i < 32; ++i)
          if (group & (1u << i))
            members |= marks[i].who;
        return members;
      };
      // A gap that closes to a few points joins two markers; once
      // joined, they part only when a wider one opens.
      const auto gap = [&] (unsigned a, unsigned b) {
        const std::uint64_t p = who (a), q = who (b);
        return std::ranges::any_of (
                 before, [&] (std::uint64_t g) { return (g & p) && (g & q); })
                 ? 30.0f * u::pt
                 : 6.0f * u::pt;
      };
      for (bool joined = true; joined;) {
        joined = false;
        for (std::size_t a = 0; a < groups.size () && !joined; ++a)
          for (std::size_t b = a + 1; b < groups.size () && !joined; ++b) {
            if (marks[std::countr_zero (groups[a])].in_view !=
                marks[std::countr_zero (groups[b])].in_view)
              continue;
            const HudBox p = box (groups[a]), q = box (groups[b]);
            const points_t g = gap (groups[a], groups[b]);
            if (p.overlaps (q, g)) {
              groups[a] |= groups[b];
              groups.erase (groups.begin () + static_cast<long> (b));
              joined = true;
            }
          }
      }
      return groups;
    }

    // The gauge and prompt outlines, in units of the gauge radius (gauge
    // shapes) or of the prompt's em (keycaps).
    struct Hud::Shape {
      SlugGlyph track;
      SlugGlyph notch;
      SlugGlyph dash;
      SlugGlyph arrow;
      SlugGlyph shade;
      SlugGlyph person;
      SlugGlyph key;
      SlugGlyph wide_key;
      std::array<SlugGlyph, machine_count> vehicles;
      std::array<SlugGlyph, WheelAction::back + 1> actions;
      SlugGlyph page, tall_page, cap, skyline;
      SlugGlyph roster_row;
      std::array<SlugGlyph, max_companions> roster;
      SlugGlyph clock_face, sun, moon;
      SlugGlyph tab, group, diamond, gear_hints, fleet_hints, travel_hints;
      // The chart's, in units of its radius: the bezel round it, the
      // hairline rim over the picture's edge, and the bezel's ticks.
      SlugGlyph bezel;
      SlugGlyph rim;
      SlugGlyph tick;
      SlugGlyph major_tick;
    };

    Hud::~Hud () = default;

    Hud::Hud () : m_diagnostics (false) {
      if (const char* mode = moppe::environment ("MOPPE_HUD")) {
        m_diagnostics = std::string (mode) == "debug";
        m_hidden = std::string (mode) == "none";
      }
    }

    void Hud::draw_picture (render::DrawList& dl,
                            int pic,
                            points_t x,
                            points_t y,
                            points_t span,
                            DisplayColor tint,
                            opacity_t alpha) const {
      if (!m_pictures)
        return;
      dl.set_texture (m_pictures.get ());
      dl.color (tint, opacity_value (alpha));
      dl.begin (render::Prim::Quads);
      const auto vertex = [&] (int i, int j) {
        dl.uv ((pic % 8 + i) / 8.f, (pic / 8 + j) / 11.f);
        dl.vertex (points_value (x + (i - .5f) * span),
                   points_value (y + (j - .5f) * span));
      };
      vertex (0, 0);
      vertex (0, 1);
      vertex (1, 1);
      vertex (1, 0);
      dl.end ();
      dl.set_texture (nullptr);
    }

    void Hud::draw_action (render::TextList& text,
                           WheelAction icon,
                           points_t x,
                           points_t y,
                           points_t size,
                           DisplayColor colour) const {
      if (m_shape)
        place_shape (text,
                     icon.kind == WheelAction::vehicle
                       ? m_shape->vehicles[int (icon.machine)]
                       : m_shape->actions[icon.kind],
                     x,
                     y,
                     size / 26,
                     {},
                     colour,
                     1.f * opacity[one]);
    }

    void Hud::load (render::Renderer& renderer) {
      m_page.reset ();
      m_guide = FieldGuide::print (renderer);
      m_pictures = load_tiled_tga (renderer, "textures/wardrobe.tga");
      try {
        m_font = render::Font::load (renderer, "fonts/Geomini-Regular.ttf");
      } catch (const std::exception& error) {
        std::cerr << "moppe: HUD font unavailable: " << error.what () << '\n';
        m_font.reset ();
      }

      render::SlugAtlasBuilder builder;
      m_shape = std::make_unique<Shape> ();
      const auto add = [&] (std::vector<OutlineContour> contours) {
        return builder.add (contours);
      };
      // In units of the gauge's radius.
      const float hairline =
        (0.55f * u::pt / gauge_radius).numerical_value_in (one);
      m_shape->track =
        add ({ stroked_arc (1.0f, hairline, gauge_start, -gauge_sweep) });
      {
        // A short radial capsule across the track, pointing along +x and
        // rotated into place when drawn.
        const float half =
          (1.15f * u::pt / gauge_radius).numerical_value_in (one);
        const float inner = 0.89f, outer = 1.14f;
        Pen pen ({ inner, -half });
        pen.line ({ outer, -half });
        pen.arc (outer, 0, half, (-0.5f * PI) * u::rad, half_turn);
        pen.line ({ inner, half });
        pen.arc (inner, 0, half, (0.5f * PI) * u::rad, half_turn);
        m_shape->notch = add ({ pen.close () });
      }
      {
        const radians_t slot = gauge_sweep / reserve_dashes;
        const radians_t sweep = slot - (7.0f * PI / 180.0f) * u::rad;
        const float half =
          (0.45f * u::pt / gauge_radius).numerical_value_in (one);
        m_shape->dash =
          add ({ stroked_arc (0.8f, half, -0.5f * sweep, sweep) });
      }
      {
        // A waymark's arrowhead, pointing along +x, notched behind.
        Pen pen ({ 1.0f, 0.0f });
        pen.line ({ -0.62f, 0.78f });
        pen.line ({ -0.22f, 0.0f });
        pen.line ({ -0.62f, -0.78f });
        m_shape->arrow = add ({ pen.close () });
      }
      m_shape->shade = add ({ disc (1.0f) });
      {
        Pen jewel ({ 0, 1 });
        jewel.line ({ -1, 0 });
        jewel.line ({ 0, -1 });
        jewel.line ({ 1, 0 });
        m_shape->diamond = add ({ jewel.close () });
      }
      m_shape->gear_hints = add ({ rounded_rect (1.f, .111f, .0555f, false) });
      m_shape->fleet_hints = add ({ rounded_rect (1.f, .079f, .0395f, false) });
      m_shape->travel_hints = add ({ rounded_rect (1.f, .052f, .026f, false) });
      m_shape->tab = add ({ rounded_rect (.685f, .17f, .085f, false) });
      m_shape->group = add ({ rounded_rect (.51f, .32f, .09f, false) });
      m_shape->page = add ({ rounded_rect (41.9f, 24.25f, 1.12f, false) });
      m_shape->tall_page = add ({ rounded_rect (21.5f, 41.9f, 1.12f, false) });
      m_shape->roster_row = add ({ rounded_rect (436.f, 29.f, 8.f, false) });
      for (std::size_t n = 0; n < max_companions; ++n)
        m_shape->roster[n] =
          add ({ rounded_rect (468.f,
                               points_value (MultiplayerView::panel_height (
                                 static_cast<int> (n + 1))),
                               18.f,
                               false) });
      m_shape->cap = add ({ rounded_rect (3.68f, 1.34f, .32f, false) });
      {
        // A little lake and a pair of peaks for the menu badge.
        Pen ridge ({ -12, -2 });
        ridge.line ({ -4, 6 });
        ridge.line ({ 1, 1 });
        ridge.line ({ 4, 4 });
        ridge.line ({ 12, -2 });
        Pen lake ({ -9, -3.3f });
        lake.line ({ 9, -3.3f });
        lake.line ({ 7, -4.5f });
        lake.line ({ -7, -4.5f });
        Pen glint ({ -4, -5.7f });
        glint.line ({ 4, -5.7f });
        glint.line ({ 2, -6.8f });
        glint.line ({ -2, -6.8f });
        Pen sun ({ 3.45f, 5.9f });
        sun.arc (1.7f, 5.9f, 1.75f, radians_t {}, full_turn);
        m_shape->skyline =
          add ({ ridge.close (), lake.close (), glint.close (), sun.close () });
      }
      for (int i = WheelAction::skates; i <= WheelAction::back; ++i)
        if (i != WheelAction::lake && i != WheelAction::ski_run)
          m_shape->actions[i] =
            add (action_outline (static_cast<WheelAction::Kind> (i)));
      {
        // A crisp person silhouette (head + rounded shoulders) inside unit
        // radius.
        Pen head ({ 0.27f, 0.36f });
        head.arc (0.0f, 0.36f, 0.27f, 0.0f * u::rad, full_turn);
        Pen body ({ 0.54f, -0.58f });
        body.arc (0.0f, -0.58f, 0.54f, 0.0f * u::rad, half_turn);
        m_shape->person = add ({ head.close (), body.close () });
      }
      m_shape->key = add ({ rounded_rect (1.55f, 1.55f, 0.32f, false),
                            rounded_rect (1.43f, 1.43f, 0.26f, true) });
      {
        m_shape->clock_face =
          add ({ rounded_rect (6.48f, 2.06f, 1.03f, false) });
        std::vector<OutlineContour> rays { disc (.55f) };
        for (int i = 0; i < 8; ++i) {
          const auto centre = polar (.86f, i * full_turn / 8);
          Pen ray ({ centre.x + .112f, centre.y });
          ray.arc (centre.x, centre.y, .112f, radians_t {}, full_turn);
          rays.push_back (ray.close ());
        }
        m_shape->sun = add (std::move (rays));
        Pen crescent (polar (.93f, 1.46f * u::rad));
        crescent.arc (0, 0, .93f, 1.46f * u::rad, 4.65f * u::rad);
        crescent.bend ({ -.28f, -.34f }, polar (.93f, 1.46f * u::rad));
        m_shape->moon = add ({ crescent.close () });
      }
      m_shape->wide_key = add ({ rounded_rect (3.4f, 1.55f, 0.32f, false),
                                 rounded_rect (3.28f, 1.43f, 0.26f, true) });
      m_shape->bezel =
        add ({ circle (chart_bezel.numerical_value_in (one), false),
               circle (0.995f, true) });
      m_shape->rim = add ({ circle (1.013f, false), circle (0.990f, true) });
      m_shape->tick = add ({ capsule (1.045f, 1.085f, 0.0085f) });
      m_shape->major_tick = add ({ capsule (1.035f, 1.125f, 0.011f) });
      for (unsigned i = 0; i < m_shape->vehicles.size (); ++i)
        m_shape->vehicles[i] = add (vehicle_outline (static_cast<Machine> (i)));
      m_shapes = renderer.create_glyph_set (builder.data ());
    }

    void Hud::place_shape (render::TextList& text,
                           const SlugGlyph& shape,
                           points_t cx,
                           points_t cy,
                           points_t scale,
                           radians_t angle,
                           DisplayColor colour,
                           opacity_t alpha,
                           points_t softness) const {
      shared::place_shape (
        m_shapes, text, shape, cx, cy, scale, angle, colour, alpha, softness);
    }

    bool Hud::Callout::contains (points_t px, points_t py, bool named) const {
      return hypot (x - px, y - py) <= std::max (.59f * em, 10.f * u::pt) ||
             (named && label.contains (px, py));
    }

    Hud::Callout Hud::callout (points_t x,
                               points_t y,
                               points_t w,
                               points_t h,
                               const std::string& title,
                               const std::string& detail,
                               bool focus,
                               points_t margin) const {
      auto em = std::clamp (h * (focus ? .034f : .024f),
                            13.f * u::pt,
                            (focus ? 26.f : 17.f) * u::pt);
      TextStyle style;
      style.size = points_value (em);
      const auto name = m_font ? m_font->measure (title, style) : 0.f;
      style.size *= .76f;
      const auto sub = m_font ? m_font->measure (detail, style) : 0.f;
      auto span = std::max (name, sub) * u::pt + .36f * em;
      auto offset = (focus ? 1.86f : .98f) * em;
      // On a phone the dial sits above the subject. A long name can
      // overflow on both sides. Fit the leader and type together,
      // keeping the pin on the object and the hit box on the text.
      const auto needed = offset + span + .6f * em;
      const bool left = x + needed > w && x > w - x;
      const auto room = left ? x : w - x;
      if (room < needed && room > points_t {}) {
        const auto scale = scalar_value (room / needed);
        em *= scale;
        span *= scale;
        offset *= scale;
      }
      const auto start = left ? x - offset - span : x + offset;
      const auto rise = (focus ? 3.08f : 1.18f) * em;
      const auto line =
        std::min (h - 1.38f * em,
                  std::max (margin + 1.24f * em,
                            y > rise + 1.6f * em ? y - rise : y + 2.45f * em));
      return { x,
               y,
               em,
               line,
               { start,
                 line - 1.24f * em,
                 start + span,
                 line + (detail.empty () ? .24f : 1.22f) * em },
               left };
    }

    void Hud::draw_callout (render::CurveList& curves,
                            render::TextList& text,
                            const Callout& c,
                            const std::string& title,
                            const std::string& detail,
                            CalloutStyle style) const {
      const auto [ink, alpha, named, hovered, pin] = style;
      if (!m_font || alpha <= unseen)
        return;
      constexpr DisplayColor backing (.029f, .092f, .103f);
      const auto bright =
        mix_display (ink, white, (hovered ? .86f : .68f) * blend_weight[one]);
      const auto strength = opacity_value (alpha);
      const auto em = points_value (c.em);
      const auto x = points_value (c.x), y = points_value (c.y);
      if (named) {
        const auto join = points_value (c.left ? c.label.right : c.label.left);
        const auto end = points_value (c.left ? c.label.left : c.label.right);
        const auto line = points_value (c.line_y);
        const auto centre = line - .71f * em;
        // A pool of shade stays local to the type, leaving the view
        // open between the caption and the thing it points to.
        curves.add_glow (points_value (c.label.left) + .29f * em,
                         centre,
                         .5f * (join + end),
                         centre,
                         points_value (c.label.right) - .29f * em,
                         centre,
                         .56f * em,
                         .56f * em,
                         backing,
                         (hovered ? .87f : .48f) * strength,
                         backing,
                         .41f * strength,
                         (hovered ? .23f : .71f) * em);
        // The leader lifts smoothly into a tapered underline. Leave
        // the cursor a few points of negative space at the near end.
        const auto elbow = x + .28f * (join - x);
        const auto dx = elbow - x, dy = line - y;
        const auto r =
          pin ? 0.f
              : std::min (.44f, 4.f / std::max (.1f, std::hypot (dx, dy)));
        const auto weight = (hovered ? .066f : .042f) * em;
        using Join = render::CurveList::Join;
        for (int layer = 0; layer < 2; ++layer) {
          const auto pen = layer ? 0.f : .53f;
          const auto colour = layer ? ink : backing;
          const auto glow = (layer ? .35f : .24f) * strength;
          const auto power = (layer ? .99f : .71f) * strength;
          curves.add_glow (x + dx * r,
                           y + dy * r,
                           elbow,
                           line,
                           join,
                           line,
                           weight * .58f + pen,
                           weight + pen,
                           colour,
                           power,
                           colour,
                           glow,
                           layer ? 3.6f : 2.3f,
                           {},
                           .82f,
                           1.f,
                           Join::end);
          curves.add_glow (join,
                           line,
                           .5f * (join + end),
                           line,
                           end,
                           line,
                           weight + pen,
                           .16f + pen,
                           colour,
                           power,
                           colour,
                           glow,
                           layer ? 3.6f : 2.3f,
                           {},
                           1.f,
                           .28f,
                           Join::start);
        }
        TextStyle caption;
        caption.size = em;
        caption.alpha = strength;
        tint (caption, bright);
        const auto start = c.label.left + .18f * c.em;
        draw_shaded (text, start, c.line_y - .35f * c.em, title, caption);
        if (!detail.empty ()) {
          caption.size *= .76f;
          tint (caption, ink);
          draw_shaded (text, start, c.line_y + .91f * c.em, detail, caption);
        }
      }
      if (!pin)
        return;
      // The same little glass setting as the pointer. The dark edge
      // separates the glint from bright water and snow.
      const auto radius = (hovered ? .29f : named ? .218f : .156f) * em;
      curves.add_glow (x,
                       y,
                       x,
                       y,
                       x,
                       y,
                       radius + .77f,
                       radius + .77f,
                       backing,
                       .94f * strength,
                       ink,
                       strength * (hovered ? .77f : .45f),
                       .38f * em);
      curves.add_line (x, y, x, y, radius, ink, strength);
      const auto off = radius * .31f;
      curves.add_line (x - off,
                       y - off,
                       x - .71f * off,
                       y - 1.09f * off,
                       .39f * radius,
                       white,
                       .93f * strength);
    }

    void Hud::draw_shaded (render::TextList& text,
                           points_t x,
                           points_t y,
                           const std::string& line,
                           const TextStyle& style,
                           TextAlign align) const {
      if (!m_font || style.alpha <= opacity_value (unseen))
        return;
      // The style's fields and the font's coordinates are floats, the
      // text layout's boundary.
      TextStyle shade = style;
      tint (shade, black);
      shade.alpha = 0.32f * style.alpha;
      shade.softness = std::max (3.0f, 0.22f * style.size);
      m_font->draw (text,
                    points_value (x),
                    points_value (y) + 0.04f * style.size,
                    line,
                    shade,
                    align);
      m_font->draw (
        text, points_value (x), points_value (y), line, style, align);
    }

    std::optional<HudBox> Hud::draw_prompt (render::TextList& text,
                                            const std::string& key,
                                            const std::string& action,
                                            opacity_t alpha,
                                            points_t width,
                                            points_t height,
                                            std::optional<Machine> ride) const {
      if (m_hidden || !m_font || !m_shape || alpha <= unseen || action.empty ())
        return {};
      auto words = prompt_words (alpha);
      auto extent = keyed_width (key, action, words);
      auto y = height - std::clamp (.10f * height, 30.f * u::pt, 54.f * u::pt);
      auto x = .5f * (width - extent);
      if ((m_last_chart_view || m_navigator) && !m_diagnostics &&
          !m_host_offers) {
        const auto left = chart_bounds (width, height).right + 8.f * u::pt;
        auto right = width - 11.f * u::pt;
        // A walker keeps the basket or the catch where the rider's
        // speedometer was. Leave that corner clear as either fades.
        if (ease (m_gauge_alpha) > unseen || ease (m_basket_alpha) > unseen)
          right -= gauge_margin + 2.f * gauge_radius;
        if (x < left || x + extent > right) {
          const auto minimum = (11.f / words.size) * extent;
          if (right - left < minimum) {
            // A long hint on a small screen can pass under the gauge.
            y = height - 12.f * u::pt;
            right = width - 11.f * u::pt;
          }
          if (extent > right - left) {
            words.size = std::max (
              11.f, words.size * scalar_value ((right - left) / extent));
            extent = keyed_width (key, action, words);
          }
          x = std::clamp (
            left, 6.f * u::pt, std::max (6.f * u::pt, right - extent));
        }
      }
      if (ride && extent <= 100.f * u::pt && width >= 160.f * u::pt) {
        const auto cx =
          std::clamp (x + .5f * extent, 76.f * u::pt, width - 76.f * u::pt);
        const auto cy = std::min (y - 5.f * u::pt, height - 24.f * u::pt);
        place_shape (text,
                     m_shape->clock_face,
                     cx,
                     cy,
                     22.f * u::pt,
                     {},
                     DisplayColor (.042f, .062f, .09f),
                     .9f * alpha);
        place_shape (text,
                     m_shape->vehicles[int (*ride)],
                     cx - .5f * extent,
                     cy,
                     1.12f * u::pt,
                     {},
                     DisplayColor (1.f, .82f, .48f),
                     alpha);
        draw_keyed (text,
                    cx - .5f * extent + 18.f * u::pt,
                    cy + 5.f * u::pt,
                    key,
                    action,
                    words,
                    alpha);
        return HudBox { cx - 71.f * u::pt,
                        cy - 23.f * u::pt,
                        cx + 71.f * u::pt,
                        cy + 23.f * u::pt };
      }
      draw_keyed (text, x, y, key, action, words, alpha);
      return HudBox { x - 7.f * u::pt,
                      y - 22.f * u::pt,
                      x + extent + 7.f * u::pt,
                      y + 11.f * u::pt };
    }

    TextStyle Hud::prompt_words (opacity_t alpha) const {
      TextStyle words;
      words.size = 15.0f;
      tint (words, ink);
      words.alpha = opacity_value (0.92f * alpha);
      words.tracking = 0.02f;
      return words;
    }

    points_t Hud::keyed_width (const std::string& key,
                               const std::string& action,
                               const TextStyle& words) const {
      if (!m_font)
        return 0.0f * u::pt;
      const points_t em = words.size * u::pt;
      const points_t key_width =
        key.empty () ? 0.0f * u::pt : (key.size () > 1 ? 3.4f : 1.55f) * em;
      const points_t gap = key.empty () ? 0.0f * u::pt : 0.6f * em;
      return key_width + gap + m_font->measure (action, words) * u::pt;
    }

    void Hud::draw_keyed (render::TextList& text,
                          points_t x,
                          points_t baseline,
                          const std::string& key,
                          const std::string& action,
                          const TextStyle& words,
                          opacity_t alpha) const {
      if (!m_font || !m_shape || alpha <= unseen)
        return;
      TextStyle cap = words;
      cap.size = (11.5f / 15.0f) * words.size;
      cap.tracking = 0.04f;
      cap.alpha = opacity_value (0.86f * alpha);

      const bool has_key = !key.empty ();
      const bool wide = key.size () > 1;
      const points_t key_em = words.size * u::pt;
      const points_t key_width =
        has_key ? (wide ? 3.4f : 1.55f) * key_em : 0.0f * u::pt;
      const points_t gap = has_key ? 0.6f * key_em : 0.0f * u::pt;

      if (has_key) {
        // The keycap sits on the text's optical centre line.
        const points_t cx = x + 0.5f * key_width;
        const points_t cy =
          baseline - 0.5f * m_font->cap_height (words.size) * u::pt;
        const SlugGlyph& outline = wide ? m_shape->wide_key : m_shape->key;
        place_shape (text,
                     outline,
                     cx,
                     cy,
                     key_em,
                     0.0f * u::rad,
                     black,
                     0.28f * alpha,
                     6.0f * u::pt);
        place_shape (
          text, outline, cx, cy, key_em, 0.0f * u::rad, ink, 0.7f * alpha);
        draw_shaded (text,
                     cx,
                     cy + 0.5f * m_font->cap_height (cap.size) * u::pt,
                     key,
                     cap,
                     TextAlign::Center);
        x += key_width + gap;
      }
      draw_shaded (text, x, baseline, action, words);
    }

    void Hud::draw_gauge (render::TextList& text,
                          const HudState& st,
                          seconds_t dt,
                          points_t width,
                          points_t height) {
      const bool instrument = !st.on_foot;
      m_gauge_alpha = approach (
        m_gauge_alpha, instrument ? opaque : transparent, 5.0f / u::s, dt);

      // The reserve shows only while it is spent or refilling, and lingers
      // a moment after it is full again.
      const proportion_t charge = clamp01 (st.boost_ready);
      const bool spending =
        instrument && !st.gliding && charge < 0.995f * proportion[one];
      m_reserve_hold =
        spending ? 1.2f * u::s : std::max (0.0f * u::s, m_reserve_hold - dt);
      m_reserve_alpha =
        approach (m_reserve_alpha,
                  m_reserve_hold > 0.0f * u::s ? opaque : transparent,
                  4.0f / u::s,
                  dt);

      const opacity_t alpha = ease (m_gauge_alpha);
      if (alpha <= unseen || !m_font || !m_shape)
        return;

      const points_t r = gauge_radius;
      const points_t cx =
        width - gauge_margin - r - (m_host_offers ? thumb_room : 0.0f * u::pt);
      const points_t cy = height - gauge_margin - r;

      // A broad, faint shade under the instrument keeps it legible over
      // snowfields without drawing a panel.
      place_shape (text,
                   m_shape->shade,
                   cx,
                   cy + 2.0f * u::pt,
                   1.25f * r,
                   0.0f * u::rad,
                   black,
                   0.20f * alpha,
                   60.0f * u::pt);

      place_shape (
        text, m_shape->track, cx, cy, r, 0.0f * u::rad, ink, 0.30f * alpha);

      const kilometres_per_hour_t kmh =
        std::max (0.0f * (u::km / u::h), st.speed);
      const proportion_t fraction = clamp01 (kmh / gauge_full_scale);
      const radians_t angle = gauge_start - radians_t (gauge_sweep * fraction);
      place_shape (text,
                   m_shape->notch,
                   cx,
                   cy,
                   r,
                   angle,
                   black,
                   0.35f * alpha,
                   4.0f * u::pt);
      place_shape (text, m_shape->notch, cx, cy, r, angle, ink, 0.95f * alpha);

      if (m_reserve_alpha > unseen) {
        const radians_t slot = gauge_sweep / reserve_dashes;
        const proportion_t filled = charge * reserve_dashes;
        for (int i = 0; i < reserve_dashes; ++i) {
          const proportion_t lit = clamp01 (filled - i * proportion[one]);
          const opacity_t a = quantity_cast<opacity> (
            (0.07f * proportion[one] + 0.36f * lit) * m_reserve_alpha * alpha);
          place_shape (text,
                       m_shape->dash,
                       cx,
                       cy,
                       r,
                       gauge_start - (i + 0.5f) * slot,
                       ink,
                       a);
        }
      }

      TextStyle numeral;
      numeral.size = 25.0f;
      tint (numeral, ink);
      numeral.alpha = opacity_value (0.94f * alpha);
      numeral.tabular_figures = true;
      const std::string speed = std::to_string (
        (int)std::lround (kmh.numerical_value_in (u::km / u::h)));
      draw_shaded (text,
                   cx,
                   cy + 0.5f * m_font->cap_height (numeral.size) * u::pt,
                   speed,
                   numeral,
                   TextAlign::Center);

      TextStyle unit;
      unit.size = 8.5f;
      tint (unit, ink);
      unit.alpha = opacity_value (0.55f * alpha);
      unit.tracking = 0.08f;
      draw_shaded (text, cx, cy + 0.80f * r, "km/h", unit, TextAlign::Center);

      if (st.gliding) {
        char climb[24];
        const float climbing = speed_value (st.vertical_speed);
        std::snprintf (climb,
                       sizeof climb,
                       "%+.1f m/s",
                       std::fabs (climbing) < 0.05f ? 0.0f : climbing);
        TextStyle vario = unit;
        vario.size = 10.0f;
        vario.alpha = opacity_value (0.75f * alpha);
        vario.tracking = 0.02f;
        vario.tabular_figures = true;
        draw_shaded (
          text, cx, cy - r - 12.0f * u::pt, climb, vario, TextAlign::Center);
      }

      // A wheelie counts its metres over the gauge as it goes, and the
      // one just ridden lingers there a moment with what it scored.
      constexpr meters_t counted = 3.0f * u::m;
      const bool wheeling = st.wheelie >= counted;
      const meters_t ridden = wheeling ? st.wheelie : st.last_wheelie;
      const proportion_t linger =
        wheeling ? 1.0f * proportion[one]
                 : clamp01 (1.0f * proportion[one] -
                            (st.wheelie_age - 1.6f * u::s) / (0.6f * u::s)) *
                     (st.last_wheelie >= counted ? 1.0f : 0.0f);
      if (!st.gliding && linger > 0.002f * proportion[one]) {
        char line[40];
        if (!wheeling && st.last_wheelie_points > 0)
          std::snprintf (line,
                         sizeof line,
                         "wheelie %.0f m  +%d",
                         meters_value (ridden),
                         st.last_wheelie_points);
        else
          std::snprintf (
            line, sizeof line, "wheelie %.0f m", meters_value (ridden));
        TextStyle tally = unit;
        tally.size = 10.0f;
        tally.alpha =
          opacity_value (quantity_cast<opacity> (0.8f * alpha * ease (linger)));
        tally.tracking = 0.02f;
        tally.tabular_figures = true;
        draw_shaded (
          text, cx, cy - r - 12.0f * u::pt, line, tally, TextAlign::Center);
      }
    }

    // The latest find has a moment in the corner. Keep the centre
    // free to follow the line and to see what else is underfoot.
    void Hud::draw_find (DrawList& dl,
                         render::TextList& text,
                         int plate,
                         std::string name,
                         const std::string& note,
                         bool warning,
                         opacity_t alpha,
                         HudBox room) const {
      if (!m_guide || name.empty ())
        return;
      const auto size = std::min (
        { 214.f * u::pt, .39f * room.height (), .41f * room.width () });
      const auto cx = room.right - .61f * size;
      const auto cy =
        room.top + .432f * size - size * .046f * (1.f - opacity_value (alpha));
      const auto ink = DisplayColor (.99f, .972f, .87f);
      const auto gold = warning ? DisplayColor (1.f, .50f, .32f)
                                : DisplayColor (1.f, .795f, .43f);
      const auto dark = DisplayColor (.035f, .09f, .094f);
      const auto pt = [&] (auto x, auto y) {
        dl.vertex (points_value (cx + size * x), points_value (cy + size * y));
      };
      const render::ui::Overlay overlay (dl);
      constexpr int steps = 80;
      const auto at = [&] (int i, auto r, auto y) {
        const auto angle = 2.f * PI * i / steps;
        pt (r * std::cos (angle), y + r * std::sin (angle));
      };
      dl.begin (render::Prim::TriangleFan);
      dl.color (dark, opacity_value (.94f * alpha));
      pt (0.f, .091f);
      for (int i = 0; i <= steps; ++i)
        at (i, .37f, .091f);
      dl.end ();
      dl.begin (render::Prim::TriangleStrip);
      for (int i = 0; i <= steps; ++i) {
        dl.color (dark, opacity_value (.94f * alpha));
        at (i, .367f, .091f);
        dl.color (dark, 0.f);
        at (i, .40f, .091f);
      }
      dl.end ();
      dl.begin (render::Prim::TriangleStrip);
      dl.color (gold, opacity_value (.79f * alpha));
      for (int i = 0; i <= steps; ++i) {
        at (i, .349f, .091f);
        at (i, .354f, .091f);
      }
      dl.end ();
      const bool fish = plate < fish_kind_count;
      const auto span =
        (fish ? 1.f : .811f) * size * (.91f + .09f * opacity_value (alpha));
      FieldGuide::draw (
        dl, *m_guide, plate, cx, cy - .021f * size, span, alpha);
      name[0] =
        static_cast<char> (std::toupper (static_cast<unsigned char> (name[0])));
      TextStyle style;
      style.size = points_value (size) * (name.size () > 13 ? .058f : .087f);
      style.alpha = opacity_value (alpha);
      tint (style, ink);
      draw_shaded (text, cx, cy + .281f * size, name, style, TextAlign::Center);
      style.size = points_value (size) * .063f;
      style.tracking = .06f;
      tint (style, gold);
      draw_shaded (text, cx, cy + .368f * size, note, style, TextAlign::Center);
    }

    void Hud::draw_basket (render::DrawList& dl,
                           render::TextList& text,
                           const HudState& st,
                           seconds_t dt,
                           points_t width,
                           points_t height) {
      if (!m_font)
        return;
      // The tally takes the gauge's corner while walking with a basket that
      // has something in it.
      const bool showing =
        st.on_foot && (st.basket_total > 0 || st.fish_total > 0);
      m_basket_alpha = approach (
        m_basket_alpha, showing ? opaque : transparent, 4.0f / u::s, dt);
      const opacity_t alpha = ease (m_basket_alpha);
      // Where the words of a moment stand, risen as they come in.
      const auto cheered = [&] (opacity_t shown) {
        return height - 96.0f * u::pt -
               points_t (10.0f * u::pt * (opaque - ease (shown)));
      };
      // Leave the adventure button clear. On a narrow screen place
      // finds below the compass and goal banner instead of beside them.
      HudBox room { {}, {}, width, height };
      if (st.adventure) {
        if (width < 790.f * u::pt)
          room.top = 82.f * u::pt;
        else
          room.right -= 62.f * u::pt;
      }
      const opacity_t fresh =
        st.reached_age < std::min (st.meal_age, st.catch_age)
          ? said (st.reached_age, 0.12f * u::s, 1.4f * u::s, 0.8f * u::s)
          : transparent;
      if (fresh > unseen && st.reached_name && st.reached_kind && m_guide) {
        draw_find (dl,
                   text,
                   FieldGuide::plate (*st.reached_kind),
                   st.reached_name,
                   st.reached_refused ? "Poisonous" : "Picked",
                   st.reached_refused,
                   ease (fresh),
                   room);
      } else if (fresh > unseen && st.reached_name) {
        TextStyle cheer;
        cheer.size = st.reached_refused ? 15.0f : 21.0f;
        tint (cheer, ink);
        cheer.alpha = opacity_value (0.95f * ease (fresh));
        cheer.tracking = 0.02f;
        const std::string name (st.reached_name);
        const std::string line =
          st.reached_refused ? "Not that one -- the " + name + " is poisonous!"
                             : (name == "egg" ? "An " : "A ") + name + "!";
        draw_shaded (
          text, 0.5f * width, cheered (fresh), line, cheer, TextAlign::Center);
      }
      // Show what was in the pan, even for a mixed meal.
      const opacity_t sated =
        said (st.meal_age, .14f * u::s, 1.6f * u::s, .55f * u::s);
      if (sated > unseen && st.meal_age < st.reached_age &&
          st.meal_age < st.catch_age) {
        const render::ui::Overlay overlay (dl);
        const auto n = st.ate_fish + st.ate_eggs + st.ate_mushrooms;
        const auto y = cheered (sated) - 12.f * u::pt;
        auto x = .5f * width - n * 18.f * u::pt;
        render::ui::fill_rounded_rect (dl,
                                       { x - 23.f * u::pt,
                                         y - 21.f * u::pt,
                                         (46.f + n * 36.f) * u::pt,
                                         42.f * u::pt },
                                       21.f * u::pt,
                                       { 1, .94f, .82f },
                                       sated);
        const auto dish = [&] (int picture) {
          draw_picture (dl, picture, x, y, 34.f * u::pt, { 1, 1, 1 }, sated);
          x += 36.f * u::pt;
        };
        if (st.ate_fish)
          dish (wardrobe::fish);
        if (st.ate_eggs)
          dish (wardrobe::eggs);
        if (st.ate_mushrooms)
          dish (wardrobe::mushroom);
        dish (st.burnt ? wardrobe::fire : wardrobe::heart);
      }
      // A fish landed, or lost, where a pick is celebrated.
      const opacity_t caught =
        st.catch_age < std::min (st.meal_age, st.reached_age)
          ? said (st.catch_age, 0.2f * u::s, 3.0f * u::s, 1.0f * u::s)
          : transparent;
      if (caught > unseen && st.caught && m_guide) {
        const auto cm = std::lround (meters_value (st.caught->length) * 100.f);
        draw_find (dl,
                   text,
                   FieldGuide::plate (st.caught->kind),
                   fish_name (st.caught->kind),
                   std::to_string (cm) + " cm",
                   false,
                   ease (caught),
                   room);
      } else if (caught > unseen && st.catch_note) {
        TextStyle word;
        word.size = 21.0f;
        tint (word, ink);
        word.alpha = opacity_value (0.95f * ease (caught));
        word.tracking = 0.02f;
        draw_shaded (text,
                     0.5f * width,
                     cheered (caught),
                     st.catch_note,
                     word,
                     TextAlign::Center);
      }
      // The race clock and news of the other player share the top
      // line. On a descent the sky can be white behind the digits.
      const auto guide = st.cable ? st.cable->cue () : nullptr;
      const auto notice = guide ? guide : st.notice;
      const opacity_t told =
        guide ? opaque
              : said (st.notice_age, 0.4f * u::s, 4.0f * u::s, 1.2f * u::s);
      if (told > unseen && notice && m_font) {
        TextStyle news;
        news.size = 15.0f;
        tint (news, ink);
        news.alpha = opacity_value (0.9f * ease (told));
        news.tracking = 0.04f;
        news.tabular_figures = true;
        const bool flags = guide && !st.cable->mounted () &&
                           !st.cable->label () && !st.cable->line.repaired () &&
                           !(st.cable->team && st.cable->wound) &&
                           !st.cable->rider;
        const auto inset = flags ? 24.f * u::pt : points_t {};
        const auto bar =
          std::max (218.f * u::pt,
                    (m_font->measure (notice, news) + 32.f) * u::pt + inset);
        const auto scale = std::min (1.f, scalar_value (.94f * width / bar));
        news.size *= scale;
        if (m_shape)
          place_shape (text,
                       bar < 298.f * u::pt ? m_shape->gear_hints
                                           : m_shape->fleet_hints,
                       .5f * width,
                       (54.f - .5f * m_font->cap_height (news.size)) * u::pt,
                       bar * scale,
                       {},
                       DisplayColor (.038f, .086f, .078f),
                       .76f * ease (told));
        if (flags && m_shape)
          place_shape (text,
                       m_shape->actions[WheelAction::rally_start],
                       .5f * width - (.5f * bar - inset) * scale,
                       49.f * u::pt,
                       scale * u::pt,
                       {},
                       st.cable->line.running () ? DisplayColor (1, .79f, .21f)
                                                 : DisplayColor (1, .31f, .18f),
                       opaque);
        draw_shaded (text,
                     0.5f * (width + inset * scale),
                     54.0f * u::pt,
                     notice,
                     news,
                     TextAlign::Center);
      }
      if (alpha <= unseen)
        return;
      const render::ui::Overlay overlay (dl);
      const auto cx =
        width - 46.f * u::pt -
        (m_host_offers && !st.adventure ? thumb_room : points_t {});
      const auto cy = height - 46.f * u::pt;
      constexpr DisplayColor pine { .08f, .18f, .17f };
      render::ui::fill_circle (dl, cx, cy, 28.f * u::pt, pine, alpha);
      render::ui::fill_circle (
        dl, cx, cy, 25.f * u::pt, { 1, .94f, .82f }, alpha);
      draw_picture (
        dl, wardrobe::basket, cx, cy, 45.f * u::pt, { 1, 1, 1 }, alpha);
      const auto count = std::to_string (st.basket_total + st.fish_total);
      const auto bx = cx + 18.f * u::pt, by = cy + 18.f * u::pt;
      const auto radius = (count.size () < 3 ? 12.f : 16.f) * u::pt;
      render::ui::fill_circle (dl, bx, by, radius, pine, alpha);
      render::ui::fill_circle (
        dl, bx, by, radius - 1.5f * u::pt, { .57f, .93f, .75f }, alpha);
      const auto style = render::ui::make_style (14.f * u::pt, pine, alpha);
      m_font->draw (text,
                    points_value (bx),
                    points_value (by) + 5.f,
                    count,
                    style,
                    TextAlign::Center);
      if (showing && st.adventure)
        m_secondary_hits.push_back (
          { .box = HudBox::around (cx, cy, 32.f * u::pt), .basket = true });
    }

    // Someone lying in the hammock watches the hours go by: the time of
    // day, small, over the prompt.
    void Hud::draw_clock (render::TextList& text,
                          const HudState& st,
                          seconds_t dt,
                          points_t width,
                          points_t height) {
      m_clock_alpha =
        approach (m_clock_alpha,
                  st.resting || m_clock_pinned ? opaque : transparent,
                  4.f / u::s,
                  dt);
      const opacity_t alpha = ease (m_clock_alpha);
      if (!m_font || alpha <= unseen)
        return;
      const int raw_minutes = static_cast<int> (
        std::floor (st.clock.numerical_value_in (u::h) * 60.0f));
      const int minutes = ((raw_minutes % (24 * 60)) + (24 * 60)) % (24 * 60);
      char reading[8];
      std::snprintf (
        reading, sizeof reading, "%02d:%02d", minutes / 60, minutes % 60);
      const bool wait = st.bench_clock && !st.phone_open;
      const auto cx = .5f * width - (wait ? 56.f : 0.f) * u::pt;
      // Leave both baskets visible as they change hands. Keep the
      // touch target on the clock, even on a narrow phone.
      const auto cy = st.garden_seat ? 32.f * u::pt : height - 96.f * u::pt;
      if (m_shape) {
        const auto day = std::clamp (
          (st.chart.daylight.numerical_value_in (one) - .07f) * 2.2f, 0.f, 1.f);
        const auto icon = cx - 29.5f * u::pt;
        place_shape (text,
                     m_shape->clock_face,
                     cx,
                     cy,
                     15.f * u::pt,
                     {},
                     { .045f, .087f, .103f },
                     .69f * alpha);
        place_shape (text,
                     m_shape->sun,
                     icon,
                     cy,
                     10.1f * u::pt,
                     {},
                     { 1.f, .776f, .28f },
                     day * alpha);
        place_shape (text,
                     m_shape->moon,
                     icon,
                     cy,
                     10.3f * u::pt,
                     {},
                     { .85f, .91f, 1.f },
                     (1.f - day) * alpha);
      }
      TextStyle hour;
      hour.size = 17.0f;
      tint (hour, ink);
      hour.alpha = opacity_value (.965f * alpha);
      hour.tracking = 0.06f;
      hour.tabular_figures = true;
      draw_shaded (text,
                   cx + 10.f * u::pt,
                   cy + 6.f * u::pt,
                   reading,
                   hour,
                   TextAlign::Center);
      if (wait && alpha > .25f * opaque) {
        hour.size = 15.f;
        hour.tracking = .025f;
        tint (hour, st.fast_clock ? DisplayColor (1.f, .77f, .35f) : ink);
        draw_shaded (text,
                     cx + 55.f * u::pt,
                     cy + 5.f * u::pt,
                     st.fast_clock ? "Time passing" : "Hold to wait",
                     hour,
                     TextAlign::Left);
        m_secondary_hits.push_back ({ .box = { cx - 48.f * u::pt,
                                               cy - 19.f * u::pt,
                                               cx + 174.f * u::pt,
                                               cy + 19.f * u::pt },
                                      .action = {},
                                      .bench_clock = true });
      }
    }

    void Hud::draw_waymarks (render::TextList& text,
                             const HudState& st,
                             seconds_t dt,
                             points_t width,
                             points_t height) {
      if (!m_font || !m_shape)
        return;
      using Mark = HudState::Waymark;
      const int mark_count = std::clamp (
        st.waymark_count, 0, static_cast<int> (st.waymarks.size ()));
      const std::span<const Mark> marks (st.waymarks.data (),
                                         static_cast<std::size_t> (mark_count));

      // A distance as the eye wants it: to five metres, or a tenth of a
      // kilometre; and a group's machines as their nearest, or as the
      // span from nearest to furthest where that is wide.
      static constexpr meters_t kilometre_cutoff = 997.5f * u::m;
      const auto distance = [] (meters_t metres, bool unit) {
        char words[32];
        if (metres >= kilometre_cutoff)
          std::snprintf (words,
                         sizeof words,
                         unit ? "%.1f km" : "%.1f",
                         metres.numerical_value_in (u::km));
        else {
          const magnitude_t steps = metres / (5.0f * u::m);
          const int m =
            5 * static_cast<int> (std::round (scalar_value (steps)));
          std::snprintf (words, sizeof words, unit ? "%d m" : "%d", m);
        }
        return std::string (words);
      };
      const auto caption = [&] (const Mark& mark) {
        // The jacket badge already points to the player. A deliberate
        // scan can still ask for their outfit and distance.
        if ((mark.who & Mark::CompanionMask) && !st.scanning_vehicles)
          return std::string {};
        auto range = distance (mark.metres, true);
        return mark.name && *mark.name ? std::string (mark.name) + "  " + range
                                       : range;
      };
      const auto span = [&] (meters_t near, meters_t far) {
        const std::string first = distance (near, true);
        const std::string last = distance (far, true);
        if (far <= 1.12f * near + 10.0f * u::m || first == last)
          return first;
        if ((near >= kilometre_cutoff) == (far >= kilometre_cutoff))
          return distance (near, false) + "\u2013" + last;
        return first + " \u2013 " + last;
      };

      TextStyle named;
      named.size = 11.0f;
      named.tracking = 0.04f;
      named.tabular_figures = true;
      TextStyle reading = named;
      reading.size = 12.0f;
      tint (reading, ink);
      constexpr points_t line = 15.0f * u::pt; // a line of words
      constexpr points_t companion_row = 28.0f * u::pt;
      constexpr points_t badge_radius = 10.5f * u::pt;
      constexpr points_t pitch = 28.0f * u::pt; // between silhouettes
      constexpr points_t tier = 22.0f * u::pt;  // a row of them
      constexpr points_t edge = 12.0f * u::pt;  // kept from the frame's

      // The chart, its heading and map key own their corner.
      const bool aside = m_diagnostics || m_host_offers;
      const bool charted =
        m_navigator || (st.chart.picture && m_chart_alpha > unseen);
      const auto corner = chart_bounds (width, height);

      // One marker for a group of marks: a pointer, and beside it a
      // block of the members' names and silhouettes. In view, the
      // pointer comes down onto the group and the block stands over it;
      // at the frame's edge the pointer points out and the block lies
      // inward of it.
      struct Arrangement {
        points_t x = 0.0f * u::pt, y = 0.0f * u::pt;
        radians_t angle = 0.0f * u::rad;
        points_t size = 0.0f * u::pt;
        DisplayColor colour = ink;
        opacity_t alpha = transparent;
        bool in_view = false;
        bool has_companion = false;
        TextAlign align = TextAlign::Center;
        std::vector<const Mark*> names;
        unsigned vehicles = 0;
        int count = 0, rows = 0, columns = 0;
        std::string machines;
        HudBox block {}, box {};
      };
      const auto arrange = [&] (unsigned group) {
        Arrangement a;
        // The sum of the members' pointing directions.
        magnitude_t across = 0.0f * one, upward = 0.0f * one;
        meters_t near = 1e9f * u::m, far = 0.0f * u::m;
        int members = 0;
        const Mark* first = nullptr;
        for (unsigned i = 0; i < marks.size () && i < 32; ++i) {
          if (!(group & (1u << i)))
            continue;
          const Mark& mark = marks[i];
          a.x += mark.x;
          a.y += mark.y;
          across += libm::cos (mark.angle) * one;
          upward += libm::sin (mark.angle) * one;
          a.alpha = std::max (a.alpha, mark.alpha);
          a.in_view = mark.in_view;
          ++members;
          if (mark.who & Mark::CompanionMask)
            a.has_companion = true;
          if (mark.vehicles ()) {
            a.vehicles |= mark.vehicles ();
            near = std::min (near, mark.metres);
            far = std::max (far, mark.metres);
          } else {
            a.names.push_back (&mark);
          }
          // The pointer takes the colour of the one that matters most:
          // the other player, then the place, then the machines.
          const auto rank = [] (const Mark& m) {
            return m.who & Mark::CompanionMask ? 0
                   : m.who & Mark::Place       ? 1
                                               : 2;
          };
          if (!first || rank (mark) < rank (*first))
            first = &mark;
        }
        if (!members)
          return a;
        std::ranges::stable_sort (a.names, {}, [] (const Mark* m) {
          return m->who & Mark::CompanionMask ? 0 : 1;
        });
        a.x /= static_cast<float> (members);
        a.y /= static_cast<float> (members);
        a.angle =
          a.in_view ? (-0.5f * PI) * u::rad : libm::atan2 (upward, across);
        a.size = a.has_companion ? (a.in_view ? 7.5f * u::pt : 9.5f * u::pt)
                 : a.in_view     ? 5.5f * u::pt
                                 : 7.0f * u::pt;
        a.colour = first->colour;
        // Quieter over the thing itself than out at the edge; companions stay
        // bold so young players never lose track of one another.
        a.alpha *= a.has_companion ? 0.96f
                   : a.vehicles    ? 0.94f
                   : a.in_view     ? 0.75f
                                   : 0.85f;
        a.count = std::popcount (a.vehicles);
        a.rows = a.count ? (a.count + 3) / 4 : 0;
        a.columns = a.count ? (a.count + a.rows - 1) / a.rows : 0;
        if (a.count && st.scanning_vehicles)
          a.machines = span (near, far);

        points_t w = a.columns * pitch, h = a.rows * tier;
        if (!a.machines.empty ())
          h += line;
        for (const Mark* m : a.names) {
          const bool is_peer = (m->who & Mark::CompanionMask) != 0;
          const auto label = caption (*m);
          points_t row_w = m_font->measure (label, named) * u::pt;
          if (is_peer)
            row_w +=
              2.f * badge_radius +
              (m->riding || !label.empty () ? 8.f * u::pt : points_t {}) +
              (m->riding ? pitch : points_t {});
          w = std::max (w, row_w);
          h += is_peer ? companion_row : line;
        }
        if (!a.machines.empty ())
          w = std::max (w, m_font->measure (a.machines, reading) * u::pt);

        // The pointer's direction on the screen (y up): a unit vector,
        // which places the block.
        const magnitude_t c = libm::cos (a.angle) * one;
        const magnitude_t s = libm::sin (a.angle) * one;
        points_t left, top;
        if (a.in_view) {
          left = a.x - 0.5f * w;
          top = a.y - 9.0f * u::pt - h;
        } else if (abs (c) > 0.35f * one) {
          a.align = c > 0.0f * one ? TextAlign::Right : TextAlign::Left;
          left = c > 0.0f * one ? a.x - 13.0f * u::pt - w : a.x + 13.0f * u::pt;
          top = a.y - 0.5f * h;
        } else {
          left = a.x - 0.5f * w;
          top = s > 0.0f * one ? a.y + 12.0f * u::pt : a.y - 12.0f * u::pt - h;
        }
        left = std::clamp (left, edge, std::max (edge, width - edge - w));
        top = std::clamp (top, edge, std::max (edge, height - edge - h));
        // Move the whole group, including its arrow. The same bounds
        // participate in grouping before the final draw.
        const auto avoid = [&] (const HudBox& box, bool below = false) {
          const auto low = std::min (top, a.y - a.size);
          const auto high = std::max (top + h, a.y + a.size);
          if (std::min (left, a.x - a.size) < box.right &&
              std::max (left + w, a.x + a.size) > box.left &&
              low < box.bottom && high > box.top) {
            const auto shift = below ? box.bottom + 6.f * u::pt - low
                                     : box.top - 6.f * u::pt - high;
            a.y += shift;
            top += shift;
          }
        };
        if (st.caption_top > points_t {})
          avoid ({ points_t {}, points_t {}, width, st.caption_top }, true);
        if (st.timetable)
          avoid (*st.timetable,
                 st.timetable->top < st.caption_top + h + 2.f * edge + a.size);
        if (charted && !a.in_view)
          avoid (corner, aside);
        if (!st.on_foot || m_gauge_alpha > unseen) {
          const auto right = width - (m_host_offers ? thumb_room : points_t {});
          const auto inset = gauge_margin + 2.3f * gauge_radius;
          avoid ({ right - inset, height - inset, right, height });
        }
        if (m_prompt_hit)
          avoid (m_prompt_hit->box);
        for (const auto& hit : m_secondary_hits)
          avoid (hit.box);
        a.block = { left, top, left + w, top + h };
        a.box = { std::min (left, a.x - a.size),
                  std::min (top, a.y - a.size),
                  std::max (left + w, a.x + a.size),
                  std::max (top + h, a.y + a.size) };
        return a;
      };

      // Group them, and fade each group's marker in and the markers of
      // groups that have come apart (or together) out.
      std::vector<std::uint64_t> before;
      for (const Marker& marker : m_markers)
        if (marker.live)
          before.push_back (marker.who);
      const auto who = [&] (unsigned group) {
        std::uint64_t members = 0;
        for (unsigned i = 0; i < marks.size () && i < 32; ++i)
          if (group & (1u << i))
            members |= marks[i].who;
        return members;
      };
      std::vector<std::uint64_t> live;
      for (unsigned group : group_waymarks (
             marks, [&] (unsigned g) { return arrange (g).box; }, before))
        live.push_back (who (group));
      for (std::uint64_t members : live)
        if (std::ranges::none_of (
              m_markers, [&] (const Marker& m) { return m.who == members; })) {
          // A group that has gained or lost a member takes over the
          // marker of the group it was, as far faded in, rather than
          // fading in under its fading copy: the same name is never
          // drawn twice.
          opacity_t alpha = m_markers.empty () ? opaque : transparent;
          std::erase_if (m_markers, [&] (const Marker& m) {
            if (!(m.who & members) || std::ranges::count (live, m.who))
              return false;
            alpha = std::max (alpha, m.alpha);
            return true;
          });
          m_markers.push_back ({ members, alpha, true });
        }
      for (Marker& marker : m_markers) {
        marker.live = std::ranges::count (live, marker.who) > 0;
        marker.alpha = approach (
          marker.alpha, marker.live ? opaque : transparent, 9.0f / u::s, dt);
      }
      std::erase_if (m_markers, [] (const Marker& m) {
        return m.alpha < 0.01f * opacity[one] && !m.live;
      });

      for (const Marker& marker : m_markers) {
        unsigned group = 0;
        for (unsigned i = 0; i < marks.size () && i < 32; ++i)
          if ((marks[i].who & marker.who) && marks[i].alpha > unseen)
            group |= 1u << i;
        if (!group)
          continue;
        const Arrangement a = arrange (group);
        const opacity_t alpha =
          quantity_cast<opacity> (a.alpha * ease (marker.alpha));
        if (alpha <= unseen)
          continue;
        place_shape (text,
                     m_shape->arrow,
                     a.x,
                     a.y,
                     a.size + (a.has_companion ? 3.2f : 1.5f) * u::pt,
                     a.angle,
                     black,
                     (a.has_companion ? 0.5f : 0.4f) * alpha,
                     4.0f * u::pt);
        if (a.has_companion)
          place_shape (text,
                       m_shape->arrow,
                       a.x,
                       a.y,
                       a.size + 1.8f * u::pt,
                       a.angle,
                       ink,
                       alpha);
        place_shape (
          text, m_shape->arrow, a.x, a.y, a.size, a.angle, a.colour, alpha);

        // The block's lines, set flush toward the pointer.
        const points_t x = a.align == TextAlign::Left    ? a.block.left
                           : a.align == TextAlign::Right ? a.block.right
                                                         : a.block.x ();
        points_t y = a.block.top;
        for (const Mark* m : a.names) {
          const bool is_peer = (m->who & Mark::CompanionMask) != 0;
          const auto label = caption (*m);
          if (is_peer) {
            const points_t text_w = m_font->measure (label, named) * u::pt;
            const points_t ride_w = m->riding ? pitch : 0.0f * u::pt;
            const points_t total_w =
              2.f * badge_radius +
              (m->riding || !label.empty () ? 8.f * u::pt : points_t {}) +
              ride_w + text_w;
            const points_t row_left = a.align == TextAlign::Left ? x
                                      : a.align == TextAlign::Right
                                        ? x - total_w
                                        : x - 0.5f * total_w;
            const points_t cy = y + 0.5f * companion_row;
            const points_t bx = row_left + badge_radius;
            // Vivid jacket-coloured person badge with white rim & shadow.
            place_shape (text,
                         m_shape->shade,
                         bx,
                         cy + 0.8f * u::pt,
                         badge_radius + 3.0f * u::pt,
                         0.0f * u::rad,
                         black,
                         0.45f * alpha,
                         4.0f * u::pt);
            place_shape (text,
                         m_shape->shade,
                         bx,
                         cy,
                         badge_radius + 1.8f * u::pt,
                         0.0f * u::rad,
                         ink,
                         alpha);
            place_shape (text,
                         m_shape->shade,
                         bx,
                         cy,
                         badge_radius,
                         0.0f * u::rad,
                         m->colour,
                         alpha);
            place_shape (text,
                         m_shape->person,
                         bx,
                         cy,
                         badge_radius * 0.86f,
                         0.0f * u::rad,
                         ink,
                         alpha);
            points_t tx = row_left + 2.0f * badge_radius + 8.0f * u::pt;
            if (m->riding) {
              const unsigned v =
                static_cast<unsigned> (std::countr_zero (m->riding));
              if (v < m_shape->vehicles.size ()) {
                const auto& shape = m_shape->vehicles[v];
                const points_t vx = tx + 0.5f * (pitch - 6.0f * u::pt);
                place_shape (text,
                             shape,
                             vx,
                             cy + 0.5f * u::pt,
                             0.9f * u::pt,
                             0.0f * u::rad,
                             black,
                             0.5f * alpha,
                             2.0f * u::pt);
                place_shape (text,
                             shape,
                             vx,
                             cy,
                             0.85f * u::pt,
                             0.0f * u::rad,
                             ink,
                             0.95f * alpha);
              }
              tx += ride_w;
            }
            TextStyle words = named;
            tint (words, ink);
            words.alpha = opacity_value (alpha);
            if (!label.empty ())
              draw_shaded (
                text, tx, cy + 4.0f * u::pt, label, words, TextAlign::Left);
            y += companion_row;
            continue;
          }
          TextStyle words = named;
          tint (words, m->colour);
          words.alpha = opacity_value (alpha);
          draw_shaded (text, x, y + 11.0f * u::pt, label, words, a.align);
          y += line;
        }
        if (!a.count)
          continue;
        // At most four silhouettes a row, balanced: five makes 3 + 2,
        // six 3 + 3, and seven 4 + 3.
        const points_t row_width = a.columns * pitch;
        int icon = 0;
        for (unsigned v = 0; v < m_shape->vehicles.size (); ++v) {
          if (!(a.vehicles & (1u << v)))
            continue;
          const int row = icon / a.columns;
          const int in_row = std::min (a.columns, a.count - row * a.columns);
          const points_t middle =
            a.align == TextAlign::Left    ? x + 0.5f * row_width
            : a.align == TextAlign::Right ? x - 0.5f * row_width
                                          : x;
          const points_t ix =
            middle + (icon % a.columns - 0.5f * (in_row - 1)) * pitch;
          const points_t iy = y + 0.5f * tier + row * tier;
          const auto& shape = m_shape->vehicles[v];
          // A soft shade keeps the small silhouettes legible over sky,
          // without a dark outline round every wheel and spoke.
          place_shape (text,
                       shape,
                       ix,
                       iy + 0.5f * u::pt,
                       0.9f * u::pt,
                       0.0f * u::rad,
                       black,
                       0.5f * alpha,
                       2.0f * u::pt);
          place_shape (
            text, shape, ix, iy, 0.9f * u::pt, 0.0f * u::rad, ink, alpha);
          ++icon;
        }
        if (a.machines.empty ())
          continue;
        y += a.rows * tier;
        TextStyle words = reading;
        words.alpha = opacity_value (alpha);
        draw_shaded (text, x, y + 11.5f * u::pt, a.machines, words, a.align);
      }
    }

    HudBox Hud::chart_bounds (points_t width, points_t height) const {
      if (m_navigator)
        return *m_navigator;
      const bool aside = m_diagnostics || m_host_offers;
      const auto chart = chart_placement (width, height, aside, m_host_offers);
      return { std::max (points_t {}, chart.x - chart.outer - 5.f * u::pt),
               chart.y - chart.outer - 34.f * u::pt,
               std::min (width, chart.x + chart.outer + 5.f * u::pt),
               chart.y + chart.outer + 7.f * u::pt };
    }

    // The chart in the corner: the map sheet's picture turned so that the
    // way the camera looks is up, under a hairline rim and a smoked bezel
    // whose ticks and letters keep to the world's quarters. The heading
    // stands over it, the subject is an arrow in its middle, and what is
    // worth finding is a dot on it -- or on its rim, pointing the way,
    // when it is further off than the chart reaches.
    void Hud::draw_chart (DrawList& dl,
                          render::TextList& text,
                          const HudState& st,
                          seconds_t dt,
                          points_t width,
                          points_t height) {
      const HudState::Chart& chart = st.chart;
      const meters_t period_x = plan_value (chart.period).x () * u::m;
      const meters_t period_z = plan_value (chart.period).z () * u::m;
      const bool wanted = chart.picture && !st.resting &&
                          period_x > 0.0f * u::m && period_z > 0.0f * u::m &&
                          std::min (width, height) >= 240.0f * u::pt;
      m_chart_alpha = approach (
        m_chart_alpha, wanted ? opaque : transparent, 3.0f / u::s, dt);
      const proportion_t pace = clamp01 ((st.speed - 15.0f * (u::km / u::h)) /
                                         (70.0f * (u::km / u::h)));
      const meters_t reach =
        st.gliding || st.flying ? chart_reach_air
        : st.on_foot
          ? chart_reach_foot
          : meters_t (chart_reach_foot +
                      (chart_reach_fast - chart_reach_foot) * ease (pace));
      m_chart_reach = m_chart_reach > 0.0f * u::m
                        ? approach (m_chart_reach, reach, 0.8f / u::s, dt)
                        : reach;
      m_last_chart_view.reset ();
      const opacity_t alpha = ease (m_chart_alpha);
      if (alpha <= unseen || !chart.picture || !m_font || !m_shape)
        return;

      // Lower left in play, upper right beside diagnostics. A touch
      // screen keeps its chart above the stick and away from the keys.
      const bool aside = m_diagnostics || m_host_offers;
      const auto placement =
        chart_placement (width, height, aside, m_host_offers);
      const points_t r = placement.radius, outer = placement.outer;
      const points_t cx = placement.x, cy = placement.y;
      const points_per_metre_t scale = r / m_chart_reach;

      // The way ahead is up, and the screen's right is the ground's to
      // the right of it.
      plan_direction_t ahead = plan_unit_direction (Vec2 (0.0f, -1.0f));
      if (const magnitude_t n = std::hypot (plan_value (chart.ahead).x (),
                                            plan_value (chart.ahead).z ()) *
                                one;
          n > 1e-4f * one)
        ahead = plan_unit_direction (plan_value (chart.ahead) /
                                     n.numerical_value_in (one));
      const plan_direction_t right = spatial::right_of (ahead);
      m_last_chart_view = MapViewTransform {
        .center = chart.subject,
        .period = chart.period,
        .span_x = 2.0f * m_chart_reach,
        .span_z = 2.0f * m_chart_reach,
        .screen_cx = cx,
        .screen_cy = cy,
        .right_x = plan_value (right).x () * scale,
        .right_z = plan_value (right).z () * scale,
        .down_x = -plan_value (ahead).x () * scale,
        .down_z = -plan_value (ahead).z () * scale,
        .scale = scale,
        .clip = render::CurveClip::circle (
          points_value (cx), points_value (cy), points_value (r)),
        .whole_world = false,
        .alpha = alpha,
      };
      // A stretch of ground from the subject to the screen, from the
      // chart's middle (y down).
      struct OnScreen {
        points_t x, y;
      };
      const auto on_screen = [&] (const plan_displacement_t& d) {
        return OnScreen { (x_of (d) * plan_value (right).x () +
                           z_of (d) * plan_value (right).z ()) *
                            scale,
                          -(x_of (d) * plan_value (ahead).x () +
                            z_of (d) * plan_value (ahead).z ()) *
                            scale };
      };

      // The picture, as rings of cells cut at the sheet's seams. On large
      // worlds, prefer the crisp local regional sheet when it covers the disc.
      const render::ui::Overlay overlay (dl);
      const auto wrap_chart_delta = [] (meters_t delta, meters_t period) {
        meters_t d =
          delta -
          period * std::floor ((delta / period).numerical_value_in (one));
        if (d > 0.5f * period)
          d -= period;
        return d;
      };
      const meters_t local_dcx = wrap_chart_delta (
        x_of (chart.subject) - x_of (chart.local_center), period_x);
      const meters_t local_dcz = wrap_chart_delta (
        z_of (chart.subject) - z_of (chart.local_center), period_z);
      const bool use_local =
        chart.local_picture && chart.local_span > 0.0f * u::m &&
        std::max (mp_units::abs (local_dcx), mp_units::abs (local_dcz)) +
            m_chart_reach * 1.02f <=
          0.5f * chart.local_span;
      const proportion_t light =
        0.72f * proportion[one] + 0.28f * clamp01 (chart.daylight);
      dl.set_texture (use_local ? chart.local_picture : chart.picture);
      dl.color (light.numerical_value_in (one) *
                  (0.90f + 0.10f * chart.daylight.numerical_value_in (one)),
                light.numerical_value_in (one) *
                  (0.94f + 0.06f * chart.daylight.numerical_value_in (one)),
                light.numerical_value_in (one),
                opacity_value (alpha));
      dl.begin (render::Prim::Triangles);
      constexpr int rings = 6;
      constexpr int sectors = 96;
      const points_t edge = 1.004f * r;
      // A sector's bound, counterclockwise from the right.
      const auto sector_angle = [] (int sector) {
        return (2.0f * PI * sector / sectors) * u::rad;
      };
      // Where a point of the chart falls on the screen, and on the sheet.
      const auto corner = [&] (points_t radius, radians_t angle) {
        const points_t sx = radius * std::cos (radians_value (angle));
        const points_t sy = radius * std::sin (radians_value (angle));
        const meters_t dx =
          (plan_value (right).x () * sx - plan_value (ahead).x () * sy) / scale;
        const meters_t dz =
          (plan_value (right).z () * sx - plan_value (ahead).z () * sy) / scale;
        const proportion_t u =
          (use_local
             ? 0.5f +
                 ((local_dcx + dx) / chart.local_span).numerical_value_in (one)
             : ((x_of (chart.subject) + dx) / period_x)
                 .numerical_value_in (one)) *
          proportion[one];
        const proportion_t v =
          (use_local
             ? 0.5f +
                 ((local_dcz + dz) / chart.local_span).numerical_value_in (one)
             : ((z_of (chart.subject) + dz) / period_z)
                 .numerical_value_in (one)) *
          proportion[one];
        return ChartCorner { points_value (cx + sx),
                             points_value (cy + sy),
                             u.numerical_value_in (one),
                             v.numerical_value_in (one) };
      };
      const ChartCorner center_corner = corner (0.0f * u::pt, 0.0f * u::rad);
      for (int ring = 0; ring < rings; ++ring) {
        const points_t inner = edge * ring / rings;
        const points_t outer_ring = edge * (ring + 1) / rings;
        for (int sector = 0; sector < sectors; ++sector) {
          const radians_t a0 = sector_angle (sector);
          const radians_t a1 = sector_angle (sector + 1);
          ChartPolygon cell;
          if (ring == 0) {
            cell.corners[cell.count++] = center_corner;
          } else {
            cell.corners[cell.count++] = corner (inner, a0);
          }
          cell.corners[cell.count++] = corner (outer_ring, a0);
          cell.corners[cell.count++] = corner (outer_ring, a1);
          if (ring > 0)
            cell.corners[cell.count++] = corner (inner, a1);
          chart_polygon (dl, cell);
        }
      }
      dl.end ();
      dl.set_texture (nullptr);

      // A lens's falloff toward the rim, so the paper sits under glass.
      dl.begin (render::Prim::Triangles);
      for (int sector = 0; sector < sectors; ++sector) {
        const radians_t a0 = sector_angle (sector);
        const radians_t a1 = sector_angle (sector + 1);
        const points_t inner = 0.70f * r;
        // The sectors' bounding directions: the vertices' floats.
        const float c0 = std::cos (radians_value (a0));
        const float s0 = std::sin (radians_value (a0));
        const float c1 = std::cos (radians_value (a1));
        const float s1 = std::sin (radians_value (a1));
        const auto at =
          [&] (points_t radius, float c, float s, opacity_t shade) {
            dl.color (0.06f,
                      0.05f,
                      0.04f,
                      opacity_value (quantity_cast<opacity> (shade * alpha)));
            dl.vertex (points_value (cx + radius * c),
                       points_value (cy + radius * s));
          };
        constexpr opacity_t rim = 0.20f * opacity[one];
        at (inner, c0, s0, transparent);
        at (edge, c0, s0, rim);
        at (edge, c1, s1, rim);
        at (inner, c0, s0, transparent);
        at (edge, c1, s1, rim);
        at (inner, c1, s1, transparent);
      }
      dl.end ();

      // The instrument: a soft shade under it, the bezel, and the rim over
      // the picture's edge.
      place_shape (text,
                   m_shape->shade,
                   cx,
                   cy + 2.0f * u::pt,
                   1.08f * outer,
                   0.0f * u::rad,
                   black,
                   0.24f * alpha,
                   40.0f * u::pt);
      place_shape (text,
                   m_shape->bezel,
                   cx,
                   cy,
                   r,
                   0.0f * u::rad,
                   DisplayColor (0.035f, 0.040f, 0.050f),
                   0.58f * alpha);
      place_shape (
        text, m_shape->rim, cx, cy, r, 0.0f * u::rad, ink, 0.88f * alpha);

      // A bearing's direction on the screen, as place_shape turns:
      // counterclockwise from the right.
      constexpr meters_t pace_of_ground = 1.0f * u::m;
      const auto bearing_angle = [&] (degrees_t bearing) {
        const radians_t b =
          (bearing.numerical_value_in (u::deg) * PI / 180.0f) * u::rad;
        const OnScreen way = on_screen (
          along (plan_unit_direction (Vec2 (std::sin (radians_value (b)),
                                            -std::cos (radians_value (b)))),
                 pace_of_ground));
        return std::atan2 (-points_value (way.y), points_value (way.x)) *
               u::rad;
      };
      for (int degrees = 10; degrees < 360; degrees += 10) {
        if (degrees % 90 == 0)
          continue;
        const bool major = degrees % 30 == 0;
        place_shape (text,
                     major ? m_shape->major_tick : m_shape->tick,
                     cx,
                     cy,
                     r,
                     bearing_angle (static_cast<float> (degrees) * u::deg),
                     ink,
                     (major ? 0.85f : 0.45f) * alpha);
      }
      TextStyle quarter;
      quarter.size =
        points_value (std::clamp (0.135f * r, 9.0f * u::pt, 12.5f * u::pt));
      quarter.tracking = 0.02f;
      const char* const quarters[] = { "N", "E", "S", "W" };
      for (int q = 0; q < 4; ++q) {
        const radians_t angle = bearing_angle ((90.0f * q) * u::deg);
        const points_t middle = quantity_cast<display_length> (
          0.5f * (1.0f * scale_factor[one] + chart_bezel) * r);
        const bool north = q == 0;
        tint (quarter, north ? DisplayColor (1.00f, 0.42f, 0.33f) : ink);
        quarter.alpha = opacity_value ((north ? 1.0f : 0.82f) * alpha);
        m_font->draw (
          text,
          points_value (cx + middle * std::cos (radians_value (angle))),
          points_value (cy - middle * std::sin (radians_value (angle)) +
                        0.5f * m_font->cap_height (quarter.size) * u::pt),
          quarters[q],
          quarter,
          TextAlign::Center);
      }

      // The heading, read off a fixed mark over the bezel.
      const degrees_t heading = wrap_heading_degrees (
        (std::atan2 (plan_value (ahead).x (), -plan_value (ahead).z ()) *
         180.0f / PI) *
        u::deg);
      place_shape (text,
                   m_shape->arrow,
                   cx,
                   cy - outer - 3.0f * u::pt,
                   4.0f * u::pt,
                   (-0.5f * PI) * u::rad,
                   ink,
                   0.92f * alpha);
      char reading[8];
      std::snprintf (reading,
                     sizeof reading,
                     "%03d",
                     static_cast<int> (heading.numerical_value_in (u::deg)));
      TextStyle figure;
      figure.size = 11.5f;
      tint (figure, ink);
      figure.alpha = opacity_value (0.9f * alpha);
      figure.tracking = 0.06f;
      figure.tabular_figures = true;
      draw_shaded (text,
                   cx,
                   cy - outer - 11.0f * u::pt,
                   reading,
                   figure,
                   TextAlign::Center);

      // Only home, camp, companions and the selected waypoint keep
      // their arrows once they leave the chart.
      const int pin_count =
        std::clamp (chart.pin_count, 0, static_cast<int> (chart.pins.size ()));
      for (int i = 0; i < pin_count; ++i) {
        const HudState::Chart::Pin& pin = chart.pins[i];
        OnScreen s = on_screen (
          terrain::torus_offset (chart.subject, pin.position, chart.period));
        const points_t far = 0.86f * r;
        const points_t off = libm::hypot (s.x, s.y);
        const bool beyond = off > far;
        using Kind = HudState::Chart::Pin::Kind;
        using Place = terrain::RoadPlace::Kind;
        const bool trailhead =
          pin.kind == Kind::Place && pin.place == Place::Trailhead;
        const bool place = pin.kind == Kind::Place && !trailhead;
        if (pin.kind == Kind::Sauna || pin.kind == Kind::Music ||
            pin.kind == Kind::Garden) {
          if (beyond || off < 14.f * u::pt)
            continue;
          const auto x = cx + s.x, y = cy + s.y;
          place_shape (
            text, m_shape->shade, x, y, 9.3f * u::pt, {}, white, alpha);
          place_shape (
            text, m_shape->shade, x, y, 8.2f * u::pt, {}, pin.colour, alpha);
          const auto icon = pin.kind == Kind::Music    ? WheelAction::fukusima
                            : pin.kind == Kind::Garden ? WheelAction::kalna
                                                       : WheelAction::sauna;
          place_shape (
            text, m_shape->actions[icon], x, y, .54f * u::pt, {}, white, alpha);
          continue;
        }
        if (pin.kind == Kind::Bus || pin.kind == Kind::BusStop) {
          // The buses and their stops show only on the chart: a bus as
          // a red dot ringed in cream, a stop as a little yellow one.
          if (off > 0.95f * r)
            continue;
          const bool bus = pin.kind == Kind::Bus;
          const points_t size = bus ? 3.6f * u::pt : 2.0f * u::pt;
          const points_t x = cx + s.x, y = cy + s.y;
          place_shape (text,
                       m_shape->shade,
                       x,
                       y + 0.5f * u::pt,
                       size + 2.0f * u::pt,
                       0.0f * u::rad,
                       black,
                       0.30f * alpha,
                       3.0f * u::pt);
          place_shape (text,
                       m_shape->shade,
                       x,
                       y,
                       size + 1.2f * u::pt,
                       0.0f * u::rad,
                       bus ? DisplayColor (0.92f, 0.87f, 0.72f)
                           : DisplayColor (0.06f, 0.42f, 0.22f),
                       alpha);
          place_shape (
            text, m_shape->shade, x, y, size, 0.0f * u::rad, pin.colour, alpha);
          continue;
        }
        if (place) {
          // Named places stay on the chart only while they are on it:
          // a peak as a triangle, the landing and an outlet as a ring.
          if (off > 0.95f * r)
            continue;
          const points_t x = cx + s.x, y = cy + s.y;
          const bool peak = pin.place == Place::Sanctuary;
          const auto& shape = peak ? m_shape->arrow : m_shape->shade;
          const radians_t angle = peak ? (0.5f * PI) * u::rad : 0.0f * u::rad;
          const points_t size =
            pin.place == Place::LakeOutlet ? 3.0f * u::pt : 3.8f * u::pt;
          place_shape (text,
                       shape,
                       x,
                       y + 0.6f * u::pt,
                       size + 2.4f * u::pt,
                       angle,
                       black,
                       0.30f * alpha,
                       3.0f * u::pt);
          place_shape (
            text, shape, x, y, size + 1.3f * u::pt, angle, white, alpha);
          place_shape (text, shape, x, y, size, angle, pin.colour, alpha);
          if (!peak)
            place_shape (text,
                         m_shape->shade,
                         x,
                         y,
                         0.45f * size,
                         0.0f * u::rad,
                         white,
                         alpha);
          continue;
        }
        opacity_t a =
          quantity_cast<opacity> (alpha * pin.visibility (off, far));
        if (a <= unseen)
          continue;
        if (beyond) {
          s.x *= (far / off).numerical_value_in (one);
          s.y *= (far / off).numerical_value_in (one);
        }
        points_t size = pin.kind == Kind::Companion ? 6.2f * u::pt
                        : trailhead                 ? 4.2f * u::pt
                                                    : 3.4f * u::pt;
        if (beyond) {
          size *= 1.3f;
          a *= pin.kind == Kind::Companion ? 0.96f : 0.8f;
        }
        const points_t x = cx + s.x, y = cy + s.y;
        const auto& shape = beyond ? m_shape->arrow : m_shape->shade;
        const radians_t angle =
          beyond ? libm::atan2 (-s.y, s.x) : 0.0f * u::rad;
        place_shape (text,
                     shape,
                     x,
                     y + 0.6f * u::pt,
                     size + 2.4f * u::pt,
                     angle,
                     black,
                     0.30f * a,
                     3.0f * u::pt);
        place_shape (text, shape, x, y, size + 1.5f * u::pt, angle, white, a);
        place_shape (text, shape, x, y, size, angle, pin.colour, a);
        if (pin.kind == Kind::Companion && !beyond)
          place_shape (
            text, m_shape->person, x, y, 0.82f * size, 0.0f * u::rad, white, a);
        if (trailhead && !beyond)
          place_shape (
            text, m_shape->shade, x, y, 0.45f * size, 0.0f * u::rad, white, a);
      }

      // The subject, facing the way they face.
      const OnScreen f = on_screen (along (chart.facing, pace_of_ground));
      const radians_t facing = libm::hypot (f.x, f.y) > 1e-6f * u::pt
                                 ? libm::atan2 (-f.y, f.x)
                                 : (0.5f * PI) * u::rad;
      place_shape (text,
                   m_shape->arrow,
                   cx,
                   cy + 0.5f * u::pt,
                   9.5f * u::pt,
                   facing,
                   black,
                   0.35f * alpha,
                   4.0f * u::pt);
      place_shape (
        text, m_shape->arrow, cx, cy, 8.6f * u::pt, facing, white, alpha);
      place_shape (text,
                   m_shape->arrow,
                   cx,
                   cy,
                   6.4f * u::pt,
                   facing,
                   DisplayColor (0.80f, 0.16f, 0.10f),
                   alpha);
    }

    void Hud::draw_prompts (render::DrawList& dl,
                            render::TextList& text,
                            const HudState& st,
                            seconds_t dt,
                            points_t width,
                            points_t height) {
      const auto button_key = [] (Button button) -> const char* {
        switch (button) {
        case Button::use:
          return deploy_key;
        case Button::mount:
          return mount_key;
        case Button::hammock:
          return hammock_key;
        case Button::fire:
          return fire_key;
        case Button::pogo:
          return pogo_key;
        }
        return "";
      };
      std::string key, action;
      if (st.prompt_keyed) {
        // The key a button is pressed with here, if there is one.
        const char* keyed = st.prompt_key ? button_key (*st.prompt_key) : "";
        key = keyed;
        const char* fallback = st.prompt_unkeyed ? st.prompt_unkeyed : "";
        // Direct controls use the short action on their touch button.
        // An adventure prompt still needs its verb (Ride, not "A bike").
        action = *keyed && (!m_host_offers || st.prompt_act) ? st.prompt_keyed
                                                             : fallback;
      } else if (st.swimming && *ride_key) {
        key = st.submerged ? ride_key : dive_key;
        action = st.submerged ? "Swim up" : "Dive";
      } else if (st.thumb_hint && st.thumb && *ride_key) {
        key = ride_key;
        action = st.thumb;
      } else if (st.wheelie_hint && *hammock_key) {
        key = hammock_key;
        action = "Lean back for a wheelie";
      }
      // The prompt's action leads the offers, then what needs no prompt.
      const bool tap_prompt = st.adventure && st.prompt_act && !st.dismount;
      const bool cable_action = st.cable && st.cable->label ();
      if (!tap_prompt && !(cable_action && st.adventure))
        offer (key, action);
      // Offers remain keyboard actions on touch hosts. Match the hint
      // itself to the last input, especially B (mount) versus LS (gear).
      const auto hint = [&] (Button button) {
        if (st.pad_pointer)
          return "Aim + A";
        if (!st.using_gamepad)
          return button_key (button);
        switch (button) {
        case Button::use:
          return "A";
        case Button::mount:
          return "B";
        case Button::hammock:
          return "LB";
        case Button::fire:
          return "RB";
        case Button::pogo:
          return "LS";
        }
        return button_key (button);
      };
      if (st.prompt_key)
        key = hint (*st.prompt_key);
      if (cable_action && m_font && m_shape && !m_hidden) {
        using C = CableCar;
        const auto& car = *st.cable;
        const bool timed = car.action == C::steady || car.action == C::tighten;
        const bool now = timed && car.in_green ();
        const auto x = width * .5f;
        const auto y = height - 50.f * u::pt;
        constexpr DisplayColor cream (1, .94f, .79f), gold (1, .72f, .25f);
        constexpr DisplayColor pine (.05f, .11f, .15f),
          green (.14f, .83f, .49f);
        m_prompt_alpha = transparent;
        place_shape (text,
                     m_shape->clock_face,
                     x,
                     y,
                     26.f * u::pt,
                     {},
                     now ? DisplayColor (.03f, .41f, .23f) : pine,
                     opaque);
        const auto icon = car.action == C::serve ? WheelAction::ladle
                          : car.action == C::meet || car.action == C::leave ||
                              car.action == C::step_out
                            ? WheelAction::approach
                          : car.action == C::wind || car.action == C::tighten
                            ? WheelAction::haul
                          : car.action == C::steady ? WheelAction::pause
                          : car.action == C::prime  ? WheelAction::flame
                          : car.action == C::climb  ? WheelAction::ladder
                                                    : WheelAction::cable_car;
        place_shape (text,
                     m_shape->actions[icon],
                     x - 57.f * u::pt,
                     y,
                     1.17f * u::pt,
                     {},
                     now ? cream : gold,
                     opaque);
        const std::string cap =
          m_host_offers || platform::touch_controls () ? ""
          : st.using_gamepad || st.pad_pointer         ? "A"
                                                       : deploy_key;
        auto words = prompt_words (opaque);
        words.size = 18.f;
        const auto extent = keyed_width (cap, action, words);
        if (extent > 113.f * u::pt)
          words.size *= scalar_value (113.f * u::pt / extent);
        draw_keyed (text,
                    x + 17.f * u::pt - keyed_width (cap, action, words) * .5f,
                    y + 5.f * u::pt,
                    cap,
                    action,
                    words,
                    opaque);
        if (timed) {
          const auto h = y - 56.f * u::pt;
          constexpr auto dial = 135.f * u::pt / u::rad;
          const auto dx = car.tilt () * dial;
          place_shape (
            text, m_shape->clock_face, x, h, 22.f * u::pt, {}, pine, opaque);
          place_shape (text,
                       m_shape->clock_face,
                       x,
                       h,
                       C::centre * dial / 3.24f,
                       {},
                       green,
                       opaque);
          place_shape (text,
                       m_shape->arrow,
                       x + dx,
                       h,
                       8.f * u::pt,
                       {},
                       now ? pine : cream,
                       opaque);
        }
        m_prompt_hit = PromptHit { .box = { x - 84.f * u::pt,
                                            y - 27.f * u::pt,
                                            x + 84.f * u::pt,
                                            y + 27.f * u::pt },
                                   .cable = true };
        return;
      }
      const int offer_count = std::clamp (
        st.button_offer_count, 0, static_cast<int> (st.button_offers.size ()));
      for (int i = 0; i < offer_count; ++i) {
        const HudState::ButtonOffer& bo =
          st.button_offers[static_cast<std::size_t> (i)];
        if (bo.label)
          offer (button_key (bo.button), bo.label);
      }
      if (st.thumb && (!st.adventure || st.dismount || st.swimming))
        offer ("Space", st.thumb);
      if (st.flying)
        offer ("Shift", "Descend");
      if (st.swimming)
        offer ("Shift", "Dive");
      if (st.skids)
        offer ("Shift", "Skid");
      if (st.wheelies)
        offer (hammock_key, "Wheelie");
      if (st.dismount && !st.adventure)
        offer (mount_key, st.dismount);
      if (!st.adventure && st.can_take_down)
        offer (hammock_key, "Take down the hammock");
      if (!st.adventure && st.can_douse_fire)
        offer (fire_key, "Put out the fire");
      else if (!st.adventure && st.can_light_fire)
        offer (fire_key, "Light a fire");
      if (!st.adventure && st.can_mount_pogo)
        offer (pogo_key, st.winter_gear ? "Change gear" : "Pogo stick");

      // Keep the same fingertip target as the float dives or the pan
      // becomes ready. A busy step occupies the space but owns no action.
      using V = Affordance::Verb;
      using M = Affordance::Moment;
      const auto picture = [] (const Affordance& a) -> int {
        if (a.verb == V::tend_line && a.moment != M::wind)
          return wardrobe::fish;
        if (a.verb == V::cook && a.moment == M::eat)
          return wardrobe::heart;
        if (a.verb == V::lie_down)
          return wardrobe::hammock;
        return activity_picture (camp_icon (a));
      };
      if (st.shore_cast && !tap_prompt)
        offer (deploy_key, "Cast");
      const bool illustrated =
        st.prompt_act && !action.empty () && picture (*st.prompt_act) >= 0 &&
        (tap_prompt || !m_host_offers || !st.prompt_key) && m_font;
      if (illustrated) {
        m_prompt_alpha = transparent;
        const render::ui::Overlay overlay (dl);
        constexpr DisplayColor pine { .07f, .17f, .16f };
        constexpr DisplayColor gold { 1, .79f, .37f };
        constexpr DisplayColor cream { 1, .95f, .83f };
        const bool pair = st.shore_cast.has_value ();
        const auto gap = 8.f * u::pt;
        const bool chart = (m_last_chart_view || m_navigator) &&
                           !m_host_offers && !m_diagnostics;
        const auto left =
          chart ? chart_bounds (width, height).right + gap : gap;
        const auto right =
          width - (st.basket_total + st.fish_total > 0 || !st.on_foot
                     ? 84.f * u::pt
                     : gap);
        const auto size = pair ? std::min (140.f * u::pt, (width - 3 * gap) / 2)
                               : 168.f * u::pt;
        const auto total = pair ? size * 2 + gap : size;
        const bool lift = total > right - left;
        const auto x =
          lift ? (width - total) / 2
               : std::clamp ((width - total) / 2, left, right - total);
        const auto y = !lift   ? height - 46.f * u::pt
                       : chart ? chart_bounds (width, height).top - 34.f * u::pt
                               : height - 112.f * u::pt;
        const auto chip = [&] (points_t start,
                               const Affordance& a,
                               const std::string& label,
                               const std::string& cap) {
          const bool busy = a.moment == M::busy;
          const bool now = a.moment == M::strike || a.moment == M::turn;
          const bool filtering = busy && a.verb == V::filter_water;
          const bool progress =
            filtering || a.moment == M::strike ||
            (a.verb == V::cook && (busy || a.moment == M::turn));
          const auto paper = now ? gold : pine;
          const auto pen = now ? pine : cream;
          const auto radius = 26.f * u::pt;
          const render::ScreenRect rect { start, y - radius, size, 2 * radius };
          render::ui::fill_rounded_rect (
            dl, rect, radius, now || busy ? pine : gold, opaque);
          const auto edge = 2.f * u::pt;
          render::ui::fill_rounded_rect (
            dl,
            { start + edge, rect.y + edge, size - 2 * edge, rect.h - 2 * edge },
            radius - edge,
            paper,
            opaque);
          render::ui::fill_circle (
            dl, start + radius, y, 21.f * u::pt, cream, opaque);
          draw_picture (dl, picture (a), start + radius, y, 35.f * u::pt);
          const auto content = start + 55.f * u::pt;
          const auto span = size - 70.f * u::pt;
          auto style = render::ui::make_style (18.f * u::pt, pen);
          const auto shortcut = m_host_offers || busy ? "" : cap;
          const auto line = keyed_width (shortcut, label, style);
          if (line > span)
            style.size *= scalar_value (span / line);
          const auto baseline = y + (progress ? 1.f : 6.f) * u::pt;
          const auto tx =
            content + (span - keyed_width (shortcut, label, style)) / 2;
          auto label_x = tx;
          if (!shortcut.empty ()) {
            const auto em = style.size * u::pt;
            const auto key_w = (shortcut.size () > 1 ? 3.4f : 1.55f) * em;
            render::ui::fill_rounded_rect (
              dl,
              { tx, baseline - 1.02f * em, key_w, 1.35f * em },
              .3f * em,
              pen,
              opaque);
            const auto cap_style = render::ui::make_style (.78f * em, paper);
            m_font->draw (text,
                          points_value (tx + key_w / 2),
                          points_value (baseline - .08f * em),
                          shortcut,
                          cap_style,
                          TextAlign::Center);
            label_x += key_w + .6f * em;
          }
          m_font->draw (text,
                        points_value (label_x),
                        points_value (baseline),
                        label,
                        style);
          if (progress) {
            const auto f =
              filtering ? st.filtering
              : a.moment == M::strike
                ? st.strike_left
                : quantity_cast<proportion> (st.frying / (1.f * doneness[one]));
            const auto bar = [&] (points_t w, DisplayColor c, opacity_t alpha) {
              render::ui::fill_rounded_rect (
                dl,
                { content, y + 9.f * u::pt, w, 5.f * u::pt },
                2.5f * u::pt,
                c,
                alpha);
            };
            bar (span, pen, .28f * opaque);
            bar (span * clamp01 (f).numerical_value_in (one),
                 now ? pine : gold,
                 opaque);
          }
          return PromptHit { rect.bounds (),
                             busy ? std::nullopt : std::optional (a) };
        };
        if (pair)
          m_secondary_hits.push_back (
            chip (x, *st.shore_cast, "Cast", hint (Button::use)));
        m_prompt_hit =
          chip (pair ? x + size + gap : x, *st.prompt_act, action, key);
      } else {
        const bool wanted = !action.empty ();
        if (wanted) {
          // A timed gesture needs its whole window. Live temperatures
          // can also change faster than a prompt fades while waiting.
          const bool timely =
            st.prompt_act &&
            (st.prompt_act->moment == Affordance::Moment::strike ||
             st.prompt_act->moment == Affordance::Moment::turn ||
             (st.prompt_act->verb == Affordance::Verb::visit_riga &&
              (st.prompt_act->activity == RigaAction::irrigate ||
               st.prompt_act->activity == RigaAction::pour ||
               st.prompt_act->activity == RigaAction::feed ||
               st.prompt_act->activity == RigaAction::bathe ||
               st.prompt_act->activity == RigaAction::split)));
          if (timely || m_prompt_alpha < 0.05f * opacity[one] ||
              action == m_prompt_action) {
            m_prompt_key = key;
            m_prompt_action = action;
          }
        }
        const bool showing = wanted && action == m_prompt_action;
        m_prompt_alpha = approach (m_prompt_alpha,
                                   showing ? opaque : transparent,
                                   showing ? 7.0f / u::s : 5.0f / u::s,
                                   dt);
        // A host with a button for it shows a keyed prompt itself.
        if (!m_host_offers || m_prompt_key.empty () || tap_prompt) {
          const auto ride = showing && tap_prompt &&
                                st.prompt_act->verb == Affordance::Verb::take
                              ? std::optional (st.prompt_act->machine)
                              : std::nullopt;
          const auto bounds = draw_prompt (text,
                                           m_host_offers ? "" : m_prompt_key,
                                           m_prompt_action,
                                           ease (m_prompt_alpha),
                                           width,
                                           height,
                                           ride);
          if (bounds) {
            const auto press = showing && st.prompt_key && !key.empty ()
                                 ? st.prompt_act
                                 : std::nullopt;
            m_prompt_hit =
              PromptHit { *bounds, press, showing && st.sauna_use };
          }
        }
      }
      if (m_host_offers || !m_prompt_hit || !m_prompt_hit->action)
        return;
      // Some fixtures offer simultaneous controls. Draw their live
      // offers in a short row with independent hit boxes. They expire
      // on the next frame and are revalidated when actually pressed.
      const auto buttons = std::span (st.button_offers).first (offer_count);
      const auto alpha = illustrated ? opaque : ease (m_prompt_alpha);
      auto words = prompt_words (alpha);
      words.size = 13.5f;
      auto gap = 18.f * u::pt;
      auto span = points_t {};
      for (const auto& bo : buttons) {
        if (!bo.action || !bo.label)
          continue;
        if (span > points_t {})
          span += gap;
        span += keyed_width (hint (bo.button), bo.label, words);
      }
      if (span <= points_t {})
        return;
      auto left = 10.f * u::pt;
      auto right = width - left;
      if ((m_last_chart_view || m_navigator) && !m_diagnostics) {
        left = chart_bounds (width, height).right + left;
        if (ease (m_gauge_alpha) > unseen || ease (m_basket_alpha) > unseen)
          right -= gauge_margin + 2.f * gauge_radius;
      }
      if (span > right - left) {
        const auto scale = scalar_value ((right - left) / span);
        if (scale < .76f)
          return;
        words.size *= scale;
        gap *= scale;
        span = right - left;
      }
      const auto& box = m_prompt_hit->box;
      const auto centre = box.x ();
      auto x =
        std::clamp (centre - span * .5f, left, std::max (left, right - span));
      const auto y = box.bottom + 30.f * u::pt < height
                       ? box.bottom + 20.f * u::pt
                       : box.top - 11.f * u::pt;
      for (const auto& bo : buttons) {
        if (!bo.action || !bo.label)
          continue;
        const auto cap = hint (bo.button);
        draw_keyed (text, x, y, cap, bo.label, words, alpha);
        const auto edge = x + keyed_width (cap, bo.label, words);
        m_secondary_hits.push_back ({ { x - 7.f * u::pt,
                                        y - 18.f * u::pt,
                                        edge + 7.f * u::pt,
                                        y + 9.f * u::pt },
                                      bo.action });
        x = edge + gap;
      }
    }

    void Hud::offer (const std::string& key, const std::string& action) {
      const platform::Key code = platform::key_named (key);
      if (code == platform::Key::Unknown || action.empty ())
        return;
      // One button a key: the first to ask for it has it.
      for (const platform::Offer& made : m_offers)
        if (made.key == code)
          return;
      m_offers.push_back ({ code, action });
    }

    void Hud::publish_offers () {
      m_host_offers = platform::offer_actions (m_offers);
      m_offers.clear ();
    }

    void Hud::draw_diagnostics (render::DrawList& dl,
                                render::TextList& text,
                                const HudState& st,
                                points_t width,
                                points_t height) {
      (void)width;
      (void)height;
      // Diagnostics are for reading, not for looks: a dark card keeps them
      // legible against any sky.
      const render::ui::Overlay overlay (dl);
      dl.color (0.015f, 0.02f, 0.03f, 0.55f);
      dl.begin (render::Prim::Quads);
      dl.vertex (8.0f, 8.0f);
      dl.vertex (268.0f, 8.0f);
      dl.vertex (268.0f, 153.0f);
      dl.vertex (8.0f, 153.0f);
      dl.end ();
      if (!m_font)
        return;
      TextStyle style;
      style.size = 11.0f;
      tint (style, ink);
      style.alpha = 0.85f;
      style.tabular_figures = true;
      // The readings are set as text: their numbers leave the types here.
      const float frame_ms =
        seconds_value (std::max (st.frame_time, 1e-4f * u::s)) * 1000.0f;
      const degrees_t heading = wrap_heading_degrees (
        (st.heading.numerical_value_in (si::radian) * 180.0f / PI) * u::deg);
      char lines[9][96];
      std::snprintf (lines[0],
                     sizeof lines[0],
                     "%.0f fps   %.1f ms",
                     m_fps.numerical_value_in (u::Hz),
                     frame_ms);
      std::snprintf (lines[1],
                     sizeof lines[1],
                     "%.0f km/h   heading %03d°",
                     st.speed.numerical_value_in (u::km / u::h),
                     static_cast<int> (heading.numerical_value_in (u::deg)));
      std::snprintf (lines[2],
                     sizeof lines[2],
                     "air %.1f s   whip %.0f°",
                     seconds_value (st.airtime),
                     st.spin.numerical_value_in (u::deg));
      std::snprintf (lines[3],
                     sizeof lines[3],
                     "last %s %.1f s   %.0f°   +%d",
                     st.landed_clean ? "clean" : "landing",
                     seconds_value (st.landed_airtime),
                     st.landed_spin.numerical_value_in (u::deg),
                     st.landed_points);
      std::snprintf (lines[4],
                     sizeof lines[4],
                     "wheelie %.0f m   last %.0f m +%d   best %.0f m",
                     meters_value (st.wheelie),
                     meters_value (st.last_wheelie),
                     st.last_wheelie_points,
                     meters_value (st.best_wheelie));
      std::snprintf (lines[5], sizeof lines[5], "score %d", st.score);
      std::snprintf (lines[6],
                     sizeof lines[6],
                     "health %.0f%%   lives %d   stars %d",
                     clamp01 (st.health).numerical_value_in (one) * 100.0f,
                     st.lives,
                     st.stars);
      std::snprintf (lines[7],
                     sizeof lines[7],
                     "odometer %.2f km   boost %.0f%%",
                     meters_value (st.odometer) / 1000.0f,
                     clamp01 (st.boost_ready).numerical_value_in (one) *
                       100.0f);
      std::snprintf (lines[8],
                     sizeof lines[8],
                     "climb %+.1f m/s",
                     speed_value (st.vertical_speed));
      points_t y = 24.0f * u::pt;
      for (const char* line : lines) {
        draw_shaded (text, 16.0f * u::pt, y, line, style);
        y += 15.0f * u::pt;
      }
    }

    void Hud::draw (render::DrawList& dl,
                    render::TextList& text,
                    const HudState& st,
                    points_t width,
                    points_t height) {
      reset_prompt_hit ();
      const seconds_t raw_dt = std::isfinite (seconds_value (st.frame_time))
                                 ? st.frame_time
                                 : (1.0f / 60.0f) * u::s;
      const seconds_t dt = std::clamp (raw_dt, 0.0f * u::s, 0.1f * u::s);
      const frequency_t instant_fps = std::min (
        240.0f * u::Hz, frequency_t (1.0f / std::max (raw_dt, 0.001f * u::s)));
      m_fps =
        m_fps > 0.0f * u::Hz ? m_fps * 0.9f + instant_fps * 0.1f : instant_fps;
      if (m_hidden)
        return;

      if (st.cooking > .52f * proportion[one] && !st.phone_open) {
        m_last_chart_view.reset ();
        const render::ui::Overlay overlay (dl);
        const auto strength = opacity_value (
          ease (((st.cooking.numerical_value_in (one) - .52f) / .48f) *
                opacity[one]));
        const points_t y = height - 31.f * u::pt;
        dl.begin (render::Prim::Quads);
        dl.color (.035f, .023f, .015f, .69f * strength);
        dl.vertex (0, points_value (height));
        dl.vertex (points_value (width), points_value (height));
        dl.color (0, 0, 0, 0);
        dl.vertex (points_value (width), points_value (y - 73.f * u::pt));
        dl.vertex (0, points_value (y - 73.f * u::pt));
        dl.end ();
        draw_prompts (dl, text, st, dt, width, height);
        return;
      }
      if (!m_navigator)
        draw_chart (dl, text, st, dt, width, height);
      if (!st.phone_open)
        draw_prompts (dl, text, st, dt, width, height);
      if (!st.phone_open && !st.resting) {
        draw_waymarks (text, st, dt, width, height);
        draw_gauge (text, st, dt, width, height);
        draw_basket (dl, text, st, dt, width, height);
      }
      draw_clock (text, st, dt, width, height);
      if (m_diagnostics)
        draw_diagnostics (dl, text, st, width, height);
    }

    void Hud::draw_game_over (render::DrawList& dl,
                              render::TextList& text,
                              points_t width,
                              points_t height) {
      // The veil's vertices and the lettering's places: the DrawList's and
      // the font's floats.
      const float w = points_value (width);
      const float h = points_value (height);
      const render::ui::Overlay overlay (dl);
      dl.color (0.02f, 0.02f, 0.025f, 1.0f);
      dl.begin (render::Prim::Quads);
      dl.vertex (0, 0);
      dl.vertex (w, 0);
      dl.vertex (w, h);
      dl.vertex (0, h);
      dl.end ();
      if (!m_font)
        return;

      TextStyle title;
      title.size = 34.0f;
      tint (title, DisplayColor (0.92f, 0.88f, 0.84f));
      title.alpha = 0.95f;
      m_font->draw (
        text, 0.5f * w, 0.5f * h - 18.0f, "Sorry.", title, TextAlign::Center);
      TextStyle line = title;
      line.size = 19.0f;
      line.alpha = 0.7f;
      m_font->draw (text,
                    0.5f * w,
                    0.5f * h + 16.0f,
                    "You are in great pain.",
                    line,
                    TextAlign::Center);
      offer (restart_key, "Ride again");
      if (!m_host_offers)
        draw_prompt (
          text, restart_key, "Ride again", 0.8f * opacity[one], width, height);
    }

    void Hud::menu_label (render::TextList& text,
                          points_t x,
                          points_t y,
                          std::string_view words,
                          points_t size,
                          points_t limit,
                          DisplayColor colour,
                          magnitude_t tracking,
                          TextAlign align) const {
      shared::menu_label (
        *m_font, text, x, y, words, size, limit, colour, tracking, align);
    }

    // Keep the most useful shortcuts together on the first spread. Each
    // column is a separate group so they can be stacked on a tall screen.
    void Hud::draw_controls (render::TextList& text,
                             const ActionWheel& wheel,
                             const ActionWheel::GuideLayout& layout) const {
      struct Binding {
        const char* cap;
        const char* verb;
      };
      struct Column {
        const char* heading;
        Binding rows[8];
      };
      struct Chapter {
        const char* title;
        Column columns[2];
      };
      static constexpr Chapter chapters[] {
        { "Basics",
          { { "ON THE MOVE",
              {
                { "WASD", "Move or steer" },
                { "Arrows", "Look around (or use mouse)" },
                { "Ctrl", "Crouch" },
                { "Shift+W", "Sprint" },
                { "Space", "Jump, boost or brake" },
                { "F / E", "Get in or out / interact" },
                { "Tab / O", "Camera / hold spyglass" },
                { "L", "Point or steer with mouse" },
              } },
            { "EXPLORING",
              {
                { "§ / `", "Choose a vehicle" },
                { "G", "Go to the nearest bus stop" },
                { "M", "Expand or fold the map" },
                { "Enter", "Open atlas, then search" },
                { "Q", "Scan and inspect nearby" },
                { "X / Y", "Dress up & ride" },
                { "C / I", "Phone or backpack" },
                { "J / F5", "Multiplayer / hold to talk" },
              } } } },
        { "Pointer",
          { { "LOOK & EXPLORE",
              {
                { "Q / E", "Hold to wave" },
                { "Click", "Walk to a spot" },
                { "Twice", "Run there" },
                { "Right", "Drag to look around" },
                { "Wheel", "Pull back or move closer" },
                { "L + R", "Grab with both buttons" },
                { "I", "Pack held item or open bag" },
                { "Hold", "Guide the hiker" },
              } },
            { "ON WHEELS",
              {
                { "Click", "Ride to a spot" },
                { "Road", "Join and follow the road" },
                { "Twice", "Travel faster" },
                { "Hold", "Pull toward the cursor" },
                { "Drag", "Steer across open ground" },
                { "Let go", "Stop at the last target" },
                { "Nearby", "Pull over and stop" },
                { "WASD", "Take the controls" },
              } } } },
        { "Outdoors",
          { { "CAMP & TRAIL",
              {
                { "B", "Pogo, skates or skis" },
                { "Z", "Sit or stand" },
                { "T", "Light or put out a fire" },
                { "R", "Hammock between two trees" },
                { "E", "Lie down or get up" },
                { "K", "Flashlight" },
                { "E", "Cast, then strike on a bite" },
                { "E", "Cook, flip or eat by the fire" },
              } },
            { "RIDES & SHORTCUTS",
              {
                { "E", "Glide from a bike jump" },
                { "R", "Wheelie on the dirt bike" },
                { "Shift", "Skid on bikes or descend" },
                { "5 / 6", "Fire Rescue or Air Mail" },
                { "P / V", "Photo or video" },
                { "H", "Show diagnostics" },
                { "N", "Create a new world" },
                { "Esc", "Main menu or back" },
              } } } },
        { "Controller",
          { { "PLAY",
              {
                { "LS", "Move or steer" },
                { "RS", "Look around" },
                { "LT", "Run, skid or dive" },
                { "RT / Y", "Jump, boost or flare" },
                { "A", "Use, pick up or interact" },
                { "B", "Get in or out" },
                { "X", "Change camera" },
                { "Menu", "Main menu or back" },
              } },
            { "GEAR & MENUS",
              {
                { "LS click", "Pogo, skates or skis" },
                { "RS click", "Vehicle wheel" },
                { "LB", "Hang or pack the hammock" },
                { "RB", "Light or put out a fire" },
                { "View", "Adventure cursor on or off" },
                { "LS / D-pad", "Aim or select an item" },
                { "LB/RB", "Change page" },
                { "A / B", "Choose or go back" },
              } } } }
      };
      static_assert (std::size (chapters) == ActionWheel::chapter_count);
      using W = WheelAction;
      struct Tip {
        W::Kind icon;
        const char* title;
        const char* gesture;
      };
      static constexpr struct {
        const char* title;
        Tip tips[4];
      } touch[] { { "Move",
                    { { W::approach, "Walk", "Tap the ground" },
                      { W::boots, "Run", "Tap twice" },
                      { W::view, "Look around", "Drag one finger" },
                      { W::inspect, "Zoom", "Pinch or spread" } } },
                  { "Explore",
                    { { W::mountains, "Adventure", "Tap the gold mountain" },
                      { W::scan, "Scan", "Find things nearby" },
                      { W::chart, "Open the map", "Tap the little map" },
                      { W::places, "Place a pin", "Tap a spot on the map" } } },
                  { "Camp",
                    { { W::pack, "Backpack", "Tap the hiker" },
                      { W::flame, "Light a fire", "Pack: matches" },
                      { W::cast_line, "Fish", "Tap open water" },
                      { W::skillet, "Cook", "Take food to the fire" } } },
                  { "Ride",
                    { { W::rides, "Choose a ride", "Open Rides in Adventure" },
                      { W::vehicle, "Travel", "Tap the road ahead" },
                      { W::view, "Change view", "Choose View in Adventure" },
                      { W::leave, "Get off", "Choose the footprints" } } } };
      static_assert (std::size (touch) == ActionWheel::chapter_count);
      constexpr DisplayColor paper (.96f, .955f, .88f);
      constexpr DisplayColor sun (1.f, .755f, .255f);
      constexpr DisplayColor dark (.045f, .105f, .125f);
      constexpr DisplayColor raised (.137f, .229f, .24f);
      const auto [cx, cy, em, tall] = layout;
      const auto& panel = tall ? m_shape->tall_page : m_shape->page;
      place_shape (text,
                   panel,
                   cx,
                   cy + .25f * em,
                   em,
                   {},
                   black,
                   .46f * opaque,
                   .6f * em);
      place_shape (text, panel, cx, cy, em, {}, dark, .968f * opaque);
      menu_label (text,
                  cx,
                  layout.tab_y () - 2.25f * em,
                  "Controls",
                  1.52f * em,
                  20.f * em,
                  paper);
      for (int i = 0; i < ActionWheel::chapter_count; ++i) {
        const bool on = i == wheel.index ();
        place_shape (text,
                     m_shape->tab,
                     layout.tab_x (i),
                     layout.tab_y (),
                     (tall ? 7.24f : 11.1f) * em,
                     {},
                     on ? sun : raised,
                     opaque);
        menu_label (text,
                    layout.tab_x (i),
                    layout.tab_y (),
                    m_host_offers ? touch[i].title : chapters[i].title,
                    .92f * em,
                    (tall ? 4.45f : 5.68f) * em,
                    on ? dark : paper);
      }
      for (int i = 0; i < 2; ++i) {
        const auto& col = chapters[wheel.index ()].columns[i];
        const auto x = cx + em * (tall ? -9.76f : i ? .9f : -19.55f);
        const auto y = cy + em * (tall ? 16.9f * i - 14.95f : -5.84f);
        if (m_host_offers) {
          for (int j = 0; j < 2; ++j) {
            const auto& tip = touch[wheel.index ()].tips[2 * i + j];
            const auto at = y + (3.f + 7.4f * j) * em;
            const auto mid = x + 9.4f * em;
            const auto& symbol =
              tip.icon == W::vehicle ? m_shape->vehicles[int (Machine::bike)]
              : tip.icon == W::mountains ? m_shape->skyline
                                         : m_shape->actions[tip.icon];
            place_shape (text,
                         symbol,
                         mid,
                         at - 1.4f * em,
                         (tip.icon == W::approach || tip.icon == W::leave
                            ? .094f
                            : .119f) *
                           em,
                         {},
                         sun,
                         opaque);
            menu_label (text,
                        mid,
                        at + .92f * em,
                        tip.title,
                        1.34f * em,
                        18.f * em,
                        paper);
            menu_label (text,
                        mid,
                        at + 2.45f * em,
                        tip.gesture,
                        1.04f * em,
                        18.f * em,
                        paper);
          }
          continue;
        }
        menu_label (text,
                    x,
                    y,
                    col.heading,
                    .75f * em,
                    18.f * em,
                    sun,
                    .14f * one,
                    TextAlign::Left);
        int row = 0;
        for (const auto& [key, verb] : col.rows) {
          const auto at = y + (1.91f + row++ * 1.7f) * em;
          const auto key_x = x + 1.84f * em;
          place_shape (text, m_shape->cap, key_x, at, em, {}, raised, opaque);
          menu_label (text, key_x, at, key, .89f * em, 3.25f * em, paper);
          menu_label (text,
                      x + 4.4f * em,
                      at,
                      verb,
                      .955f * em,
                      14.25f * em,
                      paper,
                      {},
                      TextAlign::Left);
        }
      }
      const auto y = layout.footer_y ();
      const bool pad = wheel.controller ();
      menu_label (text,
                  cx - 3.65f * em,
                  y,
                  m_host_offers ? "Tap a tab"
                  : pad         ? "LB / RB   Page"
                                : "A / D   Page",
                  .84f * em,
                  8.f * em,
                  paper);
      place_shape (text,
                   m_shape->tab,
                   layout.back_x (),
                   y,
                   9.8f * em,
                   {},
                   wheel.welcome ? sun : raised,
                   opaque);
      menu_label (text,
                  layout.back_x (),
                  y,
                  wheel.welcome   ? (m_host_offers ? "Okay"
                                     : pad         ? "A   Okay"
                                                   : "Enter   Okay")
                  : m_host_offers ? "Back"
                  : pad           ? "B   Back"
                                  : "Esc   Back",
                  .86f * em,
                  5.9f * em,
                  wheel.welcome ? dark : paper);
    }

    void Hud::draw_ride_prompt (render::TextList& text,
                                opacity_t alpha,
                                points_t width,
                                points_t height) {
      offer (ride_key, "Begin");
      if (*ride_key && !m_host_offers && !m_hidden)
        draw_prompt (text, ride_key, "Begin", alpha, width, height);
    }

    HudBox Hud::draw_adventure_button (render::DrawList& dl,
                                       render::TextList& text,
                                       points_t width,
                                       bool packing,
                                       bool toboggan) const {
      if (!m_shape)
        return {};
      const auto x = width - 38.f * u::pt, y = 38.f * u::pt;
      constexpr DisplayColor gold (1.f, .82f, .49f);
      constexpr DisplayColor pine (.06f, .14f, .16f);
      if (packing) {
        const render::ui::Overlay overlay (dl);
        constexpr auto hit = 34.f * u::pt;
        render::ui::fill_circle (dl, x, y, hit, pine, opaque);
        render::ui::fill_circle (dl, x, y, hit - 3.f * u::pt, gold, opaque);
        draw_picture (dl, wardrobe::pack, x, y, 54.f * u::pt);
        return { x - hit, y - hit, x + hit, y + hit };
      }
      place_shape (text, m_shape->shade, x, y, 25.f * u::pt, {}, gold, opaque);
      place_shape (text, m_shape->shade, x, y, 23.f * u::pt, {}, pine, opaque);
      place_shape (text,
                   toboggan ? m_shape->actions[WheelAction::toboggan]
                            : m_shape->skyline,
                   x,
                   y,
                   1.28f * u::pt,
                   {},
                   gold,
                   opaque);
      const auto hit = 28.f * u::pt;
      return { x - hit, y - hit, x + hit, y + hit };
    }

    void Hud::draw_action_wheel (render::DrawList& dl,
                                 render::TextList& text,
                                 points_t width,
                                 points_t height,
                                 const ActionWheel& wheel,
                                 bool online) const {
      if ((wheel.outings () || wheel.page () != ActionWheel::interact) &&
          wheel.page () != ActionWheel::gear) {
        const render::ui::Overlay overlay (dl);
        dl.color (.012f, .036f, .041f, wheel.menu_open () ? .352f : .179f);
        dl.begin (render::Prim::Quads);
        dl.vertex (0, 0);
        dl.vertex (points_value (width), 0);
        dl.vertex (points_value (width), points_value (height));
        dl.vertex (0, points_value (height));
        dl.end ();
      }
      if (!m_font || !m_shape || !wheel.open ())
        return;
      if (wheel.page () == ActionWheel::guide) {
        draw_controls (text, wheel, wheel.guide_layout (width, height));
        return;
      }
      const auto layout = wheel.layout (width, height);
      const auto cx = layout.x, cy = layout.y, r = layout.radius;
      if (r <= points_t {})
        return;
      constexpr DisplayColor dark (.066f, .099f, .113f);
      constexpr DisplayColor paper (.976f, .967f, .917f);
      constexpr DisplayColor sun (.958f, .822f, .594f);
      const bool gear = wheel.page () == ActionWheel::gear;
      const bool interact = wheel.page () == ActionWheel::interact;
      const bool menu = wheel.menu_open ();
      const bool confirm = wheel.page () == ActionWheel::confirm;
      const bool tabs = wheel.fleet ();
      const bool paired = layout.paired ();
      const bool kit =
        interact && wheel.sheet ()->form == ActionSheet::Form::kit;
      const shared::WheelFace face {
        wheel,    layout, *m_font,
        m_shapes, text,   menu || kit || (interact && wheel.count () <= 5)
      };
      for (int i = 0; i < wheel.count (); ++i) {
        const auto item = wheel.action (i);
        const auto& symbol =
          item.kind == WheelAction::vehicle
            ? m_shape->vehicles[static_cast<int> (item.machine)]
            : m_shape
                ->actions[item.kind == WheelAction::lake ? WheelAction::skates
                          : item.kind == WheelAction::ski_run
                            ? WheelAction::skis
                            : item.kind];
        const auto scale =
          r * (item.kind == WheelAction::approach ? .009f
               : kit                              ? (paired ? .0138f : .0107f)
               : interact ? (item.kind == WheelAction::vehicle   ? .014f
                             : item.kind == WheelAction::inspect ? .0112f
                                                                 : .0125f)
               : gear     ? .0138f
               : menu     ? .0109f
                          : .0106f);
        const auto tilt =
          item.kind == WheelAction::pogo ? -.27f * u::rad
          : item.kind == WheelAction::skis || item.kind == WheelAction::ski_run
            ? .49f * u::rad
            : radians_t {};
        std::optional<DisplayColor> ink;
        if (item.kind == WheelAction::blanket ||
            item.kind == WheelAction::flame || item.kind == WheelAction::rides)
          ink = DisplayColor (1.f, .62f, .52f);
        if (item.kind == WheelAction::quilt ||
            item.kind == WheelAction::phone ||
            item.kind == WheelAction::canteen ||
            item.kind == WheelAction::ladle)
          ink = DisplayColor (.61f, .84f, 1.f);
        if (item.kind == WheelAction::chart || item.kind == WheelAction::scan)
          ink = DisplayColor (.58f, .94f, .77f);
        if (item.kind == WheelAction::sell ||
            item.kind == WheelAction::basket || item.kind == WheelAction::pack)
          ink = sun;
        if (item.kind == WheelAction::vehicle &&
            unlock_badges (item.machine) > wheel.destinations ().badges)
          ink = DisplayColor (.45f, .48f, .52f);
        const std::string_view label =
          interact ? std::string_view (wheel.sheet ()->options.at (i).label)
          : wheel.page () == ActionWheel::landscape
            ? wheel.landscape_value (item)
            : item.name ();
        face.wedge (i, symbol, label, scale, tilt, ink);
      }
      if (tabs) {
        const SlugGlyph* icons[] { &m_shape->vehicles[int (Machine::bike)],
                                   &m_shape->vehicles[int (Machine::tractor)],
                                   &m_shape->vehicles[int (Machine::plane)],
                                   &m_shape->actions[WheelAction::places] };
        for (int i = 0; i < ActionWheel::page_count; ++i) {
          const auto group = static_cast<ActionWheel::Page> (i);
          const bool on = group == wheel.page ();
          const auto x = layout.tab_x (i);
          const auto y = layout.tab_y ();
          place_shape (
            text, m_shape->group, x, y, r, {}, on ? sun : dark, .94f * opaque);
          place_shape (text,
                       *icons[i],
                       x,
                       y - .052f * r,
                       .007f * r,
                       {},
                       on ? dark : paper,
                       opaque);
          menu_label (text,
                      x,
                      y + .079f * r,
                      wheel.title (group),
                      .090f * r,
                      .46f * r,
                      on ? dark : paper);
        }
      }
      const auto selected = wheel.selected ();
      const bool transit = wheel.page () == ActionWheel::places;
      if (confirm) {
        const bool quit = wheel.action (1).kind == WheelAction::quit;
        menu_label (text,
                    cx,
                    cy - .114f * r,
                    quit ? "Quit Moppe?" : "New world?",
                    .115f * r,
                    .73f * r,
                    sun);
        menu_label (text,
                    cx,
                    cy + .052f * r,
                    "This ends your",
                    .074f * r,
                    .75f * r,
                    paper);
        menu_label (text,
                    cx,
                    cy + .152f * r,
                    "current trip.",
                    .074f * r,
                    .75f * r,
                    paper);
      } else if (wheel.page () == ActionWheel::sites) {
        const auto count = wheel.settings->landscape.pins.size ();
        menu_label (text,
                    cx,
                    cy - .135f * r,
                    "PLACES",
                    .073f * r,
                    .68f * r,
                    sun,
                    .08f * one);
        menu_label (text,
                    cx,
                    cy + .045f * r,
                    std::to_string (count) + " / " +
                      std::to_string (Landscape::capacity),
                    .14f * r,
                    .75f * r,
                    paper);
        menu_label (text,
                    cx,
                    cy + .215f * r,
                    selected.kind == WheelAction::defaults ? "Clear pins"
                    : selected.kind == WheelAction::undo   ? "Last pin"
                    : selected.kind == WheelAction::back   ? "Finish"
                    : count == Landscape::capacity         ? "Map full"
                                                           : "Pick a spot",
                    .10f * r,
                    .65f * r,
                    sun);
      } else if (wheel.page () == ActionWheel::landscape) {
        menu_label (text,
                    cx,
                    cy - .135f * r,
                    "NEW WORLD",
                    .073f * r,
                    .68f * r,
                    sun,
                    .08f * one);
        menu_label (text,
                    cx,
                    cy + .045f * r,
                    selected.name (),
                    .14f * r,
                    .75f * r,
                    paper);
        menu_label (text,
                    cx,
                    cy + .215f * r,
                    selected.kind == WheelAction::create_world ? "Review"
                    : selected.kind == WheelAction::places
                      ? "Open map"
                      : wheel.landscape_value (selected),
                    .10f * r,
                    .65f * r,
                    sun);
      } else if (wheel.page () == ActionWheel::world) {
        const auto& settings = *wheel.settings;
        constexpr const char* seasons[] {
          "SPRING", "SUMMER", "AUTUMN", "WINTER"
        };
        constexpr const char* months[] { "MAR", "APR", "MAY", "JUN",
                                         "JUL", "AUG", "SEP", "OCT",
                                         "NOV", "DEC", "JAN", "FEB" };
        const auto date = play_date ();
        char calendar[24];
        std::snprintf (calendar,
                       sizeof calendar,
                       "%s  %d %s",
                       seasons[int (date.season ())],
                       date.index % 30 + 1,
                       months[date.index / 30]);
        const int minutes =
          int (settings.clock.numerical_value_in (u::h) * 60) % (24 * 60);
        char reading[12];
        std::snprintf (
          reading, sizeof reading, "%02d:%02d", minutes / 60, minutes % 60);
        menu_label (text,
                    cx,
                    cy - .14f * r,
                    calendar,
                    .092f * r,
                    .82f * r,
                    sun,
                    .06f * one);
        menu_label (
          text, cx, cy + .062f * r, reading, .17f * r, .72f * r, paper);
        menu_label (text,
                    cx,
                    cy + .23f * r,
                    settings.weather ? sky_kind_name (*settings.weather)
                                     : "changing",
                    .103f * r,
                    .66f * r,
                    sun);
      } else if (wheel.page () == ActionWheel::shortcuts || kit) {
        if (!paired)
          face.centre (interact
                         ? wheel.sheet ()->options.at (wheel.index ()).label
                         : selected.name (),
                       std::min (22.f * u::pt, .14f * r),
                       .73f * r);
        if (kit && !wheel.sheet ()->copy.empty ()) {
          const auto& sheet = *wheel.sheet ();
          const auto y = cy + (paired ? .61f : 1.22f) * r;
          const auto span = std::min (.92f * width, 2.9f * r);
          place_shape (
            text, m_shape->gear_hints, cx, y, span, {}, dark, .9f * opaque);
          const auto em = std::min (17.f * u::pt, .102f * r);
          menu_label (
            text, cx, y - .067f * r, sheet.copy, em, .88f * span, paper);
          menu_label (
            text, cx, y + .065f * r, sheet.detail, em, .88f * span, sun);
        }
      } else if (wheel.outings ()) {
        face.centre ("Outings", .146f * r, .74f * r);
        return;
      } else if (menu) {
        place_shape (text,
                     m_shape->skyline,
                     cx,
                     cy - .157f * r,
                     .0178f * r,
                     {},
                     sun,
                     opaque);
        menu_label (text,
                    cx,
                    cy + .063f * r,
                    "MOPPE",
                    .155f * r,
                    .68f * r,
                    paper,
                    .09f * one);
        menu_label (text,
                    cx,
                    cy + .232f * r,
                    online ? "ONLINE" : "PAUSED",
                    .065f * r,
                    .57f * r,
                    sun,
                    .185f * one);
      } else if (tabs) {
        menu_label (text,
                    cx,
                    cy - .076f * r,
                    selected.name (),
                    std::min (22.f * u::pt, .128f * r),
                    .71f * r,
                    paper);
        const bool locked =
          selected.kind == WheelAction::vehicle &&
          unlock_badges (selected.machine) > wheel.destinations ().badges;
        if (wheel.can_switch ())
          place_shape (text,
                       m_shape->tab,
                       cx,
                       cy + .152f * r,
                       .95f * r,
                       {},
                       wheel.swap () ? sun : paper,
                       opaque);
        menu_label (
          text,
          cx,
          cy + .152f * r,
          locked ? "Locked  " + std::to_string (wheel.destinations ().badges) +
                     "/" + std::to_string (unlock_badges (selected.machine))
                 : std::string (wheel.mode_label ()),
          .092f * r,
          .57f * r,
          wheel.can_switch () ? dark : sun);
      } else if (!paired && interact && wheel.count () <= 5 && m_pictures &&
                 activity_picture (selected.kind) >= 0) {
        const render::ui::Overlay overlay (dl);
        render::ui::fill_circle (dl, cx, cy, .394f * r, paper, opaque);
        draw_picture (dl, activity_picture (selected.kind), cx, cy, .68f * r);
      } else if (!paired && interact) {
        const auto& verb = wheel.sheet ()->options.at (wheel.index ()).label;
        face.centre (verb, std::min (21.f * u::pt, .166f * r), .795f * r);
      } else if (!paired) {
        face.centre (
          selected.name (), std::min (22.f * u::pt, .138f * r), .728f * r);
      }
      if (m_host_offers || kit || (interact && !wheel.controller ()))
        return;
      // At small view sizes keep the icon ring clear of the controls.
      const bool pad = wheel.controller ();
      const bool main = wheel.page () == ActionWheel::menu;
      using Hint = std::pair<std::string, std::string>;
      std::array<Hint, 8> hints;
      size_t count = 0;
      const auto hint = [&] (const char* key, const char* verb) {
        hints[count++] = { key, verb };
      };
      hint (pad ? "LS" : menu ? "WASD" : gear ? "A/D" : "W/S", "Choose");
      if (main)
        hint (pad ? "X" : "J", "Multiplayer");
      else if (tabs)
        hint (pad ? "LB/RB" : "A/D", "Group");
      if (wheel.can_switch ())
        hint (pad ? "X" : "Q",
              transit ? (wheel.swap () ? "On foot" : "Keep ride")
                      : (wheel.swap () ? "Go to ride" : "Bring here"));
      hint (pad ? "A" : "Space",
            menu || interact ? "Select"
            : gear           ? "Equip"
            : transit        ? "Visit"
                             : "Ride");
      if (!pad && transit) {
        const auto places = wheel.destinations ();
        if (places.fukusima)
          hint ("J", WheelAction (WheelAction::fukusima).name ());
        if (places.kalna)
          hint ("G", WheelAction (WheelAction::kalna).name ());
        if (places.hola)
          hint ("L", WheelAction (WheelAction::hola).name ());
      }
      hint (pad ? "B" : "Esc", "Back");
      const auto shown = std::span { hints }.first (count);
      const auto em = std::clamp (.091f * r, 11.f * u::pt, 15.f * u::pt);
      const auto baseline =
        cy + (layout.ratio.numerical_value_in (one) + .249f) * r;
      auto strip = [&] (std::span<const Hint> row, points_t y) {
        TextStyle words = prompt_words (opaque);
        words.size = points_value (em);
        const auto space = 1.65f * em;
        points_t span = -space;
        for (const auto& [key, verb] : row)
          span += keyed_width (key, verb, words) + space;
        const auto bar = span + 2.45f * em;
        const auto scale = std::min (1.f, scalar_value (.943f * width / bar));
        words.size *= scale;
        // A stick can reveal the hints beneath a menu that opened hard
        // against the edge of the room.
        const auto margin = .517f * bar * scale;
        const auto middle = std::clamp (cx, margin, width - margin);
        place_shape (text,
                     row.size () > 4    ? m_shape->travel_hints
                     : row.size () == 4 ? m_shape->fleet_hints
                                        : m_shape->gear_hints,
                     middle,
                     y - .5f * m_font->cap_height (words.size) * u::pt,
                     bar * scale,
                     {},
                     dark,
                     .82f * opaque);
        auto x = middle - .5f * span * scale;
        for (const auto& [key, verb] : row) {
          draw_keyed (text, x, y, key, verb, words, opaque);
          x += keyed_width (key, verb, words) + space * scale;
        }
      };
      // In portrait, give the named destinations their own line.
      if (count > 4 && width < 54.f * em && baseline + 5.2f * em < height) {
        strip (shown.first (3), baseline);
        strip (shown.subspan (3), baseline + 3.65f * em);
      } else
        strip (shown, baseline);
    }

    int Hud::MultiplayerView::Selection::row (
      std::span<const CompanionSnapshot> friends) const {
      if (!player)
        return connection;
      const auto peer =
        std::ranges::find (friends, player, &CompanionSnapshot::player);
      return peer == friends.end ()
               ? -1
               : connections + static_cast<int> (peer - friends.begin ());
    }

    void Hud::MultiplayerView::Selection::select (
      std::span<const CompanionSnapshot> friends, int choice) {
      const int count = connections + static_cast<int> (friends.size ());
      choice = (choice % count + count) % count;
      connection = choice < connections ? choice : 0;
      player = choice < connections ? 0 : friends[choice - connections].player;
    }

    Hud::MultiplayerView::Layout
    Hud::MultiplayerView::layout (points_t width, points_t height) const {
      const auto count =
        static_cast<int> (std::min (peers.size (), max_companions));
      const points_t h = panel_height (count);
      const points_t unit =
        std::min ({ 1.26f * u::pt,
                    width / 496.f,
                    height / points_value (h + 30.f * u::pt) });
      return {
        .5f * width, .5f * (height - panel_height (count, unit)), unit, count
      };
    }

    points_t Hud::MultiplayerView::Layout::row (int choice) const {
      if (choice >= connections)
        return y + (111.f + (choice - connections) * 32.f) * unit;
      return y + (147.f + 32.f * std::max (1, friends) + 32.f * choice) * unit;
    }

    int Hud::MultiplayerView::Layout::hit (points_t px, points_t py) const {
      if (abs (px - x) <= 218.f * unit)
        for (int i = 0; i < connections + friends; ++i)
          if (abs (py - row (i)) <= 15.f * unit)
            return i;
      return -1;
    }

    void Hud::draw_multiplayer_menu (render::DrawList& dl,
                                     render::TextList& text,
                                     points_t width,
                                     points_t height,
                                     const MultiplayerView& view) const {
      const float w = points_value (width);
      const float h = points_value (height);
      const render::ui::Overlay overlay (dl);
      dl.color (0.02f, 0.02f, 0.025f, 0.54f);
      dl.begin (render::Prim::Quads);
      dl.vertex (0, 0);
      dl.vertex (w, 0);
      dl.vertex (w, h);
      dl.vertex (0, h);
      dl.end ();
      if (!m_font || !m_shape)
        return;

      constexpr DisplayColor paper (.96f, .955f, .88f);
      constexpr DisplayColor sun (1.f, .755f, .255f);
      constexpr DisplayColor dark (.045f, .105f, .125f);
      constexpr DisplayColor pale (.7f, .81f, .8f);
      constexpr DisplayColor faint (.56f, .68f, .69f);
      const auto panel = view.layout (width, height);
      const auto [cx, y, em, count] = panel;
      const points_t ph = MultiplayerView::panel_height (count, em);
      const auto& page = m_shape->roster[std::max (1, count) - 1];
      const points_t cy = y + .5f * ph;
      place_shape (
        text, page, cx, cy + 4.f * em, em, {}, black, .5f * opaque, 8.f * em);
      place_shape (text, page, cx, cy, em, {}, dark, .973f * opaque);
      const auto label = [&] (points_t x,
                              points_t at,
                              std::string_view s,
                              points_t size,
                              points_t limit,
                              DisplayColor colour,
                              TextAlign align = TextAlign::Left) {
        menu_label (text, cx + x, at, s, size, limit, colour, {}, align);
      };
      const auto dot = [&] (points_t dx, points_t at, DisplayColor jacket) {
        const points_t x = cx + dx;
        place_shape (text, m_shape->shade, x, at, 6.7f * em, {}, paper, opaque);
        place_shape (
          text, m_shape->shade, x, at, 5.4f * em, {}, jacket, opaque);
      };
      const auto focus = [&] (int i) {
        place_shape (
          text, m_shape->roster_row, cx, panel.row (i), em, {}, paper, opaque);
      };
      label (-206.f * em,
             y + 31.f * em,
             "Multiplayer",
             22.f * em,
             180.f * em,
             paper);
      label (206.f * em,
             y + 31.f * em,
             view.world_line,
             12.f * em,
             237.f * em,
             pale,
             TextAlign::Right);
      label (-206.f * em,
             y + 56.f * em,
             view.error_line.empty () ? view.status_line : view.error_line,
             12.5f * em,
             412.f * em,
             view.error_line.empty () ? pale : sun);
      label (-206.f * em, y + 84.f * em, "PLAYERS", 11.5f * em, 90.f * em, sun);
      dot (88.f * em, y + 84.f * em, view.self_jacket);
      label (101.f * em,
             y + 84.f * em,
             "You · " + view.self_name,
             12.f * em,
             108.f * em,
             paper);

      constexpr int first = MultiplayerView::connections;
      const bool friend_row =
        view.chosen >= first && view.chosen < first + count;
      if (!count)
        label (-206.f * em,
               panel.row (first),
               view.active ? "Waiting for friends in this world"
                           : "Connect to play together",
               14.f * em,
               412.f * em,
               pale);
      for (int i = 0; i < count; ++i) {
        const auto& peer = view.peers[i];
        const points_t at = panel.row (first + i);
        const bool on = view.chosen == first + i;
        if (on)
          focus (first + i);
        dot (-199.f * em, at, peer.jacket);
        label (
          -184.f * em, at, peer.name, 15.f * em, 93.f * em, on ? dark : paper);
        label (-82.f * em,
               at,
               peer.activity,
               13.f * em,
               121.f * em,
               on ? dark : pale);
        label (108.f * em,
               at,
               peer.distance,
               13.f * em,
               65.f * em,
               on ? dark : paper,
               TextAlign::Right);
        label (205.f * em,
               at,
               peer.ride ? "Ride along"
                         : std::to_string (peer.delay_ms) + " ms",
               12.f * em,
               85.f * em,
               on          ? dark
               : peer.ride ? sun
                           : faint,
               TextAlign::Right);
      }
      label (-206.f * em,
             panel.row (0) - 28.f * em,
             "CONNECTION",
             11.5f * em,
             160.f * em,
             sun);
      auto address = view.input;
      if (address.size () > 45)
        address = "..." + address.substr (address.size () - 42);
      const std::array<std::string, first> labels {
        view.active ? "Switch to local network" : "Local network (LAN)",
        "Create relay room",
        view.editing       ? address + "_"
        : address.empty () ? "Join address or room..."
                           : "Join " + address,
        "Disconnect",
      };
      for (int i = 0; i < first; ++i) {
        const bool on = view.chosen == i;
        if (on)
          focus (i);
        label (-205.f * em,
               panel.row (i),
               labels[i],
               15.f * em,
               400.f * em,
               on ? dark : (i == 3 && !view.active ? faint : paper));
      }

      if (m_host_offers)
        return;
      using Hint = std::pair<std::string, std::string>;
      std::vector<Hint> hints;
      const bool pad = view.pad;
      if (view.editing)
        hints = { { pad ? "A" : "Enter", "Connect" },
                  { pad ? "B" : "Esc", "Cancel" } };
      else if (friend_row) {
        if (view.on_foot) {
          hints.emplace_back (pad ? "A" : "Enter", "Meet");
          if (view.peers[view.chosen - first].ride)
            hints.emplace_back (pad ? "Y" : "F", "Ride along");
        } else
          hints.emplace_back ("", "Meet on foot");
        hints.emplace_back (pad ? "X" : "Tab", "Pin");
        hints.emplace_back (pad ? "B" : "Esc", "Back");
      } else {
        hints = { { pad ? "LS" : "W/S", "Choose" },
                  { pad ? "A" : "Enter", "Select" },
                  { pad ? "B" : "Esc", "Back" } };
      }
      auto words = prompt_words (opaque);
      words.size = points_value (13.f * em);
      points_t gap = 18.f * em;
      points_t span = -gap;
      for (const auto& [key, verb] : hints)
        span += keyed_width (key, verb, words) + gap;
      const auto scale = std::min (1.f, scalar_value (420.f * em / span));
      words.size *= scale;
      points_t x = cx - .5f * span * scale;
      for (const auto& [key, verb] : hints) {
        draw_keyed (text, x, y + ph - 26.f * em, key, verb, words, opaque);
        x += keyed_width (key, verb, words) + gap * scale;
      }
    }

    void Hud::draw_title_card (render::TextList& text,
                               bool title,
                               const std::string& line,
                               opacity_t alpha,
                               proportion_t y,
                               points_t width,
                               points_t height) const {
      if (!m_font || alpha <= unseen)
        return;
      constexpr proportion_t unplaced = 0.0f * proportion[one];
      TextStyle style;
      tint (style, ink);
      if (title) {
        // The name alone, large and widely spaced, at the frame's optical
        // centre.
        style.size = points_value (
          std::clamp (0.105f * height, 30.0f * u::pt, 140.0f * u::pt));
        style.tracking = 0.14f;
        style.alpha = opacity_value (0.94f * alpha);
        const points_t baseline =
          points_t ((y >= unplaced ? y : 0.47f * proportion[one]) * height) +
          0.5f * m_font->x_height (style.size) * u::pt;
        draw_shaded (
          text, 0.5f * width, baseline, line, style, TextAlign::Center);
      } else {
        // A credit, small, in the lower third.
        style.size = points_value (
          std::clamp (0.027f * height, 13.0f * u::pt, 40.0f * u::pt));
        style.tracking = 0.09f;
        style.alpha = opacity_value (0.9f * alpha);
        draw_shaded (
          text,
          0.5f * width,
          points_t ((y >= unplaced ? y : 0.74f * proportion[one]) * height),
          line,
          style,
          TextAlign::Center);
      }
    }
  }
}
