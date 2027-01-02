#pragma once

#include <moppe/game/target_range.hh>
#include <moppe/platform/input.hh>
#include <moppe/platform/voice.hh>
#include <moppe/render/panels.hh>

#include <string>

namespace moppe::game {
  inline void draw_gallery (const TargetRange& g,
                            render::DrawList& dl,
                            render::TextList& text,
                            const render::Font* font) {
    using namespace render::ui;
    const Overlay overlay (dl);
    const auto w = g.width, h = g.height, r = g.radius ();
    const auto mid = w / 2.f;
    const auto caption = [&] (points_t y, points_t size, std::string label) {
      if (font)
        font->draw (text,
                    points_value (mid),
                    points_value (y),
                    label,
                    { .size = points_value (size), .tabular_figures = true },
                    render::TextAlign::Center);
    };
    const auto line =
      [&] (points_t x, points_t y, points_t x2, points_t y2, points_t weight) {
        dl.line (points_value (x),
                 points_value (y),
                 points_value (x2),
                 points_value (y2),
                 points_value (weight));
      };
    const auto small = std::min (16.f * u::pt, w / 38.f);
    const auto* mic = platform::voice ? platform::voice->status () : nullptr;
    const auto clear = std::ranges::all_of (g.down, [] (bool b) { return b; });
    const auto hint = mic                      ? mic
                      : g.tagged               ? "Tagged!"
                      : g.protected_at (g.aim) ? "Animal shield"
                      : !g.near
                        ? (platform::touch_controls () ? "Range" : "G   Range")
                      : clear ? "Clear"
                              : "";
    const auto top = 14.f * u::pt;
    const auto label =
      std::to_string (g.score) + (*hint ? std::string ("    ") + hint : "");
    const auto half = std::min (
      mid,
      .5f *
          (font ? font->measure (label, { .size = points_value (small) })
                : 300.f) *
          u::pt +
        4.f * small);
    dl.color (.015f, .045f, .055f, .77f);
    rounded (
      dl,
      { mid - half, top, mid + half, top + small * (g.near ? 4.2f : 2.15f) },
      small);
    caption (top + small * 1.42f, small, label);
    // A tiny score: the three notes heard, then the two open beats.
    if (g.near) {
      const auto& b = g.bells;
      for (int i = 0; i < 5; ++i) {
        const bool played = i < b.count;
        const int note = played ? b.answer[i] : i < 3 ? b.note (i) : 2;
        const auto x = mid + (i - 2) * small * 1.2f;
        const auto y = top + (3.f - .24f * (note - 2)) * small;
        dl.color (.83f, .92f, .94f, .38f);
        disc (dl, x, y, .22f * small);
        if (played || (i < 3 && (b.count || i < b.cursor))) {
          dl.color (1.f, played ? .68f : .97f, played ? .12f : .84f);
          disc (dl, x, y, .28f * small);
          line (x + .22f * small,
                y,
                x + .22f * small,
                y - .65f * small,
                .11f * small);
        }
      }
    }
    if (g.near && !g.bells.waiting && g.bells.count < 3) {
      const int i = g.bells.note (g.bells.count);
      const auto d = displacement_value (g.visible[i] - g.eye);
      const auto z = dot (d, direction_value (g.ahead));
      if (g.clear[i] && z > .1f)
        stroke_circle (
          dl,
          g.principal.x + g.focal * (dot (d, direction_value (g.right)) / z),
          g.principal.y - g.focal * (dot (d, direction_value (g.up)) / z),
          g.focal * (meters_value (g.board) / z) + 4.f * u::pt,
          DisplayColor (1.f, .78f, .24f),
          1.f * opacity[one],
          3.f * u::pt);
    }
    const auto age =
      seconds_value (g.age - (g.fired_rocket ? g.flight : seconds_t {}));
    for (const auto& peer : g.friends)
      stroke_circle (dl,
                     peer.at.x,
                     peer.at.y,
                     peer.radius,
                     DisplayColor (1.f, .72f, .1f),
                     .95f * opacity[one],
                     2.f * u::pt);
    for (const auto& shield : g.shields) {
      const auto [sx, sy] = shield.at;
      const auto size = shield.radius;
      dl.color (.08f, .85f, .88f, .13f);
      disc (dl, sx, sy, size);
      stroke_circle (dl,
                     sx,
                     sy,
                     size,
                     DisplayColor (.25f, 1.f, .92f),
                     .82f * opacity[one],
                     1.6f * u::pt);
      const auto b = std::min (11.f * u::pt, size * .55f);
      const auto cy = std::max (b * 1.5f, sy - size);
      dl.color (.02f, .27f, .32f);
      disc (dl, sx, cy, b * 1.3f);
      dl.color (.55f, 1.f, .93f);
      const auto thick = b * .18f;
      for (int sign : { -1, 1 }) {
        const auto edge = sx + b * (.68f * sign);
        line (sx, cy - b * .8f, edge, cy - b * .56f, thick);
        line (edge, cy - b * .56f, edge, cy + b * .25f, thick);
        line (edge, cy + b * .25f, sx, cy + b * .89f, thick);
      }
    }
    const auto [x, y] = g.aim;
    dl.color (.98f, .54f, .07f);
    if (g.flying) {
      const auto t = seconds_value (g.age) / seconds_value (g.flight);
      disc (dl,
            mid + (g.impact.x - mid) * t,
            h + (g.impact.y - h) * t - r * 4.f * t * (1.f - t),
            r * .23f);
    } else if (age < .4f) {
      if (g.fired_rocket) {
        dl.color (1.f, .43f, .04f, .68f - age * 1.7f);
        disc (dl, g.impact.x, g.impact.y, r * std::min (2.6f, age * 16.f));
      }
      dl.color (.015f, .045f, .055f, .77f);
      rounded (dl,
               { mid - 3.f * small,
                 top + 4.4f * small,
                 mid + 3.f * small,
                 top + 6.1f * small },
               small * .8f);
      caption (top + small * 5.65f,
               small * 1.2f,
               g.last ? std::string (g.scored_tag ? "Tag +" : "+") +
                          std::to_string (g.last)
                      : "Miss");
    }
    const auto sight = g.rocket ? .58f * r : .37f * r;
    for (int pass = 0; pass < 2; ++pass) {
      const auto weight = (pass ? 1.5f : 4.f) * u::pt;
      if (pass)
        dl.color (1.f, 1.f, .88f);
      else
        dl.color (.015f, .02f, .025f);
      line (x - sight, y, x + sight, y, weight);
      line (x, y - sight, x, y + sight, weight);
    }
  }
}
