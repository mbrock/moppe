#include <moppe/game/directions.hh>
#include <moppe/game/map_grid.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/gfx/signal.hh>

#include <moppe/render/renderer.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <numbers>
#include <ranges>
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

    std::string
    grid_figure_words (meters_t place, meters_t period, meters_t step) {
      const auto lap = std::max (1L, std::lround (meters_value (period)));
      const auto m = (std::lround (meters_value (place)) % lap + lap) % lap;
      std::string result = std::to_string (m / 1000);
      if (lap >= 10000 && result.size () < 2)
        result = "0" + result;
      if (step < 1000.f * u::m) {
        result += '.';
        result += char ('0' + m / 100 % 10);
        if (std::lround (meters_value (step)) % 100 != 0)
          result += char ('0' + m / 10 % 10);
      }
      return result;
    }

    // A soft pass centred on a stroke leaves the map visible right up
    // to the letter, especially on a dense display. Overprint the paper
    // on all four sides in *points* and set the sharp ink just once.
    void label (render::TextList& text,
                const render::Font& font,
                points_t x,
                points_t y,
                std::string_view words,
                const TextStyle& set,
                TextAlign align = TextAlign::Left) {
      if (align != TextAlign::Left)
        x -= font.measure (words, set) * u::pt *
             (align == TextAlign::Right ? 1.f : .5f);
      auto paper = set;
      paper.red = 1.f;
      paper.green = .985f;
      paper.blue = .942f;
      paper.softness = 1.8f;
      paper.alpha = .94f;
      constexpr auto halo = 1.f * u::pt;
      const auto lay = [&] (points_t left, points_t base, const TextStyle& s) {
        font.draw (text, points_value (left), points_value (base), words, s);
      };
      lay (x - halo, y, paper);
      lay (x + halo, y, paper);
      lay (x, y - halo, paper);
      lay (x, y + halo, paper);
      lay (x, y, set);
    }

    using Box = std::array<points_t, 4>; // left, top, right, bottom
    using Mark = MapSheet::Mark;

    // Give permanent names precedence over the fleet. A passing bus
    // should never dislodge a village or a mountain from the map.
    int rank (const Mark& mark) {
      switch (mark.kind) {
      case Mark::Kind::Walker:
        return 0;
      case Mark::Kind::Waypoint:
        return 1;
      case Mark::Kind::Companion:
      case Mark::Kind::Wildfire:
      case Mark::Kind::Sauna:
      case Mark::Kind::Music:
      case Mark::Kind::Garden:
      case Mark::Kind::Station:
        return 2;
      case Mark::Kind::Place:
        if (mark.keep_bearing)
          return 2;
        return mark.named () ? 3 : 5;
      case Mark::Kind::RoutePlace:
        return mark.max_span >= 32000.f * u::m ? 3 : 4;
      case Mark::Kind::Camp:
        return mark.keep_bearing ? 2 : 5;
      case Mark::Kind::BusStop:
        return 7;
      case Mark::Kind::Bus:
        return 8;
      default:
        return 6;
      }
    }

    // Keep an unbroken rim of paper around every word. Occupancy uses
    // display points including the halo, independent of the scene scale.
    bool intersects (const Box& a, const Box& b) {
      return a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3];
    }

    Box centered_box (points_t x, points_t y, points_t half) {
      return { x - half, y - half, x + half, y + half };
    }

    struct Lettering {
      Box bounds;
      std::vector<Box> occupied;

      bool contains (const Box& box) const {
        return box[0] >= bounds[0] && box[1] >= bounds[1] &&
               box[2] <= bounds[2] && box[3] <= bounds[3];
      }

      bool clear (const Box& box) const {
        return contains (box) &&
               std::ranges::none_of (
                 occupied, [&] (const Box& b) { return intersects (box, b); });
      }

      // Try the same eight short offsets in a fixed order on every
      // sheet. A name without a clear seat stays available on hover.
      // Never send a word across a valley on a long leader line.
      std::optional<Box> beside (
        points_t x, points_t y, points_t radius, points_t w, points_t h) const {
        for (const auto& [dx, dy] :
             std::array<std::pair<int, int>, 8> { { { 1, 0 },
                                                    { -1, 0 },
                                                    { 1, -1 },
                                                    { -1, -1 },
                                                    { 1, 1 },
                                                    { -1, 1 },
                                                    { 0, -1 },
                                                    { 0, 1 } } }) {
          const auto l = x - .5f * w + dx * (radius + .5f * w);
          const auto t = y - .5f * h + dy * (radius + .5f * h);
          const Box candidate { l, t, l + w, t + h };
          if (clear (candidate))
            return candidate;
        }
        return {};
      }
    };

    // Strength follows the feature. Fleet and service notes use the
    // regular face, settlements and named landmarks the road-sign face.
    struct MapType {
      TextStyle words;
      bool strong;
    };

    MapType type_for (const Mark& mark, bool found, points_t em) {
      using enum Mark::Kind;
      const auto make = [] (points_t size, DisplayColor ink, bool heavy) {
        return MapType {
          style (size, ink, (heavy ? .018f : .006f) * proportion[one]), heavy
        };
      };
      if (found || mark.kind == Waypoint)
        return make (12.7f * em, DisplayColor (.54f, .064f, .046f), true);
      if (mark.kind == Station)
        return make (12.3f * em, map_ink, true);
      if (mark.kind == Wildfire)
        return make (12.2f * em, DisplayColor (.61f, .09f, .02f), true);
      if (mark.kind == Sauna)
        return make (11.4f * em, DisplayColor (.38f, .075f, .028f), true);
      if (mark.kind == Music || mark.kind == Garden)
        return make (11.4f * em, mark.colour, true);
      if (mark.kind == Companion || mark.keep_bearing)
        return make (11.4f * em, map_ink, true);
      if (mark.named ()) {
        if (mark.place == terrain::RoadPlace::Kind::Sanctuary)
          return make (10.6f * em, DisplayColor (.35f, .096f, .10f), true);
        return make (11.2f * em, DisplayColor (.025f, .153f, .26f), true);
      }
      if (mark.kind == RoutePlace) {
        const auto ink = DisplayColor (mark.colour.red * .65f,
                                       mark.colour.green * .65f,
                                       mark.colour.blue * .65f);
        if (mark.max_span >= 32000.f * u::m)
          return make (12.3f * em, ink, true);
        if (mark.max_span >= 16000.f * u::m)
          return make (10.8f * em, ink, true);
        return make (10.4f * em, ink, true);
      }
      if (mark.kind == Camp)
        return make (10.2f * em, DisplayColor (.52f, .116f, .044f), true);
      return make ((mark.kind == Place ? 10.4f : 9.9f) * em, map_ink, false);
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
        set_ink (dl, sheet_white, solid);
        box (dl,
             x - 1.5f * unit,
             y - 1.5f * unit,
             x + 1.5f * unit,
             y + 1.5f * unit);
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
      case Mark::Kind::Wildfire:
      case Mark::Kind::Sauna:
      case Mark::Kind::Music:
      case Mark::Kind::Garden:
        MapSheet::site_symbol (dl, mark.kind, x, y, unit, mark.colour);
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
          // draw_map_structures already put a triangle and dot here.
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

      MapViewTransform camera (const MapReliefCache& terrain) const {
        MapViewTransform view {
          .center = plan_position (west + .5f * span, north + .5f * span_z),
          .period = plan_extent (period_x, period_z),
          .span_x = span,
          .span_z = span_z,
          .screen_cx = map_x + .5f * side,
          .screen_cy = map_y + .5f * side,
          .right_x = scale,
          .down_z = scale,
          .scale = scale,
          .clip = render::CurveClip::rect (points_value (map_x),
                                           points_value (map_y),
                                           points_value (map_x + side),
                                           points_value (map_y + side)),
          .whole_world = !near,
        };
        if (near) {
          const auto close =
            1.f - smoothstep (240.f, 2300.f, meters_value (span));
          view.tilt (.62f * close * inclination[si::radian], terrain.patch);
        }
        return view;
      }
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
      if (view == MapSheet::View::Closed || view == MapSheet::View::Navigator ||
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
      const meters_t min_span = std::min (period_x, 165.f * u::m);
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
    // Load the stronger of the two sign faces just once per sheet,
    // never on each local tile upload or zoom. A renderer without
    // glyph support can still paint and pick a fully working map.
    if (m_texture && !m_names) {
      try {
        m_names = render::Font::load (renderer, "fonts/Geomini-SemiBold.ttf");
      } catch (const std::exception& e) {
        std::cerr << "moppe: map lettering: " << e.what () << '\n';
      }
    }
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
    // Swedish letters remain distinct when typed. A keyboard without
    // them may still use plain A for Å or Ä and O for Ö.
    std::u32string destination_key (std::string_view name) {
      auto key = render::decode_utf8 (name);
      for (auto& c : key) {
        if (c >= 'A' && c <= 'Z')
          c += 'a' - 'A';
        else if (c == U'Å' || c == U'Ä' || c == U'Ö')
          c += U'å' - U'Å';
        else if (c == U'Š')
          c = U'š';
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
    auto key = destination_key (query);
    if (key.starts_with (U"fukush"))
      key.replace (4, 2, U"š");
    // Exact names first, then prefixes, then matches within a name.
    std::array<std::vector<const Mark*>, 3> groups;
    int count = 0;
    for (const auto& mark : marks) {
      if (!mark.name || !*mark.name || mark.kind == Mark::Kind::Walker)
        continue;
      const auto name = destination_key (mark.name);
      const auto match =
        std::ranges::search (name, key, [] (char32_t letter, char32_t typed) {
          return letter == typed ||
                 (typed == 'a' && (letter == U'å' || letter == U'ä')) ||
                 (typed == 's' && letter == U'š') ||
                 (typed == 'o' && letter == U'ö');
        });
      if (!match.empty ()) {
        groups[name.size () == key.size ()       ? 0
               : match.begin () == name.begin () ? 1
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

  void MapSheet::prepare_relief (const map::SurfaceGeometry& surface,
                                 const terrain::WaterView& water,
                                 meters_t sea,
                                 plan_position_t subject) {
    const auto [at, span] = active_region (subject);
    if (span < 2300.f * u::m && span > meters_t {}) {
      const auto prior = m_relief.patch;
      m_relief.update (surface, water, sea, at, span, period ());
      // Reapply a pending gesture once with the exact terrain being
      // drawn. A zoom can change both lens tilt and relief resolution.
      if (m_grab && prior != m_relief.patch)
        align_grab ();
    }
    m_grab.reset ();
  }

  void MapSheet::forget () {
    m_relief = {};
    m_texture.reset ();
    m_names.reset ();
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
    if (wheel_delta != 0.f && std::isfinite (wheel_delta))
      reposition (x, y, {}, {}, width, height, reference, wheel_delta);
  }

  void MapSheet::drag_at (points_t x,
                          points_t y,
                          points_t dx,
                          points_t dy,
                          points_t width,
                          points_t height,
                          const position_t& reference) {
    reposition (x, y, dx, dy, width, height, reference, 0.f);
  }

  void MapSheet::reposition (points_t x,
                             points_t y,
                             points_t dx,
                             points_t dy,
                             points_t width,
                             points_t height,
                             const position_t& reference,
                             float wheel_delta) {
    if (!open () || !std::isfinite (points_value (x - dx)) ||
        !std::isfinite (points_value (y - dy)))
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
    if (!lay || (wheel_delta == 0.f && !lay->near))
      return;
    const auto sx = std::clamp (x, lay->map_x, lay->map_x + lay->side);
    const auto sy = std::clamp (y, lay->map_y, lay->map_y + lay->side);
    const auto anchor = lay->camera (m_relief).pick (sx - dx, sy - dy);
    const float factor = std::pow (.82f, std::clamp (wheel_delta, -6.f, 6.f));
    m_custom_span = std::clamp (
      lay->span * factor, std::min (period_x, 165.f * u::m), period_x);
    if (m_custom_span >= .985f * period_x) {
      show (View::Whole);
      return;
    }
    m_grab = Grab { anchor, sx - lay->map_x, sy - lay->map_y, lay->side };
    align_grab ();
  }

  void MapSheet::align_grab () {
    const auto& g = *m_grab;
    const auto w = x_of (period ()), h = z_of (period ());
    const SheetLayout layout { .side = g.side,
                               .period_x = w,
                               .period_z = h,
                               .span = m_custom_span,
                               .span_z = m_custom_span * (h / w),
                               .scale = g.side / m_custom_span,
                               .near = true };
    auto camera = layout.camera (m_relief);
    camera.center_on (g.at, g.x, g.y);
    const auto at = camera.center;
    m_custom_center =
      plan_position (wrap_mod (x_of (at), w), wrap_mod (z_of (at), h));
    m_has_custom_center = true;
  }

  void MapSheet::set_route (std::shared_ptr<const PostedRoute> route) {
    clear_waypoint ();
    if (route) {
      m_waypoint = route->place;
      m_waypoint_name = route->name;
      m_route = std::move (route);
    }
  }

  void MapSheet::show_route (plan_position_t here) {
    if (m_route)
      show_route (here, *m_route);
  }

  void MapSheet::show_route (plan_position_t here, const PostedRoute& route) {
    if (route.line.points.empty ())
      return;
    const auto period = m_sheet.period;
    const auto w = x_of (period), h = z_of (period);
    if (w <= meters_t {} || h <= meters_t {})
      return;
    // At a seam the nearest copy of the destination is the one at
    // the end of the line, which can be a whole lap from its start.
    const auto& road = route.line.points;
    auto bounds = route.bounds ();
    bounds.include (terrain::nearest_image (here, road.front (), period));
    bounds.include (terrain::nearest_image (route.place, road.back (), period));
    const auto span =
      1.32f * std::max (bounds.right - bounds.left,
                        (bounds.bottom - bounds.top) * scalar_value (w / h));
    focus (bounds.middle (), std::max (span, 500.f * u::m));
  }

  void MapSheet::focus (plan_position_t centre, meters_t span) {
    const auto w = x_of (m_sheet.period), h = z_of (m_sheet.period);
    if (w <= meters_t {} || h <= meters_t {} || span >= .985f * w) {
      show (View::Whole);
      return;
    }
    show (View::Near);
    m_custom_span = std::clamp (span, std::min (w, 165.f * u::m), w);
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
    if (open () && m_custom_span > 0.f * u::m && m_has_custom_center)
      return { m_custom_center, m_custom_span };
    if (m_view == View::Whole)
      return { plan_position (.5f * period_x, .5f * z_of (m_sheet.period)),
               period_x };
    return { subject, default_span };
  }

  meters_t MapSheet::atlas_reach (meters_t span) {
    if (span <= meters_t {})
      return {};
    // Screen size cancels out when unprojecting the corners. A square
    // with unit half-extent uses the same lens as the displayed sheet.
    constexpr auto side = 2.f * u::pt;
    const SheetLayout layout { .side = side,
                               .span = span,
                               .span_z = span,
                               .scale = side / span,
                               .near = true };
    return layout.camera ({}).reach ();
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
    return terrain::nearest_image (
      lay->camera (m_relief).pick (x, y), plan (reference), m_sheet.period);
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
    const auto view = lay->camera (m_relief);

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

    draw_ground (dl, view);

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

    return view;
  }

  namespace {
    void engrave_frame (render::DrawList& dl,
                        render::TextList& text,
                        const render::Font* font,
                        const SheetLayout& layout,
                        const MapViewTransform& camera) {
      const auto map_x = layout.map_x, map_y = layout.map_y;
      const auto side = layout.side;
      const auto period_x = layout.period_x, period_z = layout.period_z;
      // The survey frame shares the plane and interval of the grid inside
      // it. Meridians hit the near and far edge at different eastings on
      // screen, so graduate each edge independently.
      const auto neat = 1.f * u::pt;
      const auto hair = .85f * u::pt;
      const auto border_w = 4.2f * u::pt;
      auto figure = style (8.5f * u::pt, map_ink);
      figure.tabular_figures = true;
      const auto tick = border_w + 2.6f * u::pt;
      const auto baseline = border_w + 5.2f * u::pt;
      auto last_x = map_x;
      auto last_y = map_y;
      map_grid::each_line (
        camera,
        [&] (bool east,
             int i,
             meters_t step,
             const map_grid::Line& a,
             const map_grid::Line& b) {
          const auto period = east ? period_x : period_z;
          const auto name = grid_figure_words (i * step, period, step);
          const auto half =
            font ? .5f * font->measure (name, figure) * u::pt : 4.f * u::pt;
          set_ink (dl, map_ink, .86f * opacity[one]);
          if (east) {
            const auto clamp = [&] (points_t x) {
              return std::clamp (x, map_x, map_x + side);
            };
            const auto far = clamp (a.a.x), near = clamp (a.b.x);
            if ((i & 1) == 0) {
              if (clamp (b.a.x) > far)
                box (dl, far, map_y - border_w, clamp (b.a.x), map_y);
              if (clamp (b.b.x) > near)
                box (dl,
                     near,
                     map_y + side,
                     clamp (b.b.x),
                     map_y + side + border_w);
            }
            if (near > map_x + 4.f * u::pt && near < map_x + side - 4.f * u::pt)
              line (dl,
                    near,
                    map_y + side + border_w,
                    near,
                    map_y + side + tick,
                    hair);
            if (far < last_x + half + 4.f * u::pt ||
                far > map_x + side - half - 4.f * u::pt)
              return;
            line (dl, far, map_y - tick, far, map_y - border_w, hair);
            if (font)
              font->draw (text,
                          points_value (far),
                          points_value (map_y - baseline),
                          name,
                          figure,
                          TextAlign::Center);
            last_x = far + half;
            return;
          }
          const auto y = std::clamp (a.a.y, map_y, map_y + side);
          const auto end = std::clamp (b.a.y, map_y, map_y + side);
          if ((i & 1) == 0 && end > y) {
            box (dl, map_x - border_w, y, map_x, end);
            box (dl, map_x + side, y, map_x + side + border_w, end);
          }
          // Keep full precision at sub-kilometre intervals. Long
          // northings run along the margin like a printed survey sheet.
          const bool rotate =
            step < 1000.f * u::m || 2.f * half > layout.pad - baseline;
          const auto extent = rotate ? half : 4.f * u::pt;
          if (y < last_y + extent + 4.f * u::pt ||
              y > map_y + side - extent - 4.f * u::pt)
            return;
          for (const int d : { -1, 1 }) {
            const auto x = d < 0 ? map_x : map_x + side;
            line (dl, x + d * border_w, y, x + d * tick, y, hair);
            if (!font)
              continue;
            const auto where = points_value (x + d * baseline);
            if (rotate) {
              const auto first = text.quads ().size ();
              font->draw (text, 0, 0, name, figure, TextAlign::Center);
              text.place (Vec3 (where, points_value (y), 0.f),
                          Vec3 (0.f, float (d), 0.f),
                          Vec3 (float (d), 0.f, 0.f),
                          first);
            } else {
              font->draw (text,
                          where,
                          points_value (y + 3.f * u::pt),
                          name,
                          figure,
                          d < 0 ? TextAlign::Right : TextAlign::Left);
            }
          }
          last_y = y + extent;
        });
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
    }

    // Keep the map itself for geography. Readings occupy the margin,
    // where the pointer cannot obscure the feature it is inspecting.
    struct SheetMargin {
      render::DrawList& dl;
      render::TextList& text;
      const render::Font& font;
      const render::Font& strong;
      const SheetLayout& layout;
      const MapViewTransform& camera;

      const points_t map_x = layout.map_x, map_y = layout.map_y;
      const points_t side = layout.side;
      const points_t right = map_x + side;
      const points_t bottom = map_y + side;
      const bool compact = layout.footer < 50.f * u::pt;
      const points_t first = bottom + (compact ? 16.8f : 20.1f) * u::pt;
      const points_t middle_y = bottom + (compact ? 27.5f : 33.9f) * u::pt;
      const points_t last = bottom + (compact ? 38.2f : 47.8f) * u::pt;
      const TextStyle small_ink =
        style ((compact ? 8.6f : 9.6f) * u::pt, muted_ink);

      static points_t line_width (const render::Font& face,
                                  std::string_view words,
                                  const TextStyle& ink) {
        return face.measure (words, ink) * u::pt;
      }
      void write (const render::Font& face,
                  points_t x,
                  points_t y,
                  std::string_view words,
                  const TextStyle& ink,
                  TextAlign align = TextAlign::Left) const {
        face.draw (text, points_value (x), points_value (y), words, ink, align);
      }
      static std::string fit (const render::Font& face,
                              std::string words,
                              const TextStyle& ink,
                              points_t room) {
        if (line_width (face, words, ink) <= room)
          return words;
        const auto limit = room - line_width (face, "…", ink);
        while (!words.empty () && line_width (face, words, ink) > limit)
          erase_letter (words);
        return words.empty () ? std::string {} : words + "…";
      }

      void lookup (
        const MapSheet::Search& search,
        const std::optional<MapSheet::Search::Match>& match,
        const std::optional<terrain::torus_plan_position_t>& middle) const {
        // Keep count and distance aligned as results move.
        const auto field = style ((compact ? 10.3f : 12.5f) * u::pt, map_ink);
        const auto result =
          style ((compact ? 10.4f : 12.3f) * u::pt, compass_north);
        auto number = std::string {};
        auto distance = std::string {};
        if (match) {
          const auto at = terrain::plan (match->mark.position);
          number = std::to_string (match->number) + " / " +
                   std::to_string (match->count);
          if (middle)
            distance = distance_words (
              length (terrain::torus_offset (*middle, at, camera.period)));
        }
        const auto n = line_width (font, number, small_ink);
        const auto prefix = line_width (strong, "Find", field) + 7.f * u::pt;
        write (strong, map_x, first, "Find", field);
        write (font, right, first, number, small_ink, TextAlign::Right);
        auto input = search.query;
        const auto room = side - n - prefix - 9.f * u::pt;
        while (!input.empty () && line_width (font, input, field) > room) {
          input.erase (0, 1);
          while (!input.empty () && (input.front () & 0xc0) == 0x80)
            input.erase (0, 1);
        }
        write (font, map_x + prefix, first, input, field);
        const auto caret =
          map_x + prefix + line_width (font, input, field) + 1.f * u::pt;
        set_ink (dl, compass_north, solid);
        line (dl,
              caret,
              first - .78f * field.size * u::pt,
              caret,
              first + .1f * field.size * u::pt,
              1.15f * u::pt);
        std::string name = match                   ? match->mark.name
                           : search.query.empty () ? "Type a destination"
                                                   : "No match";
        const auto d = line_width (font, distance, small_ink);
        write (strong,
               map_x,
               middle_y,
               fit (strong, name, result, side - d - 7.f * u::pt),
               result);
        write (font, right, middle_y, distance, small_ink, TextAlign::Right);
        for (const auto* keys :
             { "Enter  preview    Tab  pin    Up / Down  choose    Esc  cancel",
               "Enter  preview   Tab  pin   Up / Down  choose",
               "Enter  preview   Tab  pin",
               "Enter  preview" })
          if (line_width (font, keys, small_ink) <= side) {
            write (font, map_x, last, keys, small_ink);
            break;
          }
      }

      points_t scale_bar () const {
        const auto scale = layout.scale;
        const auto span = layout.span;
        // The scale bar measures a distance on this actual display. A
        // representative fraction would require a physical print size.
        const bool rose = side > 152.f * u::pt;
        const auto rose_x = right - (compact ? 11.5f : 16.f) * u::pt;
        const auto rose_y = middle_y - .5f * u::pt;
        const auto bar_edge =
          rose ? rose_x - (compact ? 22.f : 26.f) * u::pt : right;
        auto room = bar_edge - map_x;
        if (side >= 240.f * u::pt) {
          const auto limit = std::min (side * .27f, 160.f * u::pt);
          meters_t unit {};
          static constexpr int intervals[] = { 1,     2,     5,    10,   20,
                                               25,    50,    100,  200,  250,
                                               500,   1000,  2000, 2500, 5000,
                                               10000, 20000, 50000 };
          for (const int n : intervals)
            if (2.f * n * u::m * scale <= limit)
              unit = float (n) * u::m;
          if (unit > meters_t {}) {
            auto figure = style ((compact ? 8.3f : 9.f) * u::pt, map_ink);
            figure.tabular_figures = true;
            const auto wide =
              distance_words (span) +
              (camera.focus > meters_t {} ? " at centre" : " across");
            const auto half = distance_words (unit);
            const auto end = distance_words (2.f * unit);
            const auto radius = unit * scale;
            const auto cap = .5f * line_width (font, end, figure);
            const auto half_title = .5f * line_width (font, wide, small_ink);
            const auto centre = bar_edge - std::max (radius + cap, half_title);
            const auto left = centre - radius;
            const auto edge = centre + radius;
            const auto y = middle_y - 5.2f * u::pt;
            const auto ht = (compact ? 3.2f : 4.3f) * u::pt;
            room = centre - std::max (radius + 4.f * u::pt, half_title) -
                   map_x - 8.f * u::pt;
            write (font, centre, first, wide, small_ink, TextAlign::Center);
            set_ink (dl, map_ink, solid);
            constexpr auto hairline = .72f * u::pt;
            box (dl,
                 left - hairline,
                 y - hairline,
                 edge + hairline,
                 y + ht + hairline);
            set_ink (dl, map_paper, solid);
            box (dl, left, y, centre - .5f * radius, y + .5f * ht);
            box (dl, centre - .5f * radius, y + .5f * ht, centre, y + ht);
            box (dl, centre, y, edge, y + .5f * ht);
            write (font, left, last, "0", figure, TextAlign::Center);
            if (.5f * line_width (font, half, figure) + cap + 4.f * u::pt <
                radius)
              write (font, centre, last, half, figure, TextAlign::Center);
            write (font, edge, last, end, figure, TextAlign::Center);
          }
        }
        if (rose)
          draw_compass_rose (
            dl, text, &font, rose_x, rose_y, (compact ? 8.3f : 11.f) * u::pt);

        return room;
      }

      void legend (points_t room) const {
        // Add only complete swatch/name pairs. Compact sheets retain
        // the three distinctions useful on foot.
        points_t x = map_x;
        const auto y = last - 3.1f * u::pt;
        const auto narrow = compact || room < 248.f * u::pt;
        const auto width = (narrow ? 10.f : 13.f) * u::pt;
        const auto key = style ((compact ? 8.4f : 9.1f) * u::pt, map_ink);
        const auto swatch = [&] (const char* name, auto draw) {
          const auto end =
            x + width + 3.f * u::pt + line_width (font, name, key);
          if (end > map_x + room)
            return;
          draw (x, x + width);
          write (font, x + width + 3.f * u::pt, last, name, key);
          x = end + (narrow ? 6.f : 9.f) * u::pt;
        };
        const auto road =
          [&] (const char* name, DisplayColor fill, points_t weight) {
            swatch (name, [&] (points_t a, points_t b) {
              set_ink (dl, DisplayColor (.235f, .195f, .16f), solid);
              line (dl, a, y, b, y, weight + 1.3f * u::pt);
              set_ink (dl, fill, solid);
              line (dl, a, y, b, y, weight);
            });
          };
        if (room >= 194.f * u::pt ||
            (layout.span > 6000.f * u::m && room >= 146.f * u::pt))
          road ("Highway", DisplayColor (.895f, .355f, .215f), 2.3f * u::pt);
        road ("Road", DisplayColor (.985f, .885f, .615f), 1.95f * u::pt);
        if (room >= 252.f * u::pt)
          road ("Track", DisplayColor (.625f, .545f, .375f), 1.2f * u::pt);
        swatch ("Trail", [&] (points_t a, points_t b) {
          set_ink (dl, DisplayColor (.825f, .14f, .115f), solid);
          line (dl, a, y, a + .38f * width, y, 1.65f * u::pt);
          line (dl, b - .38f * width, y, b, y, 1.65f * u::pt);
        });
        swatch ("River", [&] (points_t a, points_t b) {
          set_ink (dl, DisplayColor (.15f, .495f, .835f), solid);
          line (dl, a, y, b, y, 2.f * u::pt);
        });
        swatch ("Building", [&] (points_t a, points_t b) {
          set_ink (dl, DisplayColor (.535f, .185f, .135f), solid);
          box (dl,
               a + 2.7f * u::pt,
               y - 2.5f * u::pt,
               b - 2.7f * u::pt,
               y + 2.5f * u::pt);
        });
        swatch ("Sanctuary", [&] (points_t a, points_t b) {
          set_ink (dl, DisplayColor (.605f, .12f, .16f), solid);
          const auto centre = .5f * (a + b);
          const auto r = 3.1f * u::pt;
          line (dl, centre - r, y + .7f * r, centre, y - r, 1.15f * u::pt);
          line (dl, centre + r, y + .7f * r, centre, y - r, 1.15f * u::pt);
          line (dl,
                centre - r,
                y + .7f * r,
                centre + r,
                y + .7f * r,
                1.15f * u::pt);
        });
      }

      void readout (const std::string& title,
                    const std::optional<MapSheet::Hover>& hover,
                    terrain::ElevationChange highest) const {
        const auto room = scale_bar ();
        const auto span = layout.span;
        // The title, search key and key to the linework have separate
        // measured spaces, so a long seed cannot touch the graticule.
        const bool narrow = compact || room < 214.f * u::pt;
        auto title_ink = style ((narrow ? 10.1f : 12.2f) * u::pt,
                                map_ink,
                                (narrow ? .035f : .082f) * proportion[one]);
        auto title_width = line_width (strong, title, title_ink);
        const auto hint_ink =
          style ((compact ? 8.6f : 9.7f) * u::pt, compass_north);
        const auto* hint =
          room >= 270.f * u::pt ? "Enter   Find destination" : "Enter   Find";
        const auto hint_width = line_width (strong, hint, hint_ink);
        const bool beside = room >= title_width + 9.f * u::pt + hint_width;
        if (title_width > room)
          title_ink.size *= std::max (.84f, scalar_value (room / title_width));
        write (strong,
               map_x,
               first,
               fit (strong, title, title_ink, room),
               title_ink);
        if (beside)
          write (strong, map_x + room, first, hint, hint_ink, TextAlign::Right);

        const bool cursor = hover && hover->x >= map_x && hover->x <= right &&
                            hover->y >= map_y && hover->y <= bottom;
        bool show_legend = true;
        if (cursor && !hover->note.empty ()) {
          auto readout = style ((compact ? 8.7f : 9.7f) * u::pt, map_ink);
          readout.tabular_figures = true;
          const auto& note = hover->note;
          const auto split = note.find ("  ·  ");
          if (split != std::string::npos &&
              line_width (font, note, readout) > room) {
            const auto start = split + std::string_view ("  ·  ").size ();
            write (font,
                   map_x,
                   middle_y,
                   fit (font, note.substr (0, split), readout, room),
                   readout);
            write (font,
                   map_x,
                   last,
                   fit (font, note.substr (start), readout, room),
                   readout);
            show_legend = false;
          } else {
            write (
              font, map_x, middle_y, fit (font, note, readout, room), readout);
          }
        } else {
          const auto elevation =
            MapContourCache::interval_for_span (span, highest);
          const auto metres = std::lround (elevation.numerical_value_in (u::m));
          std::string details = beside ? "" : "Enter  Find";
          for (const auto& addition :
               { "Contours " + std::to_string (metres) + " m",
                 std::string ("Scroll to zoom"),
                 std::string ("Drag to pan"),
                 std::string ("Right-click to teleport") }) {
            const auto more =
              details.empty () ? addition : details + "   ·   " + addition;
            if (line_width (font, more, small_ink) <= room)
              details = more;
          }
          write (font,
                 map_x,
                 middle_y,
                 fit (font, details, small_ink, room),
                 small_ink);
        }

        if (show_legend)
          legend (room);
      }
    };
  }

  void MapSheet::site_symbol (render::DrawList& dl,
                              Mark::Kind kind,
                              points_t x,
                              points_t y,
                              points_t unit,
                              DisplayColor colour) {
    set_ink (dl, sheet_white, solid);
    disc (dl, x, y, 8.5f * unit);
    set_ink (dl, colour, solid);
    disc (dl, x, y, 7.3f * unit);
    set_ink (dl, sheet_white, solid);
    if (kind == Mark::Kind::Wildfire) {
      // A white flame with an amber centre against the red incident disk.
      disc (dl, x, y + 1.2f * unit, 3.9f * unit);
      const auto tongue =
        [&] (points_t a, points_t b, points_t tip, points_t height) {
          dl.begin (render::Prim::Triangles);
          vertex (dl, x + a, y + 1.6f * unit);
          vertex (dl, x + tip, y - height);
          vertex (dl, x + b, y + 1.6f * unit);
          dl.end ();
        };
      tongue (-3.5f * unit, 2.8f * unit, -.7f * unit, 5.7f * unit);
      tongue (-.8f * unit, 3.8f * unit, 3.8f * unit, 3.1f * unit);
      set_ink (dl, DisplayColor (1.f, .61f, .06f), solid);
      disc (dl, x, y + 2.5f * unit, 1.97f * unit);
      tongue (-1.8f * unit, 1.7f * unit, .4f * unit, 1.25f * unit);
      return;
    }
    if (kind == Mark::Kind::Music) {
      for (int i = 0; i < 2; ++i) {
        const auto a = x + (5.f * i - 2.f) * unit;
        disc (dl, a - unit, y + 2.4f * unit, 1.65f * unit);
        box (
          dl, a - .7f * unit, y - 3.6f * unit, a + .6f * unit, y + 2.4f * unit);
      }
      box (
        dl, x - 2.7f * unit, y - 3.6f * unit, x + 3.6f * unit, y - 1.8f * unit);
      return;
    }
    if (kind == Mark::Kind::Garden) {
      box (dl, x - .6f * unit, y - .5f * unit, x + .6f * unit, y + 4.f * unit);
      for (int i : { -1, 1 }) {
        const auto a = x + i * unit;
        disc (dl, a, y - .2f * unit, 1.4f * unit);
        disc (dl, a + 1.3f * i * unit, y - 1.6f * unit, 1.94f * unit);
      }
      box (
        dl, x - 3.6f * unit, y + 3.f * unit, x + 3.6f * unit, y + 4.2f * unit);
      return;
    }
    // The white gable, door and chimney stay readable at chart scale.
    dl.begin (render::Prim::Triangles);
    vertex (dl, x - 5.2f * unit, y);
    vertex (dl, x, y - 4.1f * unit);
    vertex (dl, x + 5.2f * unit, y);
    dl.end ();
    box (dl, x - 3.6f * unit, y - .4f * unit, x + 3.6f * unit, y + 3.7f * unit);
    box (dl, x + 2.1f * unit, y - 4.5f * unit, x + 3.4f * unit, y);
    set_ink (dl, colour, solid);
    box (dl, x - 1.f * unit, y + .5f * unit, x + 1.f * unit, y + 4.f * unit);
  }

  void MapSheet::Targets::add (const Mark& mark, const Box& box) {
    using Kind = Mark::Kind;
    if (!mark.name || !*mark.name || mark.kind == Kind::Walker ||
        mark.kind == Kind::Waypoint || mark.kind == Kind::Bus ||
        mark.kind == Kind::Companion || mark.at_depot)
      return;
    visible.push_back ({ box, terrain::plan (mark.position), mark.name });
  }

  const MapSheet::Targets::Place* MapSheet::Targets::find (points_t x,
                                                           points_t y) const {
    for (const auto& place : visible) {
      const auto& box = place.box;
      if (x >= box[0] && y >= box[1] && x <= box[2] && y <= box[3])
        return &place;
    }
    return nullptr;
  }

  void MapSheet::draw_overlay (render::DrawList& dl,
                               render::TextList& text,
                               const render::Font* font,
                               std::span<const Mark> marks,
                               std::span<const ContourLabel> contour_labels,
                               const std::string& title,
                               points_t width,
                               points_t height,
                               const std::optional<Hover>& hover,
                               Targets* targets) const {
    if (targets)
      targets->visible.clear ();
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
    const meters_t span = lay->span;

    const auto camera = lay->camera (m_relief);
    // The same relief that carries the road carries every mark.
    const auto place = [&] (const terrain::torus_plan_position_t& at,
                            points_t& x,
                            points_t& y) {
      const auto p =
        camera.project (plan_position (terrain::x_of (at), terrain::z_of (at)));
      x = p.x;
      y = p.y;
      return x >= map_x && x <= map_x + side && y >= map_y && y <= map_y + side;
    };

    render::DrawState state;
    state.blend = true;
    state.depth_test = false;
    state.depth_write = false;
    state.cull = false;
    dl.state (state);
    dl.lit (false);
    dl.fogged (false);

    engrave_frame (dl, text, font, *lay, camera);

    // Search keeps the selected feature visible even if it is parked
    // in the depot or normally named only on a more detailed sheet.
    const auto match = search ? search->find (marks) : std::nullopt;
    const auto selected = [&] (const Mark& m) {
      return match && match->mark.kind == m.kind &&
             match->mark.position == m.position && m.name &&
             std::string_view (match->mark.name) == m.name;
    };
    const auto* strong = font ? &this->names (*font) : nullptr;
    const auto em =
      std::clamp (.92f * u::pt + .0002f * side, .94f * u::pt, 1.18f * u::pt);
    constexpr auto inset = 4.f * u::pt;
    Lettering sheet { .bounds = { map_x + inset,
                                  map_y + inset,
                                  map_x + side - inset,
                                  map_y + side - inset } };
    struct Feature {
      points_t x, y, radius;
      scale_factor_t scale;
      const Mark* mark;
      int priority;
      bool found;
      bool visible = false;
    };
    std::vector<Feature> features;
    using K = Mark::Kind;
    const bool local = span <= 6000.f * u::m;
    const bool district = span <= 16000.f * u::m;
    for (const Mark& mark : marks) {
      const auto kind = mark.kind;
      const bool found = selected (mark);
      if (!found && ((mark.at_depot && span > 4000.f * u::m) ||
                     (!local && (kind == K::Bus || kind == K::BusStop)) ||
                     (mark.max_span > meters_t {} && span > mark.max_span)))
        continue;
      points_t x, y;
      if (!place (terrain::plan (mark.position), x, y))
        continue;
      const bool vehicle = kind == K::Bike || kind == K::Jeep;
      const auto factor =
        (mark.at_depot && !found                             ? .56f
         : kind == K::Walker || kind == K::Waypoint || found ? 1.f
         : vehicle                                           ? (local      ? .83f
                                                                : district ? .66f
                                                                           : .54f)
         : kind == K::Bus                                    ? .72f
                          : (local ? .94f : .84f)) *
        scale_factor[one];
      const auto radius = (found                                       ? 9.2f
                           : kind == K::Walker || kind == K::Companion ? 10.5f
                           : kind == K::Waypoint                       ? 8.f
                           : kind == K::BusStop                        ? 3.8f
                           : vehicle ? (mark.at_depot ? 3.2f
                                        : local       ? 5.f
                                                      : 3.5f)
                                     : 5.7f) *
                          u::pt;
      features.push_back (
        { x, y, radius, factor, &mark, found ? -1 : rank (mark), found });
    }
    std::ranges::stable_sort (features, {}, &Feature::priority);
    sheet.occupied.reserve (2 * features.size () + 40);
    // Reserve the fold control and any search pointer before admitting
    // type. An off-page result keeps a bearing even when the map has
    // been panned away from the player or across the seam.
    const Box fold { map_x, map_y, map_x + 34.f * u::pt, map_y + 34.f * u::pt };
    sheet.occupied.push_back (fold);
    struct Bearing {
      points_t x, y;
      plan_direction_t way;
    };
    std::optional<Bearing> outside;
    if (match) {
      points_t x, y;
      if (!place (terrain::plan (match->mark.position), x, y)) {
        const auto cx = map_x + .5f * side;
        const auto cy = map_y + .5f * side;
        const auto dx = x - cx;
        const auto dy = y - cy;
        const auto along = std::max (abs (dx), abs (dy));
        if (along > points_t {}) {
          for (const auto margin : { 15.f, 48.f }) {
            const auto travel =
              scalar_value ((.5f * side - margin * u::pt) / along);
            x = cx + travel * dx;
            y = cy + travel * dy;
            const auto seat = centered_box (x, y, 13.f * u::pt);
            if (intersects (seat, fold))
              continue;
            sheet.occupied.push_back (seat);
            outside = Bearing { x,
                                y,
                                plan_unit_direction (normalized (Vec2 (
                                  points_value (dx), points_value (dy)))) };
            break;
          }
        }
      }
    }
    struct Name {
      points_t x, y;
      std::string_view word;
      MapType type;
    };
    std::vector<Name> names;
    // Lay out the geography before the movable symbols. Dense groups of
    // parked machines collapse to unobtrusive dots. Hover and Find still
    // address every individual object.
    for (const bool utility : { false, true }) {
      for (Feature& f : features) {
        if ((f.priority >= 5) != utility)
          continue;
        const auto cell = centered_box (f.x, f.y, f.radius);
        if (utility && !sheet.clear (cell))
          continue;
        // A station symbol meeting the frame can read as a graduation.
        // Only a player, pin or active search may straddle the margin.
        if (!utility && f.priority >= 2 &&
            (!sheet.contains (cell) || intersects (fold, cell)))
          continue;
        f.visible = true;
        sheet.occupied.push_back (cell);
        if (targets)
          targets->add (*f.mark, cell);
      }
      for (const Feature& f : features) {
        const auto& mark = *f.mark;
        if (!font || !f.visible || !mark.name || !*mark.name ||
            (f.priority >= 5) != utility)
          continue;
        if (!f.found &&
            (mark.kind == K::Companion || mark.at_depot ||
             ((mark.kind == K::Bike || mark.kind == K::Jeep) && !local) ||
             (mark.kind == K::Bus && span > 2600.f * u::m)))
          continue;
        const auto type = type_for (mark, f.found, em);
        const auto& face = type.strong ? *strong : *font;
        // On regional sheets let the station stand for its town. Find
        // and the local sheet keep the full station name.
        std::string_view word = mark.name;
        if (!local && !f.found && mark.kind == K::Station &&
            word.ends_with (" Central") && word.size () > 8)
          word.remove_suffix (8);
        const auto w = face.measure (word, type.words) * u::pt;
        const auto size = type.words.size * u::pt;
        // A station, stop, town and pin can all bear the same name.
        if (std::ranges::any_of (names, [&] (const Name& other) {
              return other.word == word &&
                     hypot (other.x - f.x, other.y - f.y) < w + 54.f * u::pt;
            }))
          continue;
        // Give secondary names room to breathe on the pocket overview.
        // Suppress a crowded label before shrinking any letterforms.
        const bool crowded =
          !district && side < 500.f * u::pt && f.priority >= 3;
        const auto room = (crowded ? 5.f : utility ? 1.8f : 3.f) * u::pt;
        const auto h = 1.06f * size + (crowded ? 7.f : 3.f) * u::pt;
        auto seat =
          sheet.beside (f.x, f.y, f.radius + .5f * u::pt, w + 2.f * room, h);
        if (!seat && f.priority <= 2)
          seat =
            sheet.beside (f.x, f.y, f.radius + 7.f * u::pt, w + 2.f * room, h);
        if (!seat)
          continue;
        sheet.occupied.push_back (*seat);
        const auto y = .5f * ((*seat)[1] + (*seat)[3]) + .32f * size;
        if (targets)
          targets->add (mark, *seat);
        names.push_back ({ (*seat)[0] + room, y, word, type });
      }
    }
    for (const auto& f : std::views::reverse (features))
      if (f.visible)
        symbol (dl, *f.mark, f.x, f.y, f.scale);
    if (!font) {
      dl.state (render::DrawState ());
      dl.lit (true);
      dl.fogged (true);
      dl.color (1, 1, 1, 1);
      return;
    }
    // A single run per face keeps the glyph atlas bound across names.
    for (const bool bold : { true, false })
      for (const auto& name : names)
        if (name.type.strong == bold)
          label (text,
                 bold ? *strong : *font,
                 name.x,
                 name.y,
                 name.word,
                 name.type.words);

    // Keep a summit and its altitude together, or leave both out. A
    // lonely triangle is easily mistaken for a sanctuary. Prefer the
    // highest nearby peak, then admit index-contour figures where clear.
    std::vector<std::pair<points_t, points_t>> heights;
    const auto close_height = [&] (points_t x, points_t y, points_t radius) {
      return std::ranges::any_of (heights, [&] (const auto& p) {
        return hypot (x - p.first, y - p.second) < radius;
      });
    };
    const auto top_style = style (9.5f * em, height_ink);
    for (const auto& top : m_sheet.summits) {
      if (heights.size () >= 22 ||
          (!district && m_sheet.highest_above_sea > 300.f * u::m &&
           top.above_sea < .14f * m_sheet.highest_above_sea))
        break;
      points_t x, y;
      if (!place (
            top.position.point_for (terrain::torus_plan_origin, m_sheet.period),
            x,
            y) ||
          close_height (x, y, (district ? 48.f : 65.f) * em))
        continue;
      const auto words =
        std::to_string (std::lround (top.above_sea.numerical_value_in (u::m)));
      const auto w = font->measure (words, top_style) * u::pt;
      const Box cell {
        x - 4.f * em, y - 6.f * em, x + 7.f * em + w, y + 6.f * em
      };
      if (!sheet.clear (cell))
        continue;
      sheet.occupied.push_back (cell);
      heights.emplace_back (x, y);
      set_ink (dl, map_paper, solid);
      disc (dl, x, y, 2.8f * em);
      set_ink (dl, height_ink, solid);
      disc (dl, x, y, 1.55f * em);
      label (text, *font, x + 4.5f * em, y + 3.2f * em, words, top_style);
    }
    if (!contour_labels.empty ()) {
      const auto land = style (8.8f * em, DisplayColor (.31f, .156f, .077f));
      const auto snow = style (8.8f * em, hydro_ink);
      std::size_t contours = 0;
      for (const auto& cl : contour_labels) {
        if (contours >= 18)
          break;
        points_t x, y;
        if (!place (cl.position.point_for (terrain::torus_plan_origin,
                                           m_sheet.period),
                    x,
                    y) ||
            close_height (x, y, 72.f * em))
          continue;
        const auto& face = cl.on_snow ? snow : land;
        const auto words = std::to_string (cl.metres);
        const auto r = .5f * font->measure (words, face) * u::pt + 3.f * em;
        const Box cell { x - r, y - 5.8f * em, x + r, y + 5.8f * em };
        if (!sheet.clear (cell))
          continue;
        sheet.occupied.push_back (cell);
        heights.emplace_back (x, y);
        ++contours;
        label (text, *font, x, y + 2.9f * em, words, face, TextAlign::Center);
      }
    }

    const SheetMargin margin { dl, text, *font, *strong, *lay, camera };
    if (search) {
      if (match) {
        const auto at = terrain::plan (match->mark.position);
        points_t x, y;
        if (place (at, x, y)) {
          // A true ring preserves the symbol beneath it.
          set_ink (dl, map_paper, solid);
          ring (dl, x, y, 7.6f * u::pt, 3.9f * u::pt);
          set_ink (dl, compass_north, solid);
          ring (dl, x, y, 7.6f * u::pt, 2.1f * u::pt);
        } else if (outside) {
          const auto& [px, py, way] = *outside;
          set_ink (dl, map_paper, solid);
          arrow (dl, px, py, way, 12.f * u::pt);
          set_ink (dl, compass_north, solid);
          arrow (dl, px, py, way, 8.6f * u::pt);
        }
      }
      margin.lookup (*search, match, middle);
    } else
      margin.readout (title, hover, m_sheet.highest_above_sea);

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
