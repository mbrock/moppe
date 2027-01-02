#include <moppe/shared/little_country.hh>

#include <moppe/render/draw.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/sand_digger.hh>

namespace moppe::game::country {
  namespace {
    using render::DrawList;
    using sand::detail::swing;
    constexpr DisplayColor honey (.96f, .73f, .41f), clay (.68f, .41f, .23f),
      wet (.53f, .32f, .18f), pine (.96f, .76f, .51f), bark (.43f, .22f, .13f),
      scarlet (1, .15f, .055f), mint (.18f, 1, .69f), foam (.89f, .98f, 1),
      sea (.07f, .61f, .71f), green (.09f, .47f, .27f);

    displacement_t point (meters_t x, meters_t y, meters_t offset = {}) {
      const auto at = swing (angle (x), radius + offset);
      return displacement (x_of (at), y, z_of (at));
    }

    // Local X follows the road. Local Z faces the viewer.
    void place (DrawList& dl, meters_t x, meters_t y, meters_t offset = {}) {
      dl.push ();
      dl.translate (point (x, y, offset));
      dl.rotate (PI * .5f * u::rad - angle (x), 0, 1, 0);
    }

    void block (DrawList& dl,
                DisplayColor color,
                int x,
                int y,
                int z,
                int w,
                int h,
                int depth) {
      dl.push ();
      dl.translate (displacement (x * mm, y * mm, z * mm));
      dl.color (color);
      dl.scale (w, h, depth);
      dl.cube (mm);
      dl.pop ();
    }

    void flag (DrawList& dl, DisplayColor cloth, int size) {
      block (dl, pine, 0, size / 2, 0, 3, size, 3);
      dl.push ();
      dl.translate (displacement ({}, size * mm, {}));
      dl.color (cloth);
      dl.begin (render::Prim::Triangles);
      dl.normal (Vec3 (0, 0, 1));
      dl.vertex (Vec3 ());
      dl.vertex (Vec3 (0, -.025f, 0));
      dl.vertex (Vec3 (.044f, -.009f, .004f));
      dl.end ();
      dl.pop ();
    }

    void gateway (DrawList& dl, bool stone, bool cutaway = false) {
      for (int side : { -1, 1 }) {
        if (side == 1 && cutaway)
          continue;
        for (int i = 0; i < 4; ++i)
          block (dl,
                 stone ? (i % 2 ? wet : clay) : (i % 2 ? bark : pine),
                 0,
                 16 + i * 32,
                 side * 84,
                 stone ? 152 : 48,
                 31,
                 50 - i * 4);
        if (stone) {
          for (int x : { -67, 67 }) {
            block (dl, clay, x, 82, side * 92, 52, 172, 56);
            for (int a : { -1, 1 })
              block (dl, honey, x + a * 18, 178, side * 92, 17, 22, 54);
            block (dl, bark, x, 122, side * 121, 9, 24, 3);
          }
        }
      }
      block (dl, stone ? clay : bark, 0, 122, 0, stone ? 158 : 57, 33, 194);
      if (stone) {
        for (int i = -3; i <= 3; ++i)
          block (dl, honey, i * 21, 146, 0, 14, 21, 162);
        dl.translate (displacement (62 * mm, 174 * mm, -88 * mm));
        flag (dl, scarlet, 78);
      } else {
        block (dl, scarlet, 0, 148, 0, 65, 17, 223);
        block (dl, pine, 0, 164, 0, 62, 14, 159);
      }
    }
  }

  FrameCameraReading
  camera (const Play& p, const KalnaSite& k, aspect_ratio_t aspect) {
    if (p.age < seconds_t {}) {
      const auto t = 1.f + seconds_value (p.age) / 1.6f;
      // Shrink on the way in, below the wooden rail under the seat.
      const auto at = k.playhouse.world (displacement (
        Vec3 (-.35f, .048f + .73f * (1 - t) * (1 - t), 2.4f - 1.24f * t)));
      const auto forward = unit_direction (normalized (
        -direction_value (k.playhouse.forward) - Vec3 (0, .44f * (1 - t), 0)));
      return { .position = at,
               .forward = forward,
               .view = Mat4::look_at (
                         Vec3 (), direction_value (forward), Vec3 (0, 1, 0)) *
                       Mat4::translation (-position_value (at)),
               .field_of_view = 66.f * u::deg };
    }
    const auto tray = sand::frame (k);
    const bool wide = p.wide || p.driving;
    const auto scale =
      std::clamp (1.55f / aspect.numerical_value_in (one), 1.f, 2.5f);
    const auto x = wide ? 17 * pitch : p.bike.x;
    const auto y =
      wide ? road : p.bike.y - (p.bike.y - height (p.course, x)) * .29f;
    // Come alongside the bike until the striped post is behind us.
    const auto trail =
      std::min (x, 108 * mm) - (p.bike.aboard ? 188 * mm : 0 * mm);
    const auto eye = wide ? point (x, y + 975 * mm * scale, 252 * mm * scale)
                          : point (x - trail,
                                   y + (p.bike.aboard ? 215 : 93) * mm * scale,
                                   (p.bike.aboard ? 360 : 191) * mm * scale);
    const auto target =
      wide ? point (x, y, -126 * mm) : point (x + 48 * mm, y + 49 * mm);
    const auto world = [&] (displacement_t d) {
      return along (tray.across (), x_of (d)) + along (tray.forward, z_of (d)) +
             displacement ({}, y_of (d), {});
    };
    const auto offset = world (eye);
    const auto at = tray.at + as_move (offset);
    const auto forward =
      unit_direction (normalized (displacement_value (world (target - eye))));
    return { .position = at,
             .forward = forward,
             .view = Mat4::look_at (
                       Vec3 (), direction_value (forward), Vec3 (0, 1, 0)) *
                     Mat4::translation (-position_value (at)),
             .field_of_view = (wide ? 54.f : 53.f) * u::deg,
             .eye_residual = eye_residual (tray.at, offset, at) };
  }

  void draw (DrawList& dl, const Play& p, bool casting) {
    if (!p.active) {
      gateway (dl, false);
      dl.translate (displacement ({}, 170 * mm, 63 * mm));
      flag (dl, scarlet, 94);
      return;
    }
    const auto& c = p.course;
    const auto saved = dl.state ();
    dl.state ().cull = false;
    dl.material (0.f, .94f, .03f);
    // One continuous ribbon: the tyre probe and both lips of every
    // slice meet at exactly the same height, even at a fresh cut.
    for (int i = 0; i < last; ++i) {
      const auto a = i * pitch, b = a + pitch;
      const auto h = floor + c.bed[i] * mm, j = floor + c.bed[i + 1] * mm;
      const auto n = normalized (
        cross (displacement_value (point (b, j) - point (a, h)),
               displacement_value (point (a, h, -90 * mm) - point (a, h))));
      dl.begin (render::Prim::Quads);
      dl.color (c.hose || c.crossing == keep ? clay : honey);
      dl.normal (n);
      dl.vertex (point (a, h, 94 * mm));
      dl.vertex (point (b, j, 94 * mm));
      dl.vertex (point (b, j, -94 * mm));
      dl.vertex (point (a, h, -94 * mm));
      // The two faint ruts follow every new grade. Leave gaps at the
      // bottom of cuts so the unfilled parts read from the saddle.
      if (h > floor && j > floor) {
        dl.color (
          c.hose || c.crossing == keep ? wet : DisplayColor (.84f, .59f, .31f));
        for (int track : { -18, 18 }) {
          dl.vertex (point (a, h + mm, (track + 2) * mm));
          dl.vertex (point (b, j + mm, (track + 2) * mm));
          dl.vertex (point (b, j + mm, (track - 2) * mm));
          dl.vertex (point (a, h + mm, (track - 2) * mm));
        }
      }
      for (int side : { -1, 1 }) {
        dl.color (side == 1 ? clay : wet);
        dl.normal (normalized (
          displacement_value (point (a, h, side * mm) - point (a, h))));
        dl.vertex (point (a, h, side * 94 * mm));
        dl.vertex (point (b, j, side * 94 * mm));
        dl.vertex (point (b, floor, side * 94 * mm));
        dl.vertex (point (a, floor, side * 94 * mm));
      }
      dl.end ();
      if (c.water > floor) {
        place (dl, a + pitch / 2, c.water);
        block (dl, sea, 0, 0, 0, 47, 3, 193);
        block (dl, foam, 0, 2, (i * 31) % 160 - 80, 19, 1, 3);
        dl.pop ();
      }
      if (i > dock && i <= dock + c.planks) {
        place (dl, a, road);
        block (dl, i % 2 ? honey : pine, 0, -5, 0, 38, 10, 159 + i % 3 * 6);
        for (int side : { -1, 1 }) {
          block (dl, bark, 0, -14, side * 59, 46, 9, 11);
          block (dl, wet, 0, 1, side * 59, 4, 2, 4);
        }
        dl.pop ();
      }
    }
    if (!casting) {
      // The same faceted grains as the ordinary tray. Toss a fan off
      // the tyre on contact, switching to spray on the flooded bridge.
      dl.begin (render::Prim::Triangles);
      for (int i = 0; i < 1300; ++i) {
        const auto sample = [i] (int j) {
          return sand::detail::speck (i * 4 + j).numerical_value_in (one);
        };
        const auto x = last * pitch * sample (0);
        const auto z = (188 * sample (1) - 94) * mm;
        const auto h = height (c, x);
        if (h < c.water ||
            (station (x) > dock && station (x) <= dock + c.planks))
          continue;
        const auto size = (1 + sample (2) * (abs (z) > 29 * mm ? 6 : 1)) * mm;
        dl.color (sample (3) < .45f ? pine : clay);
        sand::detail::fleck (dl, point (x, h, z), size, i);
      }
      const auto& b = p.bike;
      if (!p.driving && p.speed > 40 * mm / u::s && b.y <= height (c, b.x) + mm)
        for (int i = 0; i < 24; ++i) {
          const auto t = std::fmod (seconds_value (p.age) * 3 + i / 24.f, 1.f);
          const auto at = point (b.x - (20 + 83 * t) * mm,
                                 b.y + (56 + i % 7 * 14) * t * (1 - t) * mm,
                                 (i % 9 - 4) * t * 7 * mm);
          dl.color (c.water >= road - 8 * mm ? foam : i % 2 ? honey : wet);
          sand::detail::fleck (dl, at, (3 - 2 * t) * mm, i);
        }
      dl.end ();
    }
    place (dl, -13 * mm, road);
    gateway (dl, false, !p.wide && !p.driving);
    dl.pop ();
    if (c.crossing == keep) {
      place (dl, castle * pitch, road);
      gateway (dl,
               true,
               !p.driving && !p.wide &&
                 abs (p.bike.x - castle * pitch) < 196 * mm);
      dl.pop ();
    }
    if (c.crossing == bridge) {
      place (dl, 5 * pitch, road, -76 * mm);
      for (int i = 0; i < bank - dock - 1 - c.planks - int (c.loaded); ++i)
        block (dl, i % 2 ? pine : honey, i % 3 * 3, i * 10, 0, 155, 9, 36);
      dl.pop ();
    }
    for (int i : { 6, 14, 22, 30, 34 }) {
      place (dl, i * pitch, height (c, i * pitch), -81 * mm);
      flag (dl,
            c.celebration > seconds_t {} || p.bike.x >= i * pitch ? mint
                                                                  : scarlet,
            i == 34 ? 145 : 80);
      dl.pop ();
    }
    place (dl, finish, height (c, finish));
    for (int i = 0; i < 10; ++i)
      for (int j = 0; j < 2; ++j)
        block (
          dl, (i + j) % 2 ? bark : foam, j * 15, 1, i * 15 - 68, 15, 2, 15);
    dl.pop ();
    place (dl, 18 * pitch, road, -159 * mm);
    block (dl, green, 0, 0, -95, 43, 44, 190);
    for (int z : { 0, 9, 18 }) {
      dl.translate (displacement ({}, {}, 9 * mm));
      dl.color (z == 9 ? honey : green);
      dl.torus (5 * mm, 21 * mm, 7, 16);
    }
    if (c.hose)
      for (int i = 0; i < 42; ++i) {
        const auto t = std::fmod (i / 42.f + seconds_value (p.age) * 1.4f, 1.f);
        dl.push ();
        dl.translate (displacement (
          (i % 7 - 3) * 3 * mm, (73 * t - 173 * t * t) * mm, 145 * t * mm));
        dl.color (i % 4 ? sea : foam);
        dl.sphere (6 * mm, 6, 4);
        dl.pop ();
      }
    dl.pop ();
    if (!casting) {
      dl.lit (false);
      place (dl, c.bucket, height (c, c.bucket) + 6 * mm);
      dl.rotate (PI * .5f * u::rad, 1, 0, 0);
      dl.color (c.loaded ? mint : honey);
      dl.torus (3 * mm, 51 * mm, 5, 32);
      dl.pop ();
      if (c.crossing == bridge && c.planks < bank - dock - 1) {
        place (dl, (c.loaded ? dock + 1 + c.planks : 5) * pitch, road);
        block (dl, mint, 0, 3, 0, 7, 3, 148);
        dl.pop ();
      }
      if (c.crossing < bridge) {
        // Marks at the two borrow piles match the empty scoop's ring.
        for (int end : { 1, 34 }) {
          place (dl, end * pitch, road, -125 * mm);
          for (int i = 0; i < 5; ++i)
            block (dl,
                   i % 2 ? clay : honey,
                   0,
                   i * 12,
                   0,
                   94 - 14 * i,
                   13,
                   78 - 10 * i);
          if (!c.loaded) {
            block (dl, mint, 0, 90, 0, 24, 5, 5);
            block (dl, mint, 0, 90, 0, 5, 24, 5);
          }
          dl.pop ();
        }
      }
      dl.lit (true);
    }
    const auto mark = [&] (const Bike& b, int lane) {
      place (dl, b.x - 28 * mm, b.y, (lane * 38 - 10) * mm);
      dl.rotate (b.tilt * .55f +
                   .055f * u::rad *
                     libm::sin (seconds_value (p.age) * 13 * u::rad),
                 0,
                 0,
                 1);
      flag (dl, b.waiting ? mint : scarlet, b.waiting ? 160 : 78);
      dl.pop ();
    };
    if (!p.driving)
      mark (p.bike, 0);
    for (int i = 0; i < p.count; ++i)
      mark (p.friends[i],
            p.driving && p.count == 1 ? 0
            : i == 0                  ? -1
            : i == 1                  ? 1
                                      : 0);
    dl.state (saved);
  }
}
