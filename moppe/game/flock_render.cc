#include <moppe/game/flocks.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/oystercatcher_render.hh>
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
      const auto open = p.spread.numerical_value_in (one);
      if (open == 0)
        return;
      dl.normal (Vec3 (0, 1, 0));
      dl.begin (render::Prim::Triangles);
      for (auto side : { -1.f, 1.f }) {
        const auto arm = p.stroke * .72f + .16f * u::rad;
        const auto hand = p.stroke * 1.16f - .12f * u::rad;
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
        dl.color (kind == Kind::crane ? DisplayColor (.61f, .61f, .59f)
                                      : DisplayColor (.14f, .17f, .21f));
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
        dl.vertex (root);
        dl.vertex (tail);
        dl.vertex (elbow);
        dl.vertex (tail);
        dl.vertex (wrist);
        dl.vertex (elbow);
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
            dl.vertex (tip - displacement (x * i * i * .004f * u::m,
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
      void
      operator() (displacement_t at, Vec3 radii, DisplayColor color) const {
        dl.push ();
        dl.translate (at);
        dl.scale (radii);
        dl.color (color);
        dl.sphere (1.f, 9, 6);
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
          dl.push ();
          dl.translate (side * .025f, -.04f, 0);
          dl.rotate (p.stride * side + (1.f - folded) * 1.5f * u::rad, 1, 0, 0);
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
      dl.translate (0, .056f + .043f * folded, .117f);
      dl.rotate (glance * folded, 0, 1, 0);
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

    void body (render::DrawList& dl,
               const Pose& p,
               bool crane,
               bool close,
               radians_t glance) {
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
             const WorldGround* land) {
    // A single untextured run shared by all flocks. Reject the whole
    // formation before evaluating individual poses or touching vertices.
    dl.lit (true);
    dl.fogged (true);
    dl.state ().cull = false;
    // Bound transient geometry even if the camera flies into a flock.
    int portraits = 6;
    for (const auto& f : flocks) {
      const auto centre =
        terrain::nearest_image (f.centre, camera.position, period);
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
      for (int i = 0; i < f.count; ++i) {
        const auto p = pose (f, i, now, land);
        const auto at =
          terrain::nearest_image (p.feet, camera.position, period);
        const bool pied = f.kind == Kind::wagtail;
        const bool oyster = f.kind == Kind::oystercatcher;
        const auto close =
          portraits && f.site != Site::roost &&
          (at - camera.position).magnitude () < span * (oyster ? 52.f
                                                        : pied ? 36.f
                                                               : 9.f);
        if (close)
          --portraits;
        const bool crane = f.kind == Kind::crane;
        dl.push ();
        dl.translate (at);
        dl.rotate (p.yaw, 0, 1, 0);
        dl.scale (
          meters_value (span), meters_value (span), meters_value (span));
        dl.translate (0, .14f, 0);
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
        if (pied)
          wagtail_body (dl, p, close, .56f * look * u::rad);
        else if (oyster)
          oystercatcher::body (dl,
                               p,
                               close,
                               i > 0 && f.count > 2 && f.lift == seconds_t {},
                               .29f * look * u::rad,
                               Oval { dl });
        else
          body (dl, p, crane, close, .91f * look * u::rad);
        wings (dl, p, close, f.kind);
        dl.pop ();
      }
    }
  }
}
