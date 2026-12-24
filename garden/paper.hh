#pragma once

#include "panel.hh"
#include "swedish.hh"

#include <moppe/render/panels.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>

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
    bool swedish = false;
    ui::Overlay overlay { dl };

    std::string display (std::string_view value) const {
      return swedish ? swedish_text (value) : std::string (value);
    }

    // English uses “Water” for both the panel and the verb.
    std::string_view action_label (std::string_view value, Action a) const {
      return swedish && a == A::water_bed ? "Vattna" : value;
    }

    void box (float x,
              float y,
              float w,
              float h,
              DisplayColor color,
              float round = 0,
              float opacity = 1) {
      ui::fill_rounded_rect (dl,
                             { display_points (x),
                               display_points (y),
                               display_points (w),
                               display_points (h) },
                             display_points (round),
                             color,
                             opacity * moppe::opacity[one]);
    }

    void label (float x,
                float y,
                std::string_view value,
                float size,
                DisplayColor color = cream,
                bool strong = false,
                TextAlign align = TextAlign::Left,
                float tracking = 0,
                float button_width = 0) {
      std::string translated;
      if (swedish) {
        translated = swedish_text (value);
        value = translated;
        if (button_width > 8) {
          const auto width = bold.measure (value, { .size = size });
          if (width > button_width - 8)
            size *= (button_width - 8) / width;
        }
      }
      auto style = ui::make_style (display_points (size * scale), color);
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
             action_label (value, a),
             14,
             active           ? pine
             : a == A::remove ? danger
                              : cream,
             true,
             TextAlign::Center,
             0,
             w);
    }

    void dot (float x, float y, float r, DisplayColor color) {
      dl.color (color);
      ui::disc (dl, display_points (x), display_points (y), display_points (r));
    }

    void line (
      Vec2 a, Vec2 b, float width, DisplayColor colour, float opacity = 1.f) {
      dl.color (colour, opacity);
      dl.line (a.x (), a.z (), b.x (), b.z (), width * scale);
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
    return p.bold.ellipsize (
      p.display (text), TextStyle { .size = size }, width * u::pt);
  }

  void draw_names (Paper& p,
                   LabelLayout& map,
                   const Survey& s,
                   const Frame& frame,
                   const View& view,
                   const Plan& plan,
                   const Inspect& inspect,
                   const game::Waterworks& supply,
                   float w,
                   float h);
  void water_map (Paper&,
                  const Survey&,
                  const Frame&,
                  const Gardener&,
                  float width,
                  float height);
  void water_panel (Paper&, const Gardener&, bool walking);
  void hose_length_controls (Paper&, float x, float y, meters_t);
  void trace_panel (Paper&,
                    const Survey&,
                    const View&,
                    const Frame&,
                    const Inspect&,
                    float,
                    float);
  void route_panel (Paper&, const View&, const Inspect&, const Gardener&);
  enum class Outline { selected, member, preview, blocked };
  void
  item_outline (Paper&, const Survey&, const Frame&, const Proposal&, Outline);
  void selection_overlay (
    Paper&, const Survey&, const Frame&, const Plan&, const Inspect&);
  void selection_panel (Paper&, const Plan&, const Selection&, float x);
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
  void item_panel (Paper&,
                   const Proposal&,
                   const Inspect&,
                   float x,
                   float y,
                   bool editing_site);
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
