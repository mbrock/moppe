#include <moppe/game/atmosphere.hh>
#include <moppe/game/soundtrack.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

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

  MOPPE_TEST (a_dive_seals_the_voice_but_the_heart_keeps_beating) {
    game::Atmosphere mix;
    game::Soundscape scene;
    scene.wearer.gain = 1.f * proportion[one];
    auto& p = scene.body;
    p.active = p.held = true;
    // Even a stale inhale value cannot breathe through a closed airway.
    p.inhale = p.depth = 1.f * blend_weight[one];
    const auto energy = [&] (proportion_t phase) {
      p.heart_phase = phase;
      mix.listen (scene);
      platform::Audio::Stereo frames[2400];
      mix.mix (frames);
      magnitude_t power {};
      for (auto [left, right] : frames)
        power += (left * left + right * right) * one;
      return power;
    };
    MOPPE_CHECK (energy (.95f * proportion[one]) == magnitude_t {});
    const auto first = energy (.02f * proportion[one]);
    MOPPE_CHECK (first > .01f * one);
    for (int i = 1; i < 8; ++i)
      energy ((.05f * i) * proportion[one]);
    const auto second = energy (.42f * proportion[one]);
    MOPPE_CHECK (second > .005f * one && second < first);
    p.held = false;
    MOPPE_CHECK (energy (.5f * proportion[one]) > .01f * one);
    // A paused frame mustn't hiss or retrigger a pulse indefinitely.
    for (int i = 0; i < 21; ++i)
      energy (.5f * proportion[one]);
    MOPPE_CHECK (energy (.5f * proportion[one]) == magnitude_t {});
  }

  MOPPE_TEST (the_voice_follows_effort_and_ignores_audio_callback_size) {
    game::Atmosphere whole, split;
    game::Soundscape scene;
    scene.wearer = { 1.f * proportion[one], .7f * control_signal[one] };
    const auto sound = [&] (game::Physiology p) {
      std::array<platform::Audio::Stereo, 800> a, b;
      magnitude_t l {}, r {};
      for (int i = 0; i < 60; ++i) {
        p.step ((1.f / 60) * u::s, {});
        scene.body = p.pose ();
        whole.listen (scene);
        split.listen (scene);
        whole.mix (a);
        split.mix (std::span (b).first (173));
        split.mix (std::span (b).subspan (173));
        MOPPE_CHECK (a == b);
        for (auto [left, right] : a) {
          l += left * left * one;
          r += right * right * one;
        }
      }
      MOPPE_CHECK (r > 2.f * l);
      return r + l;
    };
    game::Physiology player;
    const auto quiet = sound (player);
    player.step (25.f * u::s, { .effort = .9f * proportion[one] });
    const auto running = sound (player);
    MOPPE_CHECK (running > 20.f * quiet);
    player.step (80.f * u::s, {});
    MOPPE_CHECK (sound (player) < .15f * running);
  }

  MOPPE_TEST (a_pour_lands_at_the_stones_and_fades_without_retriggering) {
    game::Atmosphere whole, split;
    game::Soundscape scene;
    scene.stones = { 1.f * proportion[one], -.7f * control_signal[one] };
    const auto sound = [&] (seconds_t age) {
      scene.steam_age = age;
      whole.listen (scene);
      split.listen (scene);
      std::array<platform::Audio::Stereo, 4800> a, b;
      whole.mix (a);
      split.mix (std::span (b).first (381));
      split.mix (std::span (b).subspan (381));
      MOPPE_CHECK (a == b);
      magnitude_t l {}, r {};
      for (auto [left, right] : a) {
        MOPPE_CHECK (std::abs (left) < 1.f && std::abs (right) < 1.f);
        l += left * left * one;
        r += right * right * one;
      }
      if (l > .01f * one)
        MOPPE_CHECK (l > r);
      return l + r;
    };
    MOPPE_CHECK (sound (-.5f * u::s) == magnitude_t {});
    const auto trickle = sound (-.2f * u::s);
    const auto hiss = sound (.2f * u::s);
    MOPPE_CHECK (trickle > magnitude_t {} && hiss > 2.f * trickle);
    const auto tail = sound (1.7f * u::s);
    MOPPE_CHECK (tail > magnitude_t {} && tail < hiss);
    for (int i = 0; i < 25; ++i)
      sound (1.7f * u::s);
    MOPPE_CHECK (sound (1.7f * u::s) == magnitude_t {});
    scene.fire = scene.stones;
    MOPPE_CHECK (sound (5.f * u::s) > magnitude_t {});
  }

  MOPPE_TEST (the_soundtrack_counts_samples_and_can_isolate_the_body) {
    namespace fs = std::filesystem;
    using Mix = game::Soundtrack::Mix;
    const auto stamp = std::chrono::steady_clock::now ().time_since_epoch ();
    const auto path =
      fs::temp_directory_path () /
      ("moppe-sound-" + std::to_string (stamp.count ()) + ".wav");
    const auto write = [&] (Mix mix, bool active) {
      game::Soundtrack track (path.string (), 29, mix);
      game::Physiology body;
      game::Soundscape scene;
      scene.wind = scene.wearer.gain = 1.f * proportion[one];
      for (int i = 0; i < 7; ++i) {
        body.step ((1.f / 29) * u::s, {});
        if (active)
          scene.body = body.pose ();
        track.add (scene);
      }
      track.finish ();
      std::ifstream in (path, std::ios::binary);
      return std::string (std::istreambuf_iterator<char> (in), {});
    };
    const auto quiet = write (Mix::body, false);
    const auto wind = write (Mix::full, false);
    const auto voice = write (Mix::body, true);
    fs::remove (path);
    const auto samples = (7 * platform::Audio::rate) / 29;
    MOPPE_CHECK (quiet.size () == 44 + 4 * samples);
    MOPPE_CHECK (quiet.substr (0, 4) == "RIFF");
    MOPPE_CHECK (quiet.substr (8, 8) == "WAVEfmt ");
    MOPPE_CHECK (quiet.substr (36, 4) == "data");
    const auto word = [&] (int start) {
      std::uint32_t value = 0;
      for (int i = 3; i >= 0; --i)
        value = (value << 8) | std::uint8_t (quiet[start + i]);
      return value;
    };
    MOPPE_CHECK (word (4) == quiet.size () - 8);
    MOPPE_CHECK (word (24) == platform::Audio::rate);
    MOPPE_CHECK (word (40) == 4 * samples);
    MOPPE_CHECK (quiet.find_first_not_of ('\0', 44) == std::string::npos);
    MOPPE_CHECK (quiet != voice && quiet != wind && voice != wind);
  }
}
