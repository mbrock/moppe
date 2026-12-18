#include <moppe/site/wiki/simulation.hh>
#include <moppe/terrain/sea_waves.hh>

namespace moppe::site {
  void swell (const Lanes& controls, Trace& samples) {
    const auto scale = terrain::sea_wave_scale (
      controls[3] * terrain::wave_amplitude[one], controls[1] * u::m);
    for (int i = 0; i <= 256; ++i) {
      const auto at = plan_position (i * (0.25f * u::m), 0.0f * u::m);
      const auto waves = terrain::sea_waves_at (at, controls[0] * u::s, scale);
      samples.push_back ({ meters_value (waves.height) });
    }
  }
}
