#include <moppe/game/eagle.hh>
#include <moppe/render/draw.hh>

namespace moppe::game::sky::eagle {
  namespace {
    const DisplayColor umber (.24f, .145f, .095f);
    const DisplayColor gold (.68f, .42f, .19f);
    const DisplayColor ink (.105f, .08f, .075f);

    // A pointed blade with a lighter vane on one side of the shaft.
    void feather (render::DrawList& dl,
                  displacement_t root,
                  displacement_t end,
                  displacement_t width,
                  DisplayColor light,
                  DisplayColor dark) {
      const auto shoulder = root + (end - root) * .76f;
      dl.color (light);
      dl.vertex (root);
      dl.vertex (shoulder + width);
      dl.vertex (end);
      dl.color (dark);
      dl.vertex (root);
      dl.vertex (shoulder - width);
      dl.vertex (end);
    }
  }

  void
  draw (render::DrawList& dl, const Pose& p, bool close, radians_t glance) {
    const auto open = p.spread.numerical_value_in (one);
    const auto folded = 1.f - open;
    dl.normal ({ 0, 1, 0 });
    dl.begin (render::Prim::Triangles);
    for (auto side : { -1.f, 1.f }) {
      if (open > 0.f) {
        const auto arm = .76f * p.stroke + .038f * u::rad;
        const auto hand = 1.22f * p.stroke - .075f * u::rad;
        const auto x = side * open;
        const displacement_t wrist =
          displacement (x * .285f * libm::cos (arm) * u::m,
                        .285f * libm::sin (arm) * u::m,
                        .086f * u::m);
        const auto blade = [&] (meters_t reach, meters_t sweep) {
          return wrist + displacement (x * reach * libm::cos (hand),
                                       reach * libm::sin (hand),
                                       sweep);
        };
        const displacement_t shoulder =
          displacement ({}, .014f * u::m, .079f * u::m);
        const displacement_t flank = displacement ({}, {}, -.081f * u::m);
        const displacement_t elbow =
          wrist +
          displacement (-x * .035f * u::m, -.017f * u::m, -.222f * u::m);
        const auto thumb = blade (.122f * u::m, -.012f * u::m);
        const auto heel = blade (.085f * u::m, -.202f * u::m);
        dl.color (umber);
        dl.vertex (shoulder);
        dl.vertex (flank);
        dl.vertex (wrist);
        dl.color (.32f, .217f, .155f);
        dl.vertex (flank);
        dl.vertex (elbow);
        dl.vertex (wrist);
        dl.color (.21f, .17f, .145f);
        dl.vertex (wrist);
        dl.vertex (elbow);
        dl.vertex (heel);
        dl.vertex (wrist);
        dl.vertex (heel);
        dl.vertex (thumb);
        for (int i = 0; i < 7; ++i) {
          const auto tip = blade ((.217f - .005f * (i - 2) * (i - 2)) * u::m,
                                  (.019f - .039f * i) * u::m);
          feather (dl,
                   wrist + displacement ({}, {}, -.029f * i * u::m),
                   tip + displacement ({}, (.021f - .002f * i) * u::m, {}),
                   displacement (x * .007f * u::m, .003f * u::m, .021f * u::m),
                   { .205f, .167f, .145f },
                   ink);
        }
        if (close)
          for (int i = 0; i < 12; ++i) {
            const auto t = (i + 1) / 13.f;
            feather (dl,
                     shoulder + (wrist - shoulder) * t,
                     flank + (elbow - flank) * t +
                       displacement ({}, -.01f * u::m, -.026f * u::m),
                     displacement (x * .018f * u::m, {}, {}),
                     { .29f, .214f, .17f },
                     umber);
          }
      }
      dl.color (umber);
      dl.vertex (0, 0, -.06f);
      dl.vertex (0, .005f, -.242f);
      dl.vertex (side * (.045f + .044f * open), .005f, -.215f);
    }
    dl.end ();
    dl.push ();
    dl.rotate (-p.bank * .48f, 0, 1, 0);
    dl.begin (render::Prim::Triangles);
    for (int i = -5; i <= 5; ++i)
      feather (dl,
               displacement (i * .006f * u::m, {}, -.052f * u::m),
               displacement (i * (.008f + .009f * open) * u::m,
                             .012f * u::m,
                             (-.257f + .0014f * i * i) * u::m),
               displacement (.014f * u::m, .002f * u::m, {}),
               umber,
               ink);
    dl.end ();
    dl.pop ();

    const auto oval = [&] (displacement_t at, Vec3 size, DisplayColor color) {
      dl.push ();
      dl.translate (at);
      dl.scale (size);
      dl.color (color);
      dl.sphere (1.f, close ? 12 : 5, close ? 8 : 3);
      dl.pop ();
    };
    oval ({}, { .059f, .062f, .144f }, umber);
    if (folded > .01f)
      for (auto side : { -1.f, 1.f }) {
        oval (displacement ({ side * .046f, .015f, -.043f }),
              { .024f * folded, .051f, .147f },
              ink);
        oval (displacement ({ side * .024f, -.065f, -.05f }),
              { .02f, .048f, .028f },
              umber);
        oval (displacement ({ side * .024f, -.111f, -.069f }),
              { .016f, .013f, .035f },
              gold);
      }
    dl.push ();
    dl.translate (0, .013f + .033f * folded, .124f);
    dl.rotate (p.pitch, 1, 0, 0);
    dl.rotate (glance * folded, 0, 1, 0);
    oval (displacement ({ 0, .009f, -.016f }), { .041f, .04f, .054f }, gold);
    if (close) {
      oval (displacement ({ 0, 0, .01f }), { .036f, .033f, .044f }, umber);
      for (auto side : { -1.f, 1.f }) {
        oval (displacement ({ side * .03f, .005f, .028f }),
              { .006f, .007f, .007f },
              gold);
        oval (displacement ({ side * .034f, .005f, .03f }),
              { .003f, .004f, .004f },
              ink);
      }
      oval (displacement ({ 0, -.004f, .052f }),
            { .017f, .014f, .02f },
            { .87f, .57f, .11f });
      oval (displacement ({ 0, -.012f, .066f }), { .009f, .018f, .01f }, ink);
    }
    dl.pop ();
  }
}
