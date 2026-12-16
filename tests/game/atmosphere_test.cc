#include <moppe/game/atmosphere.hh>
#include <tests/test.hh>

namespace moppe::test {
  MOPPE_TEST (a_departure_ducks_the_river_then_lets_it_return) {
    game::Atmosphere mix;
    game::Soundscape scene;
    scene.river.gain = 1.f * proportion[one];
    // Subtracting the channels cancels the centred horn and its echo.
    const auto river_power = [&] {
      mix.listen (scene);
      platform::Audio::Stereo frames[480];
      magnitude_t power {};
      for (int i = 0; i < 200; ++i) {
        mix.mix (frames);
        if (i >= 150)
          for (auto [left, right] : frames)
            power += (left - right) * (left - right) * one;
      }
      return power;
    };
    const auto open = river_power ();
    scene.horn.gain = 1.f * proportion[one];
    const auto under = river_power ();
    MOPPE_CHECK (under > magnitude_t {} && under < open * .2f);
    scene.horn.gain = {};
    scene.farewell = .65f * proportion[one];
    const auto wave = river_power ();
    MOPPE_CHECK (wave > under && wave < open * .5);
    scene.farewell = {};
    MOPPE_CHECK (river_power () > open * .5);
    scene.river_shadow = 1.f * proportion[one];
    MOPPE_CHECK (river_power () < open * .15);
  }
}
