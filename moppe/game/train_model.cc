#include <moppe/game/mesh_primitives.hh>

#include <array>

namespace moppe::game {
  void build_train_car (render::DrawList& dl,
                        bool locomotive,
                        bool distant,
                        bool rear) {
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
    // Use the tangent across the neighbouring waterlines and stations, not
    // the normal of each facet. Keep the roof seam and end caps crisp.
    const auto skin = [&] (size_t i, int s, size_t j) {
      const auto row = contour (lines[i], s);
      const auto next =
        contour (lines[i + 1 < std::size (lines) ? i + 1 : i], s);
      const auto prev = contour (lines[i ? i - 1 : i], s);
      const auto across =
        row[j + 1 < row.size () ? j + 1 : j] - row[j ? j - 1 : j];
      dl.normal (normalized (cross (displacement_value (next[j] - prev[j]),
                                    displacement_value (across) * s)));
      dl.vertex (row[j]);
    };
    const DisplayColor lens = rear ? DisplayColor (1, .025f, .01f) : ivory;
    dl.material (.16f, .30f, .65f);
    dl.begin (render::Prim::Quads);
    for (size_t i = 0, next; i + 1 < std::size (lines); i = next) {
      // Collapse shallow changes in curvature but retain both edges of
      // the light strip, waist stripe and window band at either distance.
      next = i + 1;
      if (distant &&
          (i == 0 || i == 2 || i == 9 || i == 11 || i == 14 || i == 17))
        ++next;
      const auto a = contour (lines[i], 1), b = contour (lines[next], 1);
      const auto c = contour (lines[i], -1), d = contour (lines[next], -1);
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
          paint = lamp ? lens : rubber;
        if (i == 9 && j <= 1)
          paint = rubber;
        if (i == 11 || i == 12) {
          if (j == 0 || j == 3)
            paint = rubber;
          dl.material (.32f, .13f, .92f);
        }
        dl.lit (!lamp);
        if (locomotive) {
          dl.color (paint);
          skin (i, 1, j);
          skin (next, 1, j);
          skin (next, 1, j + 1);
          skin (i, 1, j + 1);
          skin (i, -1, j);
          skin (i, -1, j + 1);
          skin (next, -1, j + 1);
          skin (next, -1, j);
        } else {
          quad (a[j], b[j], b[j + 1], a[j + 1], paint);
          quad (c[j], c[j + 1], d[j + 1], d[j], paint);
        }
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

    if (locomotive) {
      // Swept snow fairing hides the lead axle from the platform.
      const auto plough = [&] (meters_t x) {
        return std::array { panel_point (x, .24f * m, 5.89f * m),
                            panel_point (x, .91f * m, 5.78f * m),
                            panel_point (x, .91f * m, 6.34f * m),
                            panel_point (x, .36f * m, 6.54f * m),
                            panel_point (x, .24f * m, 6.49f * m) };
      };
      section_mesh (dl, plough (-.97f * m), plough (.97f * m), iron);
      // Keep all three markers, even when the approaching train is tiny.
      dl.push ();
      dl.translate (panel_point (m0, 3.29f * m, 4.14f * m));
      dl.rotate (-1.107f * u::rad, axis_x);
      box (-.18f * m,
           -.076f * m,
           -.03f * m,
           .18f * m,
           .076f * m,
           .018f * m,
           rubber);
      dl.lit (false);
      box (
        -.14f * m, -.043f * m, .018f * m, .14f * m, .043f * m, .027f * m, lens);
      dl.lit (true);
      dl.pop ();
    }

    const auto collector_arm = [&] (meters_t x, meters_t r) {
      dl.push ();
      dl.translate (panel_point (x, 4.85f * m, -2.02f * m));
      for (int arm : { -1, 1 }) {
        dl.push ();
        dl.rotate (arm * .34f * u::rad, axis_x);
        box (-r, -r, -1.86f * m, r, r, m0, red);
        dl.pop ();
      }
      dl.pop ();
    };

    if (distant) {
      // No glass pass or cabin. Bake the shadow of the seats and reflected
      // sky into five bays, leaving the same cream vestibule doors.
      box (
        -1.26f * m, .47f * m, -5.69f * m, 1.26f * m, .94f * m, 5.69f * m, iron);
      for (int turn : { 0, 1 }) {
        dl.push ();
        dl.rotate (turn * (tau / 2), world_up);
        box (-1.04f * m,
             .085f * m,
             3.14f * m,
             1.04f * m,
             .61f * m,
             5.65f * m,
             rubber);
        if (turn || !locomotive)
          box (-.8f * m, 1.06f * m, end, .8f * m, 3.56f * m, 7.f * m, rubber);
        if (!locomotive) {
          dl.begin (render::Prim::Quads);
          const auto panel = [&] (meters_t x,
                                  meters_t y,
                                  meters_t high,
                                  meters_t z,
                                  meters_t far,
                                  DisplayColor paint) {
            quad (panel_point (x, y, z),
                  panel_point (x, high, z),
                  panel_point (x, high, far),
                  panel_point (x, y, far),
                  paint);
          };
          panel (1.46f * m, 1.82f * m, 3.12f * m, -end, end, red);
          panel (
            1.465f * m, 1.82f * m, 3.12f * m, -4.83f * m, 4.83f * m, rubber);
          for (int i = -2; i <= 2; ++i) {
            const meters_t z = i * (1.9f * m);
            panel (1.47f * m,
                   1.82f * m,
                   2.21f * m,
                   z - .87f * m,
                   z + .87f * m,
                   glass);
            panel (
              1.47f * m, 2.21f * m, 3.12f * m, z - .87f * m, z + .87f * m, sky);
          }
          for (int s : { -1, 1 }) {
            const meters_t z = s * (5.55f * m);
            panel (1.48f * m,
                   1.13f * m,
                   3.35f * m,
                   z - .54f * m,
                   z + .54f * m,
                   ivory);
            panel (1.49f * m,
                   1.85f * m,
                   3.09f * m,
                   z - .38f * m,
                   z + .38f * m,
                   glass);
          }
          dl.end ();
        }
        dl.pop ();
      }
      if (locomotive) {
        collector_arm (m0, .055f * m);
        box (-.98f * m,
             5.44f * m,
             -3.89f * m,
             .98f * m,
             5.535f * m,
             -3.65f * m,
             iron);
        box (-.74f * m,
             3.90f * m,
             -4.78f * m,
             .74f * m,
             4.25f * m,
             -1.67f * m,
             iron);
      }
      dl.plain ();
      return;
    }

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
      // Twin parked wipers on the raked glass. Each blade follows the
      // tangent of the screen just outboard of the centre section.
      dl.material (.43f, .41f, .14f);
      for (int s : { -1, 1 }) {
        dl.push ();
        dl.translate (panel_point (s * (.46f * m), 2.19f * m, 6.16f * m));
        dl.rotate (-1.067f * u::rad, axis_x);
        emit_cyl_z (dl,
                    m0,
                    m0,
                    -.04f * m,
                    .045f * m,
                    .043f * m,
                    .038f * m,
                    10,
                    rubber,
                    slate);
        dl.rotate (s * .24f * u::rad, axis_z);
        box (-.014f * m, m0, .024f * m, .014f * m, .81f * m, .044f * m, iron);
        dl.translate (panel_point (m0, .79f * m, m0));
        dl.rotate (-s * .30f * u::rad, axis_z);
        box (-.019f * m,
             -.49f * m,
             .008f * m,
             .019f * m,
             .49f * m,
             .026f * m,
             rubber);
        dl.pop ();
      }
      // Winged enamel badge below the glass.
      dl.push ();
      dl.translate (panel_point (m0, 1.97f * m, 6.516f * m));
      dl.rotate (-.942f * u::rad, axis_x);
      box (-.27f * m,
           -.017f * m,
           -.012f * m,
           .27f * m,
           .017f * m,
           .015f * m,
           steel);
      dl.rotate (tau / 8, axis_z);
      box (
        -.09f * m, -.09f * m, -.02f * m, .09f * m, .09f * m, .019f * m, ivory);
      box (-.055f * m,
           -.055f * m,
           .019f * m,
           .055f * m,
           .055f * m,
           .027f * m,
           wine);
      dl.pop ();
      // Lower cooling slot with a stainless lip and centre divider.
      dl.push ();
      dl.translate (panel_point (m0, .59f * m, 6.46f * m));
      dl.rotate (-.349f * u::rad, axis_x);
      box (-.8f * m, -.15f * m, -.03f * m, .8f * m, .15f * m, .01f * m, rubber);
      for (int k : { -1, 0, 1 }) {
        const meters_t y = k * (.075f * m);
        box (
          -.77f * m, y, -.01f * m, .77f * m, y + .019f * m, .022f * m, slate);
      }
      box (-.04f * m, -.15f * m, m0, .04f * m, .15f * m, .028f * m, iron);
      box (-.95f * m,
           -.245f * m,
           -.023f * m,
           .95f * m,
           -.219f * m,
           .028f * m,
           steel);
      dl.pop ();
      for (int s : { -1, 1 }) {
        dl.push ();
        dl.translate (panel_point (s * (1.47f * m), m0, m0));
        // Crew access, inset handle, window gasket and step.
        box (-.014f * m,
             1.08f * m,
             .18f * m,
             .014f * m,
             3.35f * m,
             .98f * m,
             rubber);
        box (
          -.018f * m, 1.12f * m, .21f * m, .018f * m, 3.32f * m, .95f * m, red);
        box (-.022f * m,
             2.08f * m,
             .28f * m,
             .022f * m,
             3.14f * m,
             .88f * m,
             rubber);
        box (-.025f * m,
             2.13f * m,
             .33f * m,
             .025f * m,
             3.09f * m,
             .83f * m,
             glass);
        box (-.033f * m,
             1.91f * m,
             .28f * m,
             .033f * m,
             1.946f * m,
             .45f * m,
             steel);
        box (
          -.15f * m, .86f * m, .20f * m, .035f * m, .91f * m, .96f * m, steel);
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
          dl.translate (panel_point (m0, 2.52f * m, (-.68f + .31f * i) * m));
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
        collector_arm (x, .037f * m);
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
        // Leather cases between the rack dividers, with brass clasps.
        for (int bay : { -2, 0, 1 }) {
          const meters_t z = (1.9f * bay + .26f * turn) * m;
          box (.81f * m,
               3.15f * m,
               z - .34f * m,
               1.22f * m,
               3.38f * m,
               z + .34f * m,
               bay ? oak : wine);
          for (int s : { -1, 1 }) {
            const meters_t strap = z + s * (.21f * m);
            box (.80f * m,
                 3.15f * m,
                 strap - .019f * m,
                 1.23f * m,
                 3.39f * m,
                 strap + .019f * m,
                 iron);
            box (.79f * m,
                 3.24f * m,
                 strap - .027f * m,
                 .81f * m,
                 3.29f * m,
                 strap + .027f * m,
                 gold);
          }
          box (.77f * m,
               3.26f * m,
               z - .08f * m,
               .81f * m,
               3.29f * m,
               z + .08f * m,
               rubber);
        }
        box (.742f * m,
             3.205f * m,
             -4.8f * m,
             .785f * m,
             3.225f * m,
             4.8f * m,
             steel);
        box (1.18f * m,
             1.752f * m,
             -4.76f * m,
             1.21f * m,
             1.799f * m,
             4.76f * m,
             oak);
        box (1.28f * m,
             1.815f * m,
             -4.76f * m,
             1.39f * m,
             1.83f * m,
             4.76f * m,
             slate);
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
               1.15f * m,
               z - .012f * m,
               1.495f * m,
               3.34f * m,
               z + .012f * m,
               rubber);
          box (1.48f * m,
               1.16f * m,
               z - .53f * m,
               1.49f * m,
               1.22f * m,
               z + .53f * m,
               gold);
          dl.push ();
          dl.translate (panel_point (1.48f * m, 1.70f * m, z + .43f * m));
          dl.rotate (tau / 4, world_up);
          emit_cyl_z (
            dl, m0, m0, m0, .02f * m, .08f * m, .07f * m, 12, iron, gold);
          emit_cyl_z (dl,
                      m0,
                      m0,
                      .02f * m,
                      .03f * m,
                      .044f * m,
                      .04f * m,
                      12,
                      rubber,
                      wool);
          dl.pop ();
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
      const auto pad = [&] (meters_t width,
                            meters_t low,
                            meters_t high,
                            meters_t back,
                            meters_t front,
                            meters_t radius,
                            DisplayColor fabric) {
        const auto profile = [&] (meters_t x) {
          return std::array { panel_point (x, low + radius, back),
                              panel_point (x, high - radius, back),
                              panel_point (x, high, back + radius),
                              panel_point (x, high, front - radius),
                              panel_point (x, high - radius, front),
                              panel_point (x, low + radius, front),
                              panel_point (x, low, front - radius),
                              panel_point (x, low, back + radius) };
        };
        section_mesh (dl, profile (-width), profile (width), fabric);
      };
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
          pad (.235f * m,
               1.49f * m,
               1.61f * m,
               -.22f * m,
               .28f * m,
               .035f * m,
               wool);
          for (int s : { -1, 1 }) {
            const meters_t edge = s * (.247f * m);
            // Bent steel supports under the cantilevered birch arms.
            dl.push ();
            dl.translate (panel_point (edge, m0, m0));
            const auto bracket = [&] (meters_t t) {
              return std::array { panel_point (t, 1.52f * m, -.20f * m),
                                  panel_point (t, 1.76f * m, -.16f * m),
                                  panel_point (t, 1.76f * m, .03f * m),
                                  panel_point (t, 1.52f * m, -.10f * m) };
            };
            section_mesh (dl, bracket (-.017f * m), bracket (.017f * m), iron);
            pad (.022f * m,
                 1.75f * m,
                 1.81f * m,
                 -.22f * m,
                 .22f * m,
                 .018f * m,
                 birch);
            dl.pop ();
          }
          dl.translate (panel_point (m0, 1.52f * m, -.20f * m));
          dl.rotate (-.14f * u::rad, axis_x);
          pad (.232f * m, m0, .65f * m, -.07f * m, .06f * m, .048f * m, wool);
          for (int s : { -1, 1 }) {
            dl.push ();
            dl.translate (panel_point (s * (.197f * m), m0, m0));
            pad (.034f * m,
                 .065f * m,
                 .575f * m,
                 .022f * m,
                 .098f * m,
                 .032f * m,
                 piping);
            dl.pop ();
          }
          box (-.19f * m,
               .12f * m,
               -.09f * m,
               .19f * m,
               .42f * m,
               -.07f * m,
               birch);
          box (-.043f * m,
               .397f * m,
               -.105f * m,
               .043f * m,
               .445f * m,
               -.07f * m,
               slate);
          pad (.225f * m,
               .54f * m,
               .697f * m,
               -.074f * m,
               .105f * m,
               .045f * m,
               piping);
          pad (.14f * m,
               .52f * m,
               .71f * m,
               -.083f * m,
               .115f * m,
               .048f * m,
               ivory);
          box (-.14f * m,
               .577f * m,
               .114f * m,
               .14f * m,
               .59f * m,
               .117f * m,
               wine);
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
