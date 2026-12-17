#include <moppe/mov/character.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  void contact (const Lanes& controls, Trace& samples) {
    const grade_t grade = controls[0] * 0.01f * moppe::grade[one];
    const mov::WalkingGround ramp { [grade] (plan_position_t at) {
                                     return plan_value (at).x () *
                                            grade.numerical_value_in (one) *
                                            u::m;
                                   },
                                    {} };
    const auto support = mov::Character::probe ({}, {}, ramp, nullptr);
    const auto& n = direction_value (support.normal);
    samples.push_back (
      { n[0],
        n[1],
        float (mov::Character::walkable (support.normal)),
        mov::Character::walkable_normal_y.numerical_value_in (one) });
  }
}
