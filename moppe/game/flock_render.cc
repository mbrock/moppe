#include <moppe/game/eagle.hh>
#include <moppe/game/flocks.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/oystercatcher_render.hh>
#include <moppe/game/sandpiper_render.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/torus.hh>

namespace moppe::game::sky {
  namespace {
    void barn_wire (render::DrawList& dl, position_t at, radians_t yaw) {
      dl.push ();
      dl.translate (at);
      dl.rotate (yaw, 0, 1, 0);
      dl.translate (-.65f, -.005f, 0);
      dl.color (.18f, .17f, .16f);
      dl.push ();
      dl.scale (4.8f, .007f, .007f);
      dl.cube (1.f);
      dl.pop ();
      for (auto side : { -1.f, 1.f }) {
        dl.push ();
        dl.translate (side * 2.4f, -.014f, -.33f);
        dl.scale (.027f, .028f, .7f);
        dl.cube (1.f);
        dl.pop ();
      }
      // Mud cups against the boards under the shelter of the eave.
      for (auto x : { -.72f, .22f }) {
        dl.push ();
        dl.translate (x, .38f, -.63f);
        dl.scale (.12f, .087f, .106f);
        dl.color (.42f, .31f, .21f);
        dl.sphere (1.f, 10, 6);
        dl.translate (0, .63f, 0);
        dl.rotate (PI * .5f * u::rad, 1, 0, 0);
        dl.color (.56f, .42f, .27f);
        dl.torus (.16f, .82f, 5, 11);
        dl.pop ();
      }
      dl.pop ();
    }

    void swallow (render::DrawList& dl,
                  const Pose& p,
                  bool close,
                  radians_t glance) {
      const DisplayColor blue (.065f, .119f, .204f), ink (.045f, .054f, .086f);
      const DisplayColor cream (.96f, .84f, .68f), rust (.76f, .258f, .105f);
      const auto open = p.spread.numerical_value_in (one);
      const auto fan =
        .047f + open * (.038f + .079f * std::abs (libm::sin (p.bank)));
      dl.normal (Vec3 (0, 1, 0));
      dl.begin (render::Prim::Triangles);
      for (auto side : { -1.f, 1.f }) {
        dl.color (ink);
        dl.vertex (0, .01f, -.06f);
        dl.vertex (side * .043f, .01f, -.075f);
        dl.vertex (side * fan, -.042f, -.423f);
        dl.vertex (0, .01f, -.06f);
        dl.vertex (0, -.004f, -.2f);
        dl.vertex (side * fan * .77f, -.019f, -.31f);
        if (close) {
          dl.color (cream);
          dl.vertex (side * fan * .37f, -.01f, -.218f);
          dl.vertex (side * fan * .56f, -.012f, -.226f);
          dl.vertex (side * fan * .59f, -.015f, -.258f);
        }
        // A high advancing wrist and one long, swept-back point.
        const auto arm = p.stroke * .74f + .14f * u::rad;
        const auto hand = p.stroke * 1.17f - .11f * u::rad;
        const auto x = side * (.066f + open * (.21f * libm::cos (arm) - .066f));
        const auto y = .02f + open * .21f * libm::sin (arm);
        const displacement_t wrist =
          displacement (x * u::m, y * u::m, (.045f + open * .087f) * u::m);
        const displacement_t elbow = displacement (
          x * u::m, (y - .064f * (1.f - open)) * u::m, -.066f * u::m);
        const displacement_t tip = displacement (
          (x + side * (.29f * open * libm::cos (hand) - .033f * (1.f - open))) *
            u::m,
          (y + .29f * open * libm::sin (hand)) * u::m,
          (-.26f + .16f * open) * u::m);
        dl.color (blue);
        dl.vertex (0, .035f, .084f);
        dl.vertex (0, .01f, -.12f);
        dl.vertex (wrist);
        dl.vertex (0, .01f, -.12f);
        dl.vertex (elbow);
        dl.vertex (wrist);
        dl.color (ink);
        dl.vertex (wrist);
        dl.vertex (elbow);
        dl.vertex (tip);
      }
      if (!close) {
        dl.vertex (0, .084f, .156f);
        dl.vertex (0, -.064f, .094f);
        dl.vertex (0, 0, -.2f);
        dl.color (cream);
        dl.vertex (-.057f, -.03f, .125f);
        dl.vertex (.057f, -.03f, .125f);
        dl.vertex (0, -.03f, -.14f);
      }
      dl.end ();
      if (!close)
        return;
      const auto oval =
        [&] (displacement_t at, displacement_t r, DisplayColor c) {
          dl.push ();
          dl.translate (at);
          dl.scale (displacement_value (r));
          dl.color (c);
          dl.sphere (1.f, 10, 7);
          dl.pop ();
        };
      oval ({}, displacement (Vec3 (.057f, .061f, .146f)), blue);
      oval (displacement (Vec3 (0, -.025f, -.012f)),
            displacement (Vec3 (.054f, .05f, .119f)),
            cream);
      if (open < 1.f)
        for (auto side : { -1.f, 1.f }) {
          oval (displacement (Vec3 (side * .05f, 0, -.022f)),
                displacement (Vec3 (.019f, .046f, .101f)),
                blue);
          oval (displacement (Vec3 (side * .021f, -.095f, .014f)),
                displacement (Vec3 (.005f, .047f, .006f)),
                ink);
          oval (displacement (Vec3 (side * .021f, -.137f, .026f)),
                displacement (Vec3 (.009f, .007f, .025f)),
                ink);
        }
      dl.push ();
      dl.translate (0, .068f - .035f * open, .104f);
      dl.rotate (glance * (1.f - open), 0, 1, 0);
      oval (displacement (Vec3 (0, -.034f, -.015f)),
            displacement (Vec3 (.056f, .062f, .057f)),
            blue);
      oval ({}, displacement (Vec3 (.052f, .055f, .059f)), blue);
      oval (displacement (Vec3 (0, -.034f, .03f)),
            displacement (Vec3 (.047f, .039f, .033f)),
            rust);
      oval (displacement (Vec3 (0, .019f, .044f)),
            displacement (Vec3 (.036f, .024f, .017f)),
            rust);
      for (auto side : { -1.f, 1.f }) {
        oval (displacement (Vec3 (side * .046f, .005f, .026f)),
              displacement (Vec3 (.009f, .011f, .011f)),
              ink);
        oval (displacement (Vec3 (side * .054f, .009f, .03f)),
              displacement (Vec3 (.0035f, .0035f, .0035f)),
              cream);
      }
      dl.translate (0, -.005f, .051f);
      dl.scale (1, .45f, 1);
      dl.color (ink);
      dl.cone (.025f, .04f, 8, 1);
      dl.pop ();
    }

    // Model coordinates in wingspans, looking along +Z. Keep the elbow
    // high as the hand comes down, splay the outer primaries like fingers.
    void wings (render::DrawList& dl, const Pose& p, bool close, Kind kind) {
      const bool duck = kind == Kind::mallard;
      const bool crane = kind == Kind::crane;
      const bool tit = kind == Kind::tit;
      const auto open = p.spread.numerical_value_in (one);
      if (open == 0)
        return;
      dl.normal (Vec3 (0, 1, 0));
      dl.begin (render::Prim::Triangles);
      for (auto side : { -1.f, 1.f }) {
        const auto extension = tit ? open : 1.f;
        const auto arm = (p.stroke * .72f + .16f * u::rad) * extension;
        const auto hand = (p.stroke * 1.16f - .12f * u::rad) * extension;
        const auto x = side * open;
        const displacement_t elbow =
          displacement (x * .24f * libm::cos (arm) * u::m,
                        .24f * libm::sin (arm) * u::m,
                        .08f * u::m);
        const displacement_t tip =
          elbow + displacement (x * .26f * libm::cos (hand) * u::m,
                                .26f * libm::sin (hand) * u::m,
                                -.055f * u::m);
        const displacement_t root = displacement ({}, {}, .08f * u::m);
        const displacement_t tail = displacement ({}, {}, -.104f * u::m);
        const displacement_t wrist =
          elbow - displacement ({}, {}, .165f * u::m);
        if (kind == Kind::oystercatcher) {
          const auto bar = wrist + displacement ({}, {}, .066f * u::m);
          const auto inner = tail + displacement ({}, {}, .068f * u::m);
          const auto edge = wrist + (tip - wrist) * .52f;
          const auto point =
            tip - displacement (x * .07f * u::m, {}, .092f * u::m);
          const auto triangle = [&] (auto a, auto b, auto c) {
            dl.vertex (a);
            dl.vertex (b);
            dl.vertex (c);
          };
          dl.color (.055f, .06f, .078f);
          triangle (root, inner, elbow);
          triangle (inner, bar, elbow);
          triangle (elbow, bar, tip);
          triangle (tip, point, edge);
          triangle (point, wrist, edge);
          dl.color (.99f, .98f, .95f);
          triangle (inner, tail, bar);
          triangle (tail, wrist, bar);
          triangle (bar, wrist, edge);
          triangle (bar, edge, tip);
          continue;
        }
        dl.color (duck    ? DisplayColor (.42f, .36f, .31f)
                  : tit   ? DisplayColor (.32f, .39f, .48f)
                  : crane ? DisplayColor (.61f, .61f, .59f)
                          : DisplayColor (.14f, .17f, .21f));
        dl.vertex (root);
        dl.vertex (tail);
        dl.vertex (elbow);
        dl.vertex (tail);
        dl.vertex (wrist);
        dl.vertex (elbow);
        if (duck) {
          // White bars either side of the violet secondaries.
          for (int j = 0; j < 3; ++j) {
            constexpr meters_t edges[] {
              {}, .012f * u::m, .068f * u::m, .08f * u::m
            };
            dl.color (j == 1 ? DisplayColor (.18f, .24f, .64f)
                             : DisplayColor (.95f, .93f, .86f));
            const auto a = displacement ({}, .002f * u::m, edges[j]);
            const auto b = displacement ({}, .002f * u::m, edges[j + 1]);
            const auto l = tail + (wrist - tail) * .29f;
            dl.vertex (l + a);
            dl.vertex (wrist + a);
            dl.vertex (l + b);
            dl.vertex (l + b);
            dl.vertex (wrist + a);
            dl.vertex (wrist + b);
          }
        }
        dl.color (.085f, .09f, .115f);
        dl.vertex (elbow);
        dl.vertex (wrist);
        dl.vertex (tip);
        if (close) {
          for (int i = 0; i < 6; ++i) {
            const displacement_t base =
              elbow - displacement ({}, {}, i * .026f * u::m);
            dl.vertex (base);
            dl.vertex (base - displacement ({}, {}, .052f * u::m));
            const auto inset = tit ? (i - 2) * (i - 2) * .009f : i * i * .004f;
            dl.vertex (tip - displacement (x * inset * u::m,
                                           .003f * i * u::m,
                                           i * .035f * u::m));
          }
        } else {
          dl.vertex (tip);
          dl.vertex (wrist);
          dl.vertex (tip - displacement (x * .055f * u::m, {}, .136f * u::m));
        }
      }
      dl.end ();
    }

    struct Oval {
      render::DrawList& dl;
      bool close = true;
      void
      operator() (displacement_t at, Vec3 radii, DisplayColor color) const {
        dl.push ();
        dl.translate (at);
        dl.scale (radii);
        dl.color (color);
        dl.sphere (1.f, close ? 9 : 5, close ? 6 : 3);
        dl.pop ();
      }
    };

    void wagtail_body (render::DrawList& dl,
                       const Pose& p,
                       bool close,
                       radians_t glance) {
      const DisplayColor soot (.055f, .06f, .073f), silver (.49f, .52f, .55f),
        snow (.97f, .965f, .92f);
      const Oval oval { dl };
      const auto folded = 1.f - p.spread.numerical_value_in (one);
      const auto standing = 1.f - p.retract.numerical_value_in (one);
      // The white outer rectrices open like scissors just before touchdown.
      dl.push ();
      dl.translate (0, .016f, -.1f);
      dl.rotate (p.tail, 1, 0, 0);
      const auto width = .037f + .085f * p.fan.numerical_value_in (one);
      dl.normal (Vec3 (0, 1, 0));
      dl.begin (render::Prim::Triangles);
      for (auto side : { -1.f, 1.f }) {
        const auto edge = width * side;
        dl.color (soot);
        dl.vertex (0, 0, 0);
        dl.vertex (0, 0, -.32f);
        dl.vertex (.76f * edge, .01f, -.31f);
        dl.vertex (0, 0, 0);
        dl.vertex (.76f * edge, .01f, -.31f);
        dl.vertex (.024f * side, .01f, 0);
        dl.color (snow);
        dl.vertex (.024f * side, .01f, 0);
        dl.vertex (.76f * edge, .01f, -.31f);
        dl.vertex (edge, .019f, -.295f);
      }
      dl.end ();
      dl.pop ();
      if (!close) {
        dl.begin (render::Prim::Triangles);
        dl.color (silver);
        dl.vertex (0, .11f, .15f);
        dl.vertex (0, -.064f, .08f);
        dl.vertex (0, .02f, -.18f);
        dl.color (snow);
        dl.vertex (-.065f, 0, .11f);
        dl.vertex (.065f, 0, .11f);
        dl.vertex (0, 0, -.17f);
        dl.end ();
        return;
      }
      oval (displacement ({}, -.01f * u::m, .012f * u::m),
            { .063f, .064f, .132f },
            snow);
      oval (displacement ({}, .023f * u::m, -.016f * u::m),
            { .062f, .05f, .134f },
            silver);
      for (auto side : { -1.f, 1.f }) {
        if (folded > .05f) {
          dl.push ();
          dl.translate (side * .049f, .009f, -.064f);
          dl.rotate (-.13f * side * u::rad, 0, 1, 0);
          dl.scale (folded, 1, 1);
          oval ({}, { .022f, .044f, .132f }, soot);
          for (auto row : { 0, 1 })
            oval (displacement (
                    .019f * side * u::m, .004f * u::m, -.039f * row * u::m),
                  { .005f, .034f, .007f },
                  snow);
          dl.pop ();
        }
        if (standing > .05f) {
          dl.push ();
          dl.translate (side * .025f, -.04f, .008f * side);
          dl.rotate (
            p.stride * side + (1.f - standing) * 1.5f * u::rad, 1, 0, 0);
          oval (displacement ({}, -.048f * u::m, {}),
                { .004f, .051f, .004f },
                soot);
          oval (displacement ({}, -.095f * u::m, .011f * u::m),
                { .007f, .005f, .038f },
                soot);
          dl.pop ();
        }
      }
      dl.push ();
      dl.rotate (p.pick, 1, 0, 0);
      oval (displacement ({}, .04f * u::m, .097f * u::m),
            { .054f, .067f, .057f },
            soot);
      dl.translate (0, .056f + .043f * standing, .117f);
      dl.rotate (glance * standing, 0, 1, 0);
      oval ({}, { .053f, .055f, .061f }, soot);
      oval (displacement ({}, -.003f * u::m, .022f * u::m),
            { .054f, .045f, .05f },
            snow);
      for (auto side : { -1.f, 1.f }) {
        oval (displacement (side * .052f * u::m, .008f * u::m, .03f * u::m),
              { .006f, .01f, .01f },
              soot);
        oval (displacement (side * .057f * u::m, .011f * u::m, .033f * u::m),
              { .002f, .002f, .002f },
              snow);
      }
      dl.color (soot);
      dl.translate (0, -.008f, .06f);
      dl.scale (1, .7f, 1);
      dl.cone (.015f, .066f, 8, 1);
      dl.pop ();
    }

    void mallard (render::DrawList& dl,
                  const Pose& p,
                  bool drake,
                  bool close,
                  bool sleep,
                  bool landing,
                  radians_t glance) {
      constexpr DisplayColor dark (.105f, .079f, .065f),
        buff (.71f, .53f, .32f), green (.035f, .325f, .215f),
        white (.96f, .94f, .86f), foot (.95f, .36f, .06f);
      const auto head = drake ? green : buff;
      const auto flank = drake ? DisplayColor (.72f, .71f, .66f) : buff;
      const Oval oval { dl, close };
      using u::m;
      const auto open = p.spread.numerical_value_in (one);
      oval (displacement ({}, {}, -.015f * m), { .112f, .106f, .226f }, flank);
      oval (displacement ({}, .018f * m, .117f * m),
            { .092f, .106f, .105f },
            drake ? DisplayColor (.42f, .19f, .12f) : buff);
      oval (displacement ({}, .04f * m, -.2f * m),
            { .083f, .031f, .099f },
            drake ? white : dark);
      oval (
        displacement ({}, .062f * m, -.17f * m), { .08f, .045f, .081f }, dark);
      if (open < .95f) {
        for (auto side : { -1.f, 1.f }) {
          oval (displacement (side * .064f * m, .057f * m, -.057f * m),
                { .049f, .055f, .159f },
                drake ? DisplayColor (.39f, .37f, .33f)
                      : DisplayColor (.43f, .29f, .17f));
          if (!close)
            continue;
          oval (displacement (side * .102f * m, .052f * m, -.103f * m),
                { .009f, .026f, .066f },
                white);
          oval (displacement (side * .107f * m, .054f * m, -.103f * m),
                { .009f, .019f, .058f },
                { .19f, .22f, .59f });
          if (!drake)
            for (int j = 0; j < 10; ++j)
              oval (displacement (
                      side * (.111f - .003f * (j % 5 - 2) * (j % 5 - 2)) * m,
                      (.027f + .044f * (j / 5)) * m,
                      (.061f - .034f * (j % 5)) * m),
                    { .006f, .01f, .018f },
                    dark);
        }
      }
      if (close) {
        for (auto side : { -1.f, 1.f }) {
          dl.push ();
          dl.translate (side * .04f, -.055f, -.049f);
          dl.rotate ((landing ? -.9f : 1.37f) * open * u::rad, 1, 0, 0);
          oval (
            displacement ({}, -.047f * m, {}), { .009f, .062f, .009f }, foot);
          oval (displacement ({}, -.105f * m, .021f * m),
                { .027f, .009f, .046f },
                foot);
          dl.pop ();
        }
      }
      dl.push ();
      dl.translate (0, .085f, .127f);
      dl.rotate ((sleep ? -.99f : open * 1.35f) * u::rad, 1, 0, 0);
      oval (displacement ({}, .042f * m, {}), { .053f, .078f, .053f }, head);
      if (drake)
        oval (displacement ({}, .037f * m, {}), { .056f, .012f, .056f }, white);
      dl.translate (0, .102f, 0);
      dl.rotate ((sleep ? .99f : -open * 1.35f) * u::rad, 1, 0, 0);
      dl.rotate (sleep ? 2.66f * u::rad : glance * (1.f - open), 0, 1, 0);
      oval (displacement ({}, {}, .014f * m), { .065f, .073f, .079f }, head);
      if (close)
        for (auto side : { -1.f, 1.f }) {
          if (!drake)
            oval (displacement (side * .062f * m, .009f * m, .009f * m),
                  { .007f, .011f, .056f },
                  dark);
          oval (displacement (side * .061f * m, .012f * m, .039f * m),
                { .006f, .009f, .009f },
                dark);
          oval (displacement (side * .066f * m, .015f * m, .041f * m),
                { .002f, .002f, .002f },
                white);
        }
      dl.rotate (.16f * u::rad, 1, 0, 0);
      oval (displacement ({}, -.009f * m, .111f * m),
            { .038f, .015f, .063f },
            drake ? DisplayColor (1.f, .78f, .13f) : foot);
      if (close)
        oval (displacement ({}, -.006f * m, .168f * m),
              { .014f, .008f, .009f },
              dark);
      dl.pop ();
    }

    // The forest mesh doesn't expose twig endpoints. Grow a fine shoot
    // out of the planned trunk, in metres, with a bare run for hopping.
    void twig (render::DrawList& dl, position_t seat) {
      dl.push ();
      dl.translate (seat);
      dl.translate (displacement (-tit_twig_reach, -.006f * u::m, {}));
      dl.rotate (.5f * PI * u::rad, 0, 1, 0);
      dl.color (.32f, .23f, .16f);
      dl.cone (.013f, 1.47f, 7, 1);
      for (int i = 0; i < 7; ++i) {
        dl.push ();
        dl.translate (0, 0, i < 4 ? .17f + .084f * i : .98f + .075f * i);
        dl.rotate ((i % 2 ? .72f : -.84f) * u::rad, 0, 0, 1);
        dl.rotate ((-.52f - .17f * (i % 3)) * u::rad, 1, 0, 0);
        dl.color (.39f, .31f, .16f);
        dl.cone (.004f, .21f, 5, 1);
        for (int j = 0; j < 5; ++j) {
          dl.translate (0, 0, .04f);
          dl.rotate (2.4f * u::rad, 0, 0, 1);
          dl.push ();
          dl.rotate (.83f * u::rad, 0, 1, 0);
          dl.translate (0, 0, .036f);
          dl.scale (.017f, .003f, .031f);
          dl.color (.26f + .036f * j, .37f + .044f * j, .15f);
          dl.sphere (1.f, 5, 3);
          dl.pop ();
        }
        dl.pop ();
      }
      dl.pop ();
    }

    void great_tit_body (render::DrawList& dl,
                         const Pose& p,
                         radians_t look,
                         const Oval& oval) {
      const DisplayColor hood (.045f, .058f, .083f);
      const DisplayColor slate (.29f, .34f, .39f);
      const DisplayColor white (.99f, .98f, .91f);
      const auto fold = 1.f - p.spread.numerical_value_in (one);
      oval (displacement ({}, .021f * u::m, -.026f * u::m),
            { .089f, .086f, .156f },
            { .46f, .52f, .19f });
      oval (displacement ({}, -.018f * u::m, .019f * u::m),
            { .094f, .088f, .137f },
            { 1.f, .84f, .13f });
      // The bib continues down the keel as a black tie.
      oval (displacement ({}, -.019f * u::m, .027f * u::m),
            { .022f, .093f, .134f },
            hood);
      oval (displacement ({}, .025f * u::m, -.221f * u::m),
            { .048f, .012f, .131f },
            slate);
      for (auto side : { -1.f, 1.f }) {
        oval (displacement (side * .042f * u::m, .026f * u::m, -.223f * u::m),
              { .008f, .009f, .12f },
              white);
        if (fold > .05f) {
          oval (displacement (side * .08f * u::m, .015f * u::m, -.063f * u::m),
                { .025f * fold, .062f, .15f },
                slate);
          for (int k = -2; k <= 2; ++k) {
            const meters_t edge = side * (.1f - .003f * k * k) * u::m;
            oval (displacement (edge,
                                (.015f + .017f * k) * u::m,
                                (-.128f + .008f * k) * u::m),
                  { .004f * fold, .006f, .065f },
                  { .47f, .52f, .56f });
          }
          oval (displacement (side * .102f * u::m, .016f * u::m, -.066f * u::m),
                { .005f * fold, .045f, .009f },
                white);
          oval (displacement (side * .03f * u::m, -.105f * u::m, {}),
                { .007f, .04f, .007f },
                slate);
          oval (displacement (side * .03f * u::m, -.14f * u::m, .006f * u::m),
                { .009f, .008f, .028f },
                hood);
        }
      }
      dl.push ();
      dl.translate (0, .052f + .049f * fold, .115f);
      dl.rotate (look * fold, 0, 1, 0);
      oval ({}, { .081f, .085f, .088f }, hood);
      for (auto side : { -1.f, 1.f }) {
        oval (displacement (side * .058f * u::m, -.018f * u::m, .013f * u::m),
              { .026f, .041f, .062f },
              white);
        oval (displacement (side * .066f * u::m, .024f * u::m, .04f * u::m),
              { .013f, .015f, .015f },
              hood);
        oval (displacement (side * .077f * u::m, .029f * u::m, .044f * u::m),
              { .004f, .004f, .004f },
              white);
      }
      dl.color (hood);
      dl.translate (0, .002f, .074f);
      dl.cone (.022f, .062f, 8, 1);
      dl.pop ();
    }

    void body (render::DrawList& dl,
               const Pose& p,
               Kind kind,
               bool close,
               radians_t glance) {
      const bool crane = kind == Kind::crane;
      const DisplayColor ink (.08f, .085f, .11f);
      const DisplayColor mantle = crane ? DisplayColor (.62f, .61f, .59f)
                                        : DisplayColor (.105f, .165f, .16f);
      dl.color (mantle);
      if (!close) {
        // A keel seen edge-on, and a second plane seen from below.
        dl.begin (render::Prim::Triangles);
        dl.vertex (0, .083f, .12f);
        dl.vertex (0, -.08f, .08f);
        dl.vertex (0, 0, -.26f);
        dl.vertex (0, .083f, .12f);
        dl.vertex (0, -.08f, .08f);
        dl.vertex (0, .04f, crane ? .4f : .22f);
        dl.vertex (-.074f, 0, .12f);
        dl.vertex (.074f, 0, .12f);
        dl.vertex (0, 0, -.26f);
        dl.end ();
        return;
      }
      const Oval oval { dl };
      if (kind == Kind::tit)
        return great_tit_body (dl, p, glance, oval);
      const auto folded = 1.f - p.spread.numerical_value_in (one);
      oval ({}, { .071f, .075f, .143f }, mantle);
      oval (displacement ({}, .012f * u::m, -.14f * u::m),
            { .058f, .013f, .079f },
            ink);
      for (auto side : { -1.f, 1.f }) {
        const meters_t leg = side * .022f * u::m;
        if (crane)
          oval (displacement (leg, -.02f * u::m, -.227f * u::m),
                { .005f, .005f, .175f },
                ink);
        if (folded > .01f) {
          oval (displacement (side * .055f * u::m, .01f * u::m, -.043f * u::m),
                { .024f * folded, .052f, .135f },
                ink);
          // Buff tips of the overlapping coverts on the folded wing.
          if (!crane && folded > .9f) {
            dl.color (.73f, .65f, .5f);
            dl.normal (Vec3 (side, 0, 0));
            dl.begin (render::Prim::Triangles);
            for (int row = -1; row <= 1; ++row)
              for (int i = -2; i <= 2; ++i) {
                const auto x =
                  side * (.08f - .003f * row * row - .0015f * i * i);
                const auto y = .012f + .021f * row;
                const auto z = -.043f + .032f * i + .008f * row;
                dl.vertex (x, y + .003f, z);
                dl.vertex (x, y - .003f, z);
                dl.vertex (x, y - .003f, z - .01f);
              }
            dl.end ();
          }
          oval (
            displacement (leg, -.09f * u::m, {}), { .006f, .05f, .006f }, ink);
          oval (displacement (leg, -.137f * u::m, .014f * u::m),
                { .01f, .006f, .03f },
                ink);
        }
      }
      if (crane) {
        oval (displacement ({}, .035f * u::m, .22f * u::m),
              { .021f, .024f, .156f },
              ink);
        oval (displacement ({}, .05f * u::m, .25f * u::m),
              { .021f, .013f, .116f },
              { .94f, .93f, .88f });
      }
      dl.push ();
      dl.translate (
        0, crane ? .05f : .057f + .037f * folded, crane ? .354f : .105f);
      dl.rotate (glance * folded, 0, 1, 0);
      if (crane) {
        dl.scale (.53f, .53f, .53f);
        oval (displacement ({}, .045f * u::m, {}),
              { .032f, .014f, .032f },
              { .78f, .09f, .05f });
      } else
        oval (displacement ({}, -.018f * u::m, -.024f * u::m),
              { .057f, .062f, .051f },
              { .145f, .11f, .165f });
      oval (displacement ({}, {}, .01f * u::m), { .05f, .052f, .057f }, ink);
      for (auto side : { -1.f, 1.f }) {
        oval (displacement (side * .045f * u::m, .008f * u::m, .029f * u::m),
              { .006f, .009f, .009f },
              { .54f, .35f, .16f });
        oval (displacement (side * .05f * u::m, .008f * u::m, .03f * u::m),
              { .003f, .006f, .005f },
              ink);
      }
      dl.color (.94f, .72f, .22f);
      dl.translate (0, -.008f, .048f);
      dl.scale (1, .72f, 1);
      dl.cone (.019f, crane ? .115f : .073f, 8, 1);
      dl.pop ();
    }
  }

  void draw (render::DrawList& dl,
             std::span<const Flock> flocks,
             const FrameCamera& camera,
             plan_extent_t period,
             play_time_t now,
             const WorldGround* land,
             const std::function<meters_t (position_t)>& level) {
    // A single untextured run shared by all flocks. Reject the whole
    // formation before evaluating individual poses or touching vertices.
    dl.lit (true);
    dl.fogged (true);
    dl.state ().cull = false;
    // Bound transient geometry even if the camera flies into a flock.
    int portraits = 6;
    for (const auto& f : flocks) {
      const auto anchor =
        f.kind == Kind::eagle ? pose (f, 0, now).feet : f.centre;
      const auto centre =
        terrain::nearest_image (anchor, camera.position, period);
      const auto ray = centre - camera.position;
      const auto span = traits (f.kind).span;
      const auto distance = ray.magnitude ();
      const bool flying = f.site == Site::passage || f.site == Site::roost ||
                          f.lift > seconds_t {};
      if (distance > span * (flying ? 510.f : 125.f) ||
          dot (displacement_value (ray),
               direction_value (camera.frame_forward)) < -55.f)
        continue;
      if (f.site == Site::wire && distance < 42.f * u::m)
        barn_wire (dl, centre, f.outward);
      const bool tit = f.kind == Kind::tit;
      if (tit && distance < 30.f * u::m) {
        twig (dl, centre);
        twig (dl, centre + as_move (f.refuge));
      }
      if (f.kind == Kind::sandpiper)
        for (const auto& seat : f.seats) {
          // Flat, partly buried cobbles stay behind when the bird lifts.
          dl.push ();
          dl.translate (terrain::nearest_image (seat, camera.position, period));
          dl.rotate (f.escape, 0, 1, 0);
          const meters_t depth = .13f * u::m;
          dl.translate (displacement ({}, -depth, {}));
          dl.scale (.31f, .132f, .21f);
          dl.color (.43f, .405f, .365f);
          dl.sphere (1.f, 11, 7);
          dl.pop ();
        }
      for (int i = 0; i < f.count; ++i) {
        const auto p = pose (f, i, now, land);
        auto at = terrain::nearest_image (p.feet, camera.position, period);
        const bool pied = f.kind == Kind::wagtail;
        const bool oyster = f.kind == Kind::oystercatcher;
        const bool duck = f.kind == Kind::mallard;
        const auto air = p.spread.numerical_value_in (one);
        if (f.site == Site::afloat && level && air < 1.f)
          at = at_height (plan (at),
                          y_of (at) +
                            (level (at) - y_of (f.seats[i])) * (1.f - air));
        const bool small = pied || tit || f.kind == Kind::sandpiper;
        const auto close =
          portraits && f.site != Site::roost &&
          (at - camera.position).magnitude () < span * (oyster  ? 52.f
                                                        : small ? 36.f
                                                        : duck  ? 24.f
                                                                : 9.f);
        if (close)
          --portraits;
        dl.push ();
        dl.translate (at);
        dl.rotate (p.yaw, 0, 1, 0);
        dl.scale (
          meters_value (span), meters_value (span), meters_value (span));
        if (!tit)
          dl.translate (0,
                        f.site == Site::afloat ? .036f + .122f * air
                        : duck                 ? .163f
                                               : .14f,
                        0);
        if (!oyster)
          dl.rotate (-p.pitch, 1, 0, 0);
        dl.rotate (p.bank, 0, 0, 1);
        const auto look =
          libm::sin ((seconds_into_play (now) * 2.5f + i * 4.f) * u::rad);
        if (f.kind == Kind::swallow) {
          swallow (dl, p, close, .91f * look * u::rad);
          dl.pop ();
          continue;
        }
        if (f.kind == Kind::eagle) {
          eagle::draw (dl, p, close, .55f * look * u::rad);
          dl.pop ();
          continue;
        }
        if (tit)
          dl.translate (0, .14f, 0);
        const radians_t glance =
          (tit ? .73f * std::clamp (look * 3.f, -1.f, 1.f) : .91f * look) *
          u::rad;
        if (pied)
          wagtail_body (dl, p, close, .56f * look * u::rad);
        else if (f.kind == Kind::sandpiper)
          sandpiper::draw (dl, p, close, .35f * look * u::rad, Oval { dl });
        else if (oyster)
          oystercatcher::body (dl,
                               p,
                               close,
                               i > 0 && f.count > 2 && f.lift == seconds_t {},
                               .29f * look * u::rad,
                               Oval { dl });
        else if (duck && distance < 60.f * u::m)
          mallard (dl,
                   p,
                   i % 2 == 1,
                   close,
                   f.sleeping && air == 0,
                   f.returning && f.lift < .8f * u::s,
                   .46f * look * u::rad);
        else
          body (dl, p, f.kind, close, glance);
        if (f.kind != Kind::sandpiper)
          wings (dl, p, close, f.kind);
        dl.pop ();
      }
    }
  }
}
