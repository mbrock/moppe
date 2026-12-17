#include <moppe/game/simulation_clock.hh>
#include <moppe/mov/character.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  void integration (const Lanes& controls, Trace& samples) {
    const int frames = int (controls[1]);
    const seconds_t dt = 1.f * u::s / frames;
    const mov::WalkingGround flat {
      [] (plan_position_t) { return meters_t {}; }, {}
    };
    mov::Character coarse, split;
    game::SimulationClock clock;
    samples.push_back ({ float (frames), controls[0] });
    samples.push_back ({});
    for (int i = 0; i < frames; ++i) {
      coarse.step (dt, { .jump = i == 0 }, flat, nullptr);
      const int steps = clock.consume (dt);
      for (int j = 0; j < steps; ++j)
        split.step (value_cast<float> (game::FIXED_SIMULATION_STEP),
                    { .jump = i == 0 && j == 0 },
                    flat,
                    nullptr);
      samples.push_back ({ position_value (coarse.position ())[1] / 1.5f,
                           position_value (split.position ())[1] / 1.5f });
    }
  }
}
