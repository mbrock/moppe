#include <moppe/game/effects_render.hh>

#include <moppe/game/stars.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/torus.hh>

namespace moppe::game {
  void
  draw_stars (render::Renderer& r, const Stars& pickups, const FrameEnv& env) {
    // One shared ring-and-core mesh and one halo mesh, baked on the
    // first frame; each visible star is then just two draw calls.
    struct Meshes {
      render::MeshPtr body, halo;
    };
    static constexpr int key = 0;
    const auto stars = pickups.stars ();
    if (stars.empty ())
      return;
    const auto& meshes = r.cached_resource<Meshes> (&key, [] (auto& r) {
      render::DrawList dl;
      dl.lit (false);
      dl.color (1.0f, 0.85f, 0.15f);
      dl.torus (0.16f, 0.75f, 10, 18);
      dl.color (1.0f, 0.95f, 0.6f);
      dl.sphere (0.3f, 8, 8);
      auto body = r.create_mesh (dl);

      // A breathing additive halo turns each pickup into a beacon
      // (the bloom pass picks it up from far off); the per-star
      // pulse rides on the model matrix.
      dl.clear ();
      dl.lit (false);
      render::DrawState glow;
      glow.blend = true;
      glow.additive = true;
      glow.depth_write = false;
      dl.state (glow);
      dl.color (1.0f, 0.80f, 0.30f, 0.15f);
      dl.sphere (1.15f, 10, 8);
      return Meshes { std::move (body), r.create_mesh (dl) };
    });

    const direction_t y_axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    const direction_t x_axis = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    constexpr meters_t draw_range = 900.0f * u::m;
    constexpr auto bob_rate = 2.0f * u::rad / u::s;
    constexpr auto spin_y_rate = 150.0f * u::deg / u::s;
    constexpr auto spin_x_rate = 95.0f * u::deg / u::s;
    for (size_t i = 0; i < stars.size (); ++i) {
      const auto& s = stars[i];
      if (s.respawn > 0.0f * u::s)
        continue;

      const position_t star_at =
        terrain::nearest_image (s.position, env.camera_pos, pickups.period ());
      const plan_displacement_t to_cam = plan (env.camera_pos) - plan (star_at);
      if (dot (to_cam, to_cam) > draw_range * draw_range)
        continue;

      const radians_t bob_phase =
        env.time * bob_rate + s.phase.numerical_value_in (u::deg) * u::rad;
      const position_t bobbed =
        star_at + as_move (displacement (0.0f * u::m,
                                         0.35f * u::m * libm::sin (bob_phase),
                                         0.0f * u::m));
      const Mat4 place = Mat4::translation (position_value (bobbed));
      r.draw_mesh (*meshes.body,
                   place *
                     Mat4::rotation (env.time * spin_y_rate + s.phase,
                                     direction_value (y_axis)) *
                     Mat4::rotation (env.time * spin_x_rate + 0.7f * s.phase,
                                     direction_value (x_axis)),
                   0x100000 + i * 2);

      const scale_factor_t pulse =
        (1.0f + 0.15f * libm::sin (bob_phase)) * scale_factor[one];
      const Vec3 pulse_vec (pulse.numerical_value_in (one),
                            pulse.numerical_value_in (one),
                            pulse.numerical_value_in (one));
      r.draw_mesh (
        *meshes.halo, place * Mat4::scaling (pulse_vec), 0x100001 + i * 2);
    }
  }
}
