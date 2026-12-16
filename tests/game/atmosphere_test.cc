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

  MOPPE_TEST (a_ladle_plunks_or_steams_then_the_room_falls_quiet) {
    const auto pour = [] (proportion_t hiss) {
      game::Atmosphere mix;
      game::Soundscape scene;
      auto& bath = scene.sauna;
      bath.stove.gain = bath.room = 1.f * proportion[one];
      bath.stove.pan = .8f * control_signal[one];
      bath.steam = hiss;
      bath.water_age = {};
      // Keep presenting the same action. One ladle gets one tail, even
      // while the render clock is paused and the audio clock continues.
      struct Energy {
        magnitude_t onset {}, tail {}, width {}, late {}, right {}, left {};
      } e;
      platform::Audio::Stereo frames[platform::Audio::rate / 60];
      for (int i = 0; i < 240; ++i) {
        mix.listen (scene);
        mix.mix (frames);
        for (auto [l, r] : frames) {
          const auto sum = (l * l + r * r) * one;
          if (i < 30) {
            e.onset += sum;
            e.left += l * l * one;
            e.right += r * r * one;
          } else if (i >= 70 && i < 100) {
            e.tail += sum;
            e.width += (l - r) * (l - r) * one;
          } else if (i >= 210)
            e.late += sum;
        }
      }
      return e;
    };
    const auto cold = pour ({});
    const auto hot = pour (1.f * proportion[one]);
    MOPPE_CHECK (cold.onset > magnitude_t {} && cold.right > cold.left * 2);
    MOPPE_CHECK (hot.onset > cold.onset * 3 && hot.tail < hot.onset);
    MOPPE_CHECK (hot.tail > cold.tail * 100 && hot.width > hot.tail * .2);
    MOPPE_CHECK (hot.late < hot.tail * 1e-6);
  }

  MOPPE_TEST (sauna_one_shots_follow_actions_not_audio_block_boundaries) {
    game::Atmosphere film, device;
    game::Soundscape scene;
    auto& bath = scene.sauna;
    bath.stove.gain = bath.block.gain = bath.door.gain = 1.f * proportion[one];
    bath.stove.pan = -1.f * control_signal[one];
    bath.block.pan = 1.f * control_signal[one];
    constexpr auto count = platform::Audio::rate / 60;
    std::array<platform::Audio::Stereo, count> a {}, b {};
    const auto step = [&] {
      film.listen (scene);
      device.listen (scene);
      film.mix (a);
      device.mix (std::span (b).first (137));
      device.mix (std::span (b).subspan (137));
      MOPPE_CHECK (a == b);
      magnitude_t power {};
      for (auto [l, r] : a) {
        MOPPE_CHECK (std::abs (l) <= 1.f && std::abs (r) <= 1.f);
        power += (l * l + r * r) * one;
      }
      return power;
    };
    bath.split_age = 8.f * u::s;
    MOPPE_CHECK (step () == magnitude_t {});
    for (auto* age : { &bath.split_age, &bath.load_age, &bath.door_age }) {
      *age = {};
      MOPPE_CHECK (step () > magnitude_t {});
      for (int i = 1; i < 62; ++i)
        step ();
      MOPPE_CHECK (step () == magnitude_t {});
    }
    bath.room = 1.f * proportion[one];
    bath.step_age = {};
    MOPPE_CHECK (step () > magnitude_t {});
    for (int i = 0; i < 80; ++i)
      step ();
    MOPPE_CHECK (step () < 1e-8f * one);
    bath.cloth = 1.f * proportion[one];
    MOPPE_CHECK (step () > magnitude_t {});
    bath.partition = .82f * proportion[one];
    bath.room = bath.fire = bath.steam = 1.f * proportion[one];
    bath.water_age = {};
    for (int i = 0; i < 55; ++i)
      step ();
  }

  MOPPE_TEST (the_sauna_muffles_the_river_without_changing_the_forest) {
    game::Atmosphere indoors, outdoors;
    game::Soundscape scene;
    scene.wind = scene.river.gain = 1.f * proportion[one];
    outdoors.listen (scene);
    scene.sauna.room = 1.f * proportion[one];
    indoors.listen (scene);
    std::array<platform::Audio::Stereo, 480> a {}, b {};
    const auto energy = [] (const auto& frames) {
      magnitude_t power {};
      for (auto [l, r] : frames)
        power += (l * l + r * r) * one;
      return power;
    };
    for (int i = 0; i < 100; ++i) {
      indoors.mix (a);
      outdoors.mix (b);
    }
    MOPPE_CHECK (energy (a) > magnitude_t {} && energy (a) < energy (b) * .2f);
    scene.sauna.room = {};
    scene.sauna.embers = scene.sauna.fire = 1.f * proportion[one];
    // The distant stove has no direct gain. Once the interior has faded,
    // a visit must not have advanced the outside soundscape's random stream.
    indoors.listen (scene);
    for (int i = 0; i < 104; ++i) {
      indoors.mix (a);
      outdoors.mix (b);
    }
    MOPPE_CHECK (a == b);
  }
}
