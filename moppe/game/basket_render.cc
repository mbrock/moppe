#include <moppe/game/basket_render.hh>

#include <moppe/game/market_craft_render.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/terrain/torus.hh>

namespace moppe::game::market {
  namespace gifts {
    using namespace grocer;
    constexpr DisplayColor jam { .896f, .076f, .132f };
    constexpr DisplayColor calendula { 1.f, .701f, .063f };

    void loaf (List& dl) {
      // A folded linen towel peeks out over both rims.
      for (int sign : { -1, 1 }) {
        block (dl,
               sign * .186f * m,
               -.207f * m,
               {},
               .013f * m,
               .087f * m,
               .174f * m,
               linen);
        for (int k = 0; k < 2; ++k)
          block (dl,
                 sign * .194f * m,
                 (-.219f - k * .013f) * m,
                 {},
                 .006f * m,
                 .006f * m,
                 .175f * m,
                 rust);
        oval (dl,
              sign * .086f * m,
              -.179f * m,
              {},
              .112f * m,
              .039f * m,
              .099f * m,
              linen);
      }
      oval (dl, {}, -.14f * m, {}, .152f * m, .072f * m, .107f * m, brass);
      for (int i = -1; i <= 1; ++i)
        oval (dl,
              i * .058f * m,
              (-.076f - .006f * i * i) * m,
              {},
              .008f * m,
              .009f * m,
              .052f * m,
              birch);
    }

    void bouquet (List& dl) {
      // Beds of scarlet and gold on either side of the garden gate.
      // Let the stems fall to either side of the bent willow bail.
      for (int j : { -1, 1 }) {
        for (int i = -2; i <= 2; ++i) {
          const auto x = (j * (.158f + (i % 2 ? .042f : -.02f))) * m;
          const auto y = (.006f - i * i * .019f + j * i * .026f) * m;
          const auto z = i * .068f * m;
          dl.color (moss);
          dl.begin (render::Prim::Triangles);
          render::tube (dl,
                        displacement ({}, -.242f * m, {}),
                        displacement (x, y, z),
                        .005f * m,
                        5);
          dl.end ();
          oval (dl,
                .65f * x,
                y * .3f - .113f * m,
                z * .68f,
                .061f * m,
                .075f * m,
                .049f * m,
                i % 2 ? leaf : moss);
          oval (dl,
                x,
                y,
                z,
                .044f * m,
                .032f * m,
                .038f * m,
                i % 2 ? calendula : jam);
          oval (dl,
                x + .012f * j * m,
                y + .021f * m,
                z,
                .018f * m,
                .012f * m,
                .017f * m,
                i % 2 ? rust : calendula);
        }
      }
    }

    void willow (List& dl, Gift gift, bool detail) {
      block (dl, {}, -.243f * m, {}, .345f * m, .135f * m, .263f * m, fir);
      const auto flowers = gift == Gift::flowers;
      if (!detail) {
        oval (dl,
              {},
              -.135f * m,
              {},
              .169f * m,
              .08f * m,
              .13f * m,
              flowers ? moss : brass);
        return;
      }
      for (int i = 0; i < 5; ++i) {
        const auto y = (-.304f + .034f * i) * m;
        block (dl,
               {},
               y,
               {},
               (.35f + .007f * i) * m,
               .018f * m,
               (.264f + .009f * i) * m,
               i == 3 ? (flowers ? bottle : rust) : birch);
      }
      dl.color (brass);
      dl.begin (render::Prim::Triangles);
      for (int i : { -1, 1 }) {
        const auto base = displacement ({}, -.232f * m, .153f * i * m);
        const auto bend = displacement ({}, -.049f * m, .14f * i * m);
        const auto grip = displacement ({}, {}, .089f * i * m);
        render::tube (dl, base, bend, .011f * m, 6);
        render::tube (dl, bend, grip, .011f * m, 6);
        render::tube (dl, grip, {}, .013f * m, 6);
      }
      dl.end ();
      if (flowers)
        bouquet (dl);
      else
        loaf (dl);
    }
  }

  void draw_seat_roof (render::DrawList& dl, const SeatRoof& roof) {
    using namespace grocer;
    constexpr DisplayColor stone { .41f, .438f, .414f };
    constexpr DisplayColor copper { .17f, .372f, .315f };
    constexpr auto w = SeatRoof::half_width;
    constexpr auto back = SeatRoof::rear;
    constexpr auto z = SeatRoof::post;
    const auto face = [&] (std::array<displacement_t, 4> corners,
                           direction_t normal,
                           DisplayColor material) {
      dl.color (material);
      building_face<4> (dl, corners, normal);
    };

    // The front stays entirely clear. Each knee grows out from a post
    // behind the bench into the long cantilever over the boots.
    for (int i = 0; i < 2; ++i) {
      const auto x = (i ? 1 : -1) * SeatRoof::radius;
      const auto foot = roof.feet[i];
      const auto high = SeatRoof::top (x) - .081f * m;
      const auto post =
        [&] (meters_t a, meters_t b, meters_t r, DisplayColor tint) {
          building_box (
            dl, x - r, a, z - r, x + r, b, z + r, tint, nullptr, .008f * m);
        };
      post (foot - .162f * m, foot + .184f * m, .133f * m, stone);
      post (foot + .184f * m, foot + .238f * m, .105f * m, tar);
      post (foot + .238f * m, high, .078f * m, fir);
      post (high - .252f * m, high - .201f * m, .089f * m, bottle);
      post (high - .201f * m, high - .17f * m, .091f * m, brass);
      block (dl,
             x,
             high - .092f * m,
             roof.middle (),
             .163f * m,
             .184f * m,
             roof.depth () - .054f * m,
             fir);
      // A concave knee cut from a stack of laminated boards.
      for (int j = 0; j < 8; ++j) {
        const auto corner = [&] (int k, int side, bool top) {
          const auto t = k / 8.f;
          const auto inset = 1.f - t;
          const auto y =
            high - (.16f + (top ? 0.f : .072f + .661f * inset * inset)) * m;
          return displacement (
            x + side * .054f * m, y, z + (.077f + .918f * t) * m);
        };
        for (int side : { -1, 1 }) {
          face ({ corner (j, side, false),
                  corner (j, side, true),
                  corner (j + 1, side, true),
                  corner (j + 1, side, false) },
                side > 0 ? axis_x : -axis_x,
                birch);
        }
        const auto low = corner (j, 1, false);
        const auto slope = corner (j + 1, 1, false) - low;
        const auto normal = unit_direction (
          Vec3 (0, -meters_value (z_of (slope)), meters_value (y_of (slope))));
        face ({ low,
                corner (j, -1, false),
                corner (j + 1, -1, false),
                corner (j + 1, 1, false) },
              normal,
              fir);
        if (j == 7)
          face ({ corner (8, 1, false),
                  corner (8, 1, true),
                  corner (8, -1, true),
                  corner (8, -1, false) },
                axis_z,
                fir);
      }
      for (int side : { -1, 1 })
        for (const auto j : { .384f, .592f })
          oval (dl,
                x + side * .079f * m,
                high - j * m,
                z,
                .014f * m,
                .026f * m,
                .026f * m,
                brass);
    }

    // One segment of the market's vault, on a much smaller span.
    // The same parabola catches rain and bounds a dry volume below it.
    constexpr int boards = 18;
    for (int j = 0; j < boards; ++j) {
      const auto end = [&] (int k, meters_t depth, meters_t down) {
        const auto x = w * (2 * k - boards) / boards;
        return displacement (x, SeatRoof::top (x) - down, depth);
      };
      constexpr auto lining = .104f * m;
      const auto a = end (j, back, {});
      const auto b = end (j + 1, back, {});
      const auto norm = unit_direction (
        Vec3 (meters_value (y_of (a - b)), meters_value (x_of (b - a)), 0));
      dl.material (.25f, .5f, 0);
      face ({ a, b, end (j + 1, roof.front, {}), end (j, roof.front, {}) },
            norm,
            copper);
      dl.material (0, 0, 0);
      face ({ end (j, back, lining),
              end (j + 1, back, lining),
              end (j + 1, roof.front, lining),
              end (j, roof.front, lining) },
            -norm,
            j % 3 == 1 ? fir : birch);
      for (const auto edge : { back, roof.front }) {
        const auto trim = [&] (meters_t lo, meters_t hi, DisplayColor tint) {
          face ({ end (j, edge, lo),
                  end (j + 1, edge, lo),
                  end (j + 1, edge, hi),
                  end (j, edge, hi) },
                edge == back ? -axis_z : axis_z,
                tint);
        };
        trim ({}, .039f * m, bottle);
        trim (.039f * m, .081f * m, birch);
        trim (.081f * m, lining, rust);
      }
      if (j % 3 == 0 && j)
        block (dl,
               x_of (a),
               y_of (a),
               roof.middle (),
               .018f * m,
               .042f * m,
               roof.depth (),
               bottle);
    }
    for (int i : { -1, 1 })
      block (dl,
             i * w,
             SeatRoof::top (w) - .054f * m,
             roof.middle (),
             .045f * m,
             .157f * m,
             roof.depth () + .018f * m,
             bottle);
  }

  void draw_footboard (render::DrawList& dl) {
    using namespace grocer;
    constexpr auto d = 2 * Neighbours::half_depth / 3;
    for (int j = -1; j <= 1; ++j) {
      const auto z = Neighbours::tread + j * d;
      block (dl,
             {},
             -.023f * m,
             z,
             2 * Neighbours::half_board,
             .046f * m,
             d - .007f * m,
             j == 0 ? birch : fir);
      for (int i : { -1, 1 })
        oval (dl, i * .697f * m, {}, z, .013f * m, .004f * m, .013f * m, tar);
    }
    for (int i : { -1, 1 }) {
      block (dl,
             i * .697f * m,
             -.082f * m,
             .388f * m,
             .086f * m,
             .077f * m,
             .657f * m,
             tar);
      block (dl,
             i * .697f * m,
             -.33f * m,
             .618f * m,
             .101f * m,
             .51f * m,
             .101f * m,
             fir);
      block (dl,
             i * .697f * m,
             -.082f * m,
             .718f * m,
             .089f * m,
             .079f * m,
             .007f * m,
             rust);
    }
  }

  void draw_gifts (render::DrawList& dl,
                   const Exchange& scene,
                   position_t eye,
                   plan_extent_t period,
                   bool casting) {
    using namespace grocer;
    const auto place = [&] (SiteFrame f, auto draw) {
      f.at = terrain::nearest_image (f.at, eye, period);
      const auto range = length (plan (eye) - plan (f.at));
      if (range > 120.f * m)
        return;
      dl.push ();
      dl.translate (f.at);
      dl.mult (Mat4::basis (direction_value (f.across ()),
                            direction_value (world_up),
                            direction_value (f.forward)));
      draw (!casting && range < 38.f * m);
      dl.pop ();
    };
    for (const auto& who : scene.people) {
      place (who.peg, [&] (bool detail) {
        block (
          dl, .228f * m, .475f * m, {}, .076f * m, 1.46f * m, .076f * m, fir);
        block (dl,
               .098f * m,
               Neighbours::hook_height - .033f * m,
               {},
               .357f * m,
               .048f * m,
               .062f * m,
               birch);
        if (detail) {
          block (dl,
                 .228f * m,
                 Neighbours::hook_height + .057f * m,
                 {},
                 .083f * m,
                 .071f * m,
                 .083f * m,
                 rust);
          block (dl,
                 -.06f * m,
                 Neighbours::hook_height - .003f * m,
                 {},
                 .024f * m,
                 .059f * m,
                 .062f * m,
                 brass);
        }
      });
    }
    for (const auto& b : scene.baskets)
      place (b.handle,
             [&] (bool detail) { gifts::willow (dl, b.gift, detail); });
  }
}
