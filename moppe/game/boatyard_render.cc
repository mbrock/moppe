#include <moppe/game/boatyard_render.hh>

#include <moppe/render/tube.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/shared/mesh_primitives.hh>

#include <algorithm>
#include <array>

namespace moppe::game {
  namespace boatbuilder {
    using carpentry::WorkBay;
    using mesh_primitives::axis_z;
    using mesh_primitives::building_box;
    using mesh_primitives::emit_cyl_y;
    using mesh_primitives::emit_cyl_z;
    using mesh_primitives::tau;
    using mesh_primitives::world_up;
    using Foot = render::GroundContact;
    constexpr auto m = u::m;
    constexpr DisplayColor spruce { .75f, .56f, .35f };
    constexpr DisplayColor pine { .54f, .37f, .225f };
    constexpr DisplayColor birch { .88f, .715f, .495f };
    constexpr DisplayColor tar { .235f, .148f, .091f };
    constexpr DisplayColor iron { .155f, .165f, .16f };
    constexpr DisplayColor paint { .55f, .135f, .067f };
    constexpr DisplayColor silver { .54f, .51f, .46f };
    constexpr DisplayColor brass { .66f, .375f, .119f };
    constexpr auto half = WorkBay::span / 2;
    constexpr auto drip = half + WorkBay::overhang;
    constexpr auto rise = 1.26f * m;

    // Draw and fit in coordinates above still water. The deck, the
    // stones and the worktop each take their levels from the survey.
    struct Frame {
      render::DrawList& dl;
      const WorkBay& bay;
      BryggaMaterials mat;
      SiteFrame origin;
      std::vector<Foot>& contacts;
      std::vector<mov::SolidBox>& boxes;
      std::vector<position_t>& lights;

      void solid (meters_t x,
                  meters_t y,
                  meters_t z,
                  meters_t w,
                  meters_t h,
                  meters_t d,
                  radians_t angle = {}) const {
        const auto across = origin.across ();
        const auto c = moppe::cos (angle);
        const auto s = moppe::sin (angle);
        const auto slope = [&] (float u, float v) {
          return unit_direction (direction_value (across) * u +
                                 direction_value (world_up) * v);
        };
        boxes.push_back ({
          .center = origin.world (displacement (x, y, z)),
          .x_axis = slope (c, s),
          .y_axis = slope (-s, c),
          .z_axis = origin.forward,
          .half_extents = spatial_extent_in_metres (
            Vec3 (meters_value (w), meters_value (h), meters_value (d)) * .5f),
        });
      }

      void timber (meters_t x,
                   meters_t y,
                   meters_t z,
                   meters_t w,
                   meters_t h,
                   meters_t d,
                   DisplayColor c,
                   meters_t bevel = .004f * m) const {
        // Local Y carries the fibres on all four long faces.
        dl.push ();
        if (w > d && w > h) {
          dl.mult (Mat4::basis ({ 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 }));
          std::swap (w, h);
          std::swap (x, y);
          x = -x;
        } else if (d > h) {
          dl.mult (Mat4::basis ({ 1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 }));
          std::swap (d, h);
          std::swap (z, y);
          z = -z;
        }
        building_box (dl,
                      x - w / 2,
                      y - h / 2,
                      z - d / 2,
                      x + w / 2,
                      y + h / 2,
                      z + d / 2,
                      c,
                      mat.timber,
                      bevel,
                      h > 1.f * m ? .55f * m : meters_t {});
        dl.pop ();
      }

      void sloping (meters_t x,
                    meters_t y,
                    meters_t dx,
                    meters_t dy,
                    meters_t z,
                    meters_t h,
                    meters_t d,
                    DisplayColor color) const {
        dl.push ();
        dl.translate (displacement (x, y, z));
        dl.rotate (libm::atan2 (dy, dx), axis_z);
        const auto run = hypot (dx, dy);
        timber (run / 2, {}, {}, run, h, d, color);
        dl.pop ();
      }

      // Each frame can stand on its own. The eave plates and ridge
      // run continuously through it. Leave both gables open to light.
      void bent (const WorkBay::Bent& b) const {
        const auto z = b.station;
        const auto tie = bay.tie;
        const auto peak = tie + .28f * m + rise;
        dl.material (0, .86f, 0);
        timber ({},
                tie + .1f * m,
                z,
                WorkBay::span + .32f * m,
                .2f * m,
                .154f * m,
                pine);
        solid (
          {}, tie + .1f * m, z, WorkBay::span + .32f * m, .2f * m, .154f * m);
        timber ({},
                (tie + .2f * m + peak) / 2,
                z,
                .128f * m,
                peak - tie - .2f * m,
                .139f * m,
                spruce);
        for (int s : { -1, 1 }) {
          const auto x = s * half;
          const auto g = b.ground[s > 0];
          const auto foot = g + WorkBay::ledge;
          building_box (dl,
                        x - .21f * m,
                        g - .16f * m,
                        z - .202f * m,
                        x + .208f * m,
                        foot,
                        z + .208f * m,
                        { .42f, .4f, .365f },
                        mat.stone,
                        .054f * m);
          contacts.push_back ({ Foot::Kind::stone,
                                origin.world (displacement (x, g, z)),
                                .224f * m });
          const auto shoe = foot + .15f * m;
          timber (
            x, (shoe + tie) / 2, z, .166f * m, tie - shoe, .166f * m, pine);
          dl.material (0, .53f, .05f);
          timber (x, foot + .075f * m, z, .17f * m, .15f * m, .17f * m, tar);
          dl.material (0, .86f, 0);
          solid (x, (g + tie) / 2, z, .18f * m, tie - g + .09f * m, .18f * m);
          solid (x, g, z, .394f * m, WorkBay::ledge * 2, .394f * m);
          sloping (x,
                   tie - .73f * m,
                   -s * .744f * m,
                   .783f * m,
                   z,
                   .117f * m,
                   .135f * m,
                   spruce);
          sloping ({},
                   peak - .067f * m,
                   s * drip,
                   -rise,
                   z,
                   .15f * m,
                   .123f * m,
                   pine);
          for (int k : { -1, 1 }) {
            const auto face = z + k * .082f * m;
            // A forged strap bridges the shoulder. Its upper bolt
            // shares the existing tie peg's bore.
            dl.material (.52f, .61f, 0);
            const auto strap = z + k * .085f * m;
            building_box (dl,
                          x - .042f * m,
                          tie - .183f * m,
                          strap - .009f * m,
                          x + .042f * m,
                          tie + .153f * m,
                          strap + .009f * m,
                          iron,
                          nullptr,
                          .003f * m);
            emit_cyl_z (dl,
                        x,
                        tie - .131f * m,
                        face - .022f * m,
                        face + .022f * m,
                        .021f * m,
                        .021f * m,
                        6,
                        iron,
                        iron);
            dl.material (0, .86f, 0);
            for (const auto& [dx, dy] : { std::pair { .0f * m, .103f * m },
                                          std::pair { .636f * m, -.061f * m },
                                          std::pair { .0f * m, -.592f * m } }) {
              emit_cyl_z (dl,
                          x - s * dx,
                          tie + dy,
                          face - .016f * m,
                          face + .016f * m,
                          .017f * m,
                          .017f * m,
                          8,
                          tar,
                          tar);
            }
          }
        }
      }

      void canopy (const render::Texture* tile, bool market) const {
        const auto z0 = bay.back () - WorkBay::overhang;
        const auto z1 = bay.front + WorkBay::apron;
        const auto z = (z0 + z1) / 2;
        const auto d = z1 - z0;
        const auto eave = bay.tie + .28f * m;
        const auto peak = eave + rise;
        timber ({}, peak - .2f * m, z, .13f * m, .16f * m, d, tar);
        for (int s : { -1, 1 }) {
          timber (s * half, bay.tie + .272f * m, z, .15f * m, .16f * m, d, tar);
          timber (
            s * drip, eave - .045f * m, z, .034f * m, .17f * m, d, silver);
          for (int i = 1; i < 6; ++i) {
            const auto x = drip * i / 6;
            timber (s * x,
                    peak - rise * i / 6 - .015f * m,
                    z,
                    .08f * m,
                    .06f * m,
                    d,
                    spruce);
          }
          solid (s * drip / 2,
                 eave + rise / 2 + .033f * m,
                 z,
                 hypot (drip, rise),
                 .12f * m,
                 d,
                 libm::atan2 (-s * rise, drip));
          for (auto end : { z0, z1 }) {
            sloping ({},
                     peak - .05f * m,
                     s * drip,
                     -rise,
                     end,
                     .15f * m,
                     .04f * m,
                     silver);
          }
        }
        dl.material (.5f, .66f, .18f);
        mesh_primitives::emit_gable_roof (
          dl,
          drip,
          z0,
          z1,
          eave,
          peak,
          .056f * m,
          market ? DisplayColor { .53f, .175f, .116f }
                 : DisplayColor { .235f, .31f, .29f },
          { .42f, .294f, .195f },
          tile);
        dl.material (0, .8f, 0);
      }

      // Leave the passing side in the open. On the working side a
      // weather wall continues inland, following the ground by bay.
      void shelter () const {
        const int s = bay.bench.x > meters_t {} ? 1 : -1;
        const auto x = s * (half + .096f * m);
        const auto top = bay.tie + .14f * m;
        for (std::size_t i = 1; i < bay.bents.size (); ++i) {
          const auto& a = bay.bents[i - 1];
          const auto& b = bay.bents[i];
          const auto foot =
            std::max (a.ground[s > 0], b.ground[s > 0]) + .078f * m;
          const auto z = (a.station + b.station) / 2;
          const auto h = top - foot;
          const auto mid = (foot + top) / 2;
          if (i == 1) {
            // Two standard sheets behind the tools. Daylight at the top.
            for (int j : { -1, 1 })
              timber (x,
                      foot + 1.25f * m,
                      z + j * WorkBay::module / 4,
                      .015f * m,
                      2.5f * m,
                      WorkBay::module / 2 - .006f * m,
                      birch,
                      .001f * m);
            solid (x, foot + 1.25f * m, z, .03f * m, 2.5f * m, WorkBay::module);
          } else {
            for (int j = 0; j < 16; ++j) {
              const auto spacing = WorkBay::module / 16;
              const auto along = b.station + (j + .5f) * spacing;
              timber (x,
                      mid,
                      along,
                      .026f * m,
                      h,
                      spacing - .006f * m,
                      j % 3 ? silver : DisplayColor { .465f, .43f, .39f },
                      .002f * m);
              timber (x + s * .023f * m,
                      mid,
                      along - spacing / 2,
                      .023f * m,
                      h,
                      .048f * m,
                      silver,
                      .002f * m);
            }
            solid (x, mid, z, .042f * m, h, WorkBay::module);
          }
          for (auto y : { foot + .14f * m, foot + 2.18f * m })
            timber (
              s * half, y, z, .135f * m, .127f * m, WorkBay::module, pine);
        }
      }

      // The passing side has a seat hung between two of the
      // posts. One person can sit across from the work without having
      // to move when a board goes out.
      void guest_seat () const {
        if (!bay.guest)
          return;
        const auto x = x_of (*bay.guest);
        const auto z = z_of (*bay.guest);
        const auto y = y_of (*bay.guest) + bay.seat_height;
        const auto s = bay.side ();
        for (int i = -1; i <= 1; ++i)
          timber (x + i * .149f * m,
                  y - .023f * m,
                  z,
                  .144f * m,
                  .046f * m,
                  2.28f * m,
                  i ? spruce : pine);
        solid (x, y - .08f * m, z, .45f * m, .16f * m, 2.28f * m);
        for (int end : { -1, 1 }) {
          const auto dz = z + end * 1.087f * m;
          timber (x - s * .063f * m,
                  y - .095f * m,
                  dz,
                  .585f * m,
                  .105f * m,
                  .121f * m,
                  pine);
          // The short pegs take the end rails back to the posts.
          timber (
            -s * half, y - .098f * m, dz, .112f * m, .094f * m, .23f * m, tar);
          sloping (-s * half,
                   y - .317f * m,
                   s * .435f * m,
                   .227f * m,
                   dz,
                   .081f * m,
                   .089f * m,
                   pine);
        }
        timber (x - s * .269f * m,
                y + .33f * m,
                z,
                .057f * m,
                .178f * m,
                WorkBay::module,
                pine);
        solid (x - s * .269f * m,
               y + .21f * m,
               z,
               .062f * m,
               .411f * m,
               WorkBay::module);
      }

      void lamp () const {
        const auto bulb = bay.pendant ();
        const auto x = x_of (bulb);
        const auto y = y_of (bulb);
        const auto z = z_of (bulb);
        timber (x,
                bay.tie + .068f * m,
                z,
                .102f * m,
                .109f * m,
                WorkBay::module,
                spruce);
        dl.material (.5f, .4f, .13f);
        emit_cyl_y (dl,
                    x,
                    z,
                    y + .11f * m,
                    bay.tie + .03f * m,
                    .007f * m,
                    .007f * m,
                    7,
                    iron);
        emit_cyl_y (dl,
                    x,
                    z,
                    y + .091f * m,
                    y + .195f * m,
                    .048f * m,
                    .035f * m,
                    10,
                    brass);
        const DisplayColor green { .094f, .275f, .246f };
        emit_cyl_y (dl,
                    x,
                    z,
                    y + .023f * m,
                    y + .118f * m,
                    .193f * m,
                    .063f * m,
                    18,
                    green);
        emit_cyl_y (dl,
                    x,
                    z,
                    y + .005f * m,
                    y + .033f * m,
                    .201f * m,
                    .193f * m,
                    18,
                    green);
        emit_cyl_y (dl,
                    x,
                    z,
                    y - .004f * m,
                    y + .007f * m,
                    .201f * m,
                    .203f * m,
                    18,
                    brass);
        const DisplayColor warm { 1.f, .88f, .635f };
        dl.material (0, .23f, .58f);
        emit_cyl_y (dl, x, z, y - .078f * m, y, .061f * m, .066f * m, 12, warm);
        emit_cyl_y (dl,
                    x,
                    z,
                    y - .109f * m,
                    y - .078f * m,
                    .031f * m,
                    .061f * m,
                    12,
                    warm);
        dl.material (0, .78f, 0);
        lights.push_back (origin.world (bulb));
      }

      // A painted truss at the lake entrance, set against the front
      // bent. Leave daylight through the gable above the carrying aisle.
      void entrance () const {
        const auto z = bay.front + .108f * m;
        const auto y = bay.tie + .1f * m;
        timber (
          {}, y, z, WorkBay::span + .26f * m, .148f * m, .066f * m, paint);
        for (int s : { -1, 1 }) {
          const auto x = s * half;
          sloping (x, y, -s * half, rise, z, .117f * m, .058f * m, paint);
          sloping (s * 1.25f * m,
                   y,
                   -s * .72f * m,
                   .995f * m,
                   z,
                   .088f * m,
                   .048f * m,
                   spruce);
          dl.material (.52f, .61f, 0);
          for (auto dx : { x, s * 1.25f * m }) {
            emit_cyl_z (dl,
                        dx,
                        y,
                        z + .031f * m,
                        z + .04f * m,
                        .048f * m,
                        .048f * m,
                        10,
                        iron,
                        iron);
            emit_cyl_z (dl,
                        dx,
                        y,
                        z + .039f * m,
                        z + .061f * m,
                        .024f * m,
                        .024f * m,
                        6,
                        iron,
                        silver);
          }
          dl.material (0, .8f, 0);
        }
      }

      void tools () const {
        const auto s = bay.side ();
        const auto x = s * 2.39f * m;
        const auto y = bay.bench.top;
        const auto z = WorkBay::bench_z;
        // A cleat screwed to the two studs. The plane and oil tins
        // live on the shelf so the whole top stays free for the plank.
        timber (x, y + .618f * m, z, .069f * m, .106f * m, 2.31f * m, pine);
        timber (x + s * .094f * m,
                y + .63f * m,
                z,
                .153f * m,
                .076f * m,
                2.31f * m,
                tar);
        timber (s * 2.379f * m,
                y + .223f * m,
                z,
                .39f * m,
                .042f * m,
                2.31f * m,
                spruce);
        for (int i : { -1, 1 }) {
          timber (s * 2.536f * m,
                  y + .47f * m,
                  z + i * .78f * m,
                  .106f * m,
                  .92f * m,
                  .088f * m,
                  pine);
          sloping (s * half,
                   y + .064f * m,
                   -s * .243f * m,
                   .151f * m,
                   z + i * .78f * m,
                   .045f * m,
                   .062f * m,
                   pine);
        }
        timber (s * 2.565f * m,
                y + .47f * m,
                z,
                .05f * m,
                1.31f * m,
                .063f * m,
                pine);
        // A retaining strip traps the blades against the cleat. The
        // shoulders of the mallet and the square rest on its top edge.
        const auto dx = x - s * .057f * m;
        timber (x - s * .094f * m,
                y + .64f * m,
                z,
                .028f * m,
                .06f * m,
                2.31f * m,
                paint);
        for (auto offset : { -1.09f * m, -.218f * m, .083f * m, 1.09f * m })
          timber (
            dx, y + .64f * m, z + offset, .052f * m, .06f * m, .052f * m, pine);
        // Chisels, mallet and a square on the wall.
        for (int i = 0; i < 6; ++i) {
          const auto dz = z + .15f * m + i * .086f * m;
          const auto r = (.014f + i * .0016f) * m;
          dl.material (.82f, .32f, 0);
          building_box (dl,
                        dx - .005f * m,
                        y + .365f * m,
                        dz - r,
                        dx + .005f * m,
                        y + .503f * m,
                        dz + r,
                        silver,
                        nullptr,
                        .001f * m);
          emit_cyl_y (dl,
                      dx,
                      dz,
                      y + .50f * m,
                      y + .68f * m,
                      r * .56f,
                      r * .45f,
                      8,
                      iron);
          emit_cyl_y (
            dl, dx, dz, y + .67f * m, y + .69f * m, .026f * m, r, 8, brass);
          dl.material (0, .48f, .08f);
          emit_cyl_y (dl,
                      dx,
                      dz,
                      y + .684f * m,
                      y + .824f * m,
                      r,
                      r * 1.19f,
                      9,
                      i % 2 ? paint : tar);
        }
        dl.material (0, .72f, 0);
        emit_cyl_y (dl,
                    dx,
                    z - .074f * m,
                    y + .36f * m,
                    y + .736f * m,
                    .021f * m,
                    .017f * m,
                    10,
                    pine);
        timber (dx,
                y + .716f * m,
                z - .074f * m,
                .077f * m,
                .092f * m,
                .208f * m,
                spruce);
        timber (dx,
                y + .6985f * m,
                z - .458f * m,
                .066f * m,
                .057f * m,
                .397f * m,
                tar);
        dl.material (.78f, .38f, 0);
        building_box (dl,
                      dx - .004f * m,
                      y + .302f * m,
                      z - .644f * m,
                      dx + .004f * m,
                      y + .69f * m,
                      z - .604f * m,
                      silver,
                      nullptr,
                      .001f * m);
        const auto shelf = y + .244f * m;
        for (int i = 0; i < 3; ++i) {
          const auto dz = z + .70f * m + i * .18f * m;
          const auto lid = shelf + (.175f - i * .031f) * m;
          const auto r = .083f * m;
          dl.material (i == 0 ? 0 : .72f, .43f, .1f);
          emit_cyl_y (dl,
                      dx - s * .055f * m,
                      dz,
                      shelf,
                      lid,
                      r,
                      r,
                      16,
                      i == 0   ? paint
                      : i == 1 ? iron
                               : brass);
          dl.material (.8f, .34f, 0);
          emit_cyl_y (dl,
                      dx - s * .055f * m,
                      dz,
                      lid,
                      lid + .015f * m,
                      r + .004f * m,
                      r + .004f * m,
                      16,
                      silver);
          dl.material (0, .85f, 0);
          emit_cyl_y (dl,
                      dx - s * .055f * m,
                      dz,
                      shelf + .038f * m,
                      shelf + .072f * m,
                      r + .002f * m,
                      r + .002f * m,
                      16,
                      birch);
        }
        // The wedge pins the plane iron against its sloping bed.
        dl.material (.78f, .34f, 0);
        dl.push ();
        dl.translate (displacement (dx, shelf, z - .836f * m));
        dl.rotate (-.72f * u::rad, mesh_primitives::axis_x);
        building_box (dl,
                      -.027f * m,
                      {},
                      -.005f * m,
                      .027f * m,
                      .168f * m,
                      .005f * m,
                      silver,
                      nullptr,
                      .001f * m);
        dl.material (0, .54f, 0);
        timber ({}, .101f * m, .017f * m, .045f * m, .086f * m, .024f * m, tar);
        dl.pop ();
        timber (dx,
                shelf + .037f * m,
                z - .868f * m,
                .073f * m,
                .074f * m,
                .322f * m,
                pine);
        emit_cyl_y (dl,
                    dx,
                    z - .779f * m,
                    shelf + .059f * m,
                    shelf + .117f * m,
                    .022f * m,
                    .03f * m,
                    9,
                    tar);
      }

      void stock () const {
        const auto s = bay.side ();
        const auto x = s * 2.164f * m;
        const auto front = bay.front - bay.module - .144f * m;
        const auto back = bay.back () + .153f * m;
        const auto z = (front + back) / 2;
        const auto depth = front - back;
        const auto base = bay.bents.back ().ground[s > 0] + .31f * m;
        // The extra bay permits a long rack, useful for spars. Keep
        // the shelf above the soil so there is air under the boards.
        for (int i : { -1, 1 }) {
          const auto end = z + i * (depth / 2 - .23f * m);
          timber (s * 2.407f * m,
                  base + .525f * m,
                  end,
                  .128f * m,
                  1.27f * m,
                  .128f * m,
                  tar);
          for (int row = 0; row < 3; ++row) {
            const auto y = base + .47f * m * row;
            timber (x, y, end, .659f * m, .074f * m, .1f * m, pine);
            sloping (s * 2.449f * m,
                     y - .225f * m,
                     -s * .405f * m,
                     .212f * m,
                     end,
                     .064f * m,
                     .081f * m,
                     spruce);
          }
        }
        for (int row = 0; row < 3; ++row) {
          for (int i = 0; i < 6 - row * 2; ++i) {
            const auto y = base + .063f * m + .47f * m * row + .054f * m * i;
            for (int j : { -1, 1 }) {
              const auto cut = (.046f * ((row * 5 + i * 3 + j + 1) % 6)) * m;
              timber (x + j * .117f * m,
                      y,
                      z - cut / 2,
                      .222f * m,
                      .05f * m,
                      depth - cut,
                      (row + i + j) % 3 ? spruce : pine,
                      .002f * m);
            }
          }
        }
        solid (x, base + .516f * m, z, .669f * m, 1.216f * m, depth);
        // Laid line hung from a peg on the loading end of the rack.
        const auto peg = s * 2.024f * m;
        const auto y = base + 1.577f * m;
        const auto dz = front - .139f * m;
        timber (s * 2.28f * m, y, dz, .59f * m, .052f * m, .058f * m, pine);
        dl.material (0, .92f, 0);
        dl.color (.83f, .646f, .387f);
        render::cord (dl, { .011f * m, 6, tar }, 160, [&] (std::size_t i) {
          const auto a = i * tau / 20;
          return displacement (peg + s * .00131f * m * i,
                               y - .235f * m + .269f * m * moppe::cos (a),
                               dz + .167f * m * moppe::sin (a));
        });
      }

      void table (bool vice) const {
        const auto& b = bay.bench;
        const auto z = WorkBay::bench_z;
        const auto x = b.x;
        const auto y = b.top;
        const int side = x > meters_t {} ? 1 : -1;
        for (int i = 0; i < 4; ++i) {
          const auto g = b.feet[i];
          const auto dx = b.offset (i);
          const auto dz = b.station (i);
          timber (
            dx, (g + y) / 2 - .071f * m, dz, .115f * m, y - g, .115f * m, pine);
          contacts.push_back ({ Foot::Kind::timber,
                                origin.world (displacement (dx, g, dz)),
                                .07f * m });
        }
        for (int s : { -1, 1 }) {
          timber (x + s * b.rail_x,
                  y - .135f * m,
                  z,
                  .075f * m,
                  .134f * m,
                  2 * b.rail_z,
                  spruce);
          timber (x,
                  y - .5f * m,
                  z + s * b.rail_z,
                  2 * b.rail_x,
                  .121f * m,
                  .082f * m,
                  pine);
        }
        const auto width = 2 * b.half_width / 5;
        for (int j = -2; j <= 2; ++j)
          timber (x + width * j,
                  y - .039f * m,
                  z,
                  width - .002f * m,
                  .078f * m,
                  2 * b.half_length,
                  j % 2 ? birch : spruce);
        solid (
          x, y - .44f * m, z, 2 * b.half_width, .88f * m, 2 * b.half_length);
        if (!vice)
          return;
        // Tie the end frames together and back the fixed jaw with an apron.
        timber (x, y - .5f * m, z, .087f * m, .117f * m, 2 * b.rail_z, tar);
        const auto edge = x - side * b.half_width;
        timber (edge + side * .016f * m,
                y - .14f * m,
                z,
                .032f * m,
                .124f * m,
                2 * b.half_length,
                pine);
        // Flush dog plugs outside the plank bed.
        for (int i = -4; i <= 4; ++i) {
          const auto dz = z + i * b.rail_z / 4;
          const auto r = abs (i) == 4 ? .016f * m : .012f * m;
          emit_cyl_y (dl,
                      edge + side * .075f * m,
                      dz,
                      y - .005f * m,
                      y + .001f * m,
                      r,
                      r,
                      8,
                      tar);
        }
        const auto hook = x - side * (b.half_width + .04f * m);
        const auto jaw = z - .68f * m;
        timber (hook, y - .094f * m, jaw, .08f * m, .188f * m, .36f * m, paint);
        dl.material (.6f, .46f, .1f);
        const auto screw = hook - side * .098f * m;
        // Work outwards from the apron on either hand of the bay.
        dl.push ();
        dl.translate (displacement (edge, y - .119f * m, jaw));
        dl.mult (Mat4::basis (
          { 0, 0, float (side) }, { 0, 1, 0 }, { float (-side), 0, 0 }));
        emit_cyl_z (dl,
                    {},
                    {},
                    .078f * m,
                    .092f * m,
                    .061f * m,
                    .061f * m,
                    12,
                    iron,
                    iron);
        emit_cyl_z (dl,
                    {},
                    {},
                    .09f * m,
                    .167f * m,
                    .039f * m,
                    .039f * m,
                    12,
                    iron,
                    silver);
        for (int s : { -1, 1 }) {
          emit_cyl_z (dl,
                      s * .128f * m,
                      {},
                      .078f * m,
                      .096f * m,
                      .017f * m,
                      .017f * m,
                      6,
                      iron,
                      silver);
          emit_cyl_z (dl,
                      side * (z - jaw) + s * b.rail_z,
                      {},
                      -.003f * m,
                      .014f * m,
                      .02f * m,
                      .02f * m,
                      6,
                      iron,
                      iron);
        }
        dl.pop ();
        dl.material (0, .51f, .08f);
        emit_cyl_y (dl,
                    screw,
                    jaw,
                    y - .37f * m,
                    y - .047f * m,
                    .017f * m,
                    .017f * m,
                    9,
                    spruce);
        dl.material (.75f, .35f, 0);
        emit_cyl_y (dl,
                    screw,
                    jaw,
                    y - .052f * m,
                    y - .024f * m,
                    .025f * m,
                    .025f * m,
                    9,
                    brass);
        emit_cyl_y (dl,
                    screw,
                    jaw,
                    y - .39f * m,
                    y - .362f * m,
                    .025f * m,
                    .025f * m,
                    9,
                    brass);
        dl.material (0, .72f, 0);
      }
    };
  }

  void draw_work_bay (render::DrawList& dl,
                      const Boatyard& yard,
                      BryggaMaterials materials,
                      const render::Texture* roof,
                      std::vector<render::GroundContact>& contacts,
                      std::vector<mov::SolidBox>& boxes,
                      std::vector<position_t>& lights) {
    using namespace boatbuilder;
    if (!yard.workshop || !yard.jetty.fitted)
      return;
    const auto at = displacement ({}, -yard.jetty.fitted->deck, {});
    const SiteFrame shore { yard.jetty.root, yard.jetty.out };
    const Frame frame { dl,        *yard.workshop,
                        materials, { shore.world (at), shore.forward },
                        contacts,  boxes,
                        lights };
    dl.push ();
    dl.translate (at);
    for (const auto& b : frame.bay.bents)
      frame.bent (b);
    frame.canopy (roof, false);
    frame.entrance ();
    frame.shelter ();
    frame.table (true);
    frame.tools ();
    frame.lamp ();
    frame.guest_seat ();
    frame.stock ();
    dl.pop ();
  }

  void draw_market_bay (render::DrawList& dl,
                        const SiteFrame& site,
                        const carpentry::WorkBay& bay,
                        BryggaMaterials materials,
                        const render::Texture* roof,
                        std::vector<render::GroundContact>& contacts,
                        std::vector<mov::SolidBox>& boxes,
                        std::vector<position_t>& lights) {
    const boatbuilder::Frame frame { dl,       bay,   materials, site,
                                     contacts, boxes, lights };
    for (const auto& b : bay.bents)
      frame.bent (b);
    frame.canopy (roof, true);
    frame.shelter ();
    frame.table (false);
    const bool right = bay.side () > 0;
    const auto base =
      std::max (bay.bents[1].ground[right], bay.bents[2].ground[right]);
    frame.solid (bay.bench.x,
                 base + .47f * u::m,
                 bay.bench_z - bay.module,
                 .67f * u::m,
                 1.18f * u::m,
                 1.94f * u::m);
    frame.lamp ();
    frame.guest_seat ();
  }
}
