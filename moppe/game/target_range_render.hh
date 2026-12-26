#pragma once

#include <moppe/game/target_range.hh>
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
    dl.color (.015f, .05f, .07f, .32f);
    rectangle (dl, { {}, {}, w, h });
    dl.color (.015f, .045f, .055f, .94f);
    rectangle (dl, { {}, {}, w, .15f * h });
    rectangle (dl, { {}, .88f * h, w, h });
    const auto name = g.rocket ? "BAZOOKA" : "RIFLE";
    caption (.065f * h,
             small * 1.3f,
             std::string (name) + "     /     " + std::to_string (g.score) +
               " pts     /     " + std::to_string (g.shots) + " shots");
    const bool clear = std::ranges::all_of (g.down, [] (bool b) { return b; });
    const auto* mic = platform::voice ? platform::voice->status () : nullptr;
    caption (.118f * h,
             small,
             mic                      ? mic
             : g.tagged               ? "You were tagged!"
             : g.protected_at (g.aim) ? "Shielded   /   Fire blocked"
             : clear                  ? "Range clear!   R to play again"
             : g.rocket               ? "Break the crates with a blast"
                                      : "Bullseye +25      Outer ring +10");
    caption (.95f * h,
             small,
             "Click   Fire       Shift-Tab   Switch       R   Reset       Esc  "
             " Leave");

    const auto age =
      seconds_value (g.age - (g.fired_rocket ? g.flight : seconds_t {}));
    for (int i = 0; i < int (g.down.size ()); ++i) {
      const auto [x, y] = g.centre (i);
      if (g.down[i]) {
        if (g.broken[i] && age < .48f) {
          for (int j = -4; j <= 4; ++j) {
            dl.color (.98f, i < 5 ? .27f : .63f, .14f, 1.f - age * 2.f);
            const auto dx = x + r * (age * j * 1.6f);
            const auto dy = y + r * (age * (14.f * age - 7.f + (j * j) % 5));
            line (dx, dy, dx + r * .14f, dy + r * .21f, r * .13f);
          }
        }
        continue;
      }
      if (i < 5) {
        dl.color (.07f, .105f, .13f);
        line (x, y, x, y + 1.55f * r, .13f * r);
        disc (dl, x, y, r * 1.07f);
        for (int ring = 5; ring > 0; --ring) {
          if (ring % 2)
            dl.color (.88f, .1f, .035f);
          else
            dl.color (1.f, .94f, .8f);
          disc (dl, x, y, r * ring / 5.f);
        }
      } else {
        const render::ScreenBounds box { x - r, y - r, x + r, y + r };
        dl.color (.32f, .145f, .045f);
        rectangle (dl, box);
        dl.color (.79f, .43f, .15f);
        border (dl, box, .16f * r);
        const auto d = .83f * r;
        line (x - d, y - d, x + d, y + d, .18f * r);
        line (x - d, y + d, x + d, y - d, .18f * r);
      }
    }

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
    const auto muzzle = mid + (x - mid) * .19f;
    const auto barrel = g.rocket ? r * .68f : r * .26f;
    const auto top =
      .79f * h + r * std::max (0.f, .5f - seconds_value (g.age) * 4.f);
    dl.color (.05f, .07f, .08f);
    line (mid, .88f * h, muzzle, top, barrel);
    dl.color (.32f, .4f, .3f);
    line (mid, .88f * h, muzzle, top, barrel * .63f);
    dl.color (.09f, .12f, .1f);
    disc (dl, muzzle, top, barrel * .61f);
    dl.color (.98f, .54f, .07f);
    if (g.flying) {
      const auto t = seconds_value (g.age) / seconds_value (g.flight);
      disc (dl,
            mid + (g.impact.x - mid) * t,
            .86f * h + (g.impact.y - .86f * h) * t - r * 4.f * t * (1.f - t),
            r * .23f);
    } else if (age < .4f) {
      if (g.fired_rocket) {
        dl.color (1.f, .43f, .04f, .68f - age * 1.7f);
        disc (dl, g.impact.x, g.impact.y, r * std::min (2.6f, age * 16.f));
      }
      caption (.214f * h,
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
