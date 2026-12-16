#include <moppe/game/directions.hh>
#include <moppe/game/map_sheet.hh>

#include <moppe/render/renderer.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace moppe::game {
  namespace {
    using render::TextAlign;
    using render::TextStyle;

    // How many points of the sheet a metre of the country takes.
    using points_per_metre_t = quantity<display_point / si::metre, float>;

    constexpr DisplayColor map_paper { 0.948f, 0.932f, 0.886f };
    constexpr DisplayColor paper_trim { 0.720f, 0.690f, 0.620f };
    constexpr DisplayColor map_ink { 0.115f, 0.110f, 0.105f };
    constexpr DisplayColor muted_ink { 0.300f, 0.280f, 0.245f };
    constexpr DisplayColor height_ink { 0.220f, 0.140f, 0.085f };
    constexpr DisplayColor hydro_ink { 0.055f, 0.225f, 0.455f };
    constexpr DisplayColor compass_north { 0.680f, 0.145f, 0.115f };
    constexpr DisplayColor sheet_white { 1.0f, 1.0f, 1.0f };

    const opacity_t solid = 1.0f * opacity[one];

    // North on the sheet, which is up.
    const plan_direction_t north_way = plan_unit_direction (Vec2 (0.0f, -1.0f));

    float ratio (auto value) {
      return value.numerical_value_in (one);
    }

    points_t floor_points (points_t value) {
      return std::floor (points_value (value)) * u::pt;
    }

    void set_ink (render::DrawList& dl, DisplayColor colour, opacity_t alpha) {
      dl.color (colour, opacity_value (alpha));
    }

    void vertex (render::DrawList& dl, points_t x, points_t y) {
      dl.vertex (points_value (x), points_value (y));
    }

    void line (render::DrawList& dl,
               points_t x0,
               points_t y0,
               points_t x1,
               points_t y1,
               points_t width) {
      dl.line (points_value (x0),
               points_value (y0),
               points_value (x1),
               points_value (y1),
               points_value (width));
    }

    meters_t sheet_delta (meters_t delta, meters_t period) {
      return terrain::minimum_image_delta (delta, period);
    }

    void box (render::DrawList& dl,
              points_t x0,
              points_t y0,
              points_t x1,
              points_t y1) {
      dl.begin (render::Prim::Quads);
      vertex (dl, x0, y0);
      vertex (dl, x1, y0);
      vertex (dl, x1, y1);
      vertex (dl, x0, y1);
      dl.end ();
    }

    void disc (render::DrawList& dl, points_t x, points_t y, points_t radius) {
      const int sides = 16;
      dl.begin (render::Prim::Triangles);
      for (int side = 0; side < sides; ++side) {
        const radians_t a = 2.0f * std::numbers::pi_v<float> *
                            static_cast<float> (side) / sides * u::rad;
        const radians_t b = 2.0f * std::numbers::pi_v<float> *
                            static_cast<float> (side + 1) / sides * u::rad;
        vertex (dl, x, y);
        vertex (dl,
                x + radius * std::cos (radians_value (a)),
                y + radius * std::sin (radians_value (a)));
        vertex (dl,
                x + radius * std::cos (radians_value (b)),
                y + radius * std::sin (radians_value (b)));
      }
      dl.end ();
    }

    // An arrowhead at (x, y) pointing `way`, the sheet's plan seen from
    // above: x to the right and z down the screen.
    void arrow (render::DrawList& dl,
                points_t x,
                points_t y,
                const plan_direction_t& way,
                points_t size) {
      const float dx = plan_value (way).x (), dy = plan_value (way).z ();
      const float sx = -dy, sy = dx;
      dl.begin (render::Prim::Triangles);
      vertex (dl, x + dx * size, y + dy * size);
      vertex (dl,
              x - dx * 0.62f * size + sx * 0.62f * size,
              y - dy * 0.62f * size + sy * 0.62f * size);
      vertex (dl, x - dx * 0.25f * size, y - dy * 0.25f * size);
      vertex (dl, x + dx * size, y + dy * size);
      vertex (dl, x - dx * 0.25f * size, y - dy * 0.25f * size);
      vertex (dl,
              x - dx * 0.62f * size - sx * 0.62f * size,
              y - dy * 0.62f * size - sy * 0.62f * size);
      dl.end ();
    }

    // Lettering `size` points to the em, with `tracking` of an em after
    // every glyph.
    TextStyle style (points_t size,
                     DisplayColor colour,
                     proportion_t tracking = 0.0f * proportion[one]) {
      TextStyle s;
      s.size = points_value (size);
      s.red = colour.red;
      s.green = colour.green;
      s.blue = colour.blue;
      s.tracking = tracking.numerical_value_in (one);
      return s;
    }

    void ring (render::DrawList& dl,
               points_t x,
               points_t y,
               points_t radius,
               points_t width) {
      const int sides = 32;
      for (int side = 0; side < sides; ++side) {
        const radians_t a = 2.0f * std::numbers::pi_v<float> *
                            static_cast<float> (side) / sides * u::rad;
        const radians_t b = 2.0f * std::numbers::pi_v<float> *
                            static_cast<float> (side + 1) / sides * u::rad;
        line (dl,
              x + radius * std::cos (radians_value (a)),
              y + radius * std::sin (radians_value (a)),
              x + radius * std::cos (radians_value (b)),
              y + radius * std::sin (radians_value (b)),
              width);
      }
    }

    // Draws one split-facet compass needle from `(cx, cy)` pointing along
    // `angle` (0 = east, -pi/2 = north) with `tip` length and `waist` width.
    void compass_needle (render::DrawList& dl,
                         points_t cx,
                         points_t cy,
                         radians_t angle,
                         points_t tip,
                         points_t waist,
                         DisplayColor dark_side,
                         DisplayColor light_side) {
      const float ca = std::cos (radians_value (angle));
      const float sa = std::sin (radians_value (angle));
      const float px = -sa;
      const float py = ca;
      const points_t tx = cx + tip * ca;
      const points_t ty = cy + tip * sa;
      const points_t lx = cx + waist * px;
      const points_t ly = cy + waist * py;
      const points_t rx = cx - waist * px;
      const points_t ry = cy - waist * py;
      set_ink (dl, dark_side, solid);
      dl.begin (render::Prim::Triangles);
      vertex (dl, cx, cy);
      vertex (dl, tx, ty);
      vertex (dl, lx, ly);
      dl.end ();
      set_ink (dl, light_side, solid);
      dl.begin (render::Prim::Triangles);
      vertex (dl, cx, cy);
      vertex (dl, rx, ry);
      vertex (dl, tx, ty);
      dl.end ();
      set_ink (dl, map_ink, 0.72f * opacity[one]);
      line (dl, tx, ty, lx, ly, 0.65f * u::pt);
      line (dl, tx, ty, rx, ry, 0.65f * u::pt);
    }

    // Engraved 8-point cartographic compass rose.
    void draw_compass_rose (render::DrawList& dl,
                            render::TextList& text,
                            const render::Font* font,
                            points_t cx,
                            points_t cy,
                            points_t radius) {
      constexpr float pi = std::numbers::pi_v<float>;
      const DisplayColor inter_dark { 0.360f, 0.340f, 0.310f };
      const DisplayColor inter_light { 0.865f, 0.840f, 0.785f };
      set_ink (dl, map_ink, 0.38f * opacity[one]);
      ring (dl, cx, cy, 0.74f * radius, 0.70f * u::pt);
      ring (dl, cx, cy, 0.62f * radius, 0.45f * u::pt);
      // Intercardinal points (NE, SE, SW, NW) behind the cardinal star.
      for (int k = 0; k < 4; ++k) {
        const radians_t a =
          (0.25f + 0.5f * static_cast<float> (k)) * pi * u::rad;
        compass_needle (dl,
                        cx,
                        cy,
                        a,
                        0.68f * radius,
                        0.15f * radius,
                        inter_dark,
                        inter_light);
      }
      // Cardinal star points (E, S, W, then prominent N).
      for (int k = 0; k < 4; ++k) {
        const radians_t a =
          (-0.5f + 0.5f * static_cast<float> (k)) * pi * u::rad;
        const bool north = k == 0;
        compass_needle (dl,
                        cx,
                        cy,
                        a,
                        (north ? 1.08f : 0.92f) * radius,
                        (north ? 0.24f : 0.20f) * radius,
                        north ? compass_north : map_ink,
                        map_paper);
      }
      set_ink (dl, map_ink, solid);
      disc (dl, cx, cy, 1.4f * u::pt);
      set_ink (dl, map_paper, solid);
      disc (dl, cx, cy, 0.65f * u::pt);
      if (font) {
        const TextStyle n_style = style (8.0f * u::pt, map_ink);
        const TextStyle c_style = style (6.6f * u::pt, muted_ink);
        font->draw (text,
                    points_value (cx),
                    points_value (cy - 1.24f * radius),
                    "N",
                    n_style,
                    TextAlign::Center);
        font->draw (text,
                    points_value (cx + 1.18f * radius),
                    points_value (cy + 2.3f * u::pt),
                    "E",
                    c_style,
                    TextAlign::Left);
        font->draw (text,
                    points_value (cx - 1.18f * radius),
                    points_value (cy + 2.3f * u::pt),
                    "W",
                    c_style,
                    TextAlign::Right);
      }
    }

    // Standard cartographic representative fraction (e.g. "1 : 50 000") for a
    // square map span printed at roughly 20 cm width.
    std::string scale_fraction_words (meters_t span) {
      const float raw = meters_value (span) / 0.20f;
      if (!(raw > 0.0f))
        return "1 : 1 000";
      constexpr int nice_rf[] = {
        1000,  2500,   5000,   10000,  20000,  25000,
        50000, 100000, 200000, 250000, 500000, 1000000
      };
      int best = nice_rf[0];
      float best_err = std::fabs (std::log (raw / static_cast<float> (best)));
      for (const int cand : nice_rf) {
        const float err =
          std::fabs (std::log (raw / static_cast<float> (cand)));
        if (err < best_err) {
          best_err = err;
          best = cand;
        }
      }
      const std::string digits = std::to_string (best);
      std::string grouped;
      for (std::size_t i = 0; i < digits.size (); ++i) {
        if (i > 0 && (digits.size () - i) % 3 == 0)
          grouped.push_back (' ');
        grouped.push_back (digits[i]);
      }
      return "1 : " + grouped;
    }

    std::string grid_figure_words (int km, int period_km) {
      if (period_km <= 0)
        return "0";
      const int wrapped = ((km % period_km) + period_km) % period_km;
      if (period_km >= 10 && wrapped < 10)
        return "0" + std::to_string (wrapped);
      return std::to_string (wrapped);
    }

    // Words over the map, backed by a crisp archival parchment knockout halo
    // so dark lettering reads effortlessly across hills, forest, and water.
    void label (render::TextList& text,
                const render::Font& font,
                points_t x,
                points_t y,
                const std::string& words,
                const TextStyle& set,
                TextAlign align = TextAlign::Left) {
      TextStyle outer = set;
      outer.red = map_paper.red;
      outer.green = map_paper.green;
      outer.blue = map_paper.blue;
      outer.alpha = 0.86f;
      outer.softness = 2.8f;
      font.draw (text, points_value (x), points_value (y), words, outer, align);
      TextStyle core = set;
      core.red = 0.992f;
      core.green = 0.985f;
      core.blue = 0.960f;
      core.alpha = 0.98f;
      core.softness = 1.45f;
      font.draw (text, points_value (x), points_value (y), words, core, align);
      font.draw (text, points_value (x), points_value (y), words, set, align);
    }

    using Box = std::array<points_t, 4>; // left, top, right, bottom
    using Mark = MapSheet::Mark;

    // Which marks matter most: their symbols are drawn over the others',
    // and their names set first.
    int rank (const Mark& mark) {
      switch (mark.kind) {
      case Mark::Kind::Walker:
        return 0;
      case Mark::Kind::Waypoint:
        return 1;
      case Mark::Kind::Companion:
      case Mark::Kind::Station:
        return 2;
      case Mark::Kind::Place:
        return mark.named () ? 3 : 4;
      case Mark::Kind::RoutePlace:
        return 4;
      case Mark::Kind::Camp:
        return 5;
      case Mark::Kind::BusStop:
        return 7;
      default:
        return 6;
      }
    }

    // A mark's symbol at (x, y), `s` times its size on the sheet.
    void symbol (render::DrawList& dl,
                 const Mark& mark,
                 points_t x,
                 points_t y,
                 scale_factor_t s) {
      // A point of the symbol at its size on the sheet.
      const points_t unit = s.numerical_value_in (one) * u::pt;
      const Vec3& heading = direction_value (mark.heading);
      Vec3 way (heading[0], 0.0f, heading[2]);
      way = length2 (way) > 1e-6f ? normalized (way) : Vec3 (0, 0, -1);
      const plan_direction_t facing = plan_unit_direction (plan (way));
      const float dx = way[0], dy = way[2];
      switch (mark.kind) {
      case Mark::Kind::Walker:
      case Mark::Kind::Companion: {
        const points_t size =
          (mark.kind == Mark::Kind::Walker ? 11.0f : 9.0f) * unit;
        set_ink (dl, sheet_white, solid);
        arrow (dl,
               x - dx * 0.8f * unit,
               y - dy * 0.8f * unit,
               facing,
               size + 4.0f * unit);
        set_ink (dl, mark.colour, solid);
        arrow (dl, x, y, facing, size);
        break;
      }
      case Mark::Kind::Waypoint: {
        // Surveyor target pin: crimson outer diamond with crisp gold core.
        const points_t outer = 7.4f * unit;
        const points_t inner = 5.4f * unit;
        const auto diamond = [&] (points_t r) {
          dl.begin (render::Prim::Quads);
          vertex (dl, x, y - r);
          vertex (dl, x + r, y);
          vertex (dl, x, y + r);
          vertex (dl, x - r, y);
          dl.end ();
        };
        set_ink (dl, sheet_white, solid);
        diamond (outer);
        set_ink (dl, mark.colour, solid);
        diamond (inner);
        set_ink (dl, DisplayColor (0.99f, 0.90f, 0.45f), solid);
        disc (dl, x, y, 2.0f * unit);
        break;
      }
      case Mark::Kind::Bike:
        set_ink (dl, sheet_white, solid);
        disc (dl, x, y, 5.2f * unit);
        set_ink (dl, mark.colour, solid);
        disc (dl, x, y, 3.6f * unit);
        break;
      case Mark::Kind::Jeep:
        set_ink (dl, sheet_white, solid);
        box (dl,
             x - 5.2f * unit,
             y - 5.2f * unit,
             x + 5.2f * unit,
             y + 5.2f * unit);
        set_ink (dl, mark.colour, solid);
        box (dl,
             x - 3.6f * unit,
             y - 3.6f * unit,
             x + 3.6f * unit,
             y + 3.6f * unit);
        break;
      case Mark::Kind::Bus: {
        // A bus seen from above, along the way it goes.
        const float sx = -dy, sy = dx;
        const auto oblong = [&] (points_t half_long, points_t half_wide) {
          dl.begin (render::Prim::Quads);
          vertex (dl,
                  x + dx * half_long + sx * half_wide,
                  y + dy * half_long + sy * half_wide);
          vertex (dl,
                  x + dx * half_long - sx * half_wide,
                  y + dy * half_long - sy * half_wide);
          vertex (dl,
                  x - dx * half_long - sx * half_wide,
                  y - dy * half_long - sy * half_wide);
          vertex (dl,
                  x - dx * half_long + sx * half_wide,
                  y - dy * half_long + sy * half_wide);
          dl.end ();
        };
        set_ink (dl, sheet_white, solid);
        oblong (7.4f * unit, 4.2f * unit);
        set_ink (dl, mark.colour, solid);
        oblong (6.0f * unit, 2.8f * unit);
        set_ink (dl, DisplayColor (0.92f, 0.87f, 0.72f), solid);
        oblong (6.0f * unit, 0.8f * unit);
        break;
      }
      case Mark::Kind::Station:
        set_ink (dl, sheet_white, solid);
        box (dl,
             x - 4.5f * unit,
             y - 4.5f * unit,
             x + 4.5f * unit,
             y + 4.5f * unit);
        set_ink (dl, mark.colour, solid);
        box (dl,
             x - 3.0f * unit,
             y - 3.0f * unit,
             x + 3.0f * unit,
             y + 3.0f * unit);
        break;
      case Mark::Kind::BusStop:
        // A hållplats's yellow plate with its green edge.
        set_ink (dl, DisplayColor (0.06f, 0.42f, 0.22f), solid);
        box (dl,
             x - 3.0f * unit,
             y - 3.0f * unit,
             x + 3.0f * unit,
             y + 3.0f * unit);
        set_ink (dl, DisplayColor (0.97f, 0.80f, 0.12f), solid);
        box (dl,
             x - 1.9f * unit,
             y - 1.9f * unit,
             x + 1.9f * unit,
             y + 1.9f * unit);
        break;
      case Mark::Kind::Camp:
        set_ink (dl, sheet_white, solid);
        arrow (dl, x, y + 1.0f * unit, north_way, 9.5f * unit);
        set_ink (dl, mark.colour, solid);
        arrow (dl, x, y + 0.4f * unit, north_way, 6.5f * unit);
        break;
      case Mark::Kind::Place:
        switch (mark.place) {
        case terrain::RoadPlace::Kind::Trailhead:
          set_ink (dl, mark.colour, solid);
          disc (dl, x, y, 5.0f * unit);
          set_ink (dl, sheet_white, solid);
          disc (dl, x, y, 3.2f * unit);
          break;
        case terrain::RoadPlace::Kind::Landing:
          // An anchor's ring and stock, as charts mark a landing place.
          set_ink (dl, sheet_white, solid);
          disc (dl, x, y, 6.2f * unit);
          set_ink (dl, mark.colour, solid);
          disc (dl, x, y, 4.8f * unit);
          set_ink (dl, sheet_white, solid);
          line (dl, x, y - 3.2f * unit, x, y + 3.0f * unit, 1.1f * unit);
          line (dl,
                x - 2.4f * unit,
                y - 1.6f * unit,
                x + 2.4f * unit,
                y - 1.6f * unit,
                1.1f * unit);
          line (dl,
                x - 2.6f * unit,
                y + 1.6f * unit,
                x,
                y + 3.0f * unit,
                1.0f * unit);
          line (dl,
                x + 2.6f * unit,
                y + 1.6f * unit,
                x,
                y + 3.0f * unit,
                1.0f * unit);
          break;
        case terrain::RoadPlace::Kind::LakeOutlet:
          // A mill wheel: a ring with spokes.
          set_ink (dl, sheet_white, solid);
          disc (dl, x, y, 5.6f * unit);
          set_ink (dl, mark.colour, solid);
          disc (dl, x, y, 4.3f * unit);
          set_ink (dl, sheet_white, solid);
          disc (dl, x, y, 1.3f * unit);
          line (dl, x - 3.4f * unit, y, x + 3.4f * unit, y, 0.9f * unit);
          line (dl, x, y - 3.4f * unit, x, y + 3.4f * unit, 0.9f * unit);
          break;
        case terrain::RoadPlace::Kind::Sanctuary:
          // The sheet already carries its triangle; a dot of fire in it.
          // In a list, where there is no triangle, the triangle too.
          if (s < 1.0f * scale_factor[one]) {
            set_ink (dl, mark.colour, solid);
            arrow (dl, x, y + 2.0f * u::pt, north_way, 8.0f * unit);
          }
          set_ink (dl, mark.colour, solid);
          disc (dl, x, y, 2.4f * unit);
          break;
        }
        break;
      case Mark::Kind::RoutePlace:
        // Symbol is already rendered scale-true by draw_map_structures.
        break;
      }
    }

    std::string distance_words (meters_t metres) {
      if (metres >= 995.0f * u::m) {
        const long tenths = std::lround (ratio (metres / (100.0f * u::m)));
        return (tenths % 10 == 0 ? std::to_string (tenths / 10)
                                 : std::to_string (tenths / 10) + "." +
                                     std::to_string (tenths % 10)) +
               " km";
      }
      return std::to_string (std::lround (meters_value (metres))) + " m";
    }

    struct SheetLayout {
      points_t pad {};
      points_t footer {};
      points_t side {};
      points_t paper_x {};
      points_t paper_y {};
      points_t map_x {};
      points_t map_y {};
      meters_t period_x {};
      meters_t period_z {};
      meters_t span {};
      meters_t span_z {};
      meters_t west {};
      meters_t north {};
      points_per_metre_t scale {};
      bool near = false;
    };

    meters_t wrap_mod (meters_t value, meters_t period) {
      if (period <= 0.0f * u::m)
        return value;
      return value - period * std::floor (ratio (value / period));
    }

    std::optional<SheetLayout>
    compute_layout (MapSheet::View view,
                    plan_extent_t period,
                    const std::optional<terrain::torus_plan_position_t>& middle,
                    meters_t custom_span,
                    const std::optional<plan_position_t>& custom_center,
                    points_t width,
                    points_t height) {
      const meters_t period_x = plan_value (period).x () * u::m;
      const meters_t period_z = plan_value (period).z () * u::m;
      if (view == MapSheet::View::Closed ||
          !std::isfinite (points_value (width)) ||
          !std::isfinite (points_value (height)) ||
          !std::isfinite (meters_value (period_x)) ||
          !std::isfinite (meters_value (period_z)) || period_x <= 0.0f * u::m ||
          period_z <= 0.0f * u::m)
        return std::nullopt;
      const bool small = std::min (width, height) < 356.f * u::pt;
      const points_t margin = (small ? 4.f : 12.f) * u::pt;
      const points_t pad = (small ? 22.f : 26.f) * u::pt;
      const points_t footer = (small ? 43.f : 56.f) * u::pt;
      const points_t side = floor_points (std::min (
        width - 2.0f * (margin + pad), height - 2.0f * margin - pad - footer));
      if (side < 96.0f * u::pt)
        return std::nullopt;
      const points_t paper_x = floor_points (0.5f * (width - side) - pad);
      const points_t paper_y =
        floor_points (0.5f * (height - (side + pad + footer)));
      const points_t map_x = paper_x + pad;
      const points_t map_y = paper_y + pad;

      const bool has_custom = custom_span > 0.0f * u::m;
      const meters_t min_span = std::min (period_x, 500.0f * u::m);
      const meters_t default_span =
        view == MapSheet::View::Near && middle.has_value ()
          ? std::min (period_x, 1800.0f * u::m)
          : period_x;
      const meters_t span = has_custom
                              ? std::clamp (custom_span, min_span, period_x)
                              : default_span;
      const bool zoomed = span < 0.985f * period_x;
      const meters_t span_z = span * period_z / period_x;
      meters_t cx = 0.5f * period_x;
      meters_t cz = 0.5f * period_z;
      if (zoomed) {
        if (custom_center) {
          cx = x_of (*custom_center);
          cz = z_of (*custom_center);
        } else if (middle) {
          cx = terrain::x_of (*middle);
          cz = terrain::z_of (*middle);
        }
      }
      const meters_t west = zoomed ? cx - 0.5f * span : 0.0f * u::m;
      const meters_t north = zoomed ? cz - 0.5f * span_z : 0.0f * u::m;
      const points_per_metre_t scale = side / span;
      return SheetLayout {
        .pad = pad,
        .footer = footer,
        .side = side,
        .paper_x = paper_x,
        .paper_y = paper_y,
        .map_x = map_x,
        .map_y = map_y,
        .period_x = period_x,
        .period_z = period_z,
        .span = span,
        .span_z = span_z,
        .west = west,
        .north = north,
        .scale = scale,
        .near = zoomed,
      };
    }
  }

  void MapSheet::set (render::Renderer& renderer, ReliefMap sheet) {
    const std::size_t expected =
      sheet.size > 0 ? static_cast<std::size_t> (sheet.size) * sheet.size * 4u
                     : 0u;
    if (expected == 0u || sheet.rgba.size () < expected) {
      forget ();
      return;
    }
    render::TextureDesc desc;
    desc.width = sheet.size;
    desc.height = sheet.size;
    desc.format = render::TextureFormat::RGBA8;
    desc.filter = render::TextureFilter::Mipmap;
    desc.wrap = render::TextureWrap::Repeat;
    m_texture = renderer.create_texture (desc, sheet.rgba.data ());
    // The picture lives on the GPU from here on.
    sheet.rgba.clear ();
    sheet.rgba.shrink_to_fit ();
    m_sheet = std::move (sheet);
    m_local_texture.reset ();
    m_local_span = 0.0f * u::m;
  }

  void MapSheet::set_local (render::Renderer& renderer,
                            LocalPicture picture,
                            plan_position_t center,
                            meters_t span) {
    const auto& sheet = picture.sheet;
    const std::size_t expected =
      sheet.size > 0 ? static_cast<std::size_t> (sheet.size) * sheet.size * 4u
                     : 0u;
    if (expected == 0u || sheet.rgba.size () < expected ||
        !std::isfinite (meters_value (span)) || span <= 0.0f * u::m) {
      m_local_texture.reset ();
      m_local_span = 0.0f * u::m;
      return;
    }
    render::TextureDesc desc;
    desc.mips = picture.mips;
    desc.width = sheet.size;
    desc.height = sheet.size;
    desc.format = render::TextureFormat::RGBA8;
    desc.filter = render::TextureFilter::Mipmap;
    desc.wrap = render::TextureWrap::Clamp;
    m_local_texture = renderer.create_texture (desc, sheet.rgba.data ());
    m_local_center = center;
    m_local_span = span;
  }

  namespace {
    // Let a keyboard without Swedish letters find Å, Ä and Ö too.
    std::u32string destination_key (std::string_view name) {
      auto key = render::decode_utf8 (name);
      for (auto& c : key) {
        if (c >= 'A' && c <= 'Z')
          c += 'a' - 'A';
        else if (c == U'Å' || c == U'å' || c == U'Ä' || c == U'ä')
          c = 'a';
        else if (c == U'Ö' || c == U'ö')
          c = 'o';
      }
      return key;
    }

    void erase_letter (std::string& s) {
      if (s.empty ())
        return;
      auto i = s.size () - 1;
      while (i && (s[i] & 0xc0) == 0x80)
        --i;
      s.resize (i);
    }
  }

  void MapSheet::Search::append (std::string_view input) {
    while (!input.empty () && query.size () < 96) {
      const auto c = static_cast<unsigned char> (input.front ());
      if (c < 32 || c == 127 || (query.empty () && c == ' ') ||
          (c & 0xc0) == 0x80) {
        input.remove_prefix (1);
        continue;
      }
      std::size_t n = 1;
      while (n < input.size () && (input[n] & 0xc0) == 0x80)
        ++n;
      if (query.size () + n > 96)
        break;
      query.append (input.substr (0, n));
      input.remove_prefix (n);
    }
    choice = 0;
  }

  void MapSheet::Search::backspace () {
    erase_letter (query);
    choice = 0;
  }

  std::optional<MapSheet::Search::Match>
  MapSheet::Search::find (std::span<const Mark> marks) const {
    if (query.empty ())
      return std::nullopt;
    const auto key = destination_key (query);
    // Exact names first, then prefixes, then matches within a name.
    std::array<std::vector<const Mark*>, 3> groups;
    int count = 0;
    for (const auto& mark : marks) {
      if (!mark.name || !*mark.name || mark.kind == Mark::Kind::Walker)
        continue;
      const auto name = destination_key (mark.name);
      if (name.contains (key)) {
        groups[name == key              ? 0
               : name.starts_with (key) ? 1
                                        : 2]
          .push_back (&mark);
        ++count;
      }
    }
    if (!count)
      return std::nullopt;
    const int index = (choice % count + count) % count;
    auto offset = static_cast<std::size_t> (index);
    for (const auto& group : groups) {
      if (offset < group.size ())
        return Match { *group[offset], index + 1, count };
      offset -= group.size ();
    }
    return std::nullopt;
  }

  void MapSheet::forget () {
    m_texture.reset ();
    m_local_texture.reset ();
    m_local_span = 0.0f * u::m;
    m_sheet = {};
    reset_camera ();
    clear_waypoint ();
  }

  void MapSheet::zoom_at (points_t x,
                          points_t y,
                          points_t width,
                          points_t height,
                          const position_t& reference,
                          float wheel_delta) {
    if (m_view == View::Closed || !std::isfinite (wheel_delta) ||
        wheel_delta == 0.0f || !std::isfinite (points_value (x)) ||
        !std::isfinite (points_value (y)))
      return;
    const meters_t period_x = plan_value (m_sheet.period).x () * u::m;
    const meters_t period_z = plan_value (m_sheet.period).z () * u::m;
    if (period_x <= 0.0f * u::m || period_z <= 0.0f * u::m)
      return;
    const std::optional<terrain::torus_plan_position_t> middle (terrain::plan (
      reference.point_for (terrain::torus_origin, m_sheet.period)));
    const std::optional<plan_position_t> custom_c =
      m_has_custom_center ? std::optional<plan_position_t> (m_custom_center)
                          : std::nullopt;
    const std::optional<SheetLayout> lay = compute_layout (
      m_view, m_sheet.period, middle, m_custom_span, custom_c, width, height);
    if (!lay)
      return;
    const float u_cur =
      std::clamp (ratio ((x - lay->map_x) / lay->side), 0.0f, 1.0f);
    const float v_cur =
      std::clamp (ratio ((y - lay->map_y) / lay->side), 0.0f, 1.0f);
    const meters_t anchor_x = lay->west + u_cur * lay->span;
    const meters_t anchor_z = lay->north + v_cur * lay->span_z;

    const float factor =
      std::pow (0.82f, std::clamp (wheel_delta, -6.0f, 6.0f));
    const meters_t min_span = std::min (period_x, 500.0f * u::m);
    const meters_t next_span =
      std::clamp (lay->span * factor, min_span, period_x);
    if (next_span >= 0.985f * period_x) {
      m_view = View::Whole;
      reset_camera ();
      return;
    }
    const meters_t next_span_z = next_span * period_z / period_x;
    const meters_t next_west = anchor_x - u_cur * next_span;
    const meters_t next_north = anchor_z - v_cur * next_span_z;
    m_custom_span = next_span;
    m_custom_center =
      plan_position (wrap_mod (next_west + 0.5f * next_span, period_x),
                     wrap_mod (next_north + 0.5f * next_span_z, period_z));
    m_has_custom_center = true;
  }

  void MapSheet::pan_by (points_t dx,
                         points_t dy,
                         points_t width,
                         points_t height,
                         const position_t& reference) {
    if (m_view == View::Closed || !std::isfinite (points_value (dx)) ||
        !std::isfinite (points_value (dy)))
      return;
    const meters_t period_x = plan_value (m_sheet.period).x () * u::m;
    const meters_t period_z = plan_value (m_sheet.period).z () * u::m;
    if (period_x <= 0.0f * u::m || period_z <= 0.0f * u::m)
      return;
    const std::optional<terrain::torus_plan_position_t> middle (terrain::plan (
      reference.point_for (terrain::torus_origin, m_sheet.period)));
    const std::optional<plan_position_t> custom_c =
      m_has_custom_center ? std::optional<plan_position_t> (m_custom_center)
                          : std::nullopt;
    const std::optional<SheetLayout> lay = compute_layout (
      m_view, m_sheet.period, middle, m_custom_span, custom_c, width, height);
    if (!lay || !lay->near)
      return;
    const meters_t cx = lay->west + 0.5f * lay->span - dx / lay->scale;
    const meters_t cz = lay->north + 0.5f * lay->span_z - dy / lay->scale;
    m_custom_span = lay->span;
    m_custom_center =
      plan_position (wrap_mod (cx, period_x), wrap_mod (cz, period_z));
    m_has_custom_center = true;
  }

  void MapSheet::set_route (std::shared_ptr<const PostedRoute> route) {
    clear_waypoint ();
    if (route) {
      m_waypoint = route->place;
      m_route = std::move (route);
    }
  }

  void MapSheet::show_route (plan_position_t here) {
    if (!m_route || m_route->line.points.empty ())
      return;
    const auto period = m_sheet.period;
    const auto w = x_of (period), h = z_of (period);
    if (w <= meters_t {} || h <= meters_t {})
      return;
    // At a seam the nearest copy of the destination is the one at
    // the end of the line, which can be a whole lap from its start.
    const auto& road = m_route->line.points;
    auto bounds = m_route->bounds ();
    bounds.include (terrain::nearest_image (here, road.front (), period));
    bounds.include (
      terrain::nearest_image (m_route->place, road.back (), period));
    const auto span =
      1.32f * std::max (bounds.right - bounds.left,
                        (bounds.bottom - bounds.top) * scalar_value (w / h));
    if (span >= .985f * w) {
      show (View::Whole);
      return;
    }
    show (View::Near);
    m_custom_span = std::clamp (span, std::min (w, 500.f * u::m), w);
    const auto centre = bounds.middle ();
    m_custom_center =
      plan_position (wrap_mod (x_of (centre), w), wrap_mod (z_of (centre), h));
    m_has_custom_center = true;
  }

  void MapSheet::toggle_waypoint (plan_position_t at, meters_t clear_radius) {
    const meters_t period_x = plan_value (m_sheet.period).x () * u::m;
    const meters_t period_z = plan_value (m_sheet.period).z () * u::m;
    if (m_waypoint && period_x > 0.0f * u::m && period_z > 0.0f * u::m) {
      const meters_t dx =
        sheet_delta (x_of (at) - x_of (*m_waypoint), period_x);
      const meters_t dz =
        sheet_delta (z_of (at) - z_of (*m_waypoint), period_z);
      if (hypot (dx, dz) <= clear_radius) {
        clear_waypoint ();
        return;
      }
    }
    set_waypoint (at);
  }

  std::pair<plan_position_t, meters_t>
  MapSheet::active_region (plan_position_t subject) const noexcept {
    const meters_t period_x = plan_value (m_sheet.period).x () * u::m;
    const meters_t default_span = m_view == View::Near
                                    ? std::min (period_x, 1800.0f * u::m)
                                    : 1800.0f * u::m;
    if (m_view != View::Closed && m_custom_span > 0.0f * u::m &&
        m_has_custom_center)
      return { m_custom_center, m_custom_span };
    return { subject, default_span };
  }

  std::optional<plan_position_t>
  MapSheet::pick (points_t x,
                  points_t y,
                  points_t width,
                  points_t height,
                  const position_t& reference) const {
    if (!std::isfinite (points_value (x)) || !std::isfinite (points_value (y)))
      return std::nullopt;
    const std::optional<terrain::torus_plan_position_t> middle =
      plan_value (m_sheet.period).x () > 0.0f &&
          plan_value (m_sheet.period).z () > 0.0f
        ? std::optional<terrain::torus_plan_position_t> (terrain::plan (
            reference.point_for (terrain::torus_origin, m_sheet.period)))
        : std::nullopt;
    const std::optional<plan_position_t> custom_c =
      m_has_custom_center ? std::optional<plan_position_t> (m_custom_center)
                          : std::nullopt;
    const std::optional<SheetLayout> lay = compute_layout (
      m_view, m_sheet.period, middle, m_custom_span, custom_c, width, height);
    if (!lay)
      return std::nullopt;
    if (x < lay->map_x || x > lay->map_x + lay->side || y < lay->map_y ||
        y > lay->map_y + lay->side)
      return std::nullopt;
    const meters_t world_x = lay->west + (x - lay->map_x) / lay->scale;
    const meters_t world_z = lay->north + (y - lay->map_y) / lay->scale;
    const meters_t ref_x =
      static_cast<float> (position_value (reference)[0]) * u::m;
    const meters_t ref_z =
      static_cast<float> (position_value (reference)[2]) * u::m;
    const meters_t target_x =
      world_x + terrain::whole_periods (meters_value (ref_x - world_x),
                                        meters_value (lay->period_x)) *
                  u::m;
    const meters_t target_z =
      world_z + terrain::whole_periods (meters_value (ref_z - world_z),
                                        meters_value (lay->period_z)) *
                  u::m;
    return plan_position (target_x, target_z);
  }

  std::optional<MapViewTransform>
  MapSheet::draw_base (render::DrawList& dl,
                       std::span<const Mark> marks,
                       points_t width,
                       points_t height) const {
    const std::optional<terrain::torus_plan_position_t> middle =
      marks.empty () ? std::nullopt
                     : std::optional<terrain::torus_plan_position_t> (
                         terrain::plan (marks.front ().position));
    const std::optional<plan_position_t> custom_c =
      m_has_custom_center ? std::optional<plan_position_t> (m_custom_center)
                          : std::nullopt;
    const std::optional<SheetLayout> lay = compute_layout (
      m_view, m_sheet.period, middle, m_custom_span, custom_c, width, height);
    if (!m_texture || !lay)
      return std::nullopt;
    const points_t pad = lay->pad;
    const points_t footer = lay->footer;
    const points_t side = lay->side;
    const points_t paper_x = lay->paper_x;
    const points_t paper_y = lay->paper_y;
    const points_t map_x = lay->map_x;
    const points_t map_y = lay->map_y;
    const meters_t period_x = lay->period_x;
    const meters_t period_z = lay->period_z;
    const bool near = lay->near;
    const meters_t span = lay->span;
    const meters_t span_z = lay->span_z;
    const meters_t west = lay->west;
    const meters_t north = lay->north;

    render::DrawState state;
    state.blend = true;
    state.depth_test = false;
    state.depth_write = false;
    state.cull = false;
    dl.state (state);
    dl.lit (false);
    dl.fogged (false);

    // The country dims behind the unfolded survey sheet, which lifts off the
    // scene on a soft two-stage paper shadow.
    const DisplayColor black { 0.0f, 0.0f, 0.0f };
    const points_t paper_r = paper_x + side + 2.0f * pad;
    const points_t paper_b = paper_y + side + pad + footer;
    set_ink (dl, black, 0.46f * opacity[one]);
    box (dl,
         -64.0f * u::pt,
         -64.0f * u::pt,
         width + 64.0f * u::pt,
         height + 64.0f * u::pt);
    set_ink (dl, black, 0.18f * opacity[one]);
    box (dl,
         paper_x + 6.0f * u::pt,
         paper_y + 8.0f * u::pt,
         paper_r + 6.0f * u::pt,
         paper_b + 8.0f * u::pt);
    set_ink (dl, black, 0.28f * opacity[one]);
    box (dl,
         paper_x + 2.5f * u::pt,
         paper_y + 3.5f * u::pt,
         paper_r + 2.5f * u::pt,
         paper_b + 3.5f * u::pt);
    set_ink (dl, map_paper, solid);
    box (dl, paper_x, paper_y, paper_r, paper_b);
    // Archival paper edge trim rule.
    const points_t trim_in = 3.0f * u::pt;
    set_ink (dl, paper_trim, 0.70f * opacity[one]);
    line (dl,
          paper_x + trim_in,
          paper_y + trim_in,
          paper_r - trim_in,
          paper_y + trim_in,
          0.75f * u::pt);
    line (dl,
          paper_r - trim_in,
          paper_y + trim_in,
          paper_r - trim_in,
          paper_b - trim_in,
          0.75f * u::pt);
    line (dl,
          paper_r - trim_in,
          paper_b - trim_in,
          paper_x + trim_in,
          paper_b - trim_in,
          0.75f * u::pt);
    line (dl,
          paper_x + trim_in,
          paper_b - trim_in,
          paper_x + trim_in,
          paper_y + trim_in,
          0.75f * u::pt);

    // The painted shaded-relief sheet. Prefer the crisp local regional texture
    // whenever zoomed in and it covers the whole frame.
    set_ink (dl, sheet_white, solid);
    const meters_t near_cx = west + 0.5f * span;
    const meters_t near_cz = north + 0.5f * span_z;
    const meters_t local_dx =
      sheet_delta (near_cx - x_of (m_local_center), period_x);
    const meters_t local_dz =
      sheet_delta (near_cz - z_of (m_local_center), period_z);
    const bool use_local =
      near && m_local_texture && m_local_span > 0.0f * u::m &&
      mp_units::abs (local_dx) + 0.5f * span <= 0.5f * m_local_span &&
      mp_units::abs (local_dz) + 0.5f * span_z <= 0.5f * m_local_span;
    if (use_local) {
      dl.set_texture (m_local_texture.get ());
      const proportion_t lu0 =
        (0.5f + ratio ((local_dx - 0.5f * span) / m_local_span)) *
        proportion[one];
      const proportion_t lu1 =
        (0.5f + ratio ((local_dx + 0.5f * span) / m_local_span)) *
        proportion[one];
      const proportion_t lv0 =
        (0.5f + ratio ((local_dz - 0.5f * span_z) / m_local_span)) *
        proportion[one];
      const proportion_t lv1 =
        (0.5f + ratio ((local_dz + 0.5f * span_z) / m_local_span)) *
        proportion[one];
      dl.begin (render::Prim::Quads);
      dl.uv (ratio (lu0), ratio (lv0));
      vertex (dl, map_x, map_y);
      dl.uv (ratio (lu1), ratio (lv0));
      vertex (dl, map_x + side, map_y);
      dl.uv (ratio (lu1), ratio (lv1));
      vertex (dl, map_x + side, map_y + side);
      dl.uv (ratio (lu0), ratio (lv1));
      vertex (dl, map_x, map_y + side);
      dl.end ();
      dl.set_texture (nullptr);
    } else {
      dl.set_texture (m_texture.get ());
      const float u0 = ratio (west / period_x),
                  u1 = ratio ((west + span) / period_x);
      const float v0 = ratio (north / period_z),
                  v1 = ratio ((north + span_z) / period_z);
      dl.begin (render::Prim::Quads);
      for (float tile_v = std::floor (v0); tile_v < v1; tile_v += 1.0f)
        for (float tile_u = std::floor (u0); tile_u < u1; tile_u += 1.0f) {
          const float ua = std::max (u0, tile_u);
          const float ub = std::min (u1, tile_u + 1.0f);
          const float va = std::max (v0, tile_v);
          const float vb = std::min (v1, tile_v + 1.0f);
          if (ub <= ua || vb <= va)
            continue;
          const points_t xa = map_x + (ua - u0) / (u1 - u0) * side;
          const points_t xb = map_x + (ub - u0) / (u1 - u0) * side;
          const points_t ya = map_y + (va - v0) / (v1 - v0) * side;
          const points_t yb = map_y + (vb - v0) / (v1 - v0) * side;
          dl.uv (ua - tile_u, va - tile_v);
          vertex (dl, xa, ya);
          dl.uv (ub - tile_u, va - tile_v);
          vertex (dl, xb, ya);
          dl.uv (ub - tile_u, vb - tile_v);
          vertex (dl, xb, yb);
          dl.uv (ua - tile_u, vb - tile_v);
          vertex (dl, xa, yb);
        }
      dl.end ();
      dl.set_texture (nullptr);
    }

    // Ultra-subtle accordion fold creases across the unfolded field sheet.
    const auto fold_v = [&] (points_t fx) {
      set_ink (dl, black, 0.032f * opacity[one]);
      box (dl, fx - 1.3f * u::pt, map_y, fx, map_y + side);
      set_ink (dl, map_paper, 0.048f * opacity[one]);
      box (dl, fx, map_y, fx + 1.1f * u::pt, map_y + side);
    };
    const auto fold_h = [&] (points_t fy) {
      set_ink (dl, black, 0.030f * opacity[one]);
      box (dl, map_x, fy - 1.2f * u::pt, map_x + side, fy);
      set_ink (dl, map_paper, 0.045f * opacity[one]);
      box (dl, map_x, fy, map_x + side, fy + 1.0f * u::pt);
    };
    fold_v (map_x + side * (1.0f / 3.0f));
    fold_v (map_x + side * (2.0f / 3.0f));
    fold_h (map_y + side * 0.5f);

    dl.state (render::DrawState ());
    dl.lit (true);
    dl.fogged (true);
    dl.color (1, 1, 1, 1);

    return MapViewTransform {
      .center = plan_position (near_cx, near_cz),
      .period = m_sheet.period,
      .span_x = span,
      .span_z = span_z,
      .screen_cx = map_x + 0.5f * side,
      .screen_cy = map_y + 0.5f * side,
      .right_x = lay->scale,
      .right_z = 0.0f * (display_point / si::metre),
      .down_x = 0.0f * (display_point / si::metre),
      .down_z = lay->scale,
      .scale = lay->scale,
      .clip = render::CurveClip::rect (points_value (map_x),
                                       points_value (map_y),
                                       points_value (map_x + side),
                                       points_value (map_y + side)),
      .whole_world = !near,
      .alpha = solid,
    };
  }

  void MapSheet::draw_overlay (render::DrawList& dl,
                               render::TextList& text,
                               const render::Font* font,
                               std::span<const Mark> marks,
                               std::span<const ContourLabel> contour_labels,
                               const std::string& title,
                               points_t width,
                               points_t height,
                               const std::optional<Hover>& hover) const {
    const std::optional<terrain::torus_plan_position_t> middle =
      marks.empty () ? std::nullopt
                     : std::optional<terrain::torus_plan_position_t> (
                         terrain::plan (marks.front ().position));
    const std::optional<plan_position_t> custom_c =
      m_has_custom_center ? std::optional<plan_position_t> (m_custom_center)
                          : std::nullopt;
    const std::optional<SheetLayout> lay = compute_layout (
      m_view, m_sheet.period, middle, m_custom_span, custom_c, width, height);
    if (!m_texture || !lay)
      return;
    const points_t side = lay->side;
    const points_t map_x = lay->map_x;
    const points_t map_y = lay->map_y;
    const meters_t period_x = lay->period_x;
    const meters_t period_z = lay->period_z;
    const bool near = lay->near;
    const meters_t span = lay->span;
    const meters_t span_z = lay->span_z;
    const meters_t west = lay->west;
    const meters_t north = lay->north;
    const points_per_metre_t scale = lay->scale;
    const meters_t kilometre = 1000.0f * u::m;

    // Where a place on the torus falls on the sheet, if it does.
    const auto place = [&] (const terrain::torus_plan_position_t& at,
                            points_t& x,
                            points_t& y) {
      meters_t dx, dz;
      if (near) {
        dx = sheet_delta (terrain::x_of (at) - (west + 0.5f * span), period_x) +
             0.5f * span;
        dz =
          sheet_delta (terrain::z_of (at) - (north + 0.5f * span_z), period_z) +
          0.5f * span_z;
      } else {
        dx = terrain::x_of (at) -
             period_x * std::floor (ratio (terrain::x_of (at) / period_x));
        dz = terrain::z_of (at) -
             period_z * std::floor (ratio (terrain::z_of (at) / period_z));
      }
      x = map_x + dx * scale;
      y = map_y + dz * scale;
      return dx >= 0.0f * u::m && dx <= span && dz >= 0.0f * u::m &&
             dz <= span_z;
    };

    render::DrawState state;
    state.blend = true;
    state.depth_test = false;
    state.depth_write = false;
    state.cull = false;
    dl.state (state);
    dl.lit (false);
    dl.fogged (false);

    // Classic graduated surveyor's border: inner neatline, outer frame,
    // alternating dark/cream bar segments aligned to world grid intervals,
    // and crisp easting/northing coordinate numerals along the margins.
    const points_t neat = 1.0f * u::pt;
    const points_t hair = 0.85f * u::pt;
    const points_t border_w = 4.2f * u::pt;
    const int across_km = std::max (
      1, static_cast<int> (std::lround (ratio (period_x / kilometre))));
    const int down_km = std::max (
      1, static_cast<int> (std::lround (ratio (period_z / kilometre))));
    int tick_step_km = 1;
    for (const int step_km : { 1, 2, 5, 10, 20 }) {
      tick_step_km = step_km;
      if (static_cast<float> (step_km) * kilometre * scale >= 34.0f * u::pt)
        break;
    }
    const meters_t bar_step = span <= 1400.0f * u::m ? 100.0f * u::m
                              : span <= 4500.0f * u::m
                                ? 250.0f * u::m
                                : static_cast<float> (tick_step_km) * kilometre;

    // Graduated bars along top & bottom borders.
    const int bx_start =
      static_cast<int> (std::floor (ratio (west / bar_step)));
    const int bx_end =
      static_cast<int> (std::ceil (ratio ((west + span) / bar_step)));
    for (int i = bx_start; i < bx_end; ++i) {
      if ((i & 1) != 0)
        continue;
      const points_t xa =
        std::clamp (map_x + (static_cast<float> (i) * bar_step - west) * scale,
                    map_x,
                    map_x + side);
      const points_t xb = std::clamp (
        map_x + (static_cast<float> (i + 1) * bar_step - west) * scale,
        map_x,
        map_x + side);
      if (xb - xa < 0.5f * u::pt)
        continue;
      set_ink (dl, map_ink, 0.86f * opacity[one]);
      box (dl, xa, map_y - border_w, xb, map_y);
      box (dl, xa, map_y + side, xb, map_y + side + border_w);
    }
    // Graduated bars along left & right borders.
    const int bz_start =
      static_cast<int> (std::floor (ratio (north / bar_step)));
    const int bz_end =
      static_cast<int> (std::ceil (ratio ((north + span_z) / bar_step)));
    for (int i = bz_start; i < bz_end; ++i) {
      if ((i & 1) != 0)
        continue;
      const points_t ya =
        std::clamp (map_y + (static_cast<float> (i) * bar_step - north) * scale,
                    map_y,
                    map_y + side);
      const points_t yb = std::clamp (
        map_y + (static_cast<float> (i + 1) * bar_step - north) * scale,
        map_y,
        map_y + side);
      if (yb - ya < 0.5f * u::pt)
        continue;
      set_ink (dl, map_ink, 0.86f * opacity[one]);
      box (dl, map_x - border_w, ya, map_x, yb);
      box (dl, map_x + side, ya, map_x + side + border_w, yb);
    }
    // Corner anchor squares & double neatline rules.
    set_ink (dl, map_ink, solid);
    box (dl, map_x - border_w, map_y - border_w, map_x, map_y);
    box (dl, map_x + side, map_y - border_w, map_x + side + border_w, map_y);
    box (dl, map_x - border_w, map_y + side, map_x, map_y + side + border_w);
    box (dl,
         map_x + side,
         map_y + side,
         map_x + side + border_w,
         map_y + side + border_w);
    const auto frame_rect =
      [&] (points_t x0, points_t y0, points_t x1, points_t y1, points_t w) {
        line (dl, x0, y0, x1, y0, w);
        line (dl, x1, y0, x1, y1, w);
        line (dl, x1, y1, x0, y1, w);
        line (dl, x0, y1, x0, y0, w);
      };
    frame_rect (map_x, map_y, map_x + side, map_y + side, neat);
    frame_rect (map_x - border_w,
                map_y - border_w,
                map_x + side + border_w,
                map_y + side + border_w,
                neat);

    const TextStyle figure = style (8.6f * u::pt, map_ink);
    const points_t outer_tick = 2.6f * u::pt;
    const int first_kx =
      static_cast<int> (std::ceil (
        ratio (west / (static_cast<float> (tick_step_km) * kilometre)))) *
      tick_step_km;
    for (int k = first_kx;
         static_cast<float> (k) * 1000.0f * u::m <= west + span;
         k += tick_step_km) {
      const points_t x =
        map_x + (static_cast<float> (k) * 1000.0f * u::m - west) * scale;
      if (x < map_x + 8.0f * u::pt || x > map_x + side - 8.0f * u::pt)
        continue;
      line (dl, x, map_y - border_w - outer_tick, x, map_y - border_w, hair);
      line (dl,
            x,
            map_y + side + border_w,
            x,
            map_y + side + border_w + outer_tick,
            hair);
      if (font)
        font->draw (text,
                    points_value (x),
                    points_value (map_y - border_w - 5.2f * u::pt),
                    grid_figure_words (k, across_km),
                    figure,
                    TextAlign::Center);
    }
    const int first_kz =
      static_cast<int> (std::ceil (
        ratio (north / (static_cast<float> (tick_step_km) * kilometre)))) *
      tick_step_km;
    for (int k = first_kz;
         static_cast<float> (k) * 1000.0f * u::m <= north + span_z;
         k += tick_step_km) {
      const points_t y =
        map_y + (static_cast<float> (k) * 1000.0f * u::m - north) * scale;
      if (y < map_y + 8.0f * u::pt || y > map_y + side - 8.0f * u::pt)
        continue;
      line (dl, map_x - border_w - outer_tick, y, map_x - border_w, y, hair);
      line (dl,
            map_x + side + border_w,
            y,
            map_x + side + border_w + outer_tick,
            y,
            hair);
      if (font) {
        const std::string num = grid_figure_words (k, down_km);
        font->draw (text,
                    points_value (map_x - border_w - 5.2f * u::pt),
                    points_value (y + 3.0f * u::pt),
                    num,
                    figure,
                    TextAlign::Right);
        font->draw (text,
                    points_value (map_x + side + border_w + 5.2f * u::pt),
                    points_value (y + 3.0f * u::pt),
                    num,
                    figure,
                    TextAlign::Left);
      }
    }

    // Prominent, well-spaced summits: `m_sheet.summits` is sorted
    // highest-first, so enforcing screen-space separation keeps continental
    // maps regal and automatically reveals regional crags as you zoom in.
    struct Top {
      points_t x, y;
      std::string words;
    };
    std::vector<Top> tops;
    const points_t min_top_sep =
      span > 20000.0f * u::m ? 46.0f * u::pt : 34.0f * u::pt;
    const terrain::ElevationChange min_top_elev =
      span > 20000.0f * u::m && m_sheet.highest_above_sea > 300.0f * u::m
        ? 0.14f * m_sheet.highest_above_sea
        : 0.0f * u::m;
    const std::size_t max_tops = span > 20000.0f * u::m ? 28u : 36u;
    for (const ReliefMap::Summit& top : m_sheet.summits) {
      if (tops.size () >= max_tops || top.above_sea < min_top_elev)
        break;
      points_t x, y;
      if (!place (
            top.position.point_for (terrain::torus_plan_origin, m_sheet.period),
            x,
            y) ||
          x < map_x + 12.0f * u::pt || x > map_x + side - 36.0f * u::pt ||
          y < map_y + 12.0f * u::pt || y > map_y + side - 10.0f * u::pt)
        continue;
      const bool too_close = std::ranges::any_of (tops, [&] (const Top& other) {
        return hypot (x - other.x, y - other.y) < min_top_sep;
      });
      if (too_close)
        continue;
      const points_t tr = 3.2f * u::pt;
      set_ink (dl, map_paper, 0.85f * opacity[one]);
      disc (dl, x, y, 3.2f * u::pt);
      set_ink (dl, height_ink, solid);
      line (dl, x, y - tr, x - 0.87f * tr, y + 0.55f * tr, 0.90f * u::pt);
      line (dl,
            x - 0.87f * tr,
            y + 0.55f * tr,
            x + 0.87f * tr,
            y + 0.55f * tr,
            0.90f * u::pt);
      line (dl, x + 0.87f * tr, y + 0.55f * tr, x, y - tr, 0.90f * u::pt);
      disc (dl, x, y + 0.1f * u::pt, 0.95f * u::pt);
      const int metres = static_cast<int> (
        std::lround (top.above_sea.numerical_value_in (u::m)));
      tops.push_back ({ x, y, std::to_string (metres) });
    }

    // What is on the sheet, the most important drawn last so that nothing
    // covers it. Bus stops appear only when zoomed in (span <= 6 km) so
    // continental maps stay calm and legible; idle depot machines collapse on
    // wide views.
    const bool show_stops = span <= 6000.0f * u::m;
    const bool show_bus_names = span <= 5000.0f * u::m;
    const bool show_depot_dots = span <= 4000.0f * u::m;
    struct Placed {
      points_t x, y;
      const Mark* mark;
    };
    std::vector<Placed> placed;
    for (const Mark& mark : marks) {
      if (!show_depot_dots && mark.at_depot)
        continue;
      if (!show_stops && mark.kind == Mark::Kind::BusStop)
        continue;
      if (mark.kind == Mark::Kind::RoutePlace && mark.max_span > 0.0f * u::m &&
          span > mark.max_span)
        continue;
      points_t x, y;
      if (place (terrain::plan (mark.position), x, y))
        placed.push_back ({ x, y, &mark });
    }
    std::ranges::stable_sort (placed, std::greater<> {}, [] (const Placed& p) {
      return rank (*p.mark);
    });
    const points_t symbol_half = 6.8f * u::pt;
    const scale_factor_t base_scale =
      (near ? 0.95f : 0.86f) * scale_factor[one];
    std::vector<Box> symbols;
    for (const Placed& p : placed) {
      const scale_factor_t s =
        p.mark->at_depot ? 0.62f * scale_factor[one]
                         : (p.mark->kind == Mark::Kind::Bus && !show_bus_names
                              ? 0.72f * scale_factor[one]
                              : base_scale);
      symbol (dl, *p.mark, p.x, p.y, s);
      const points_t half = p.mark->at_depot ? 3.5f * u::pt : symbol_half;
      symbols.push_back ({ p.x - half, p.y - half, p.x + half, p.y + half });
    }
    if (!font) {
      dl.state (render::DrawState ());
      dl.lit (true);
      dl.fogged (true);
      dl.color (1, 1, 1, 1);
      return;
    }

    // Names. Marks whose symbols run together at this scale share one compact
    // label listing them (capped to keep the terrain clear).
    std::vector<std::vector<std::size_t>> groups;
    {
      std::vector<std::size_t> of (placed.size ());
      for (std::size_t i = 0; i < placed.size (); ++i)
        of[i] = i;
      const auto root = [&] (std::size_t i) {
        while (of[i] != i)
          i = of[i] = of[of[i]];
        return i;
      };
      // Stops and moving buses are named only when zoomed in; depot-parked
      // machines stay clean dots (hover reveals any machine's name).
      const auto named = [show_stops, show_bus_names] (const Mark& mark) {
        if (!mark.name[0] || mark.at_depot)
          return false;
        if (mark.kind == Mark::Kind::BusStop && !show_stops)
          return false;
        if (mark.kind == Mark::Kind::Bus && !show_bus_names)
          return false;
        return true;
      };
      // A town, a stop and the pin placed by a sign can all carry the
      // same name. Keep the highest ranked label and all three symbols.
      std::vector<bool> printed (placed.size (), false);
      for (std::size_t i = 0; i < placed.size (); ++i) {
        const auto& a = *placed[i].mark;
        if (!named (a))
          continue;
        for (std::size_t j = i + 1; j < placed.size (); ++j) {
          const auto& b = *placed[j].mark;
          if (!named (b))
            continue;
          const auto gap =
            hypot (placed[i].x - placed[j].x, placed[i].y - placed[j].y);
          if (gap < 57.f * u::pt &&
              (b.kind == Mark::Kind::Waypoint ||
               a.kind == Mark::Kind::BusStop ||
               a.kind == Mark::Kind::RoutePlace) &&
              std::string_view (a.name) == b.name) {
            printed[i] = true;
            break;
          }
          if (gap < 13.f * u::pt)
            of[root (j)] = root (i);
        }
      }
      std::vector<std::size_t> slot (placed.size (), SIZE_MAX);
      for (std::size_t i = placed.size (); i-- > 0;) {
        if (printed[i] || !named (*placed[i].mark))
          continue;
        std::size_t& g = slot[root (i)];
        if (g == SIZE_MAX) {
          g = groups.size ();
          groups.emplace_back ();
        }
        groups[g].push_back (i);
      }
    }

    const auto words_of = [&] (const Mark& mark) {
      if (mark.kind == Mark::Kind::Waypoint)
        return style (10.0f * u::pt, compass_north, 0.04f * proportion[one]);
      if (mark.kind == Mark::Kind::RoutePlace)
        return style (9.8f * u::pt, mark.colour, 0.045f * proportion[one]);
      return mark.named ()
               ? style (10.5f * u::pt,
                        mark.place == terrain::RoadPlace::Kind::Sanctuary
                          ? mark.colour
                          : hydro_ink,
                        (mark.place == terrain::RoadPlace::Kind::Sanctuary
                           ? 0.08f
                           : 0.05f) *
                          proportion[one])
               : style (9.6f * u::pt, map_ink, 0.02f * proportion[one]);
    };
    const auto meets = [] (const Box& a, const Box& b) {
      return a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3];
    };
    const points_t inset = 4.0f * u::pt;
    const Box sheet {
      map_x + inset, map_y + inset, map_x + side - inset, map_y + side - inset
    };
    const points_t edge = 1.5f * u::pt;
    constexpr std::size_t max_group_lines = 5;
    const float nowhere = 1e9f;
    std::vector<Box> set;
    for (const auto& group : groups) {
      const bool clipped = group.size () > max_group_lines;
      const std::size_t shown = clipped ? max_group_lines : group.size ();
      const std::size_t extra = clipped ? group.size () - shown : 0;
      const std::string extra_words =
        clipped ? "+ " + std::to_string (extra) + " more" : std::string ();
      const TextStyle extra_style = style (8.6f * u::pt, muted_ink);
      const bool list = group.size () > 1;
      const points_t line_height = 12.0f * u::pt;
      const points_t indent = list ? 11.5f * u::pt : 0.0f * u::pt;
      points_t w = 0.0f * u::pt;
      for (std::size_t idx = 0; idx < shown; ++idx) {
        const std::size_t i = group[idx];
        w = std::max (
          w,
          font->measure (placed[i].mark->name, words_of (*placed[i].mark)) *
            u::pt);
      }
      if (clipped)
        w = std::max (w, font->measure (extra_words, extra_style) * u::pt);
      w += indent;
      const std::size_t line_count = shown + (clipped ? 1u : 0u);
      const points_t h =
        line_height * static_cast<float> (line_count) - 1.0f * u::pt;
      const points_t far = 1e9f * u::pt;
      const points_t reach = 5.5f * u::pt;
      Box around { far, far, -far, -far };
      for (std::size_t i : group)
        around = { std::min (around[0], placed[i].x - reach),
                   std::min (around[1], placed[i].y - reach),
                   std::max (around[2], placed[i].x + reach),
                   std::max (around[3], placed[i].y + reach) };
      const points_t cx = 0.5f * (around[0] + around[2]);
      const points_t cy = 0.5f * (around[1] + around[3]);

      float cost = nowhere;
      Box best {};
      int ring_used = 0;
      for (int ring = 0; ring < 4; ++ring) {
        const points_t d =
          4.0f * u::pt + 16.0f * static_cast<float> (ring) * u::pt;
        const points_t c = 0.72f * d + 1.0f * u::pt;
        const std::array<std::pair<points_t, points_t>, 8> corners { {
          { around[2] + d, cy - 0.5f * h },
          { around[0] - d - w, cy - 0.5f * h },
          { around[2] + c, around[1] - c - h },
          { around[2] + c, around[3] + c },
          { around[0] - c - w, around[1] - c - h },
          { around[0] - c - w, around[3] + c },
          { cx - 0.5f * w, around[1] - d - h },
          { cx - 0.5f * w, around[3] + d },
        } };
        for (std::size_t k = 0; k < corners.size (); ++k) {
          const auto [left, top] = corners[k];
          const Box box {
            left - edge, top - edge, left + w + edge, top + h + edge
          };
          if (box[0] < sheet[0] || box[2] > sheet[2] || box[1] < sheet[1] ||
              box[3] > sheet[3])
            continue;
          float here = 24.0f * ring + 2.0f * k;
          for (std::size_t s = 0; s < symbols.size (); ++s)
            if (std::ranges::find (group, s) == group.end () &&
                meets (box, symbols[s]))
              here += 400.0f;
          for (const Box& other : set)
            if (meets (box, other))
              here += 1000.0f;
          for (const Top& top : tops)
            if (meets (box,
                       { top.x - 4.0f * u::pt,
                         top.y - 4.0f * u::pt,
                         top.x + 26.0f * u::pt,
                         top.y + 6.0f * u::pt }))
              here += 35.0f;
          if (here < cost) {
            cost = here;
            best = box;
            ring_used = ring;
          }
        }
      }
      // Strictly avoid drawing any label over another placed label.
      if (cost >= nowhere || cost >= 1000.0f)
        continue;
      set.push_back (best);

      if (ring_used > 0) {
        const points_t lx = std::clamp (cx, best[0], best[2]);
        const points_t ly = std::clamp (cy, best[1], best[3]);
        const points_t dx = lx - cx, dy = ly - cy;
        const points_t n = std::max (1e-3f * u::pt, hypot (dx, dy));
        const points_t r =
          0.5f * std::max (around[2] - around[0], around[3] - around[1]) +
          1.5f * u::pt;
        set_ink (dl, map_paper, 0.88f * opacity[one]);
        line (dl, cx + dx / n * r, cy + dy / n * r, lx, ly, 2.2f * u::pt);
        set_ink (dl, map_ink, 0.78f * opacity[one]);
        line (dl, cx + dx / n * r, cy + dy / n * r, lx, ly, 0.75f * u::pt);
      }
      const bool right = best[2] <= around[0] + 0.5f * u::pt;
      points_t baseline = best[1] + edge + 8.6f * u::pt;
      for (std::size_t idx = 0; idx < shown; ++idx) {
        const std::size_t i = group[idx];
        const Mark& mark = *placed[i].mark;
        const TextStyle words = words_of (mark);
        if (mark.kind == Mark::Kind::Waypoint && m_route) {
          // A destination can sit right on blue water or on a contour.
          // Keep the paper behind this one name, within its label box.
          const auto w = font->measure (mark.name, words) * u::pt;
          const auto x =
            right ? best[2] - edge - indent - w : best[0] + edge + indent;
          set_ink (dl, map_paper, .96f * opacity[one]);
          box (dl,
               x - edge,
               baseline - 9.5f * u::pt,
               x + w + edge,
               baseline + 2.4f * u::pt);
        }
        if (list)
          symbol (dl,
                  mark,
                  right ? best[2] - 5.2f * u::pt : best[0] + 5.2f * u::pt,
                  baseline - 3.3f * u::pt,
                  0.58f * scale_factor[one]);
        if (right)
          label (text,
                 *font,
                 best[2] - edge - indent,
                 baseline,
                 mark.name,
                 words,
                 TextAlign::Right);
        else
          label (
            text, *font, best[0] + edge + indent, baseline, mark.name, words);
        baseline += line_height;
      }
      if (clipped) {
        if (right)
          label (text,
                 *font,
                 best[2] - edge - indent,
                 baseline,
                 extra_words,
                 extra_style,
                 TextAlign::Right);
        else
          label (text,
                 *font,
                 best[0] + edge + indent,
                 baseline,
                 extra_words,
                 extra_style);
      }
    }

    // Summit heights, strictly non-overlapping with place names, symbols, and
    // each other.
    const TextStyle top_style = style (9.2f * u::pt, height_ink);
    for (const Top& top : tops) {
      const points_t tw = font->measure (top.words, top_style) * u::pt;
      const Box box { top.x + 3.5f * u::pt,
                      top.y - 6.0f * u::pt,
                      top.x + 6.0f * u::pt + tw,
                      top.y + 4.5f * u::pt };
      if (box[2] > sheet[2] ||
          std::ranges::any_of (set,
                               [&] (const Box& b) { return meets (box, b); }) ||
          std::ranges::any_of (symbols,
                               [&] (const Box& b) { return meets (box, b); }))
        continue;
      set.push_back (box);
      label (text,
             *font,
             top.x + 4.8f * u::pt,
             top.y + 3.0f * u::pt,
             top.words,
             top_style);
    }

    // Inline index-contour elevation numerals on zoomed topographic sheets.
    if (!contour_labels.empty ()) {
      const TextStyle cl_land =
        style (7.8f * u::pt, DisplayColor (0.435f, 0.275f, 0.160f));
      const TextStyle cl_snow =
        style (7.8f * u::pt, DisplayColor (0.230f, 0.485f, 0.755f));
      std::vector<std::pair<points_t, points_t>> placed_cl;
      for (const ContourLabel& cl : contour_labels) {
        if (placed_cl.size () >= 18)
          break;
        points_t x {}, y {};
        if (!place (cl.position.point_for (terrain::torus_plan_origin,
                                           m_sheet.period),
                    x,
                    y))
          continue;
        if (x < map_x + 24.0f * u::pt || x > map_x + side - 24.0f * u::pt ||
            y < map_y + 18.0f * u::pt || y > map_y + side - 18.0f * u::pt)
          continue;
        const bool crowded =
          std::ranges::any_of (placed_cl, [&] (const auto& p) {
            return hypot (x - p.first, y - p.second) < 76.0f * u::pt;
          });
        if (crowded)
          continue;
        const std::string words = std::to_string (cl.metres);
        const TextStyle& st = cl.on_snow ? cl_snow : cl_land;
        const points_t tw = font->measure (words, st) * u::pt;
        const Box box { x - 0.5f * tw - 3.0f * u::pt,
                        y - 6.0f * u::pt,
                        x + 0.5f * tw + 3.0f * u::pt,
                        y + 5.0f * u::pt };
        if (std::ranges::any_of (
              set, [&] (const Box& b) { return meets (box, b); }) ||
            std::ranges::any_of (symbols,
                                 [&] (const Box& b) { return meets (box, b); }))
          continue;
        set.push_back (box);
        placed_cl.emplace_back (x, y);
        label (text, *font, x, y + 2.8f * u::pt, words, st, TextAlign::Center);
      }
    }

    const auto compact = lay->footer < 50.f * u::pt;
    if (search) {
      const auto match = search->find (marks);
      std::string result =
        search->query.empty () ? "Type a destination" : "No match";
      if (match) {
        const auto at = terrain::plan (match->mark.position);
        const auto distance =
          length (terrain::torus_offset (*middle, at, m_sheet.period));
        result = std::to_string (match->number) + " / " +
                 std::to_string (match->count) + "     " + match->mark.name +
                 "   ·   " + distance_words (distance);
        points_t x, y;
        if (place (at, x, y)) {
          set_ink (dl, map_paper, solid);
          disc (dl, x, y, 8.0f * u::pt);
          set_ink (dl, compass_north, solid);
          disc (dl, x, y, 6.0f * u::pt);
          set_ink (dl, map_paper, solid);
          disc (dl, x, y, 2.5f * u::pt);
        }
      }
      const auto row = [&] (points_t y, std::string words, TextStyle face) {
        while (!words.empty () && font->measure (words, face) * u::pt > side)
          erase_letter (words);
        font->draw (text,
                    points_value (map_x),
                    points_value (map_y + side + y),
                    words,
                    face);
      };
      const auto field = style ((compact ? 10.f : 13.f) * u::pt, map_ink);
      std::string input = "Find   " + search->query + "|";
      while (font->measure (input, field) * u::pt > side) {
        input.erase (0, 1);
        while (!input.empty () && (input.front () & 0xc0) == 0x80)
          input.erase (0, 1);
      }
      row ((compact ? 15.f : 18.f) * u::pt, input, field);
      row ((compact ? 26.f : 33.f) * u::pt,
           result,
           style ((compact ? 9.2f : 12.f) * u::pt, compass_north));
      row ((compact ? 37.f : 47.f) * u::pt,
           side < 198.f * u::pt ? "Enter go   Tab pin"
           : side < 310.f * u::pt
             ? "Enter go   Tab pin   Up/Down   Esc cancel"
             : "Enter  teleport    Tab  pin    Up/Down  choose    Esc  cancel",
           style ((compact ? 8.2f : 10.f) * u::pt, muted_ink));
      dl.state (render::DrawState ());
      dl.lit (true);
      dl.fogged (true);
      dl.color (1, 1, 1, 1);
      return;
    }

    // On a short sheet the compass shares three lines with the
    // title and scale. Leave room for the coordinate marks above.
    if (side < 365.f * u::pt) {
      const auto room = side - 29.f * u::pt;
      const auto row =
        [&] (points_t y, const std::string& words, TextStyle face) {
          const auto width = font->measure (words, face) * u::pt;
          if (width > room)
            face.size *= scalar_value (room / width);
          font->draw (text,
                      points_value (map_x),
                      points_value (map_y + side + y),
                      words,
                      face);
        };
      row (16.f * u::pt,
           title,
           style (11.4f * u::pt, map_ink, .07f * proportion[one]));
      row (27.f * u::pt,
           "Scale  " + scale_fraction_words (span),
           style (8.5f * u::pt, muted_ink));
      row (38.f * u::pt,
           side < 170.f * u::pt ? "ENTER   Find" : "ENTER   Find destination",
           style (8.5f * u::pt, compass_north));
      draw_compass_rose (dl,
                         text,
                         font,
                         map_x + side - 10.f * u::pt,
                         map_y + side + 27.f * u::pt,
                         8.3f * u::pt);
    } else {
      // Checkerboard surveyor's scale bar + representative fraction.
      const meters_t nice[] = { 50.0f * u::m,   100.0f * u::m,  200.0f * u::m,
                                250.0f * u::m,  500.0f * u::m,  1000.0f * u::m,
                                2000.0f * u::m, 5000.0f * u::m, 10000.0f * u::m,
                                20000.0f * u::m };
      meters_t unit = nice[0];
      for (const meters_t candidate : nice)
        if (2.0f * candidate <= 0.27f * span)
          unit = candidate;
      const points_t rose_x = map_x + side - 18.0f * u::pt;
      const points_t rose_y = map_y + side + 33.5f * u::pt;
      const points_t bar_right = map_x + side - 66.0f * u::pt;
      const points_t bar_left = bar_right - 2.0f * unit * scale;
      const points_t bar_mid = bar_left + unit * scale;
      const points_t bar_q = bar_left + 0.5f * unit * scale;
      const points_t bar_y = map_y + side + 25.0f * u::pt;
      const points_t bar_h = 4.4f * u::pt;
      const points_t bar_half_y = bar_y + 0.5f * bar_h;
      const points_t bar_edge = 0.75f * u::pt;

      const points_t title_y = map_y + side + 20.5f * u::pt;
      const points_t sub_y = map_y + side + 34.0f * u::pt;
      const points_t leg_y = map_y + side + 47.0f * u::pt;
      // Reserve the entire scale, even at intermediate zooms and
      // when the world seed takes ten digits to print.
      const auto available = bar_left - map_x - 17.f * u::pt;
      auto title_style = style (13.6f * u::pt, map_ink, .13f * proportion[one]);
      auto title_w = font->measure (title, title_style) * u::pt;
      if (title_w > available) {
        title_style.size *= scalar_value (available / title_w);
        title_w = available;
      }
      font->draw (
        text, points_value (map_x), points_value (title_y), title, title_style);
      const std::string hint = "ENTER   Find destination";
      const auto key_face = style (10.5f * u::pt, compass_north);
      const bool wide =
        title_w + 10.f * u::pt + font->measure (hint, key_face) * u::pt <=
        available;
      if (wide)
        font->draw (text,
                    points_value (map_x + title_w + 10.0f * u::pt),
                    points_value (title_y - 1.0f * u::pt),
                    hint,
                    key_face);

      const terrain::ElevationChange shown_interval =
        MapContourCache::interval_for_span (span, m_sheet.highest_above_sea);
      const std::string size_words =
        distance_words (period_x) == distance_words (period_z)
          ? std::to_string (across_km) + " × " + distance_words (period_z)
          : distance_words (period_x) + " × " + distance_words (period_z);
      const auto interval =
        static_cast<int> (shown_interval.numerical_value_in (u::m));
      const auto detail_style =
        style (8.7f * u::pt, wide ? muted_ink : compass_north);
      std::string details =
        wide ? size_words + "  ·  contours " + std::to_string (interval) + " m"
             : hint;
      if (wide) {
        for (const auto* key :
             { "scroll zoom", "drag pan", "right-click teleport" }) {
          auto next = details + "  ·  " + key;
          if (font->measure (next, detail_style) * u::pt <= available)
            details = std::move (next);
        }
      }
      font->draw (text,
                  points_value (map_x),
                  points_value (sub_y),
                  details,
                  detail_style);

      // Compact horizontal map key in the lower-left footer margin.
      if (available > 221.f * u::pt) {
        points_t kx = map_x;
        const points_t ky = leg_y - 2.6f * u::pt;
        const TextStyle key_style = style (8.0f * u::pt, muted_ink);
        const auto advance_key = [&] (const char* name) {
          font->draw (
            text, points_value (kx), points_value (leg_y), name, key_style);
          kx += font->measure (name, key_style) * u::pt + 12.0f * u::pt;
        };
        // Highway swatch.
        set_ink (dl, DisplayColor (0.360f, 0.140f, 0.100f), solid);
        line (dl, kx, ky, kx + 14.0f * u::pt, ky, 3.6f * u::pt);
        set_ink (dl, DisplayColor (0.900f, 0.340f, 0.200f), solid);
        line (dl, kx + 0.5f * u::pt, ky, kx + 13.5f * u::pt, ky, 2.2f * u::pt);
        kx += 18.0f * u::pt;
        advance_key ("Highway");
        // Road swatch.
        set_ink (dl, DisplayColor (0.235f, 0.195f, 0.160f), solid);
        line (dl, kx, ky, kx + 14.0f * u::pt, ky, 3.0f * u::pt);
        set_ink (dl, DisplayColor (0.985f, 0.885f, 0.615f), solid);
        line (dl, kx + 0.5f * u::pt, ky, kx + 13.5f * u::pt, ky, 1.8f * u::pt);
        kx += 18.0f * u::pt;
        advance_key ("Road");
        // Forest track swatch.
        set_ink (dl, DisplayColor (0.360f, 0.320f, 0.240f), solid);
        line (dl, kx, ky, kx + 12.0f * u::pt, ky, 2.0f * u::pt);
        set_ink (dl, DisplayColor (0.760f, 0.720f, 0.550f), solid);
        line (dl, kx + 0.5f * u::pt, ky, kx + 11.5f * u::pt, ky, 1.1f * u::pt);
        kx += 16.0f * u::pt;
        advance_key ("Track");
        // Trail swatch.
        set_ink (dl, DisplayColor (0.825f, 0.140f, 0.115f), solid);
        line (dl, kx, ky, kx + 4.5f * u::pt, ky, 1.5f * u::pt);
        line (dl, kx + 7.5f * u::pt, ky, kx + 12.0f * u::pt, ky, 1.5f * u::pt);
        kx += 16.0f * u::pt;
        advance_key ("Trail");
        // River swatch.
        set_ink (dl, DisplayColor (0.150f, 0.495f, 0.835f), solid);
        line (dl, kx, ky, kx + 12.0f * u::pt, ky, 1.6f * u::pt);
        kx += 16.0f * u::pt;
        advance_key ("River");
        if (kx + 105.f * u::pt <= map_x + available) {
          // Building swatch.
          set_ink (dl, DisplayColor (0.535f, 0.185f, 0.135f), solid);
          box (dl, kx, ky - 2.2f * u::pt, kx + 5.8f * u::pt, ky + 2.2f * u::pt);
          kx += 9.5f * u::pt;
          advance_key ("Building");
          // Peak sanctuary swatch.
          const points_t sx = kx + 3.0f * u::pt;
          set_ink (dl, DisplayColor (0.605f, 0.120f, 0.160f), solid);
          line (dl,
                sx,
                ky - 3.0f * u::pt,
                sx - 2.8f * u::pt,
                ky + 2.2f * u::pt,
                1.0f * u::pt);
          line (dl,
                sx - 2.8f * u::pt,
                ky + 2.2f * u::pt,
                sx + 2.8f * u::pt,
                ky + 2.2f * u::pt,
                1.0f * u::pt);
          line (dl,
                sx + 2.8f * u::pt,
                ky + 2.2f * u::pt,
                sx,
                ky - 3.0f * u::pt,
                1.0f * u::pt);
          kx += 9.5f * u::pt;
          advance_key ("Peak");
        }
      }

      font->draw (text,
                  points_value (0.5f * (bar_left + bar_right)),
                  points_value (bar_y - 5.2f * u::pt),
                  "Scale  " + scale_fraction_words (span),
                  style (8.3f * u::pt, muted_ink, 0.04f * proportion[one]),
                  TextAlign::Center);

      set_ink (dl, map_ink, solid);
      box (dl,
           bar_left - bar_edge,
           bar_y - bar_edge,
           bar_right + bar_edge,
           bar_y + bar_h + bar_edge);
      set_ink (dl, map_paper, solid);
      box (dl, bar_left, bar_y, bar_right, bar_y + bar_h);
      set_ink (dl, map_ink, solid);
      box (dl, bar_left, bar_y, bar_q, bar_half_y);
      box (dl, bar_q, bar_half_y, bar_mid, bar_y + bar_h);
      box (dl, bar_mid, bar_y, bar_right, bar_half_y);
      const TextStyle scale_figure = style (8.6f * u::pt, map_ink);
      font->draw (text,
                  points_value (bar_left),
                  points_value (bar_y + bar_h + 11.5f * u::pt),
                  "0",
                  scale_figure,
                  TextAlign::Center);
      font->draw (text,
                  points_value (bar_mid),
                  points_value (bar_y + bar_h + 11.5f * u::pt),
                  distance_words (unit),
                  scale_figure,
                  TextAlign::Center);
      font->draw (text,
                  points_value (bar_right),
                  points_value (bar_y + bar_h + 11.5f * u::pt),
                  distance_words (2.0f * unit),
                  scale_figure,
                  TextAlign::Center);

      // Engraved 8-point compass rose on the right.
      draw_compass_rose (dl, text, font, rose_x, rose_y, 11.5f * u::pt);
    }

    // Delicate cartographic target crosshair + archival parchment readout pill
    // under the pointer when actively hovering inside the neatline.
    if (hover && hover->x >= map_x && hover->x <= map_x + side &&
        hover->y >= map_y && hover->y <= map_y + side) {
      const points_t hx = hover->x;
      const points_t hy = hover->y;
      const points_t gap = 4.5f * u::pt;
      const points_t arm = 11.5f * u::pt;
      const DisplayColor target_ink (0.72f, 0.14f, 0.11f);
      set_ink (dl, map_paper, 0.88f * opacity[one]);
      line (dl, hx - arm, hy, hx - gap, hy, 2.4f * u::pt);
      line (dl, hx + gap, hy, hx + arm, hy, 2.4f * u::pt);
      line (dl, hx, hy - arm, hx, hy - gap, 2.4f * u::pt);
      line (dl, hx, hy + gap, hx, hy + arm, 2.4f * u::pt);
      set_ink (dl, target_ink, 0.95f * opacity[one]);
      line (dl, hx - arm, hy, hx - gap, hy, 1.05f * u::pt);
      line (dl, hx + gap, hy, hx + arm, hy, 1.05f * u::pt);
      line (dl, hx, hy - arm, hx, hy - gap, 1.05f * u::pt);
      line (dl, hx, hy + gap, hx, hy + arm, 1.05f * u::pt);
      disc (dl, hx, hy, 1.5f * u::pt);
      if (font && !hover->note.empty ()) {
        const TextStyle pill_style = style (9.2f * u::pt, map_ink);
        const points_t tw = font->measure (hover->note, pill_style) * u::pt;
        const points_t pad_x = 7.0f * u::pt;
        const points_t pill_h = 18.0f * u::pt;
        const points_t pill_w = tw + 2.0f * pad_x;
        const bool flip_left =
          hx + 14.0f * u::pt + pill_w > map_x + side - 6.0f * u::pt;
        const points_t px0 = flip_left ? std::max (map_x + 6.0f * u::pt,
                                                   hx - 12.0f * u::pt - pill_w)
                                       : hx + 12.0f * u::pt;
        const points_t py0 = hy < map_y + 28.0f * u::pt
                               ? hy + 10.0f * u::pt
                               : hy - pill_h - 8.0f * u::pt;
        set_ink (dl, map_ink, 0.22f * opacity[one]);
        box (dl,
             px0 + 1.5f * u::pt,
             py0 + 2.0f * u::pt,
             px0 + pill_w + 1.5f * u::pt,
             py0 + pill_h + 2.0f * u::pt);
        set_ink (dl, map_paper, 0.95f * opacity[one]);
        box (dl, px0, py0, px0 + pill_w, py0 + pill_h);
        set_ink (dl, paper_trim, 0.90f * opacity[one]);
        frame_rect (px0, py0, px0 + pill_w, py0 + pill_h, 0.75f * u::pt);
        font->draw (text,
                    points_value (px0 + pad_x),
                    points_value (py0 + 12.4f * u::pt),
                    hover->note,
                    pill_style,
                    TextAlign::Left);
      }
    }

    dl.state (render::DrawState ());
    dl.lit (true);
    dl.fogged (true);
    dl.color (1, 1, 1, 1);
  }

  void MapSheet::draw (render::DrawList& dl,
                       render::TextList& text,
                       const render::Font* font,
                       std::span<const Mark> marks,
                       const std::string& title,
                       points_t width,
                       points_t height,
                       const std::optional<Hover>& hover) const {
    if (!draw_base (dl, marks, width, height))
      return;
    draw_overlay (dl, text, font, marks, {}, title, width, height, hover);
  }
}
