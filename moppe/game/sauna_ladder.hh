#ifndef MOPPE_GAME_SAUNA_LADDER_HH
#define MOPPE_GAME_SAUNA_LADDER_HH

#include <moppe/gfx/math.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>

namespace moppe::game {
  struct AvatarSkeleton;
  struct WalkerPose;
  struct SaunaPerformance;

  namespace sauna_ladder {
    inline constexpr seconds_t duration = 5.85f * u::s;
    inline constexpr seconds_t step = .4f * u::s;
    inline constexpr int count = 10;
    inline constexpr seconds_t start_step = .46f * u::s;
    inline constexpr auto boot_lift (int rung) {
      return start_step + step * (rung - 1);
    }
    // A downward stride visits the same pose backwards, so its impact
    // is the lift of the ascending foot. Include the steps off the rail.
    inline seconds_t contact_age (seconds_t elapsed, bool rising) {
      auto age = -1.f * u::s;
      const auto strike = [&] (seconds_t lift, seconds_t land) {
        const auto dt = elapsed - (rising ? land : duration - lift);
        if (dt >= seconds_t {} && (age < seconds_t {} || dt < age))
          age = dt;
      };
      for (int i = 1; i <= count; ++i)
        strike (boot_lift (i), boot_lift (i) + step);
      strike (4.46f * u::s, 4.94f * u::s);
      strike (4.94f * u::s, 5.43f * u::s);
      strike (5.43f * u::s, 5.79f * u::s);
      return age;
    }
    inline constexpr meters_t line = -.405f * u::m;
    inline constexpr meters_t loft = 2.46f * u::m;
    inline const auto bottom = displacement (3.675f * u::m, {}, line);
    inline const auto top = displacement (1.695f * u::m, loft, line);

    inline displacement_t tread (int index) {
      return displacement (
        (3.24f - .0785f * index) * u::m, index * (loft / count), line);
    }

    // The capsule glides over the average rise, easing into the first
    // and last strides. Individual heel and hand contacts ride above it.
    inline displacement_t at (proportion_t progress) {
      if (progress <= proportion_t {})
        return bottom;
      if (progress >= 1.f * proportion[one])
        return top;
      const auto t = progress.numerical_value_in (one) * duration;
      const auto rung = scalar_value ((t - .63f * u::s) / step);
      const auto a = std::clamp (rung + .5f, 0.f, 1.f);
      const auto b = std::clamp (count + .5f - rung, 0.f, 1.f);
      const auto climbed = rung < .5f           ? .5f * a * a
                           : rung > count - .5f ? count - .5f * b * b
                                                : rung;
      const auto reach = smoothstep (.24f, 1.4f, seconds_value (t));
      const auto land = smoothstep (4.26f, 5.76f, seconds_value (t));
      const auto x = x_of (bottom) -
                     (climbed * .0785f + .13f * reach + 1.065f * land) * u::m;
      return displacement (x, (loft / count) * climbed, line);
    }

    // The pose clock runs from bottom to top. Play it backwards to descend.
    AvatarSkeleton pose (const WalkerPose& walker,
                         direction_t lake,
                         proportion_t progress,
                         seconds_t time,
                         const SaunaPerformance* action = nullptr);
  }
}

#endif
