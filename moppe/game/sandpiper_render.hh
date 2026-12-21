#pragma once

#include <moppe/game/flocks.hh>
#include <moppe/render/draw.hh>

namespace moppe::game::sky::sandpiper {
  inline void draw (render::DrawList& dl,
                    const Pose& p,
                    bool close,
                    radians_t glance,
                    const auto& oval) {
    const DisplayColor earth (.43f, .35f, .24f), umber (.24f, .18f, .14f),
      cream (.98f, .96f, .88f), ink (.055f, .046f, .04f);
    const auto open = p.spread.numerical_value_in (one);
    const auto folded = 1.f - open;
    // Narrow, pointed primaries. The white bar crosses the secondaries
    // and runs out to a point short of the dark hand.
    if (open > 0) {
      dl.normal ({ 0, 1, 0 });
      dl.begin (render::Prim::Triangles);
      for (auto side : { -1.f, 1.f }) {
        const auto arm = p.stroke + .14f * u::rad;
        const auto hand = p.stroke - .17f * u::rad;
        const meters_t inner = .245f * open * u::m;
        const meters_t outer = .255f * open * u::m;
        const displacement_t wrist =
          displacement (side * inner * libm::cos (arm),
                        inner * libm::sin (arm),
                        .085f * u::m);
        const displacement_t tip =
          wrist + displacement (side * outer * libm::cos (hand),
                                outer * libm::sin (hand),
                                -.15f * u::m);
        const displacement_t bar = wrist - displacement ({}, {}, .092f * u::m);
        const displacement_t hem = wrist - displacement ({}, {}, .126f * u::m);
        const displacement_t back = wrist - displacement ({}, {}, .161f * u::m);
        const displacement_t root = displacement ({}, {}, .07f * u::m);
        const displacement_t stripe = displacement ({}, {}, -.06f * u::m);
        const displacement_t edge = displacement ({}, {}, -.095f * u::m);
        const auto triangle =
          [&] (displacement_t a, displacement_t b, displacement_t c) {
            dl.vertex (a);
            dl.vertex (b);
            dl.vertex (c);
          };
        dl.color (earth);
        triangle (root, stripe, wrist);
        triangle (stripe, bar, wrist);
        dl.color (umber);
        triangle (wrist, bar, tip);
        triangle (hem, back, tip);
        triangle (edge, hem, back);
        triangle (edge, back, displacement ({}, {}, -.13f * u::m));
        dl.color (cream);
        triangle (stripe, bar, hem);
        triangle (stripe, hem, edge);
        triangle (bar, hem, tip);
      }
      dl.end ();
    }
    if (!close) {
      dl.begin (render::Prim::Triangles);
      dl.color (earth);
      dl.vertex (0, .115f, .15f);
      dl.vertex (0, 0, .21f);
      dl.vertex (0, 0, -.26f);
      dl.color (cream);
      dl.vertex (0, 0, .21f);
      dl.vertex (0, -.08f, .04f);
      dl.vertex (0, 0, -.26f);
      dl.vertex (-.068f, 0, .13f);
      dl.vertex (.068f, 0, .13f);
      dl.vertex (0, 0, -.26f);
      dl.end ();
      return;
    }
    oval (displacement ({ 0, -.018f, .012f }), { .069f, .064f, .148f }, cream);
    oval (displacement ({ 0, .016f, -.015f }), { .066f, .057f, .15f }, earth);
    oval (displacement ({ 0, .02f, -.16f }), { .048f, .012f, .098f }, umber);
    oval (displacement ({ 0, .029f, .095f }),
          { .061f, .067f, .063f },
          { .72f, .62f, .47f });
    for (auto s : { -1.f, 1.f }) {
      if (folded > .01f) {
        oval (displacement ({ s * .052f, .012f, -.059f }),
              { .023f * folded, .049f, .144f },
              earth);
        // White hook from the belly up between breast and folded wing.
        dl.color (cream);
        dl.normal ({ s, 0, 0 });
        dl.begin (render::Prim::Triangles);
        dl.vertex (s * .067f, .043f, .069f);
        dl.vertex (s * .071f, -.033f, .086f);
        dl.vertex (s * .074f, -.034f, .013f);
        dl.end ();
        dl.push ();
        dl.rotate (p.pitch, 1, 0, 0);
        const DisplayColor olive (.44f, .42f, .23f);
        const meters_t lift =
          .024f * std::max (0.f, -s * libm::sin (p.stride)) * u::m;
        const meters_t reach = s * .038f * libm::cos (p.stride) * u::m;
        const meters_t hip = s * .025f * u::m;
        oval (displacement (hip, -.098f * u::m + lift, reach),
              { .0045f, .043f, .0045f },
              olive);
        oval (displacement (hip, -.138f * u::m + lift, reach + .012f * u::m),
              { .008f, .004f, .029f },
              olive);
        dl.pop ();
      }
    }
    dl.push ();
    dl.translate (0, .042f + .055f * folded, .144f + .032f * open);
    dl.rotate (glance * folded, 0, 1, 0);
    oval (displacement ({ 0, -.018f, .006f }), { .048f, .04f, .052f }, cream);
    oval ({}, { .052f, .049f, .061f }, earth);
    for (auto s : { -1.f, 1.f }) {
      oval (displacement ({ s * .046f, .015f, .011f }),
            { .006f, .006f, .036f },
            cream);
      oval (displacement ({ s * .047f, .002f, .006f }),
            { .006f, .008f, .042f },
            umber);
      oval (displacement ({ s * .051f, .004f, .019f }),
            { .005f, .01f, .01f },
            cream);
      oval (displacement ({ s * .054f, .004f, .019f }),
            { .005f, .008f, .008f },
            ink);
      oval (displacement ({ s * .059f, .007f, .021f }),
            { .0015f, .0015f, .0015f },
            cream);
    }
    dl.translate (0, -.009f, .049f);
    dl.color (ink);
    dl.cone (.009f, .103f, 8, 1);
    dl.pop ();
  }
}
