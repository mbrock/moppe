#include <moppe/game/water_spray.hh>

namespace moppe::game {
  void advance_splashes (std::vector<WaterSplash>& splashes,
                         SpraySource source,
                         seconds_t dt,
                         direction_t wind) {
    if (splashes.empty ())
      return;
    const bool bucket = source == SpraySource::bucket;
    const auto ms2 = u::m / pow<2> (u::s);
    const auto air = (bucket ? 2.f : 1.8f) * isq::acceleration[ms2];
    const auto& w = direction_value (wind);
    const auto vertical = [&] (acceleration_component_t a) {
      return velocity ({}, a * dt, {});
    };
    struct Step {
      velocity_t impulse;
      proportion_t retain;
    };
    const auto drag = [&] (damping_t rate) {
      return (1.f - std::min (.95f, scalar_value (dt * rate))) *
             proportion[one];
    };
    // Update the three materials' velocity changes once per step. A
    // droplet falls under gravity. Steam rises and travels with the wind.
    const Step drop { vertical (-9.81f * isq::acceleration[ms2]),
                      drag (.55f / u::s) };
    const Step steam { velocity (w[0] * air * dt,
                                 (bucket ? 1.8f : 1.5f) *
                                   isq::acceleration[ms2] * dt,
                                 w[2] * air * dt),
                       drag ((bucket ? .68f : .72f) / u::s) };
    const Step mist { vertical ((bucket ? -1.4f : -1.1f) *
                                isq::acceleration[ms2]),
                      drag ((bucket ? 1.20f : 1.35f) / u::s) };
    auto dest = splashes.begin ();
    for (auto& splash : splashes) {
      splash.age += dt;
      if (splash.age >= splash.lifetime)
        continue;
      const auto& step = splash.kind == WaterSplash::Kind::droplet ? drop
                         : splash.kind == WaterSplash::Kind::steam ? steam
                                                                   : mist;
      splash.velocity =
        (splash.velocity + step.impulse) * step.retain.numerical_value_in (one);
      splash.position +=
        as_move (quantity_cast<isq::displacement> (splash.velocity * dt));
      if (&*dest != &splash)
        *dest = splash;
      ++dest;
    }
    splashes.erase (dest, splashes.end ());
  }
}
