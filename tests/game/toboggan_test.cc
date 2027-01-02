#include <moppe/game/input_frame.hh>
#include <moppe/game/toboggan.hh>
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
