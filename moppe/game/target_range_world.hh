#pragma once

#include <moppe/game/pointing.hh>
#include <moppe/game/target_range.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/tube.hh>
#include <moppe/terrain/torus.hh>

namespace moppe::game {
  inline void draw_range_weapon (render::DrawList& dl,
                                 const TargetRange& g,
                                 const pointing_detail::Lens& lens) {
    dl.push ();
    dl.translate (lens.camera.position);
    dl.mult (Mat4::basis (direction_value (lens.right),
                          direction_value (lens.up),
                          -direction_value (lens.ahead)));
    const auto kick = std::max (0.f, 1.f - seconds_value (g.age) * 6.f);
    dl.translate (.156f, -.16f, -.29f + kick * .05f);
    dl.rotate ((.13f - .22f * scalar_value ((g.aim.x - lens.cx) / lens.focal)) *
                 u::rad,
               0,
               1,
               0);
    dl.rotate ((.06f + kick * .095f -
                .22f * scalar_value ((g.aim.y - lens.cy) / lens.focal)) *
                 u::rad,
               1,
               0,
               0);
    const auto mm = .001f * u::m;
    const auto shaft =
      [&] (meters_t y, meters_t start, meters_t end, meters_t radius) {
        dl.begin (render::Prim::Triangles);
        render::tube (dl,
                      displacement (0 * mm, y, -start),
                      displacement (0 * mm, y, -end),
                      radius,
                      24);
        dl.end ();
      };
    dl.lit (true);
    if (g.rocket) {
      dl.color (.19f, .22f, .105f);
      shaft (0 * mm, -180 * mm, 630 * mm, 60 * mm);
      dl.color (.055f, .065f, .052f);
      for (int z : { 45, 65, 330, 560, 625 })
        shaft (0 * mm, z * mm, (z + 16) * mm, 65 * mm);
      dl.color (.76f, .52f, .105f);
      shaft (0 * mm, 500 * mm, 518 * mm, 61 * mm);
    } else {
      dl.color (.31f, .115f, .047f);
      shaft (-32 * mm, -180 * mm, 435 * mm, 36 * mm);
      dl.material (.68f, .36f, .1f);
      dl.color (.095f, .108f, .125f);
      shaft (0 * mm, 0 * mm, 710 * mm, 13 * mm);
      shaft (0 * mm, -70 * mm, 211 * mm, 24 * mm);
      dl.color (.24f, .26f, .27f);
      shaft (0 * mm, -80 * mm, 15 * mm, 20 * mm);
      dl.begin (render::Prim::Triangles);
      render::tube (dl,
                    displacement (0 * mm, 0 * mm, 0 * mm),
                    displacement (68 * mm, -12 * mm, 20 * mm),
                    8 * mm,
                    12);
      dl.end ();
      dl.push ();
      dl.translate (.068f, -.012f, .02f);
      dl.sphere (16 * mm, 18, 10);
      dl.pop ();
      dl.color (.045f, .055f, .062f);
      for (int z : { 40, 54, 175, 189 })
        shaft (0 * mm, z * mm, (z + 7) * mm, 26 * mm);
      for (int z : { 240, 415 })
        shaft (-26 * mm, z * mm, (z + 18) * mm, 44 * mm);
      // Steel rings, saddle blocks and the windage and elevation caps.
      const auto axis = 61 * mm;
      shaft (axis, 60 * mm, 350 * mm, 17 * mm);
      for (int z : { 126, 238 }) {
        shaft (axis, z * mm, (z + 19) * mm, 22 * mm);
        dl.push ();
        dl.translate (displacement (0 * mm, 34 * mm, -(z + 9) * mm));
        dl.scale (.036f, .035f, .022f);
        dl.cube (1.f * u::m);
        dl.pop ();
        dl.begin (render::Prim::Triangles);
        render::tube (dl,
                      displacement (-22 * mm, 32 * mm, -(z + 9) * mm),
                      displacement (22 * mm, 32 * mm, -(z + 9) * mm),
                      6 * mm,
                      6);
        dl.end ();
      }
      for (int i = 0; i < 2; ++i) {
        dl.push ();
        dl.translate (displacement (0 * mm, axis, -187 * mm));
        dl.rotate (1.5708f * u::rad, 1 - i, i, 0);
        shaft (0 * mm, 0 * mm, 36 * mm, 15 * mm);
        for (int j : { 21, 25, 29 })
          shaft (0 * mm, j * mm, (j + 2) * mm, 17 * mm);
        dl.pop ();
      }
      shaft (axis, 282 * mm, 375 * mm, 29 * mm);
      shaft (axis, 53 * mm, 111 * mm, 27 * mm);
      dl.color (.13f, .14f, .145f);
      for (int j : { 57, 66, 72, 78, 84, 90, 359, 368 })
        shaft (axis, j * mm, (j + 3) * mm, 30 * mm);
      dl.color (.57f, .37f, .12f);
      shaft (axis, 99 * mm, 102 * mm, 28 * mm);
      dl.color (.012f, .018f, .022f);
      shaft (axis, 47 * mm, 55 * mm, 29 * mm);
      dl.push ();
      dl.translate (displacement (0 * mm, axis, -47 * mm));
      dl.torus (2 * mm, 25 * mm, 10, 36);
      dl.material (.5f, .09f, .95f);
      dl.color (.028f, .105f, .125f);
      dl.scale (1, 1, .28f);
      dl.sphere (23 * mm, 32, 14);
      dl.pop ();
      dl.material (.68f, .36f, .1f);
      dl.color (.045f, .055f, .062f);
      shaft (0 * mm, 675 * mm, 694 * mm, 17 * mm);
    }
    dl.color (.055f, .06f, .065f);
    dl.translate (0, g.rocket ? .075f : .03f, g.rocket ? -.57f : -.684f);
    dl.torus (3 * mm, 21 * mm, 8, 24);
    dl.scale (.005f, .023f, .007f);
    dl.translate (0, -.5f, 0);
    dl.cube (1.f * u::m);
    dl.pop ();
    dl.plain ();
  }

  inline void draw_range_props (render::DrawList& dl,
                                const TargetRange& range,
                                position_t eye,
                                plan_extent_t period) {
    const auto line = terrain::nearest_image (range.line, eye, period);
    if (length (plan (line) - plan (eye)) > 180.f * u::m)
      return;
    const auto box = [&] (meters_t x,
                          meters_t y,
                          meters_t z,
                          meters_t w,
                          meters_t h,
                          meters_t d) {
      dl.push ();
      dl.translate (displacement (x, y, z));
      dl.scale (meters_value (w), meters_value (h), meters_value (d));
      dl.cube (1.f * u::m);
      dl.pop ();
    };
    const auto zero = 0.f * u::m;
    dl.lit (true);
    dl.push ();
    dl.translate (line);
    dl.color (.54f, .31f, .14f);
    box (zero, .045f * u::m, zero, 4.f * u::m, .09f * u::m, 1.8f * u::m);
    dl.color (1.f, .63f, .05f);
    box (zero, .095f * u::m, .78f * u::m, 4.f * u::m, .02f * u::m, .09f * u::m);
    dl.pop ();
    for (int i = 0; i < 8; ++i) {
      dl.push ();
      dl.translate (terrain::nearest_image (range.props[i], eye, period));
      if (i < 5) {
        // Stagger the timber backstops with the slope of each lane.
        for (int plank = 0; plank < 10; ++plank) {
          dl.color ((.31f + .024f * ((plank * 7 + i) % 5)), .255f, .17f);
          box (zero,
               (-2.78f + plank * .43f) * u::m,
               1.f * u::m,
               2.64f * u::m,
               .415f * u::m,
               .29f * u::m);
          dl.color (.19f, .135f, .09f);
          for (int k = 0; k < 4; ++k)
            box (((plank * 11 + k * 7 + i) % 17 - 8) * .11f * u::m,
                 (-2.93f + plank * .43f + k * .095f) * u::m,
                 .85f * u::m,
                 (.32f + .08f * ((k + plank) % 5)) * u::m,
                 .014f * u::m,
                 .018f * u::m);
        }
        dl.color (.12f, .18f, .18f);
        box (zero,
             1.34f * u::m,
             1.f * u::m,
             2.65f * u::m,
             .15f * u::m,
             .5f * u::m);
        for (int side : { -1, 1 }) {
          box (side * 1.22f * u::m,
               -.84f * u::m,
               .8f * u::m,
               .12f * u::m,
               4.4f * u::m,
               .13f * u::m);
        }
        if (i == 0 || i == 4) {
          const auto edge = (i == 0 ? -1.22f : 1.22f) * u::m;
          box (edge,
               2.f * u::m,
               .8f * u::m,
               .07f * u::m,
               1.6f * u::m,
               .07f * u::m);
          dl.color (.94f, .13f, .025f);
          box (edge + .42f * u::m,
               2.55f * u::m,
               .8f * u::m,
               .84f * u::m,
               .5f * u::m,
               .04f * u::m);
        }
        dl.color (.35f, .2f, .09f);
        box (zero,
             -1.42f * u::m,
             .08f * u::m,
             .14f * u::m,
             2.94f * u::m,
             .14f * u::m);
      }
      if (i < 5) {
        if (range.down[i]) {
          const auto elapsed =
            range.age -
            (range.fired_rocket ? TargetRange::flight : seconds_t {});
          const auto t =
            range.broken[i]
              ? std::clamp (seconds_value (elapsed) * 4.f, 0.f, 1.f)
              : 1.f;
          dl.translate (0, -.74f, 0);
          dl.rotate (1.55f * t * t * u::rad, 1, 0, 0);
          dl.translate (0, .74f, 0);
        }
        dl.color (.08f, .1f, .12f);
        dl.push ();
        dl.scale (1, 1, .12f);
        dl.sphere (TargetRange::board * 1.07f, 40, 8);
        dl.pop ();
        dl.lit (false);
        for (int ring = 5; ring > 0; --ring) {
          if (ring % 2)
            dl.color (.36f, .018f, .009f);
          else
            dl.color (.57f, .52f, .44f);
          dl.push ();
          dl.translate (
            displacement (zero, zero, (-.14f + ring * .008f) * u::m));
          dl.scale (1, 1, .005f);
          dl.sphere (TargetRange::board * ring / 5.f, 40, 6);
          dl.pop ();
        }
        dl.lit (true);
      } else if (!range.down[i]) {
        dl.color (.38f, .255f, .14f);
        dl.cube (2.f * TargetRange::crate);
        dl.color (.13f, .085f, .04f);
        for (int j = -2; j <= 2; ++j)
          box (j * .18f * u::m,
               zero,
               -TargetRange::crate,
               .015f * u::m,
               1.f * u::m,
               .02f * u::m);
        dl.color (.57f, .395f, .22f);
        for (int side : { -1, 1 }) {
          const auto offset = side * .52f * u::m;
          box (offset, zero, zero, .12f * u::m, 1.2f * u::m, 1.2f * u::m);
          box (zero, offset, zero, 1.2f * u::m, .12f * u::m, 1.2f * u::m);
          dl.push ();
          dl.rotate (side * .785398f * u::rad, 0, 0, 1);
          box (
            zero, zero, -.60f * u::m, 1.38f * u::m, .105f * u::m, .05f * u::m);
          dl.pop ();
        }
      } else if (range.broken[i]) {
        const auto t =
          seconds_value (range.age - (range.fired_rocket ? TargetRange::flight
                                                         : seconds_t {}));
        if (t < .65f) {
          dl.color (.85f, .42f, .11f);
          for (int j = -4; j <= 4; ++j)
            box (j * t * u::m,
                 t * (3.f + (j * j) % 4 - 10.f * t) * u::m,
                 -t * (j % 3) * u::m,
                 .14f * u::m,
                 .22f * u::m,
                 .11f * u::m);
        }
      }
      dl.pop ();
    }
  }
}
