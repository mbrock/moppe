#pragma once

#include "panel.hh"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace moppe::garden::panel {
  using namespace render;
  using A = Action;
  constexpr DisplayColor pine (.065f, .156f, .147f);
  constexpr DisplayColor tint (.127f, .242f, .212f);
  constexpr DisplayColor sea (.202f, .337f, .299f);
  constexpr DisplayColor cream (.98f, .965f, .874f);
  constexpr DisplayColor sage (.70f, .793f, .708f);
  constexpr DisplayColor sun (.993f, .788f, .387f);
  constexpr DisplayColor mint (.587f, .879f, .683f);
  constexpr DisplayColor danger (.989f, .58f, .451f);
  constexpr DisplayColor water_blue (.387f, .836f, .951f);

  template <class... Args>
  std::string format (const char* fmt, Args... args) {
    char buffer[168];
    std::snprintf (buffer, sizeof buffer, fmt, args...);
    return buffer;
  }

  struct Paper {
    const Font& regular;
    const Font& bold;
    DrawList& dl;
    TextList& text;
    std::vector<Button>& buttons;
    float scale;
    points_t mx, my;

    void box (float x,
              float y,
              float w,
              float h,
              DisplayColor color,
              float round = 0,
              float opacity = 1) {
      dl.color (color, opacity);
      if (round < .01f) {
        dl.begin (Prim::Quads);
        dl.vertex (x, y);
        dl.vertex (x + w, y);
        dl.vertex (x + w, y + h);
        dl.vertex (x, y + h);
        dl.end ();
        return;
      }
      const float r = std::min ({ round, w / 2, h / 2 });
      dl.begin (Prim::TriangleFan);
      dl.vertex (x + .5f * w, y + .5f * h);
      for (int j = 0; j < 4; ++j) {
        float cx = x + ((j == 0 || j == 3) ? w - r : r);
        float cy = y + ((j == 0 || j == 1) ? h - r : r);
        for (int i = 0; i <= 5; ++i) {
          float a = (5 * j + i) * std::numbers::pi_v<float> / 10;
          dl.vertex (cx + r * std::cos (a), cy + r * std::sin (a));
        }
      }
      dl.vertex (x + w, y + h - r);
      dl.end ();
    }

    void label (float x,
                float y,
                std::string_view value,
                float size,
                DisplayColor color = cream,
                bool strong = false,
                TextAlign align = TextAlign::Left,
                float tracking = 0) {
      TextStyle style;
      style.size = size * scale;
      style.red = color.red;
      style.green = color.green;
      style.blue = color.blue;
      style.tracking = tracking;
      (strong ? bold : regular)
        .draw (text, x * scale, y * scale, value, style, align);
    }

    void hit (float x, float y, float w, float h, Action a, int arg = 0) {
      const auto unit = display_points (scale);
      buttons.push_back (
        { { x * unit, y * unit, w * unit, h * unit }, a, arg });
    }

    void panel (float x, float y, float w, float h) {
      box (x, y + 3, w, h, { .02f, .06f, .05f }, 13, .23f);
      box (x, y, w, h, pine, 13, .96f);
      hit (x, y, w, h, A::none);
    }

    void button (float x,
                 float y,
                 float w,
                 std::string_view value,
                 Action a,
                 bool active = false,
                 int arg = 0,
                 float h = 30) {
      hit (x, y, w, h, a, arg);
      bool over = buttons.back ().contains (mx, my);
      box (x, y, w, h, active ? sun : over ? sea : tint, 7);
      label (x + w * .5f,
             y + h * .5f + 4.65f,
             value,
             14,
             active           ? pine
             : a == A::remove ? danger
                              : cream,
             true,
             TextAlign::Center);
    }

    void dot (float x, float y, float r, DisplayColor color) {
      box (x - r, y - r, r * 2, r * 2, color, r);
    }

    void line (
      Vec2 a, Vec2 b, float width, DisplayColor colour, float opacity = 1.f) {
      const auto d = b - a;
      const auto n =
        Vec2 (-d.z (), d.x ()) *
        (width * .5f / std::max (.001f, std::hypot (d.x (), d.z ())));
      dl.color (colour, opacity);
      dl.begin (Prim::Quads);
      for (auto v : { a + n, a - n, b - n, b + n })
        dl.vertex (v.x (), v.z ());
      dl.end ();
    }

    void compass (float x, float y, degrees_t yaw, degrees_t bearing) {
      auto pin = [&] (degrees_t angle, float radius) {
        float a = radians_in (radians_t (angle));
        return Vec2 (x + radius * std::sin (a), y - radius * std::cos (a));
      };
      auto tip = pin (-yaw, 17), mid = pin (-yaw, -10),
           l = pin (-yaw - 90.f * u::deg, 4), r = pin (-yaw + 90.f * u::deg, 4);
      dot (x, y, 24, tint);
      dl.begin (Prim::Triangles);
      dl.color (cream);
      dl.vertex (tip.x (), tip.z ());
      dl.vertex (l.x (), l.z ());
      dl.vertex (r.x (), r.z ());
      dl.color (sea);
      dl.vertex (mid.x (), mid.z ());
      dl.vertex (l.x (), l.z ());
      dl.vertex (r.x (), r.z ());
      dl.end ();
      auto s = pin (bearing - yaw, 20);
      dot (s.x (), s.z (), 4.3f, sun);
    }
  };

  inline std::string
  fit (Paper& p, std::string_view text, float width, float size) {
    return p.bold.ellipsize (text, TextStyle { .size = size }, width * u::pt);
  }

  void water_map (Paper&,
                  const Survey&,
                  const Frame&,
                  const Gardener&,
                  float width,
                  float height);
  void water_panel (Paper&, const Gardener&, bool walking);
  void hose_length_controls (Paper&, float x, float y, meters_t);
  void route_panel (Paper&, const View&, const Inspect&, const Gardener&);
  void layout_switch (Paper&, const Layouts&, float x);
  void item_outline (Paper&,
                     const Survey&,
                     const Frame&,
                     const Proposal&,
                     bool valid,
                     bool selected);
  std::string covering_text (const Proposal&);
  void item_title (
    Paper&, const Proposal&, const Inspect&, float x, float y, float width);
  void item_fields (Paper&,
                    const Proposal&,
                    const Inspect&,
                    float x,
                    float y,
                    float width,
                    int step);
  void
  arrange_overlay (Paper&, const Survey&, const Frame&, const Arrangement&);
  void arrange_panel (Paper&, const Inspect&, float x);
  void item_panel (Paper&, const Proposal&, const Inspect&, float x, float y);
  void rain_panel (Paper&,
                   const Survey&,
                   const Frame&,
                   const View&,
                   const Shade&,
                   const Plan&,
                   const Proposal&,
                   const Inspect&,
                   float width,
                   float top);
  void section_panel (Paper&,
                      const Survey&,
                      const Frame&,
                      const Inspect&,
                      float width,
                      float top);
  void layout_tag (Paper&, const Layouts&, float right, float width);
  void layout_panel (Paper&,
                     const Survey&,
                     const Layouts&,
                     const LayoutMenu&,
                     float width,
                     float height);
  void sun_key (Paper&,
                float,
                float,
                const SunMap*,
                bool,
                std::string reference,
                bool compact);
  void sun_panel (Paper&,
                  const Frame&,
                  const View&,
                  const LightStudy&,
                  const std::string& previous,
                  float width,
                  float top);
}
