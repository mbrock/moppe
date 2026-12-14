#include <moppe/game/mesh_primitives.hh>

#include <array>

namespace moppe::game {
  void build_train_car (render::DrawList& dl, bool locomotive) {
    using namespace mesh_primitives;
    using u::m;
    const DisplayColor red (.88f, .085f, .105f), wine (.52f, .04f, .08f);
    const DisplayColor ivory (1, .94f, .79f), gold (1, .64f, .16f);
    const DisplayColor rubber (.055f, .07f, .095f), iron (.17f, .2f, .24f);
    const DisplayColor slate (.31f, .36f, .40f), steel (.70f, .75f, .78f);
    const DisplayColor glass (.075f, .18f, .24f), sky (.19f, .34f, .42f);
    const DisplayColor birch (.89f, .69f, .44f), oak (.56f, .31f, .16f);
    const DisplayColor wool (.09f, .36f, .41f), piping (.22f, .53f, .53f);
    const meters_t end = 6.52f * m;
    const auto box = [&] (meters_t x,
                          meters_t y,
                          meters_t z,
                          meters_t right,
                          meters_t top,
                          meters_t front,
                          DisplayColor color) {
      emit_box (dl, x, y, z, right, top, front, color);
    };

    // Horizontal waterlines. The chin projects beyond the wraparound visor;
    // each successive section pulls its shoulders further aft on the climb
    // to the roof. Carry the same enamel and pinstripes down the whole set.
    struct Line {
      meters_t height, width, tip;
      DisplayColor paint;
    };
    const Line lines[] = { { .84f * m, 1.19f * m, 6.34f * m, iron },
                           { .99f * m, 1.34f * m, 6.56f * m, wine },
                           { 1.21f * m, 1.43f * m, 6.77f * m, red },
                           { 1.46f * m, 1.46f * m, 6.86f * m, red },
                           { 1.52f * m, 1.46f * m, 6.86f * m, red },
                           { 1.59f * m, 1.46f * m, 6.85f * m, red },
                           { 1.65f * m, 1.46f * m, 6.83f * m, ivory },
                           { 1.69f * m, 1.46f * m, 6.81f * m, red },
                           { 1.75f * m, 1.46f * m, 6.77f * m, rubber },
                           { 1.82f * m, 1.46f * m, 6.71f * m, red },
                           { 2.14f * m, 1.46f * m, 6.27f * m, rubber },
                           { 2.21f * m, 1.46f * m, 6.14f * m, glass },
                           { 2.97f * m, 1.46f * m, 4.74f * m, sky },
                           { 3.12f * m, 1.46f * m, 4.46f * m, rubber },
                           { 3.23f * m, 1.46f * m, 4.25f * m, red },
                           { 3.50f * m, 1.44f * m, 3.71f * m, red },
                           { 3.68f * m, 1.36f * m, 3.27f * m, wine },
                           { 3.81f * m, 1.21f * m, 2.91f * m, slate },
                           { 3.90f * m, .98f * m, 2.58f * m, slate },
                           { 3.93f * m, .68f * m, 2.31f * m, slate } };
    const auto contour = [&] (Line l, int side) {
      const auto p = [&] (meters_t width, meters_t z) {
        return panel_point (side * width, l.height, z);
      };
      const meters_t w = l.width, t = l.tip;
      return std::array { p (w, -end),
                          p (w, locomotive ? 1.0f * m : end),
                          p (.98f * w, t * .60f),
                          p (.91f * w, t * .77f),
                          p (.79f * w, t * .88f),
                          p (.64f * w, t * .94f),
                          p (.41f * w, t * .985f),
                          p (.13f * w, t),
                          p (m0, t) };
    };
    const auto quad = [&] (displacement_t a,
                           displacement_t b,
                           displacement_t c,
                           displacement_t d,
                           DisplayColor color) {
      dl.color (color);
      // Average the two triangles on a twisting panel symmetrically.
      dl.normal (normalized (
        cross (displacement_value (c - a), displacement_value (d - b))));
      dl.vertex (a);
      dl.vertex (b);
      dl.vertex (c);
      dl.vertex (d);
    };
    dl.material (.16f, .30f, .65f);
    dl.begin (render::Prim::Quads);
    for (size_t i = 0; i + 1 < std::size (lines); ++i) {
      const auto a = contour (lines[i], 1), b = contour (lines[i + 1], 1);
      const auto c = contour (lines[i], -1), d = contour (lines[i + 1], -1);
      quad (a[0], c[0], d[0], b[0], wine);
      if (!locomotive) {
        quad (c[1], a[1], b[1], d[1], wine);
        // Leave the daylight opening entirely clear, including the lining.
        if (i >= 9 && i < 13)
          continue;
      }
      const size_t count = locomotive ? a.size () - 1 : 1;
      for (size_t j = 0; j < count; ++j) {
        DisplayColor paint = lines[i].paint;
        const bool lamp = i == 4 && j >= 4 && j <= 6;
        if (i >= 3 && i <= 5 && j >= 4 && j <= 6)
          paint = lamp ? ivory : rubber;
        if (i == 9 && j <= 1)
          paint = rubber;
        if (i == 11 || i == 12) {
          if (j == 0 || j == 3)
            paint = rubber;
          dl.material (.32f, .13f, .92f);
        }
        dl.lit (!lamp);
        quad (a[j], b[j], b[j + 1], a[j + 1], paint);
        quad (c[j], c[j + 1], d[j + 1], d[j], paint);
        dl.lit (true);
        dl.material (.16f, .30f, .65f);
      }
    }
    for (bool roof : { false, true }) {
      const auto l = roof ? lines[std::size (lines) - 1] : lines[0];
      const auto a = contour (l, roof ? 1 : -1);
      const auto b = contour (l, roof ? -1 : 1);
      // The last two points share a flat face across the centreline.
      const size_t count = locomotive ? a.size () - 2 : 1;
      for (size_t j = 0; j < count; ++j)
        quad (a[j], b[j], b[j + 1], a[j + 1], l.paint);
    }
    dl.end ();

    // Recessed bogies below the side skirts, bellows at coupled ends only.
    dl.material (.44f, .54f, 0);
    box (-1.19f * m, .41f * m, -2.60f * m, 1.19f * m, .9f * m, 2.60f * m, iron);
    for (int turn : { 0, 1 }) {
      dl.push ();
      dl.rotate (turn * (tau / 2), world_up);
      for (const meters_t z : { 3.33f * m, 5.45f * m }) {
        dl.push ();
        dl.translate (panel_point (m0, .46f * m, z));
        dl.rotate (tau / 4, world_up);
        emit_cyl_z (dl,
                    m0,
                    m0,
                    -1.12f * m,
                    1.12f * m,
                    .13f * m,
                    .13f * m,
                    10,
                    iron,
                    steel);
        for (int s : { -1, 1 }) {
          const meters_t x = s * (.75f * m);
          emit_cyl_z (dl,
                      m0,
                      m0,
                      x - .09f * m,
                      x + .09f * m,
                      .46f * m,
                      .46f * m,
                      16,
                      steel,
                      iron);
        }
        dl.pop ();
      }
      for (int s : { -1, 1 }) {
        const meters_t x = s * (.98f * m);
        box (x - .09f * m,
             .34f * m,
             3.06f * m,
             x + .09f * m,
             .58f * m,
             5.72f * m,
             iron);
        emit_cyl_y (
          dl, x, 4.39f * m, .56f * m, .91f * m, .27f * m, .27f * m, 10, rubber);
      }
      const meters_t skirt = locomotive ? 4.55f * m : 5.79f * m;
      box (1.24f * m, .54f * m, -skirt, 1.33f * m, 1.03f * m, skirt, rubber);
      box (
        1.33f * m, .58f * m, -2.68f * m, 1.36f * m, 1.02f * m, 2.68f * m, wine);
      if (!locomotive || turn) {
        box (-.77f * m, 1.08f * m, end, .77f * m, 3.53f * m, 7 * m, rubber);
        for (int i : { 0, 1, 2 }) {
          const meters_t z = (6.56f + .15f * i) * m;
          box (
            -.82f * m, 1.06f * m, z, .82f * m, 3.58f * m, z + .06f * m, iron);
        }
        box (-.17f * m, .64f * m, 6.28f * m, .17f * m, 1.09f * m, 7 * m, iron);
      }
      dl.pop ();
    }

    if (locomotive) {
      for (int s : { -1, 1 }) {
        dl.push ();
        dl.translate (panel_point (s * (1.47f * m), m0, m0));
        // Louver banks and the twin diamonds of the line.
        for (int i : { 0, 1, 2 }) {
          const meters_t z = (-5.25f + 1.52f * i) * m;
          for (int k = 0; k < 7; ++k) {
            const meters_t y = (2.10f + .14f * k) * m;
            box (-.024f * m,
                 y,
                 z - .68f * m,
                 .024f * m,
                 y + .046f * m,
                 z + .68f * m,
                 slate);
          }
        }
        for (int i : { -1, 1 }) {
          dl.push ();
          dl.translate (panel_point (m0, 2.52f * m, (-.36f + .31f * i) * m));
          dl.rotate (tau / 8, axis_x);
          box (-.02f * m,
               -.22f * m,
               -.22f * m,
               .02f * m,
               .22f * m,
               .22f * m,
               ivory);
          box (
            -.03f * m, -.14f * m, -.14f * m, .03f * m, .14f * m, .14f * m, red);
          dl.pop ();
        }
        dl.pop ();
      }
      // Asymmetric collector with twin upper links and carbon strips.
      box (-.78f * m,
           3.90f * m,
           -4.78f * m,
           .78f * m,
           4.02f * m,
           -1.67f * m,
           iron);
      for (int s : { -1, 1 }) {
        const meters_t x = s * (.39f * m);
        for (auto z : { -4.43f * m, -2.03f * m })
          emit_cyl_y (
            dl, x, z, 4.02f * m, 4.19f * m, .095f * m, .07f * m, 8, ivory);
        box (x - .05f * m,
             4.17f * m,
             -4.51f * m,
             x + .05f * m,
             4.25f * m,
             -1.97f * m,
             iron);
        dl.push ();
        dl.translate (panel_point (x, 4.85f * m, -2.02f * m));
        for (int arm : { -1, 1 }) {
          dl.push ();
          dl.rotate (arm * .34f * u::rad, axis_x);
          box (
            -.037f * m, -.037f * m, -1.86f * m, .037f * m, .037f * m, m0, red);
          dl.pop ();
        }
        dl.pop ();
      }
      box (-.98f * m,
           5.44f * m,
           -3.89f * m,
           .98f * m,
           5.50f * m,
           -3.65f * m,
           iron);
      for (auto z : { -3.89f * m, -3.69f * m })
        box (
          -.87f * m, 5.50f * m, z, .87f * m, 5.535f * m, z + .04f * m, steel);
    } else {
      dl.material (0, .67f, .08f);
      box (-1.35f * m,
           1.04f * m,
           -6.48f * m,
           1.35f * m,
           1.15f * m,
           6.48f * m,
           iron);
      box (-1.32f * m,
           3.44f * m,
           -6.48f * m,
           1.32f * m,
           3.62f * m,
           6.48f * m,
           ivory);
      for (int turn : { 0, 1 }) {
        dl.push ();
        dl.rotate (turn * (tau / 2), world_up);
        box (-1.40f * m,
             1.14f * m,
             6.39f * m,
             1.40f * m,
             3.48f * m,
             6.50f * m,
             birch);
        box (-.59f * m,
             1.15f * m,
             6.33f * m,
             .59f * m,
             3.24f * m,
             6.40f * m,
             steel);
        box (-.46f * m,
             1.81f * m,
             6.32f * m,
             .46f * m,
             3.09f * m,
             6.34f * m,
             glass);
        box (-.015f * m,
             1.15f * m,
             6.31f * m,
             .015f * m,
             3.24f * m,
             6.33f * m,
             iron);

        // Lined window reveals, birch ledge, luggage shelf and cove light.
        box (1.32f * m,
             1.14f * m,
             -6.4f * m,
             1.39f * m,
             1.79f * m,
             6.4f * m,
             ivory);
        box (1.20f * m,
             1.76f * m,
             -4.76f * m,
             1.45f * m,
             1.82f * m,
             4.76f * m,
             birch);
        box (1.21f * m,
             1.745f * m,
             -4.76f * m,
             1.34f * m,
             1.76f * m,
             4.76f * m,
             oak);
        box (1.29f * m,
             3.12f * m,
             -6.4f * m,
             1.43f * m,
             3.52f * m,
             6.4f * m,
             ivory);
        box (.77f * m,
             3.09f * m,
             -4.8f * m,
             1.36f * m,
             3.15f * m,
             4.8f * m,
             birch);
        box (
          .74f * m, 3.07f * m, -4.8f * m, .78f * m, 3.21f * m, 4.8f * m, oak);
        dl.lit (false);
        box (
          .38f * m, 3.42f * m, -6.3f * m, .53f * m, 3.45f * m, 6.3f * m, ivory);
        box (
          .82f * m, 3.07f * m, -4.7f * m, .91f * m, 3.10f * m, 4.7f * m, ivory);
        dl.lit (true);
        for (int i = -2; i <= 3; ++i) {
          const meters_t z = (1.90f * i - .95f) * m;
          box (1.32f * m,
               1.94f * m,
               z - .08f * m,
               1.46f * m,
               3.00f * m,
               z + .08f * m,
               rubber);
          for (bool top : { false, true }) {
            const meters_t y = top ? 3.00f * m : 1.82f * m;
            const meters_t a = top ? .08f * m : .20f * m;
            const meters_t b = top ? .20f * m : .08f * m;
            const auto flare = [&] (meters_t x) {
              return std::array { panel_point (x, y, z - a),
                                  panel_point (x, y + .12f * m, z - b),
                                  panel_point (x, y + .12f * m, z + b),
                                  panel_point (x, y, z + a) };
            };
            section_mesh (dl, flare (1.32f * m), flare (1.46f * m), rubber);
          }
          box (1.30f * m,
               1.82f * m,
               z - .075f * m,
               1.33f * m,
               3.10f * m,
               z + .075f * m,
               birch);
          box (.76f * m,
               3.15f * m,
               z - .02f * m,
               1.31f * m,
               3.45f * m,
               z + .02f * m,
               steel);
        }
        for (int s : { -1, 1 }) {
          const meters_t z = s * (5.55f * m);
          const meters_t jamb = s * (5.65f * m);
          box (1.31f * m,
               1.16f * m,
               jamb - .85f * m,
               1.40f * m,
               3.40f * m,
               jamb + .85f * m,
               ivory);
          box (1.40f * m,
               1.82f * m,
               jamb - .87f * m,
               1.455f * m,
               3.12f * m,
               jamb + .87f * m,
               red);
          box (1.45f * m,
               1.08f * m,
               z - .58f * m,
               1.47f * m,
               3.39f * m,
               z + .58f * m,
               rubber);
          box (1.47f * m,
               1.13f * m,
               z - .54f * m,
               1.48f * m,
               3.35f * m,
               z + .54f * m,
               ivory);
          box (1.30f * m,
               1.85f * m,
               z - .38f * m,
               1.49f * m,
               3.09f * m,
               z + .38f * m,
               glass);
          box (1.48f * m,
               1.66f * m,
               z + .40f * m,
               1.51f * m,
               1.78f * m,
               z + .50f * m,
               gold);
          box (1.20f * m,
               .94f * m,
               z - .57f * m,
               1.5f * m,
               1.02f * m,
               z + .57f * m,
               steel);
          emit_cyl_y (dl,
                      1.21f * m,
                      z - .54f * m,
                      1.15f * m,
                      3.44f * m,
                      .025f * m,
                      .025f * m,
                      8,
                      gold);
        }
        dl.pop ();
      }

      // Two plus one, the single on the platform side. The head rolls sit
      // below seated eye height so the landscape stays visible along the car.
      dl.material (0, .74f, 0, .32f);
      for (int row = -4; row <= 4; ++row) {
        for (auto x : { -.99f * m, -.45f * m, .84f * m }) {
          dl.push ();
          dl.translate (panel_point (x, m0, row * (1.04f * m)));
          box (-.14f * m,
               1.15f * m,
               -.16f * m,
               .14f * m,
               1.51f * m,
               .14f * m,
               slate);
          box (-.24f * m,
               1.49f * m,
               -.22f * m,
               .24f * m,
               1.61f * m,
               .28f * m,
               wool);
          for (int s : { -1, 1 }) {
            const meters_t edge = s * (.247f * m);
            box (edge - .022f * m,
                 1.75f * m,
                 -.22f * m,
                 edge + .022f * m,
                 1.81f * m,
                 .22f * m,
                 birch);
          }
          dl.translate (panel_point (m0, 1.52f * m, -.20f * m));
          dl.rotate (-.14f * u::rad, axis_x);
          box (-.24f * m, m0, -.07f * m, .24f * m, .67f * m, .06f * m, wool);
          box (-.19f * m,
               .12f * m,
               -.09f * m,
               .19f * m,
               .42f * m,
               -.07f * m,
               birch);
          box (-.236f * m,
               .58f * m,
               -.074f * m,
               .236f * m,
               .69f * m,
               .08f * m,
               piping);
          box (-.155f * m,
               .53f * m,
               -.08f * m,
               .155f * m,
               .71f * m,
               .092f * m,
               ivory);
          dl.pop ();
        }
      }

      const auto before = dl.state ();
      auto glazing = before;
      glazing.glass = glazing.blend = true;
      glazing.depth_write = false;
      dl.state (glazing);
      dl.material (.06f, .13f, .58f);
      dl.color (sky, .09f);
      dl.begin (render::Prim::Quads);
      for (int s : { -1, 1 }) {
        dl.normal (s > 0 ? axis_x : -axis_x);
        const meters_t x = s * (1.42f * m), z = s * (4.75f * m);
        emit_vertex (dl, x, 1.82f * m, -z);
        emit_vertex (dl, x, 3.12f * m, -z);
        emit_vertex (dl, x, 3.12f * m, z);
        emit_vertex (dl, x, 1.82f * m, z);
      }
      dl.end ();
      dl.state (before);
    }
    dl.plain ();
  }
}
