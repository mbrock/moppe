#pragma once

#include <moppe/render/tube.hh>
#include <moppe/shared/hola.hh>
#include <moppe/shared/mesh_primitives.hh>

namespace moppe::game::hola {
  constexpr DisplayColor linen { .98f, .89f, .69f }, sand { .79f, .67f, .48f },
    wood { .66f, .40f, .23f }, slat { .79f, .55f, .32f },
    bark { .34f, .19f, .12f }, lava { .21f, .19f, .18f },
    mint { .16f, .39f, .34f }, red { .75f, .22f, .12f },
    honey { 1.f, .63f, .16f }, brass { .76f, .51f, .17f },
    steel { .62f, .72f, .73f };

  // A cutting list in mm, measured from the bottom centre of each piece.
  struct Model {
    render::DrawList& dl;
    void box (int x, int z, int y, int w, int d, int h, DisplayColor c) const {
      mesh_primitives::emit_box (dl,
                                 (x - w / 2) * mm,
                                 y * mm,
                                 (z - d / 2) * mm,
                                 (x + w / 2) * mm,
                                 (y + h) * mm,
                                 (z + d / 2) * mm,
                                 c);
    }
    void round (int x,
                int z,
                int y,
                int h,
                int r,
                int top,
                DisplayColor c,
                int sides = 16) const {
      mesh_primitives::emit_cyl_y (
        dl, x * mm, z * mm, y * mm, (y + h) * mm, r * mm, top * mm, sides, c);
    }
    void
    rod (int x, int y, int z, int a, int b, int c, int r, DisplayColor colour)
      const {
      dl.color (colour);
      dl.begin (render::Prim::Triangles);
      render::tube (dl,
                    displacement (x * mm, y * mm, z * mm),
                    displacement (a * mm, b * mm, c * mm),
                    r * mm,
                    7);
      dl.end ();
    }
    void pivot (int x, int z, radians_t angle) const {
      dl.push ();
      dl.translate (displacement (x * mm, {}, z * mm));
      dl.rotate (angle, 0, 1, 0);
    }

    void tent (Yurt t, bool roof) const {
      const int r = t.radius;
      const auto trim = t.z > 0 ? mint : t.x > 0 ? red : brass;
      if (roof) {
        round (0, 0, 2550, 90, r + 200, r + 200, trim, panels);
        round (0, 0, 2640, 1160, r + 200, 840, linen, panels);
        round (0, 0, 3800, 90, 865, 865, bark);
        round (0, 0, 3890, 60, 780, 640, steel);
        for (int i = 0; i < panels; ++i) {
          pivot (0, 0, i * turn);
          rod (0, 2640, r + 200, 0, 3810, 840, 21, slat);
          if (i % 3 == 0)
            rod (0, 3960, 0, 0, 3940, 790, 28, bark);
          dl.pop ();
        }
        return;
      }
      round (0, 0, -50, 210, r + 230, r + 230, wood, panels);
      for (int i = 1; i < panels - 1; ++i) {
        pivot (0, 0, (i + .5f) * turn);
        const int w = r * 265 / 1000;
        box (0, r, 160, w, 82, 2390, linen);
        for (int y : { 210, 470, 2370 })
          box (0, r, y, w, 110, 115, trim);
        for (int sign : { -1, 1 }) {
          box (sign * w / 2, r, 160, 55, 165, 2400, bark);
          rod (-w / 2,
               1380 - sign * 820,
               r - 55,
               w / 2,
               1380 + sign * 820,
               r - 55,
               19,
               slat);
        }
        if (i >= 6 && i < 18) {
          box (0, r - 480, 160, w - 95, 720, 410, wood);
          box (0, r - 480, 570, w - 115, 750, 85, t.z > 0 ? mint : slat);
          box (0, r - 150, 720, w - 65, 190, 310, i % 3 ? slat : trim);
        }
        dl.pop ();
      }
      box (0, r, 2280, 2150, 210, 270, trim);
      for (int side : { -1, 1 }) {
        box (side * r / 4, r - 80, 160, 110, 180, 2160, bark);
        box (side * 1370, r + 1150, 100, 100, 100, 2300, wood);
      }
      box (0, r + 650, 2390, 3150, 1650, 110, slat);
      if (t.z < 0) {
        round (0, -1350, 160, 890, 420, 420, lava);
        for (int i = 0; i < 12; ++i) {
          pivot (0, -1350, 2 * i * turn);
          box (0, 418, 260, 80, 20, 470, red);
          round (0, 285, 1000, 160, 115, 74, i % 2 ? lava : bark, 7);
          dl.pop ();
        }
        round (0, -1350, 1040, 140, 210, 140, lava);
      } else {
        round (0, 0, 160, 310, 325, 325, bark);
        round (0, 0, 470, 60, 740, 740, slat);
        for (int i = 0; i < 6; ++i) {
          pivot (0, 0, i * 4 * turn);
          round (0, 1360, 160, 180, 390, 355, i % 2 ? red : mint);
          round (0, 500, 530, 110, 42, 57, linen);
          dl.pop ();
        }
      }
    }

    void baths () const {
      for (int i = 0; i < 64; ++i)
        box (-5000, -10900 + 150 * i, 35, 11700, 147, 60, i % 4 ? wood : slat);
      for (int x : pools) {
        for (int side : { -1, 1 }) {
          box (x + side * 1170, -8200, 95, 140, 4800, 915, linen);
          box (x, -8200 + side * 2310, 95, 2200, 180, 915, linen);
          const int post = x + side * 745;
          rod (post, 170, -4480, post, 1120, -4480, 38, steel);
          rod (post, 1120, -4480, post, 1860, -5700, 38, steel);
          rod (post, 1860, -5700, post, 1860, -6250, 38, steel);
          rod (post, 1860, -6250, post, 920, -6250, 38, steel);
        }
        for (int i = 0; i < 4; ++i) {
          box (x, -4480 - i * 320, 95, 1450, 315, 145 + i * 190, slat);
          box (x, -6300 - i * 320, 95, 1450, 315, 715 - i * 190, slat);
        }
        box (x, -5840, 960, 1450, 480, 50, slat);
        dl.material (0, .12f, .32f);
        box (x, -8200, 880, 2200, 4440, 35, { .10f, .67f, .69f });
        dl.material (0, .78f, .035f);
      }
      for (int x : { -8900, -6600, -3400, -1100 }) {
        rod (x, 90, -1330, x, 2490, -1330, 36, steel);
        rod (x, 2490, -1330, x, 2490, -710, 35, steel);
        round (x, -710, 2400, 80, 174, 105, steel);
        box (x, -690, 50, 1180, 1200, 50, wood);
      }
      box (-5000, -3890, 95, 1290, 640, 860, mint);
      box (-5000, -4010, 955, 120, 120, 1540, bark);
      mesh_primitives::emit_cyl_z (dl,
                                   -5000 * mm,
                                   2110 * mm,
                                   -4140 * mm,
                                   -3880 * mm,
                                   355 * mm,
                                   355 * mm,
                                   24,
                                   brass,
                                   linen);
      rod (-5000, 2110, -3870, -5160, 2250, -3870, 20, lava);
      rod (-5000, 2110, -3870, -4810, 2200, -3870, 18, lava);
    }

    void pavilion () const {
      box (-7150, 13875, 25, 11400, 6250, 75, wood);
      for (int x : { -12600, -7000, -1700 })
        for (int z : { 11000, 16800 })
          box (x, z, 100, 180, 180, 2750, bark);
      for (int i = 0; i < 60; ++i)
        box (
          -13050 + i * 200, 13875, 2800, 196, 7100, 145, i % 3 ? slat : wood);
      box (-9900, 12000, 100, 5600, 2200, 2360, wood);
      for (int i = 0; i < 4; ++i) {
        const int x = -11750 + i * 1650;
        box (x, 15950, 100, 1640, 2100, 2360, slat);
        for (int j = 0; j < 10; ++j)
          box (
            x - 675 + 150 * j, 14870, 190, 150, 100 + j % 2 * 40, 2080, mint);
      }
      for (int i = 0; i < 30; ++i) {
        int x = -6750 + 300 * (i % 10), y = 100 + 660 * (i / 10);
        box (x, 11900, y, 292, 600, 650, wood);
        box (x + 90, 12210, y + 315, 40, 50, 70, brass);
      }
      box (-3000, 16500, 100, 2500, 750, 895, mint);
      box (-3000, 16500, 995, 2630, 840, 65, slat);
      for (int i = 0; i < 4; ++i)
        box (-3600, 16500, 1060 + 85 * i, 640, 450, 80, linen);
      // Raised timber letters over the welcome desk.
      box (-3100, 16960, 2030, 2900, 130, 715, mint);
      constexpr int letters[][5] { { 5, 5, 7, 5, 5 },
                                   { 7, 5, 5, 5, 7 },
                                   { 4, 4, 4, 4, 7 },
                                   { 7, 5, 7, 5, 5 } };
      for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 5; ++j)
          for (int k = 0; k < 3; ++k)
            if (letters[i][j] & (4 >> k))
              box (-3940 + 480 * i + 120 * k,
                   17045,
                   2570 - 120 * j,
                   121,
                   60,
                   121,
                   linen);
      for (int x : { 5000, 9400 })
        box (x, 17000, 0, 150, 150, 2860, bark);
      for (int i = 0; i < 8; ++i) {
        int x = 5100 + 1400 * (i % 4), z = 15700 + 1750 * (i / 4);
        box (x, z, 2800, 1400, 1750, 70, steel);
        box (x, z, 2870, 1340, 1690, 20, { .11f, .22f, .38f });
      }
      for (int x : { 6200, 8200 })
        box (x, 17000, 60, 1650, 1100, 2000, steel);
    }

    void terrace () const {
      box (17000, 14000, 2630, 9400, 3800, 140, slat);
      for (int x : { 12500, 21500 })
        for (int z : { 12400, 15600 })
          box (x, z, 0, 160, 160, 2700, wood);
      for (int i : { -1, 0, 1 }) {
        for (int x : { 17000 + 3000 * i, -18000 + 2300 * i }) {
          int w = x > 0 ? 2150 : 1300;
          box (x, 14000, 70, w, 2800, 240, wood);
          box (x, 14000, 310, w, 2800, 180, linen);
          box (x, 13000, 490, w - 150, 550, 160, mint);
          box (x, 14900, 490, w, 610, 45, red);
        }
        int x = 17000 + 2400 * i;
        for (int z : { -10000, -6000 })
          box (x, z, 10, 140, 140, 1820, bark);
        for (int j = -8; j <= 8; ++j)
          box (x,
               -8000 + j * 224,
               570 + 14 * j * j,
               1040 - 8 * j * j,
               265,
               86,
               j % 3 ? linen : red);
      }
      for (int i = -5; i <= 5; ++i) {
        pivot (8700, 3800, i * turn);
        box (0, -3020, 50, 810, 850, 435, red);
        box (0, -3020, 485, 780, 790, 100, linen);
        box (0, -3330, 585, 830, 150, 540, red);
        dl.pop ();
      }
      round (8700, 3800, 30, 70, 1840, 1840, wood, 32);
      box (17100, 4450, 50, 5500, 1150, 760, slat);
      for (int i = 0; i < 6; ++i)
        for (int side : { -1, 1 }) {
          int x = 14850 + i * 900;
          round (x, 4450 + side * 1050, 40, 460, 230, 290, mint);
          round (x, 4450 + side * 380, 810, 125, 45, 58, linen);
        }
      box (15000, 1250, 100, 2000, 870, 900, mint);
      for (int x : { 14100, 15900 })
        box (x, 1250, 1000, 80, 80, 1300, bark);
      for (int i = 0; i < 11; ++i)
        box (13900 + i * 220, 1250, 2300, 220, 1460, 120, i % 2 ? linen : mint);
      for (int x : { 15800, 20500 }) {
        round (x, 7950, 40, 2350, 50, 50, bark);
        round (x, 7950, 650, 100, 810, 810, wood);
        round (x, 7950, 2260, 480, 1720, 140, x > 18000 ? linen : red, 10);
      }
    }

    void garden () const {
      box (0, 0, -200, 50000, 40000, 224, { .31f, .25f, .21f });
      box (0, 6000, 24, 4000, 28000, 26, sand);
      box (1200, 4570, 24, 27700, 8540, 34, sand);
      box (17400, 4800, 24, 10100, 10400, 40, sand);
      for (int i = 0; i < 4; ++i) {
        round (
          1900, 4100, 60 + i * 300, 240, 820 - i * 55, 760 - i * 55, lava, 10);
        round (
          1900, 4100, 300 + i * 300, 60, 690 - i * 55, 690 - i * 55, honey);
      }
      for (int i = 0; i < 57; ++i) {
        int x = -22400 + i * 800, z = -14600 + (i % 6) * 115;
        round (x, z, 0, 890 + (i * 331) % 930, 800, 460, lava, 7);
      }
      // A band of volcanic stones and agaves between the two paths.
      for (int i = 0; i < 18; ++i) {
        const int x = -8900 + 350 * i, z = 5100 + (i * 431) % 730;
        round (x, z, 55, 250 + i % 3 * 65, 410, 280, lava, 7);
        for (int j = 0; j < 7; ++j) {
          pivot (x, z, j * turn * 24 / 7);
          rod (0,
               250,
               0,
               0,
               460 + (j + i) % 4 * 130,
               390,
               72,
               j % 2 ? mint : DisplayColor { .43f, .56f, .30f });
          dl.pop ();
        }
      }
      for (auto [x, z] : palms) {
        round (x, z, 0, 4400, 255, 138, bark, 9);
        for (int i = 0; i < 13; ++i) {
          pivot (x, z, turn * i * 24 / 13);
          const int h = 4620 + i % 3 * 230;
          auto leaf = i % 2 ? DisplayColor { .32f, .48f, .16f }
                            : DisplayColor { .18f, .34f, .10f };
          rod (0, 4280, 0, 0, h, 1070, 100, leaf);
          for (int j = 0; j < 9; ++j) {
            dl.push ();
            dl.translate (
              displacement ({}, (h - 22 * j * j) * mm, (990 + 162 * j) * mm));
            dl.rotate (j * .15f * u::rad, 1, 0, 0);
            box (0, 0, 0, 440 - j * 40, 330, 55, leaf);
            dl.pop ();
          }
          rod (0, 0, 190, 0, 420 + i % 4 * 160, 850, 110, mint);
          dl.pop ();
        }
      }
    }
  };
}
