#include <moppe/game/mesh_primitives.hh>

#include <array>

namespace moppe::game {
  void build_train_car (render::DrawList& dl, bool locomotive) {
    using namespace mesh_primitives;
    using u::m;
    const DisplayColor red (0.81f, 0.095f, 0.085f);
    const DisplayColor wine (0.45f, 0.055f, 0.065f);
    const DisplayColor ivory (1.0f, 0.89f, 0.66f);
    const DisplayColor rubber (0.065f, 0.075f, 0.09f);
    const DisplayColor iron (0.18f, 0.21f, 0.24f);
    const DisplayColor slate (0.32f, 0.37f, 0.40f);
    const DisplayColor steel (0.68f, 0.72f, 0.72f);
    const DisplayColor glass (0.085f, 0.19f, 0.24f);
    const DisplayColor sky (0.23f, 0.39f, 0.46f);
    const DisplayColor brass (0.99f, 0.61f, 0.15f);

    // The cab windscreens rake back one in five above the waist.
    const meters_t end = 6.48f * m;
    const meters_t top = locomotive ? 6.18f * m : end;
    const auto wall = [&] (meters_t x) {
      return std::array {
        panel_point (x, 1.10f * m, -end), panel_point (x, 2.10f * m, -end),
        panel_point (x, 3.60f * m, -top), panel_point (x, 3.60f * m, top),
        panel_point (x, 2.10f * m, end),  panel_point (x, 1.10f * m, end)
      };
    };
    dl.material (0.14f, 0.34f, 0.48f);
    section_mesh (dl, wall (-1.43f * m), wall (1.43f * m), red);
    const auto band =
      [&] (meters_t w, meters_t y, meters_t h, meters_t z, DisplayColor paint) {
        emit_box (dl, -w, y, -z, w, y + h, z, paint);
      };
    band (1.44f * m, 1.05f * m, 0.22f * m, 6.49f * m, wine);
    band (1.44f * m, 1.81f * m, 0.05f * m, 6.49f * m, ivory);
    band (1.44f * m, 1.91f * m, 0.18f * m, 6.49f * m, ivory);
    band (1.44f * m, 3.47f * m, 0.10f * m, top - 0.01f * m, ivory);
    dl.material (0.42f, 0.55f, 0.0f);
    band (1.30f * m, 0.91f * m, 0.16f * m, end, iron);
    band (0.95f * m, 0.39f * m, 0.55f * m, 2.52f * m, rubber);

    // Roll the roof shoulders down over the rain gutters.
    const auto roof = [] (meters_t z) {
      return std::array { panel_point (z, 3.58f * m, -1.47f * m),
                          panel_point (z, 3.71f * m, -1.47f * m),
                          panel_point (z, 3.88f * m, -1.26f * m),
                          panel_point (z, 3.97f * m, -0.90f * m),
                          panel_point (z, 3.97f * m, 0.90f * m),
                          panel_point (z, 3.88f * m, 1.26f * m),
                          panel_point (z, 3.71f * m, 1.47f * m),
                          panel_point (z, 3.58f * m, 1.47f * m) };
    };
    dl.push ();
    dl.rotate (tau / 4, world_up);
    section_mesh (dl, roof (-top - 0.09f * m), roof (top + 0.09f * m), slate);
    dl.pop ();

    // Local +X is out of the pane, Z runs across it.
    const auto window = [&] (meters_t x, meters_t z, meters_t w) {
      const auto layer = [&] (meters_t depth,
                              meters_t low,
                              meters_t high,
                              meters_t width,
                              DisplayColor color) {
        emit_box (dl, x, low, z - width, x + depth, high, z + width, color);
      };
      layer (0.028f * m, 2.17f * m, 3.35f * m, w, rubber);
      dl.material (0.28f, 0.15f, 0.8f);
      layer (0.04f * m, 2.23f * m, 3.29f * m, w - 0.06f * m, glass);
      layer (0.045f * m, 3.04f * m, 3.28f * m, w - 0.07f * m, sky);
      dl.material (0.42f, 0.55f, 0.0f);
      layer (0.055f * m, 3.01f * m, 3.05f * m, w - 0.04f * m, slate);
      layer (0.06f * m, 2.16f * m, 2.20f * m, w, steel);
    };

    // A half turn repeats one side, one bogie and one end.
    for (int end_index : { 0, 1 }) {
      dl.push ();
      dl.rotate (end_index * (tau / 2), world_up);
      for (int side : { -1, 1 }) {
        const meters_t z = side * (5.43f * m);
        emit_box (dl,
                  1.22f * m,
                  0.55f * m,
                  z - 0.46f * m,
                  1.29f * m,
                  0.98f * m,
                  z + 0.46f * m,
                  iron);
        for (int i : { 0, 1, 2 }) {
          const meters_t y = (0.54f + 0.20f * i) * m;
          emit_box (dl,
                    1.21f * m,
                    y,
                    z - 0.48f * m,
                    1.50f * m,
                    y + 0.06f * m,
                    z + 0.48f * m,
                    steel);
        }
        emit_box (dl,
                  1.43f * m,
                  1.11f * m,
                  z - 0.51f * m,
                  1.45f * m,
                  3.46f * m,
                  z + 0.51f * m,
                  wine);
        emit_box (dl,
                  1.45f * m,
                  1.15f * m,
                  z - 0.47f * m,
                  1.46f * m,
                  3.42f * m,
                  z + 0.47f * m,
                  red);
        window (1.46f * m, z, 0.36f * m);
        emit_box (dl,
                  1.46f * m,
                  1.84f * m,
                  z + 0.31f * m,
                  1.51f * m,
                  2.08f * m,
                  z + 0.36f * m,
                  brass);
      }
      if (locomotive) {
        for (int side : { -1, 1 }) {
          window (1.43f * m, side * (4.30f * m), 0.49f * m);
          for (int i : { 1, 2 }) {
            const meters_t z = side * ((1.56f * i - 0.28f) * m);
            emit_box (dl,
                      1.43f * m,
                      2.32f * m,
                      z - 0.69f * m,
                      1.45f * m,
                      3.31f * m,
                      z + 0.69f * m,
                      rubber);
            for (int j = 0; j < 7; ++j) {
              const meters_t y = (2.37f + j * 0.135f) * m;
              emit_box (dl,
                        1.45f * m,
                        y,
                        z - 0.67f * m,
                        1.49f * m,
                        y + 0.07f * m,
                        z + 0.67f * m,
                        slate);
            }
          }
        }
        // Enamel diamond between the intake banks.
        dl.push ();
        dl.translate (panel_point (1.44f * m, 2.81f * m, m0));
        dl.rotate (tau / 8, axis_x);
        emit_box (dl,
                  -0.02f * m,
                  -0.31f * m,
                  -0.31f * m,
                  0.03f * m,
                  0.31f * m,
                  0.31f * m,
                  ivory);
        emit_box (dl,
                  0.03f * m,
                  -0.20f * m,
                  -0.20f * m,
                  0.05f * m,
                  0.20f * m,
                  0.20f * m,
                  red);
        dl.pop ();
      } else {
        for (int i = -3; i <= 3; ++i)
          window (1.43f * m, (i * 1.37f) * m, 0.61f * m);
      }

      // Wheelsets, polished tyres and projecting axle boxes.
      for (const meters_t z : { 3.33f * m, 5.45f * m }) {
        dl.push ();
        dl.translate (panel_point (m0, 0.46f * m, z));
        dl.rotate (tau / 4, world_up);
        const auto disc = [&] (meters_t a,
                               meters_t b,
                               meters_t r,
                               DisplayColor rim,
                               DisplayColor face) {
          emit_cyl_z (dl, m0, m0, a, b, r, r, 16, rim, face);
        };
        disc (-1.12f * m, 1.12f * m, 0.13f * m, iron, steel);
        for (int s : { -1, 1 }) {
          const meters_t x = s * (0.75f * m);
          disc (x - 0.09f * m, x + 0.09f * m, 0.46f * m, steel, slate);
          disc (x - 0.10f * m, x + 0.10f * m, 0.38f * m, iron, rubber);
        }
        dl.pop ();
      }
      for (int s : { -1, 1 }) {
        const meters_t x = s * (0.98f * m);
        emit_box (dl,
                  x - 0.09f * m,
                  0.36f * m,
                  3.07f * m,
                  x + 0.09f * m,
                  0.61f * m,
                  5.71f * m,
                  iron);
        emit_cyl_y (dl,
                    x,
                    4.39f * m,
                    0.58f * m,
                    0.92f * m,
                    0.29f * m,
                    0.29f * m,
                    12,
                    rubber);
        emit_cyl_z (dl,
                    x,
                    1.01f * m,
                    6.40f * m,
                    6.79f * m,
                    0.13f * m,
                    0.11f * m,
                    12,
                    iron,
                    iron);
        emit_cyl_z (dl,
                    x,
                    1.01f * m,
                    6.79f * m,
                    6.86f * m,
                    0.22f * m,
                    0.22f * m,
                    12,
                    slate,
                    iron);
      }
      emit_box (dl,
                -0.14f * m,
                0.79f * m,
                6.27f * m,
                0.14f * m,
                1.02f * m,
                7.0f * m,
                rubber);

      const auto lamp = [&] (meters_t x, meters_t y, meters_t z) {
        emit_cyl_z (
          dl, x, y, z, z + 0.15f * m, 0.17f * m, 0.15f * m, 12, iron, steel);
        dl.lit (false);
        emit_cyl_z (dl,
                    x,
                    y,
                    z + 0.15f * m,
                    z + 0.18f * m,
                    0.12f * m,
                    0.10f * m,
                    12,
                    brass,
                    locomotive && end_index == 0 ? ivory : red);
        dl.lit (true);
      };
      for (int s : { -1, 1 })
        lamp (s * (1.04f * m), 1.53f * m, 6.45f * m);
      if (locomotive) {
        lamp (m0, 3.62f * m, top);
        dl.push ();
        dl.translate (panel_point (m0, 2.10f * m, end));
        dl.rotate (-0.197396f * u::rad, axis_x);
        dl.translate (panel_point (m0, -2.10f * m, m0));
        dl.rotate (-tau / 4, world_up);
        for (int s : { -1, 1 })
          window (m0, s * (0.65f * m), 0.59f * m);
        dl.pop ();
      } else {
        emit_box (dl,
                  -0.65f * m,
                  1.17f * m,
                  end,
                  0.65f * m,
                  3.41f * m,
                  6.91f * m,
                  rubber);
        emit_box (dl,
                  -0.50f * m,
                  1.25f * m,
                  6.90f * m,
                  0.50f * m,
                  3.26f * m,
                  6.92f * m,
                  slate);
      }
      for (int i : { 1, 2, 3 }) {
        const meters_t z = i * (1.57f * m);
        emit_cyl_y (
          dl, m0, z, 3.94f * m, 4.06f * m, 0.28f * m, 0.28f * m, 12, rubber);
        emit_cyl_y (
          dl, m0, z, 4.06f * m, 4.14f * m, 0.38f * m, 0.31f * m, 12, steel);
      }
      dl.pop ();
    }

    if (locomotive) {
      // Diamond pantograph on porcelain feet, with a wide contact shoe.
      for (int s : { -1, 1 }) {
        const meters_t x = s * (0.53f * m);
        for (int t : { -1, 1 })
          emit_cyl_y (dl,
                      x,
                      t * (0.57f * m),
                      3.96f * m,
                      4.22f * m,
                      0.13f * m,
                      0.08f * m,
                      8,
                      ivory);
        emit_box (dl,
                  x - 0.07f * m,
                  4.20f * m,
                  -0.73f * m,
                  x + 0.07f * m,
                  4.29f * m,
                  0.73f * m,
                  iron);
        for (int t : { -1, 1 }) {
          dl.push ();
          dl.translate (panel_point (x, 4.85f * m, t * (1.20f * m)));
          for (int arm : { -1, 1 }) {
            dl.push ();
            dl.rotate (arm * 0.463648f * u::rad, axis_x);
            emit_box (dl,
                      -0.045f * m,
                      -0.045f * m,
                      t > 0 ? -1.35f * m : m0,
                      0.045f * m,
                      0.045f * m,
                      t > 0 ? m0 : 1.35f * m,
                      red);
            dl.pop ();
          }
          dl.pop ();
        }
      }
      band (1.00f * m, 5.42f * m, 0.08f * m, 0.11f * m, iron);
      band (0.88f * m, 5.50f * m, 0.035f * m, 0.07f * m, brass);
    }
    dl.plain ();
  }
}
