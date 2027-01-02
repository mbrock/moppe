#include <moppe/game/input_frame.hh>
#include <moppe/game/toboggan.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

MOPPE_TEST (toboggan_bank_reveals_the_lake_and_ramp_can_overshoot) {
  using namespace moppe;
  using Run = game::Toboggan;
  Run run;
  const auto until = [&] (Run::Phase phase) {
    for (int i = 0; i < 1200 && run.phase != phase; ++i)
      run.step (1.f * u::s / 60, {});
    MOPPE_CHECK (run.phase == phase);
  };
  run.act (Run::ride);
  until (Run::Phase::berries);
  until (Run::Phase::ready);
  run.act (Run::bank);
  run.act (Run::send);
  until (Run::Phase::splash);
  until (Run::Phase::ready);
  run.act (Run::ramp);
  run.act (Run::raft);
  run.act (Run::lift);
  run.act (Run::ride);
  until (Run::Phase::landed);
  until (Run::Phase::hauling);
  until (Run::Phase::ready);
  run.act (Run::ramp);
  run.act (Run::ride);
  until (Run::Phase::splash);
  MOPPE_CHECK (run.splash > run.landing ());
}

MOPPE_TEST (toboggan_public_waits_for_the_lever_and_retries_after_a_crash) {
  using namespace moppe;
  using Run = game::Toboggan;
  Run run;
  run.act (Run::kiosk);
  run.act (Run::lever);
  run.act (Run::invite);
  for (int i = 0; i < 60 * 16; ++i)
    run.step (1.f * u::s / 60, {});
  MOPPE_CHECK (run.visitors.size () == 4 && run.phase == Run::Phase::ready);
  run.act (Run::send);
  MOPPE_CHECK (run.visitors.size () == 3);
  const int first = run.rider;
  run.act (Run::lever);
  for (int i = 0; i < 60 * 12; ++i)
    run.step (1.f * u::s / 60, {});
  MOPPE_CHECK (run.rider != first && run.phase == Run::Phase::running);
}

MOPPE_TEST (toboggan_rendered_lip_follows_build_and_undo) {
  using namespace moppe;
  struct Survey : test::RecordingRenderer {
    struct Shape : render::Mesh {
      std::vector<render::Vertex> vertices;
    };
    meters_t lip {};
    render::MeshPtr
    create_indexed_mesh (const render::IndexedMesh& m) override {
      auto shape = std::make_shared<Shape> ();
      shape->vertices = m.vertices;
      return shape;
    }
    void draw_mesh_at (const render::Mesh& mesh,
                       const render::MeshTransform& pose,
                       uint64_t) override {
      for (const auto& v : static_cast<const Shape&> (mesh).vertices) {
        const auto p = pose.local.transform_point ({ v.px, v.py, v.pz });
        if (std::abs (p[0]) < 1.9f && std::abs (p[2]) < .12f)
          lip = std::max (lip, p[1] * u::m);
      }
    }
  } survey;
  game::Toboggan run;
  render::DrawList stream;
  const auto check = [&] {
    survey.lip = {};
    run.draw (survey, stream, run.site.at);
    MOPPE_CHECK (abs (survey.lip - run.deck ({})) < .15f * u::m);
  };
  check ();
  run.act (run.ramp);
  check ();
  run.act (run.ramp);
  check ();
  run.act (run.reverse);
  check ();
}
