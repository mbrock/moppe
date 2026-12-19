#include <moppe/game/station_render.hh>

#include <moppe/game/programming_terminal.hh>
#include <moppe/shared/tiled_texture.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace moppe::game {
  namespace {
    // The key bed uses the same cell coordinates as the distant plate.
    void keyboard_mesh (render::DrawList& dl, const render::Texture* atlas) {
      constexpr meters_t pitch_x = .37f * u::m / 18;
      constexpr meters_t pitch_z = .1184f * u::m / 6;
      constexpr meters_t deck = .0006f * u::m;
      dl.lit (true);
      dl.material (.08f, .54f, .04f);
      dl.color (DisplayColor (.10f, .13f, .14f));
      dl.begin (render::Prim::Quads);
      dl.normal (Vec3 (0, 1, 0));
      for (int j = 0; j < 6; ++j)
        for (int i = 0; i < 18; ++i) {
          const meters_t x = (i - 9) * pitch_x, z = (j - 3) * pitch_z;
          dl.vertex (displacement (x, deck, z));
          dl.vertex (displacement (x, deck, z + pitch_z));
          dl.vertex (displacement (x + pitch_x, deck, z + pitch_z));
          dl.vertex (displacement (x + pitch_x, deck, z));
        }
      dl.end ();
      dl.set_texture (atlas);
      dl.color (DisplayColor (1, 1, 1));
      dl.begin (render::Prim::Quads);
      for (int j = 0; j < 6; ++j) {
        for (int i = 0; i < 18;) {
          const int span = j == 5 && i == 3 ? 7 : 1;
          // A short bevel catches light around the flat legend face.
          constexpr meters_t inset[] = { .0009f * u::m,
                                         .0022f * u::m,
                                         .0031f * u::m };
          constexpr meters_t rise[] = { 0.f * u::m,
                                        .008f * u::m,
                                        .009f * u::m };
          const auto cap = [&] (int side, int tier) {
            const bool right = side >= 2, front = side == 1 || side == 2;
            const meters_t edge = inset[tier];
            const meters_t x =
              (i - 9) * pitch_x + (right ? span * pitch_x - edge : edge);
            const meters_t z =
              (j - 3) * pitch_z + (front ? pitch_z - edge : edge);
            return Vec3 (
              meters_value (x), meters_value (rise[tier]), meters_value (z));
          };
          dl.uv ((52 * i + 10) / 1024.f, (320 + 52 * j + 10) / 1024.f);
          for (int tier = 0; tier < 2; ++tier)
            for (int k = 0; k < 4; ++k) {
              const int next = (k + 1) % 4;
              const auto a = cap (k, tier), b = cap (next, tier),
                         c = cap (next, tier + 1);
              dl.normal (normalized (cross (b - a, c - a)));
              dl.vertex (a);
              dl.vertex (b);
              dl.vertex (c);
              dl.vertex (cap (k, tier + 1));
            }
          dl.normal (Vec3 (0, 1, 0));
          for (int k = 0; k < 4; ++k) {
            dl.uv ((52 * i + (k >= 2 ? 52 * span - 4 : 4)) / 1024.f,
                   (320 + 52 * j + (k == 1 || k == 2 ? 48 : 4)) / 1024.f);
            dl.vertex (cap (k, 2));
          }
          i += span;
        }
      }
      dl.end ();
      dl.bake_ambient_occlusion (.04f * u::m);
      dl.batch_static_materials ();
    }

    render::OutlineContour scope_circle (magnitude_t radius, int winding) {
      render::OutlineContour contour;
      const radians_t step = winding * std::numbers::pi_v<float> / 8 * u::rad;
      auto point = [] (magnitude_t r, radians_t a) -> render::OutlinePoint {
        return { scalar_value (r) * libm::cos (a),
                 scalar_value (r) * libm::sin (a) };
      };
      for (int i = 0; i < 16; ++i)
        contour.push_back (
          { point (radius, i * step),
            point (radius / libm::cos (step / 2), (i + .5f) * step),
            point (radius, (i + 1) % 16 * step) });
      return contour;
    }
  }

  void StationInstruments::load (render::Renderer& renderer) {
    panels.clear ();
    keyboards.clear ();
    atlas = load_tiled_tga (renderer, "textures/station.tga");
    render::DrawList dl;
    keyboard_mesh (dl, atlas.get ());
    keys = renderer.create_mesh (dl);
    render::SlugAtlasBuilder builder;
    const std::array circles { scope_circle (1.f * one, 1),
                               scope_circle (.984f * one, -1) };
    dot = builder.add (std::span (circles).first (1));
    ring = builder.add (circles);
    const render::OutlineContour box { { { -1, -1 }, { 0, -1 }, { 1, -1 } },
                                       { { 1, -1 }, { 1, 0 }, { 1, 1 } },
                                       { { 1, 1 }, { 0, 1 }, { -1, 1 } },
                                       { { -1, 1 }, { -1, 0 }, { -1, -1 } } };
    bar = builder.add (std::span (&box, 1));
    marks = renderer.create_glyph_set (builder.data ());
  }

  void StationInstruments::draw (render::Renderer& renderer,
                                 const position_t& camera,
                                 const render::Font* font,
                                 const ProgrammingTerminal& terminal,
                                 const TerminalContext& context) {
    const auto origin =
      terrain::nearest_image (context.radar_origin, camera, context.period);
    const auto shift = Mat4::translation (
      position_value (origin) - position_value (context.radar_origin));
    const auto eye = position_value (camera);
    const pixels_t focal = renderer.scene_focal_pixels () * u::px;
    for (const auto& keyboard : keyboards) {
      const auto model = shift * keyboard;
      const auto pitch = model.transform_vector (Vec3 (.020f, 0, 0));
      const auto center = model.transform_point ({});
      if (keys && length (pitch) * focal > 4 * u::px * length (eye - center) &&
          renderer.in_scene (position (center), .22f * u::m))
        renderer.draw_mesh (*keys, model);
    }
    if (!marks)
      return;
    graphics.clear ();
    labels.clear ();
    const auto contacts = terminal.filtered_contacts (context);
    const auto range = terminal.radar_range ();
    const degrees_t sweep = terminal.sweep ();
    const magnitude_t pulse =
      terminal.dish_command ().pulse_age / (2.2f * u::s);
    std::array<int, 40> bins {};
    for (const auto* c : contacts) {
      const magnitude_t fraction = c->distance / range;
      ++bins[std::min (39, int (40 * scalar_value (fraction)))];
    }
    const int peak = std::max (1, std::ranges::max (bins));
    constexpr DisplayColor mint (.41f, 1, .77f), amber (1, .70f, .26f),
      grid (.19f, .45f, .48f), white (.84f, .97f, .95f);
    // All instruments share a 256-point vertical scale, with north up.
    auto mark = [&] (const render::SlugGlyph& g,
                     points_t x,
                     points_t y,
                     points_t w,
                     points_t h,
                     DisplayColor color,
                     radians_t angle = 0.f * u::rad,
                     opacity_t alpha = 1.f * opacity[one]) {
      const auto c = libm::cos (angle), s = libm::sin (angle);
      graphics.add (
        marks,
        { { points_value (x), points_value (y), 0, 1 },
          { points_value (w * c), points_value (w * s) },
          { points_value (h * s), points_value (-h * c) },
          { g.min_x, g.min_y, g.max_x, g.max_y },
          { color.red, color.green, color.blue, opacity_value (alpha) },
          { g.band_offset, g.horizontal_bands, g.vertical_bands } });
    };
    for (const auto& panel : panels) {
      const auto frame = shift * panel.frame;
      const auto center = frame.transform_point ({});
      const auto view = eye - center;
      const meters_t distance = std::max (.01f, length (view)) * u::m;
      const pixels_t pixels = focal * (panel.height / distance);
      if (pixels < 12 * u::px ||
          moppe::dot (view, frame.transform_vector (Vec3 (0, 0, 1))) <= 0 ||
          !renderer.in_scene (position (center), panel.width))
        continue;
      const auto first = graphics.quads ().size (),
                 start = labels.quads ().size ();
      constexpr auto pt = u::pt;
      const points_t width = 256.f * pt * (panel.width / panel.height);
      const auto text = [&] (points_t x,
                             points_t y,
                             std::string_view str,
                             points_t size,
                             DisplayColor ink,
                             points_t limit = 0.f * u::pt) {
        if (!font || pixels < 32 * u::px)
          return;
        render::TextStyle style { .size = points_value (size),
                                  .red = ink.red,
                                  .green = ink.green,
                                  .blue = ink.blue,
                                  .tabular_figures = true };
        if (limit > 0 * pt) {
          const points_t advance = font->measure (str, style) * pt;
          if (advance > limit)
            style.size *= scalar_value (limit / advance);
        }
        font->draw (labels, points_value (x), points_value (y), str, style);
      };
      const bool wall = panel.page == 4;
      const bool scope = wall || panel.page == 0;
      const int minutes =
        int (context.clock.numerical_value_in (u::h) * 60) % 1440;
      mark (bar, width / 2, 36.f * pt, width / 2 - 12.f * pt, 1.f * pt, grid);
      text (14.f * pt,
            26.f * pt,
            scope             ? "RADAR   /   03"
            : panel.page == 2 ? "RETURNS   /   RANGE"
                              : "CONTACTS",
            23.f * pt,
            mint);
      text (width - 81.f * pt,
            26.f * pt,
            std::format ("{:02}:{:02}", minutes / 60, minutes % 60),
            23.f * pt,
            white);
      if (scope) {
        constexpr points_t cx = 120.f * pt, cy = 145.f * pt, radius = 96.f * pt;
        for (int i = 1; i <= 4; ++i)
          mark (ring, cx, cy, radius * i / 4, radius * i / 4, grid);
        for (int i = 0; i < 12; ++i) {
          const radians_t a = i * std::numbers::pi_v<float> / 12 * u::rad;
          if (i % 2 == 0)
            mark (bar, cx, cy, radius, .55f * pt, grid, a);
          for (int k : { -1, 1 })
            mark (bar,
                  cx + k * 100.f * pt * libm::cos (a),
                  cy + k * 100.f * pt * libm::sin (a),
                  3.f * pt,
                  1.f * pt,
                  mint,
                  a);
        }
        for (int i = pixels > 80.f * u::px ? 12 : 0; i >= 0; --i) {
          const radians_t a = (sweep - (90.f + i * 2) * u::deg).in (u::rad);
          const points_t half = radius / 2;
          mark (bar,
                cx + half * libm::cos (a),
                cy + half * libm::sin (a),
                half,
                (i ? 2.f : 1.3f) * pt,
                mint,
                a,
                (i ? .015f * (13 - i) : 1.f) * opacity[one]);
        }
        if (pulse > 0.f * one && pulse < 1.f * one)
          mark (ring, cx, cy, radius * pulse, radius * pulse, amber);
        for (const auto* c : contacts) {
          const points_t x =
            cx + radius * (x_of (c->offset_from_radar) / range);
          const points_t y =
            cy + radius * (z_of (c->offset_from_radar) / range);
          const auto lag = std::fmod (
            (sweep - c->bearing).numerical_value_in (u::deg) + 360, 360.f);
          const points_t r =
            (2 + 2 * c->signal_strength.numerical_value_in (one)) * pt;
          mark (dot,
                x,
                y,
                r,
                r,
                c->color,
                0.f * u::rad,
                (.55f + .45f * std::exp (-lag / 55)) * opacity[one]);
          if (terminal.track ().active && terminal.track ().id == c->id)
            mark (ring, x, y, 10.f * pt, 10.f * pt, amber);
        }
      }
      if (panel.page == 2 || wall) {
        const points_t left = wall ? width * .55f : 16.f * pt;
        const points_t step = (width - left - 16.f * pt) / 40;
        for (int i = 0; i <= 4; ++i)
          mark (bar,
                left + 20 * step,
                (208.f - i * 31) * pt,
                20 * step,
                .7f * pt,
                grid);
        for (int i = 0; i < 40; ++i) {
          const points_t h = 62.f * pt * bins[i] / peak;
          if (bins[i])
            mark (bar,
                  left + (i + .5f) * step,
                  208.f * pt - h,
                  step * .34f,
                  h,
                  bins[i] == peak ? amber : mint);
        }
        text (left,
              66.f * pt,
              std::format ("{} RETURNS", contacts.size ()),
              21.f * pt,
              amber);
        text (left, 236.f * pt, "0 m", 18.f * pt, white);
        text (width - 112.f * pt,
              236.f * pt,
              std::format ("{:.0f} m", meters_value (range)),
              18.f * pt,
              white);
      }
      if (panel.page != 2) {
        const points_t x = (scope ? 238.f : 16.f) * pt;
        const points_t end = wall ? width * .51f : width - 12.f * pt;
        text (x,
              66.f * pt,
              std::format (
                "{}  /  {:.0f} m", contacts.size (), meters_value (range)),
              21.f * pt,
              amber,
              end - x);
        for (size_t i = 0; i < std::min<size_t> (6, contacts.size ()); ++i) {
          const auto& c = *contacts[i];
          const points_t y = (95.f + 27 * i) * pt;
          mark (dot, x + 4.f * pt, y - 6.f * pt, 4.f * pt, 4.f * pt, c.color);
          text (
            x + 16.f * pt, y, c.name, 18.f * pt, white, end - x - 90.f * pt);
          text (end - 63.f * pt,
                y,
                std::format ("{:.0f} m", meters_value (c.distance)),
                17.f * pt,
                mint,
                62.f * pt);
        }
      }
      if (wall)
        text (300.f * pt,
              26.f * pt,
              std::format ("CLOUD  {:.0f}%      RAIN  {:.0f}%      FIRES  {}",
                           100 * context.cloudiness.numerical_value_in (one),
                           100 * context.rain.numerical_value_in (one),
                           context.active_fire_clusters),
              21.f * pt,
              white);
      const meters_t unit = panel.height / 256;
      const auto right =
        frame.transform_vector (Vec3 (meters_value (unit), 0, 0));
      const auto up = frame.transform_vector (Vec3 (0, meters_value (unit), 0));
      const auto corner = center - right * points_value (width / 2) + up * 128;
      graphics.place (corner, right, up, first, true);
      labels.place (corner, right, up, start, true);
    }
    renderer.draw_world_labels (graphics);
    renderer.draw_world_labels (labels);
  }
}
