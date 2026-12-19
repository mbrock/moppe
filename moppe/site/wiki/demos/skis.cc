#include <moppe/mov/box3d_vec.hh>
#include <moppe/shared/walker.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  void skis (const Lanes& controls, Trace& samples) {
    const grade_t fall = controls[1] * .01f * grade[one];
    const mov::WalkingGround hill { [fall] (plan_position_t at) {
                                     return -plan_value (at).z () *
                                            fall.numerical_value_in (one) *
                                            u::m;
                                   },
                                    {} };
    constexpr proportion_t snow = 1.f * proportion[one];
    game::Walker upright, tucked;
    for (auto* skier : { &upright, &tucked }) {
      skier->spawn ({}, unit_direction (Vec3 (0, 0, 1)));
      skier->put_on_skis (hill, snow);
    }
    tucked.set_run (true);
    samples.push_back ({ 960, controls[0] / 8 });
    for (int i = 0; i <= 960; ++i) {
      if (i)
        for (auto* skier : { &upright, &tucked })
          skier->advance (mov::machine_step,
                          hill,
                          {},
                          nullptr,
                          nullptr,
                          {},
                          1.f * scale_factor[one],
                          snow);
      samples.push_back ({ velocity_value (upright.velocity ())[2] / 25,
                           velocity_value (tucked.velocity ())[2] / 25 });
    }
  }
}
