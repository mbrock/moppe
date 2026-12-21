#pragma once

#include <moppe/game/world_ground.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <random>

namespace moppe::game::sky {
  struct BirdShore {
    position_t feet;
    direction_t out;
    meters_t level;
  };

  // Keep both ends in the same torus image. Dry cells may report sea
  // level even by an upland lake, so read the level on the wet side.
  inline std::optional<BirdShore> bird_bank (const WorldGround& land,
                                             plan_position_t dry,
                                             plan_position_t wet) {
    const auto out = direction_of (at_height (wet, {}) - at_height (dry, {}));
    for (int i = 0; i < 13; ++i) {
      const auto mid = dry + (wet - dry) * .5f;
      if (land.water_depth (mid) > terrain::ElevationChange {})
        wet = mid;
      else
        dry = mid;
    }
    const auto level =
      y_of (terrain::at_elevation (wet, land.still_water (wet)));
    const auto p = dry - plan (along (out, .45f * u::m));
    const auto feet = terrain::at_elevation (p, land.elevation (p));
    const auto rise = y_of (feet) - level;
    if (rise < .025f * u::m || rise > .19f * u::m ||
        land.water_depth (p) > terrain::ElevationChange {} ||
        land.frozen_water (wet) || land.on_road (p, 2.f * u::m, true))
      return {};
    return BirdShore { feet, out, level };
  }

  inline std::vector<BirdShore>
  bird_shores (const WorldGround& land, position_t home, unsigned seed) {
    std::mt19937 rng (seed ^ 0xbad5eaU);
    const auto sample = [&] { return (rng () >> 8) * 0x1p-24f; };
    std::vector<BirdShore> shores;
    const auto period = land.period ();
    for (int i = 0; i < 5000 && shores.size () < 96; ++i) {
      const auto x = sample ();
      const auto z = sample ();
      auto a = i < 600
                 ? plan (home) + plan_displacement ((x - .5f) * 900 * u::m,
                                                    (z - .5f) * 900 * u::m)
                 : plan_position (x * x_of (period), z * z_of (period));
      const auto turn = sample () * 2.f * PI * u::rad;
      auto b = a + plan_displacement (cos (turn) * 90.f * u::m,
                                      sin (turn) * 90.f * u::m);
      const auto da = land.water_depth (a), db = land.water_depth (b);
      if ((da > terrain::ElevationChange {}) ==
          (db > terrain::ElevationChange {}))
        continue;
      if (da > db)
        std::swap (a, b);
      const auto bank = bird_bank (land, a, b);
      if (bank && std::ranges::none_of (shores, [&] (const BirdShore& s) {
            return length (terrain::torus_offset (
                     plan (s.feet), plan (bank->feet), period)) < 65.f * u::m;
          }))
        shores.push_back (*bank);
    }
    return shores;
  }
}
