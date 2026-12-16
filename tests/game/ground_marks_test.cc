#include <moppe/game/ground_marks.hh>
#include <moppe/render/curves.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cmath>

namespace moppe::game::pointing_detail {
  namespace {
    struct RingViewport : test::RecordingRenderer {
      int width_pts () const override {
        return 1440;
      }
      int height_pts () const override {
        return 900;
      }
    };
  }

  MOPPE_TEST (the_projected_ring_meets_the_ground_at_every_angle) {
    RingViewport r;
    for (auto eye : { Vec3 (-3, 5, 6), Vec3 (0, 1, 21), Vec3 (1, 14, 1) }) {
      FrameCamera camera;
      camera.position = position (eye);
      camera.frame_forward = unit_direction (normalized (-eye));
      camera.view = Mat4::look_at (eye, Vec3 {}, Vec3 (0, 1, 0));
      Lens lens (camera, r);
      const auto centre = position (Vec3 (1.3f, .22f, -.5f));
      for (const float rise : { -.61f, 0.f, .3f }) {
        const auto a = displacement (Vec3 (1.f, rise, 0));
        const auto b = displacement (Vec3 (0, .35f * rise, 1.f));
        const auto ring = project_ring (lens, centre, a, b);
        MOPPE_CHECK (ring && ring->major >= ring->minor);
        const auto angle = ring->angle.numerical_value_in (u::rad);
        const auto c = std::cos (angle), s = std::sin (angle);
        for (int i = 0; i < 80; ++i) {
          const auto theta = i * .07853981634f;
          const auto p = lens.project (
            centre + quantity_cast<isq::position_vector> (
                       a * std::cos (theta) + b * std::sin (theta)));
          MOPPE_CHECK (p.has_value ());
          const auto x = p->first - ring->x, y = p->second - ring->y;
          const auto u = scalar_value ((x * c + y * s) / ring->major);
          const auto v = scalar_value ((y * c - x * s) / ring->minor);
          MOPPE_CHECK_NEAR (u * u + v * v, 1.f, .0003f);
        }
      }
    }
  }

  MOPPE_TEST (rings_crossing_the_eye_cannot_flash_across_the_screen) {
    RingViewport r;
    FrameCamera camera;
    camera.frame_forward = unit_direction (Vec3 (0, 0, -1));
    camera.view = Mat4::look_at (Vec3 {}, Vec3 (0, 0, -1), Vec3 (0, 1, 0));
    const Lens lens (camera, r);
    const auto a = displacement (Vec3 (1, 0, 0));
    const auto b = displacement (Vec3 (0, 0, 1));
    for (auto point : { Vec3 (0, -1, -.6f), Vec3 (0, -1, 3), Vec3 (0, 0, -4) })
      MOPPE_CHECK (!project_ring (lens, position (point), a, b));
  }

  MOPPE_TEST (safe_insets_translate_a_ring_without_moving_its_light) {
    render::CurveList curves;
    const auto gold = DisplayColor (1.f, .6f, .24f);
    curves.add_ellipse (10.f,
                        12.f,
                        .6f,
                        .8f,
                        17.f,
                        6.f,
                        .9f,
                        gold,
                        1.f,
                        gold,
                        .32f,
                        4.f,
                        1.f,
                        0.f,
                        .8f,
                        render::CurveClip::circle (14.f, 32.f, 26.f));
    curves.translate (5.f, -1.f);
    MOPPE_CHECK (curves.size () == 1);
    const auto& c = curves.curves ().front ();
    MOPPE_CHECK (c.p01[0] == 15.f && c.p01[1] == 11.f);
    MOPPE_CHECK (c.p01[2] == 1.f && c.p01[3] == 0.f);
    MOPPE_CHECK (c.p2w[0] == .6f && c.p2w[1] == .8f);
    MOPPE_CHECK (c.p2w[2] == 17.f && c.p2w[3] == 6.f);
    MOPPE_CHECK (c.clip[0] == 19.f && c.clip[1] == 31.f);
    MOPPE_CHECK (c.clip[2] == 26.f && c.clip[3] == -1.f);
  }
}
