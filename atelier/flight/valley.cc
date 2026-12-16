#include <atelier/flight/tiles.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/terrain/noise.hh>

#include <cmath>

namespace moppe::flight {
  namespace {
    const terrain::PeriodicNoise noise { 123 };

    // Dimensionless lattice coordinates. Warp the range before carving
    // ridges, so the ribs follow the same folds down to the valley floor.
    auto hills (float u, float v, int octaves = 4) {
      return noise.fbm (u, v, { 256, octaves, 2, 0.49f })
        .numerical_value_in (one);
    }
  }

  meters_t channel (meters_t z) {
    return 1250.0f * u::m * hills (1.87f, meters_value (z) / 2250.0f, 3);
  }

  terrain::ElevationField valley () {
    return [] (plan_position_t p) {
      const auto x = meters_value (x_of (p));
      const auto z = meters_value (z_of (p));
      const auto bend = hills (x / 960.0f - 64.2f, z / 960.0f + 32.3f);
      const auto shore =
        std::abs (x - meters_value (channel (z_of (p))) + 128.0f * bend);
      const auto fold = hills (x / 1380.0f, z / 1380.0f);
      const auto u1 = (x + 630.0f * bend) / 1560.0f;
      const auto v1 = (z + 590.0f * fold) / 1560.0f;
      const auto ribs =
        noise.ridged (u1 + 8.2f, v1 + 9.7f, { 256, 9, 2, 0.48f })
          .numerical_value_in (one);
      const auto mass = hills (u1 * 0.62f + 5.3f, v1 * 0.62f - 2.7f, 3);
      const auto apron = smoothstep (130.0f, 2100.0f, shore + 250.0f * bend);
      const auto ridges = 215.0f + 840.0f * ribs + 810.0f * mass;
      const auto moraine = hills (x / 207.0f, z / 207.0f, 7);
      const auto floor = -27.0f + 0.145f * std::min (shore, 450.0f) +
                         48.0f * fold + 16.0f * moraine;
      return terrain::surface_elevation_point (
        (floor + apron * (ridges + 65.0f * moraine)) * u::m);
    };
  }
}
