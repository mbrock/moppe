#pragma once

#include <moppe/game/flocks.hh>
#include <moppe/render/draw.hh>

namespace moppe::game::sky::oystercatcher {
  inline void body (render::DrawList& dl,
                    const Pose& p,
                    bool close,
                    bool tucked,
                    radians_t glance,
                    const auto& oval) {
    const DisplayColor black (.046f, .051f, .072f);
    const DisplayColor white (.98f, .975f, .93f);
    const DisplayColor coral (1.f, .46f, .45f);
    const DisplayColor orange (1.f, .275f, .025f);
    const auto folded = 1.f - p.spread.numerical_value_in (one);
    if (!close) {
      dl.normal (Vec3 (0, 1, 0));
      dl.begin (render::Prim::Triangles);
      dl.color (white);
      dl.vertex (0, -.083f, .06f);
      dl.vertex (0, .015f, .095f);
      dl.vertex (0, .012f, -.22f);
      dl.vertex (-.072f, 0, .10f);
      dl.vertex (.072f, 0, .10f);
      dl.vertex (0, 0, -.22f);
      dl.color (black);
      dl.vertex (0, .008f, -.24f);
      dl.vertex (0, -.043f, .13f);
      dl.vertex (0, .085f, .10f);
      dl.vertex (0, .09f + .04f * folded, .20f);
      dl.vertex (0, -.04f, .115f);
      dl.vertex (0, .07f, .045f);
      dl.color (orange);
      dl.vertex (0, .08f + .04f * folded, .17f);
      dl.vertex (0, .045f + .04f * folded, .17f);
      dl.vertex (0, .06f + .04f * folded, .31f);
      dl.end ();
      return;
    }
    for (auto side : { -1.f, 1.f }) {
      if (tucked && side < 0)
        continue;
      dl.push ();
      dl.translate (side * .024f, -.038f, -.01f);
      dl.rotate ((1.f - folded) * 1.38f * u::rad + side * p.stride, 1, 0, 0);
      oval (
        displacement ({}, -.052f * u::m, {}), { .005f, .059f, .005f }, coral);
      for (int toe = -1; toe <= 1; ++toe) {
        dl.push ();
        dl.rotate (toe * .56f * u::rad, 0, 1, 0);
        oval (displacement ({}, -.10f * u::m, .019f * u::m),
              { .003f, .003f, .024f },
              coral);
        dl.pop ();
      }
      dl.pop ();
    }
    dl.push ();
    dl.rotate (-p.pitch, 1, 0, 0);
    oval (displacement ({}, -.012f * u::m, -.014f * u::m),
          { .079f, .073f, .155f },
          white);
    oval (displacement ({}, .022f * u::m, -.19f * u::m),
          { .061f, .013f, .046f },
          black);
    oval (displacement ({}, .024f * u::m, -.131f * u::m),
          { .063f, .023f, .061f },
          white);
    oval (displacement ({}, .029f * u::m, .011f * u::m),
          { .077f, .055f, .135f },
          black);
    oval (displacement ({}, .018f * u::m, .101f * u::m),
          { .066f, .074f, .066f },
          black);
    for (auto side : { -1.f, 1.f })
      if (folded > .01f)
        oval (displacement (side * .055f * u::m, .022f * u::m, -.055f * u::m),
              { .031f * folded, .051f, .148f },
              black);
    dl.translate (0, .042f + .066f * folded, .159f - .032f * folded);
    dl.rotate (glance * folded, 0, 1, 0);
    dl.rotate (-p.pitch * .32f, 1, 0, 0);
    oval (displacement ({}, -.021f * u::m, -.01f * u::m),
          { .048f, .056f, .047f },
          black);
    oval (displacement ({}, {}, .012f * u::m), { .049f, .049f, .057f }, black);
    for (auto side : { -1.f, 1.f }) {
      oval (displacement (side * .045f * u::m, .008f * u::m, .029f * u::m),
            { .005f, .010f, .010f },
            orange);
      oval (displacement (side * .049f * u::m, .008f * u::m, .029f * u::m),
            { .003f, .006f, .006f },
            black);
      oval (displacement (side * .052f * u::m, .010f * u::m, .031f * u::m),
            { .001f, .0016f, .0016f },
            white);
    }
    // A compressed chisel, blunt to the very end.
    dl.translate (0, -.006f, .048f);
    dl.color (orange);
    dl.scale (.65f, 1.f, 1.f);
    dl.cone (.019f, .13f, 9, 1);
    oval (displacement ({}, {}, .074f * u::m),
          { .008f, .008f, .046f },
          { 1.f, .42f, .045f });
    dl.pop ();
  }
}
