#include <moppe/mov/box3d_vec.hh>
#include <moppe/shared/walker.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  void skates (const Lanes& controls, Trace& samples) {
    mov::WalkingGround rink { [] (plan_position_t) { return meters_t {}; },
                              {} };
    rink.ice = [] (position_t) { return meters_t {}; };
    game::Walker slow, fast;
    for (auto* skater : { &slow, &fast }) {
      game::Walker::State state;
      state.body.velocity = velocity (Vec3 (0, 0, skater == &slow ? 5 : 10));
      skater->restore (state);
      skater->put_on_skates (rink);
      skater->set_strafe (controls[1] * control_signal[one]);
    }
    const auto turn = [] (const game::Walker& skater) {
      const auto v = velocity_value (skater.velocity ());
      return std::atan2 (std::abs (v[0]), v[2]) / PI;
    };
    samples.push_back ({ 120, controls[0] });
    for (int i = 0; i <= 120; ++i) {
      if (i)
        for (auto* skater : { &slow, &fast })
          skater->advance (mov::machine_step, rink, {});
      samples.push_back ({ turn (slow), turn (fast) });
    }
  }
}
