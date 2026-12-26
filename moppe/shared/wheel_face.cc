#include <moppe/shared/wheel_face.hh>

namespace moppe::shared {
  using render::SlugGlyph;
  using render::TextAlign;
  using render::TextStyle;
  namespace {
    constexpr opacity_t opaque = 1.0f * opacity[one];
    constexpr opacity_t unseen = 0.002f * opacity[one];
    void tint (TextStyle& style, DisplayColor colour) {
      style.red = colour.red;
      style.green = colour.green;
      style.blue = colour.blue;
    }
    constexpr radians_t full_turn = (2.0f * PI) * u::rad;
    constexpr DisplayColor paper (.976f, .967f, .917f);
    constexpr DisplayColor lit (1.f, .888f, .648f);
  }
  // A rounded rectangle centred on the origin, wound counterclockwise
  // or, for a hole, clockwise.
  OutlineContour
  rounded_rect (float width, float height, float corner, bool clockwise) {
    const float x = 0.5f * width - corner;
    const float y = 0.5f * height - corner;
    const radians_t quarter = (0.5f * PI) * u::rad;
    if (!clockwise) {
      Pen pen ({ x + corner, -y });
      pen.line ({ x + corner, y });
      pen.arc (x, y, corner, 0.0f * u::rad, quarter);
      pen.line ({ -x, y + corner });
      pen.arc (-x, y, corner, quarter, quarter);
      pen.line ({ -x - corner, -y });
      pen.arc (-x, -y, corner, 2.0f * quarter, quarter);
      pen.line ({ x, -y - corner });
      pen.arc (x, -y, corner, 3.0f * quarter, quarter);
      return pen.close ();
    }
    Pen pen ({ x + corner, -y });
    pen.arc (x, -y, corner, 0.0f * u::rad, -quarter);
    pen.line ({ -x, -y - corner });
    pen.arc (-x, -y, corner, -quarter, -quarter);
    pen.line ({ -x - corner, y });
    pen.arc (-x, y, corner, -2.0f * quarter, -quarter);
    pen.line ({ x, y + corner });
    pen.arc (x, y, corner, -3.0f * quarter, -quarter);
    return pen.close ();
  }

  std::vector<OutlineContour> outline (Icon kind) {
    std::vector<OutlineContour> outlines;
    const auto add = [&] (std::initializer_list<OutlinePoint> points) {
      Pen pen (*points.begin ());
      for (auto p = points.begin () + 1; p != points.end (); ++p)
        pen.line (*p);
      outlines.push_back (pen.close ());
    };
    switch (kind) {
    case Icon::steering:
    case Icon::timepiece:
    case Icon::coin: {
      outlines = { rounded_rect (22, 22, 11, false),
                   rounded_rect (17, 17, 8.5f, true) };
      if (kind == Icon::steering)
        add ({ { -9, 2 },
               { 9, 2 },
               { 9, 0 },
               { 3, -2 },
               { 1, -9 },
               { -1, -9 },
               { -3, -2 },
               { -9, 0 } });
      else if (kind == Icon::timepiece)
        add (
          { { -1, 6 }, { 1, 6 }, { 1, 0 }, { 6, -2 }, { 5, -4 }, { -1, -1 } });
      else
        add ({ { 0, 7 },
               { 2, 2 },
               { 7, 0 },
               { 2, -2 },
               { 0, -7 },
               { -2, -2 },
               { -7, 0 },
               { -2, 2 } });
      break;
    }
    case Icon::map:
      add ({ { -12, 7 }, { -5, 10 }, { -5, -7 }, { -12, -10 } });
      add ({ { -3, 10 }, { 3, 7 }, { 3, -10 }, { -3, -7 } });
      add ({ { 5, 7 }, { 12, 10 }, { 12, -7 }, { 5, -10 } });
      break;
    case Icon::phone:
      outlines.push_back (rounded_rect (15, 24, 3, false));
      outlines.push_back (rounded_rect (11, 16, 1, true));
      add ({ { -2, -9 }, { 2, -9 }, { 2, -10.5f }, { -2, -10.5f } });
      break;
    case Icon::mail:
      add ({ { -11, 8 }, { 11, 8 }, { 0, 0 } });
      add ({ { -12, 6 }, { 0, -3 }, { 12, 6 }, { 12, -8 }, { -12, -8 } });
      break;
    case Icon::basket:
      add ({ { -1, 10 }, { -4, 10 }, { -9, 3 }, { -6, 3 } });
      add ({ { 1, 10 }, { 4, 10 }, { 9, 3 }, { 6, 3 } });
      add ({ { -12, 2 }, { 12, 2 }, { 9, -9 }, { -9, -9 } });
      break;
    case Icon::camera:
      outlines.push_back (rounded_rect (24, 16, 3, false));
      outlines.push_back (rounded_rect (10, 10, 5, true));
      add ({ { -6, 8 }, { -4, 11 }, { 4, 11 }, { 6, 8 } });
      break;
    case Icon::pause:
      add ({ { -8, 9 }, { -2, 9 }, { -2, -9 }, { -8, -9 } });
      add ({ { 2, 9 }, { 8, 9 }, { 8, -9 }, { 2, -9 } });
      break;
    case Icon::chair: {
      // A bent back and cushion, clear at button size.
      Pen seat ({ -11, 9 });
      seat.bend ({ -9, 13 }, { -7, 9 });
      seat.line ({ -5, .5f });
      seat.line ({ 8, .5f });
      seat.bend ({ 12, .5f }, { 10, -3 });
      seat.line ({ 8, -3.4f });
      seat.line ({ 9, -10 });
      seat.line ({ 6.5f, -10 });
      seat.line ({ 5, -3.5f });
      seat.line ({ -4, -3.5f });
      seat.line ({ -6, -10 });
      seat.line ({ -8.5f, -10 });
      seat.line ({ -7.5f, -3.4f });
      seat.bend ({ -9, -2.5f }, { -11, 9 });
      outlines.push_back (seat.close ());
      break;
    }
    case Icon::pack: {
      Pen bag ({ -9, -8 });
      bag.line ({ -9, 2 });
      bag.bend ({ -9, 9 }, { 0, 9 });
      bag.bend ({ 9, 9 }, { 9, 2 });
      bag.line ({ 9, -8 });
      bag.bend ({ 9, -11 }, { 6, -11 });
      bag.line ({ -6, -11 });
      bag.bend ({ -9, -11 }, { -9, -8 });
      outlines.push_back (bag.close ());
      add ({ { -4, 9 },
             { -3, 12 },
             { 3, 12 },
             { 4, 9 },
             { 2, 9 },
             { 1.6f, 10.4f },
             { -1.6f, 10.4f },
             { -2, 9 } });
      add ({ { -6, -8 },
             { -4.5f, -8 },
             { -4.5f, -2 },
             { 4.5f, -2 },
             { 4.5f, -8 },
             { 6, -8 },
             { 6, -.5f },
             { -6, -.5f } });
      add ({ { -2, 4 }, { 0, 2 }, { 2, 4 }, { 0, 6 } });
      break;
    }
    case Icon::inspect:
      for (const auto x : { -7.f, 7.f }) {
        for (const auto r : { 6.f, 4.65f }) {
          Pen glass ({ x + r, 0.f });
          glass.arc (x, 0, r, {}, r > 5.f ? full_turn : -full_turn);
          outlines.push_back (glass.close ());
        }
        const auto sign = x < 0.f ? -1.f : 1.f;
        add ({ { 12.9f * sign, .4f },
               { 14.4f * sign, .4f },
               { 14.4f * sign, 1.65f },
               { 12.75f * sign, 1.65f } });
      }
      add ({ { -1.32f, 1.78f },
             { 0, 2.15f },
             { 1.32f, 1.78f },
             { 1.02f, .29f },
             { 0, .66f },
             { -1.02f, .29f } });
      break;
    case Icon::approach:
      // Each boot leaves a heel, a sole with a staggered tread and
      // a round toe. Gaps remain legible down to small dial sizes.
      for (int side : { -1, 1 }) {
        const auto at = [side] (OutlinePoint p) {
          const auto [x, y] = p;
          return OutlinePoint { side * (5.5f + x + .141f * y),
                                2.8f * side + y - .141f * x };
        };
        Pen toe (at ({ -4.f, 5.f }));
        toe.bend (at ({ -3.8f, 10.f }), at ({ 0.f, 10.f }));
        toe.bend (at ({ 3.4f, 10.f }), at ({ 3.9f, 5.f }));
        outlines.push_back (toe.close ());
        for (const auto y : { 4.f, 1.f, -2.f }) {
          const auto w = y > 0 ? 4.05f : 3.4f;
          add ({ at ({ -w, y }),
                 at ({ -.4f, y - .35f }),
                 at ({ -.4f, y - 2.41f }),
                 at ({ -w, y - 1.81f }) });
          add ({ at ({ .4f, y - .35f }),
                 at ({ w, y }),
                 at ({ w, y - 1.81f }),
                 at ({ .4f, y - 2.41f }) });
        }
        Pen heel (at ({ -3.2f, -5.8f }));
        heel.line (at ({ 3.2f, -5.8f }));
        heel.bend (at ({ 3.95f, -11.f }), at ({ 0.f, -11.f }));
        heel.bend (at ({ -3.95f, -11.f }), at ({ -3.2f, -5.8f }));
        outlines.push_back (heel.close ());
      }
      break;
    case Icon::controls: {
      // A keyboard with two rows of keys and a long space bar.
      outlines.push_back (rounded_rect (23, 15, 2, false));
      for (int row = -1; row <= 1; ++row) {
        const int last = row == -1 ? 0 : 2;
        for (int col = -last; col <= last; ++col) {
          auto key = rounded_rect (last ? 2.32f : 10.4f, 2, .24f, true);
          for (auto& curve : key)
            for (auto p : { &curve.p1, &curve.p2, &curve.p3 }) {
              p->x += 4 * col;
              p->y += 4 * row;
            }
          outlines.push_back (std::move (key));
        }
      }
      break;
    }
    case Icon::back: {
      Pen arrow ({ -11.f, 3.6f });
      arrow.line ({ -3.4f, 9.2f });
      arrow.line ({ -3.4f, 5.f });
      arrow.bend ({ 13.8f, 5.f }, { 9.15f, -9.f });
      arrow.line ({ 5.85f, -8.55f });
      arrow.bend ({ 9.5f, 2.15f }, { -3.4f, 2.15f });
      arrow.line ({ -3.4f, -2.1f });
      outlines.push_back (arrow.close ());
      break;
    }
    case Icon::ladder: {
      // A slight rake and the handrails extending above the top rung.
      add ({ { -9, -10 }, { -5, 10 }, { -2.6f, 10 }, { -6.6f, -10 } });
      add ({ { 2, -10 }, { 6, 10 }, { 8.4f, 10 }, { 4.4f, -10 } });
      for (int n = 0; n < 4; n++) {
        const auto y = -7.5f + 4.3f * n;
        const auto x = .2f * y;
        add ({ { x - 4.9f, y },
               { x + 4.4f, y },
               { x + 4.78f, y + 1.9f },
               { x - 4.52f, y + 1.9f } });
      }
      break;
    }
    case Icon::door:
      add ({ { -9, -9 },
             { -9, 10 },
             { 7, 10 },
             { 7, -9 },
             { 5, -9 },
             { 5, 8 },
             { -7, 8 },
             { -7, -9 } });
      add ({ { -5.8f, 7 },
             { 2, 5 },
             { 2, .5f },
             { -.5f, .5f },
             { -.5f, -1.6f },
             { 2, -1.6f },
             { 2, -10 },
             { -5.8f, -8 } });
      break;
    case Icon::log: {
      Pen timber ({ -7, 3 });
      timber.line ({ 6, 9 });
      timber.bend ({ 13, 9 }, { 11, 0 });
      timber.line ({ -.8f, -7 });
      timber.bend ({ .5f, 1 }, { -7, 3 });
      outlines.push_back (timber.close ());
      for (const points_t radius : { 5.f * u::pt, 2.f * u::pt }) {
        const auto r = radius.numerical_value_in (u::pt);
        Pen ring ({ -6 + r, -3.8f });
        ring.arc (-6, -3.8f, r, 0.f * u::rad, r > 3 ? full_turn : -full_turn);
        outlines.push_back (ring.close ());
      }
      break;
    }
    }
    return outlines;
  }

  void place_shape (const render::GlyphSetPtr& shapes,
                    render::TextList& text,
                    const SlugGlyph& shape,
                    points_t cx,
                    points_t cy,
                    points_t scale,
                    radians_t angle,
                    DisplayColor colour,
                    opacity_t alpha,
                    points_t softness) {
    if (!shapes || shape.empty () || alpha <= unseen)
      return;
    // Shapes are authored y-up; the HUD is y-down, so a counterclockwise
    // turn on screen negates the y components.
    const points_t horizontal = scale * libm::cos (angle);
    const points_t vertical = scale * libm::sin (angle);
    render::GlyphQuad quad {};
    quad.origin[0] = points_value (cx);
    quad.origin[1] = points_value (cy);
    quad.origin[3] = points_value (softness);
    quad.axis_x[0] = points_value (horizontal);
    quad.axis_x[1] = -points_value (vertical);
    quad.axis_y[0] = -points_value (vertical);
    quad.axis_y[1] = -points_value (horizontal);
    quad.bounds[0] = shape.min_x;
    quad.bounds[1] = shape.min_y;
    quad.bounds[2] = shape.max_x;
    quad.bounds[3] = shape.max_y;
    quad.color[0] = colour.red;
    quad.color[1] = colour.green;
    quad.color[2] = colour.blue;
    quad.color[3] = opacity_value (alpha);
    quad.glyph[0] = shape.band_offset;
    quad.glyph[1] = shape.horizontal_bands;
    quad.glyph[2] = shape.vertical_bands;
    text.add (shapes, quad);
  }

  void menu_label (const render::Font& font,
                   render::TextList& text,
                   points_t x,
                   points_t y,
                   std::string_view words,
                   points_t size,
                   points_t limit,
                   DisplayColor colour,
                   magnitude_t tracking,
                   TextAlign align) {
    TextStyle style;
    style.alpha = .92f;
    style.size = points_value (size);
    style.tracking = scalar_value (tracking);
    tint (style, colour);
    const points_t width = font.measure (words, style) * u::pt;
    if (width > limit)
      style.size *= scalar_value (limit / width);
    const points_t baseline = y + .5f * font.cap_height (style.size) * u::pt;
    font.draw (
      text, points_value (x), points_value (baseline), words, style, align);
  }

  void WheelFace::wedge (int i,
                         const SlugGlyph& symbol,
                         std::string_view verb,
                         points_t size,
                         radians_t tilt,
                         std::optional<DisplayColor> colour) const {
    const auto r = layout.radius;
    const bool paired = layout.paired ();
    const auto lift = wheel.emphasis ().numerical_value_in (one);
    const auto a = wheel.angle (i);
    const bool on = i == wheel.index ();
    const auto [x, y] = layout.project (a,
                                        r * (paired ? .471f
                                             : menu ? .698f
                                                    : .709f));
    const auto scale = size * (on ? 1.f + .041f * lift : 1.f);
    const auto base = paired ? y - .101f * r : menu ? y - .052f * r : y;
    const auto raised = on ? lift * .008f * r : points_t {};
    const auto ink = colour.value_or (on ? lit : paper);
    place_shape (shapes,
                 text,
                 symbol,
                 x,
                 base - raised,
                 scale,
                 tilt,
                 ink,
                 on ? opaque : .848f * opaque);
    if (paired) {
      menu_label (font,
                  text,
                  x,
                  y + .141f * r,
                  verb,
                  std::min (19.f * u::pt, .145f * r),
                  .807f * r,
                  on ? lit : paper);
    } else if (menu)
      menu_label (font,
                  text,
                  x,
                  y + .12f * r,
                  verb,
                  .094f * r,
                  .431f * r,
                  on ? lit : paper);
  }

  void WheelFace::centre (std::string_view words,
                          points_t size,
                          points_t width) const {
    const auto cx = layout.x, cy = layout.y;
    // Keep short verbs at reading size. When the caption does need
    // two lines, balance their measured widths before reducing the type.
    TextStyle measure;
    measure.tracking = .02f;
    measure.size = points_value (size);
    const auto length = [&] (std::string_view s) {
      return font.measure (s, measure) * u::pt;
    };
    auto widest = length (words);
    auto cut = words.npos;
    if (widest > 1.12f * width) {
      for (auto k = words.find (' '); k != words.npos;
           k = words.find (' ', k + 1)) {
        const auto part = std::max (length (words.substr (0, k)),
                                    length (words.substr (k + 1)));
        if (part < widest) {
          cut = k;
          widest = part;
        }
      }
    }
    if (cut == words.npos) {
      menu_label (font, text, cx, cy, words, size, width, paper);
      return;
    }
    width *= .93f;
    const auto fit = size * std::min (1.f, scalar_value (width / widest));
    menu_label (font,
                text,
                cx,
                cy - .539f * fit,
                words.substr (0, cut),
                fit,
                width,
                paper);
    menu_label (font,
                text,
                cx,
                cy + .539f * fit,
                words.substr (cut + 1),
                fit,
                width,
                paper);
  }
}
