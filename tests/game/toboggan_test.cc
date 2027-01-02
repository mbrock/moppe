#include <moppe/game/companion.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/toboggan.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

MOPPE_TEST (toboggan_friends_share_a_gate_and_swap_seats_over_the_wire) {
  using namespace moppe;
  using namespace moppe::game;
  using R = Toboggan;
  R a, b;
  a.view = b.view = R::View::gate;
  const auto deliver = [&] (R& from, R& to) {
    CompanionSnapshot packet;
    packet.player = &from == &a ? 11 : 22;
    packet.run = from;
    const auto bytes = encode (packet);
    MOPPE_CHECK (bytes[4] == 45 && !foreign_wire_version (bytes));
    auto heard = decode (bytes);
    MOPPE_CHECK (heard && heard->run);
    to.meet (&to == &a ? 11 : 22, { &*heard, 1 });
  };
  deliver (b, a);
  deliver (a, b);
  MOPPE_CHECK (a.host && !b.host);
  b.choose (R::bank);
  deliver (b, a);
  deliver (b, a);
  deliver (a, b);
  MOPPE_CHECK (a.works.bank == 1 && b.works.bank == 1 && b.undo);
  MOPPE_CHECK (a.view == R::View::gate && b.view == R::View::bend);
  b.choose (R::sit);
  deliver (b, a);
  deliver (a, b);
  MOPPE_CHECK (a.seat == 22 && b.view == R::View::ride);
  a.choose (R::ride);
  MOPPE_CHECK (a.phase == R::Phase::ready);
  a.choose (R::send);
  for (int i = 0; i < 120; ++i)
    a.step (1.f * u::s / 60, {});
  deliver (a, b);
  const auto fast = b.speed;
  b.step (1.f * u::s / 60, { .drive = -1.f * control_signal[one] });
  deliver (b, a);
  for (int i = 0; i < 30; ++i)
    a.step (1.f * u::s / 60, {});
  deliver (a, b);
  MOPPE_CHECK (a.speed < fast && b.z == a.z && b.speed == a.speed);
  b.step (1.f * u::s / 60, {});
  deliver (b, a);
  for (int i = 0; i < 900; ++i)
    a.step (1.f * u::s / 60, {});
  a.choose (R::sit);
  deliver (a, b);
  b.choose (R::send);
  deliver (b, a);
  deliver (a, b);
  MOPPE_CHECK (a.seat == 11 && a.view == R::View::ride &&
               b.phase == R::Phase::running && b.view == R::View::bend);
  b.meet (22, {});
  b.step (1.f * u::s / 60, {});
  MOPPE_CHECK (!b.me && !b.seat && b.z > a.z);
}

MOPPE_TEST (toboggan_packets_keep_both_other_outings_and_reject_bad_track) {
  using namespace moppe::game;
  CompanionSnapshot p;
  p.player = 12;
  MOPPE_CHECK (encode (p)[4] == 43);
  p.cable.outing = 8;
  p.country.active = true;
  auto& r = p.run.emplace ();
  r.host = true;
  r.visitors.push_back ({ 9, true });
  auto bytes = encode (p);
  auto decoded = decode (bytes);
  MOPPE_CHECK (decoded && decoded->country.active &&
               decoded->cable.outing == 8 && decoded->run &&
               decoded->run->visitors.size () == 1 &&
               decoded->run->visitors.front ().ice);
  bytes.pop_back ();
  MOPPE_CHECK (!decode (bytes));
  r.works.bank = 3;
  MOPPE_CHECK (!decode (encode (p)));
}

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
