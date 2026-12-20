#include <moppe/game/basket_render.hh>

#include <moppe/game/market_craft_render.hh>
#include <moppe/render/tube.hh>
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
