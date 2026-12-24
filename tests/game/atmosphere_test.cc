#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/soundtrack.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace moppe::test {
  MOPPE_TEST (the_carol_keeps_time_across_buffers_and_fades_when_leaving) {
    game::Atmosphere film, speakers, quiet;
    const game::Soundscape music { .carol = .85f * proportion[one] };
    film.listen (music);
    speakers.listen (music);
    std::array<platform::Audio::Stereo, 1600> a {}, b {}, room {};
    for (int i = 0; i < 100; ++i) {
      if (i == 70) {
        film.listen ({});
        speakers.listen ({});
      }
      film.mix (a);
      speakers.mix (std::span (b).first (513));
      speakers.mix (std::span (b).subspan (513));
      quiet.mix (room);
      MOPPE_CHECK (a == b);
      if (i < 70)
        MOPPE_CHECK (a != room);
    }
    MOPPE_CHECK (a == room);
  }

  MOPPE_TEST (a_held_cork_cue_pops_once_then_rearms) {
    game::Atmosphere room;
    const auto block = [&] (bool cork) {
      room.listen ({ .cork = cork });
      std::array<platform::Audio::Stereo, 480> samples {};
      room.mix (samples);
      magnitude_t energy {};
      for (auto [l, r] : samples)
        energy += (l * l + r * r) * one;
      return energy;
    };
    const auto quiet = block (false);
    const auto pop = block (true);
    MOPPE_CHECK (pop > quiet + 1.f * one);
    for (int i = 0; i < 105; ++i)
      block (true);
    MOPPE_CHECK (block (true) < pop / 10);
    block (false);
    MOPPE_CHECK (block (true) > pop / 2);
  }

  MOPPE_TEST (a_boot_strikes_once_per_support_change_and_only_under_load) {
    game::Atmosphere shoes, quiet;
    game::Soundscape source;
    source.wearer.gain = 1.f * proportion[one];
    const auto block = [&] (proportion_t phase, proportion_t load) {
      source.boots = { phase, load, .8f * proportion[one] };
      shoes.listen (source);
      auto reference = source;
      reference.boots = {};
      quiet.listen (reference);
      std::array<platform::Audio::Stereo, 480> a {}, b {};
      shoes.mix (a);
      quiet.mix (b);
      magnitude_t energy {};
      for (std::size_t i = 0; i < a.size (); ++i) {
        const auto d = a[i][0] - b[i][0];
        energy += (d * d) * one;
      }
      return energy;
    };
    const auto one_step = 1.f * proportion[one];
    const auto left = .47f * one_step, right = .54f * one_step;
    for (int i = 0; i < 20; ++i)
      MOPPE_CHECK (block (left, one_step) == magnitude_t {});
    MOPPE_CHECK (block (right, one_step) > .01f * one);
    for (int i = 0; i < 20; ++i)
      block (right, one_step);
    MOPPE_CHECK (block (right, one_step) == magnitude_t {});
    MOPPE_CHECK (block (.02f * one_step, {}) == magnitude_t {});
    MOPPE_CHECK (block (left, one_step) == magnitude_t {});
    MOPPE_CHECK (block (right, one_step) > .01f * one);
  }

  MOPPE_TEST (the_bike_mix_follows_load_across_device_buffer_sizes) {
    game::Atmosphere film, speakers;
    game::Soundscape scene;
    scene.bike.pipe.gain = 1.f * proportion[one];
    std::array<platform::Audio::Stereo, 1600> a {}, b {};
    const auto power = [&] {
      film.listen (scene);
      speakers.listen (scene);
      magnitude_t total {};
      for (int i = 0; i < 24; ++i) {
        film.mix (a);
        speakers.mix (std::span (b).first (373));
        speakers.mix (std::span (b).subspan (373));
        MOPPE_CHECK (a == b);
        for (auto [l, r] : a) {
          MOPPE_CHECK (std::abs (l) < 1.f && std::abs (r) < 1.f);
          if (i > 12)
            total += (l * l + r * r) * one;
        }
      }
      return total;
    };
    const auto idle = power ();
    scene.bike.speed = scene.bike.throttle = 1.f * proportion[one];
    const auto riding = power ();
    scene.bike = {};
    const auto parked = power ();
    MOPPE_CHECK (idle > magnitude_t {} && riding > 3.f * idle);
    MOPPE_CHECK (parked < .02f * idle);
  }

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
