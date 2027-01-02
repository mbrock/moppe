#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::mov::live {
  // Only the simulation thread running the voice session opts in. The
  // native module sees scalar inputs, never pointers into the world.
  enum Rule {
    pace,
    jump,
    gravity,
    steering,
    boost,
    acceleration,
    braking,
    coyote,
    buffer,
    swim
  };
  enum Condition { grounded = 1, rising = 2, falling = 4, crouching = 8 };
  using Evaluate = float (*) (int, int);
  inline thread_local Evaluate evaluate = nullptr;

  inline scale_factor_t scale (Rule rule, int conditions) {
    return (evaluate ? evaluate (rule, conditions) : 1.f) * scale_factor[one];
  }
}
