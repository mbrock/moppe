#include <moppe/gfx/math.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  // One second of a unit step, including the starting sample. Compare
  // the chase camera's old per-frame weight with its current decay rate.
  void smoothing (const Lanes& controls, Trace& samples) {
    const int frames = int (controls[1]);
    const seconds_t dt = 1.0f * u::s / frames;
    constexpr damping_t rate = 3.1f / u::s;
    constexpr blend_weight_t fixed = 0.05f * blend_weight[one];
    const blend_weight_t adjusted = smoothing_alpha (rate, dt);
    constexpr meters_t target = 1.0f * u::m;
    meters_t old {}, current {};
    for (int i = 0; i <= frames; ++i) {
      samples.push_back ({ meters_value (old), meters_value (current) });
      old += meters_t ((target - old) * fixed);
      current += meters_t ((target - current) * adjusted);
    }
  }
}
