#include <moppe/game/flocks.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/torus.hh>

namespace moppe::game::sky {
  namespace {
    // Model coordinates in wingspans, looking along +Z. Keep the elbow
    // high as the hand comes down, splay the outer primaries like fingers.
    void wings (render::DrawList& dl, const Pose& p, bool close, bool crane) {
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
        dl.color (crane ? DisplayColor (.61f, .61f, .59f)
                        : DisplayColor (.14f, .17f, .21f));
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
      const auto oval =
        [&] (displacement_t at, Vec3 radii, DisplayColor color) {
          dl.push ();
          dl.translate (at);
          dl.scale (radii);
          dl.color (color);
          dl.sphere (1.f, 9, 6);
          dl.pop ();
        };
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
             play_time_t now) {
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
      for (int i = 0; i < f.count; ++i) {
        const auto p = pose (f, i, now);
        const auto at =
          terrain::nearest_image (p.feet, camera.position, period);
        const auto close = portraits && f.site != Site::roost &&
                           (at - camera.position).magnitude () < span * 9.f;
        if (close)
          --portraits;
        const bool crane = f.kind == Kind::crane;
        dl.push ();
        dl.translate (at);
        dl.rotate (p.yaw, 0, 1, 0);
        dl.scale (
          meters_value (span), meters_value (span), meters_value (span));
        dl.translate (0, .14f, 0);
        dl.rotate (-p.pitch, 1, 0, 0);
        dl.rotate (p.bank, 0, 0, 1);
        const auto look =
          libm::sin ((seconds_into_play (now) * 2.5f + i * 4.f) * u::rad);
        body (dl, p, crane, close, .91f * look * u::rad);
        wings (dl, p, close, crane);
        dl.pop ();
      }
    }
  }
}
