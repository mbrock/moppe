#include <moppe/game/atmosphere.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  void Atmosphere::listen (const Soundscape& scene) {
    std::lock_guard guard (m_mutex);
    m_target = scene;
  }

  void Atmosphere::mix (std::span<Stereo> frames) {
    Soundscape target;
    {
      std::lock_guard guard (m_mutex);
      target = m_target;
    }
    constexpr auto sample = (1.f / rate) * u::s;
    constexpr auto attack = .024f * u::s, release = .54f * u::s;
    const auto follow = [sample] (auto& now, auto goal, seconds_t time) {
      now += (goal - now) * scalar_value (sample / time);
    };
    const auto noise = [&] {
      m_seed ^= m_seed << 13;
      m_seed ^= m_seed >> 17;
      m_seed ^= m_seed << 5;
      return (m_seed >> 8) * 0x1p-23f - 1.f;
    };
    const auto cycle = [sample] (radians_t& phase, frequency_t frequency) {
      phase += PI2 * u::rad * (frequency * sample).numerical_value_in (one);
      if (phase >= PI2 * u::rad)
        phase -= PI2 * u::rad;
      return radians_value (phase);
    };
    auto& s = m_now;
    for (auto& frame : frames) {
      const auto move = [&] (Sound& sound, Sound goal, seconds_t tail) {
        follow (
          sound.gain, goal.gain, goal.gain > sound.gain ? .055f * u::s : tail);
        follow (sound.pan, goal.pan, .05f * u::s);
      };
      move (s.river, target.river, .22f * u::s);
      move (s.horn, target.horn, .37f * u::s);
      move (s.diesel, target.diesel, .16f * u::s);
      move (s.sizzle, target.sizzle, .12f * u::s);
      follow (s.wind, target.wind, .15f * u::s);
      follow (s.canopy, target.canopy, .22f * u::s);
      follow (s.birds, target.birds, .22f * u::s);
      follow (s.wind_shadow, target.wind_shadow, .12f * u::s);
      follow (s.river_shadow, target.river_shadow, .12f * u::s);
      follow (s.throttle, target.throttle, .13f * u::s);
      follow (s.downshift, target.downshift, .09f * u::s);

      // Strongest audible cue wins. Stacking them mustn't mute the forest.
      const auto cue = std::max (
        { target.horn.gain,
          target.farewell,
          target.sizzle.gain,
          target.diesel.gain * target.downshift.numerical_value_in (one) });
      follow (m_duck, cue, cue > m_duck ? attack : release);
      const auto bed = 1.f - .75f * m_duck.numerical_value_in (one);

      const auto gust = std::sin (cycle (m_gust, .119f * u::Hz));
      const auto swell = std::sin (cycle (m_swell, .073f * u::Hz));
      // A pair of descending whistles with a longer rest between pairs.
      m_phrase += sample;
      if (m_phrase >= .46f * u::s) {
        m_phrase = (-8.f + 4.f * noise ()) * u::s;
        m_pitch = (2650.f + 380.f * noise ()) * u::Hz;
      }
      auto song = 0.f;
      if (m_phrase >= seconds_t {}) {
        const bool answer = m_phrase >= .23f * u::s;
        const auto t = scalar_value (m_phrase / (.23f * u::s)) - int (answer);
        const auto shape = std::sin (PI * t);
        const auto note = m_pitch * ((answer ? .88f : 1.f) - .17f * t * t);
        song = .024f * s.birds.numerical_value_in (one) * shape * shape *
               std::sin (cycle (m_song, note));
      }
      // Two slightly beating ranks, with more brass under pressure.
      const auto a = cycle (m_reed, (146.f + .35f * gust) * u::Hz);
      const auto b = cycle (m_fifth, (219.7f + .29f * swell) * u::Hz);
      const auto horn = .105f * std::sin (a) + .072f * std::sin (b) +
                        s.horn.gain.numerical_value_in (one) *
                          (.055f * std::sin (2 * a) + .04f * std::sin (3 * a) +
                           .029f * std::sin (2 * b) + .018f * std::sin (5 * a));
      // A quieter return from the far bank, arriving from both sides.
      const auto echo = .24f * m_echo[m_cursor];
      m_echo[m_cursor] = horn * s.horn.gain.numerical_value_in (one) + echo;
      m_cursor = (m_cursor + 1) % m_echo.size ();
      const auto gear = s.downshift.numerical_value_in (one);
      const auto rev = cycle (
        m_motor,
        (36.f + 31.f * s.throttle.numerical_value_in (one) + 34.f * gear) *
          u::Hz);
      const auto engine =
        (.052f + .062f * gear) * (std::sin (rev) + .65f * std::sin (2 * rev) +
                                  .35f * std::sin (4 * rev) +
                                  .22f * std::sin (7 * rev) + .16f * noise ());

      for (int i = 0; i < 2; ++i) {
        const auto level = [i] (Sound voice) {
          return voice.gain.numerical_value_in (one) *
                 std::sqrt (1.f + (i ? .83f : -.83f) *
                                    voice.pan.numerical_value_in (one));
        };
        auto& ear = m_ear[i];
        const auto air = noise ();
        ear.bass += .006f * (air - ear.bass);
        ear.air += .04f * (air - ear.air);
        ear.needles += .31f * (air - ear.needles);
        const auto wind =
          s.wind.numerical_value_in (one) *
          (.84f + .24f * gust + .15f * swell) *
          (.43f * ear.bass + .16f * (ear.air - ear.bass) +
           .045f * s.canopy.numerical_value_in (one) * (ear.needles - ear.air));
        ear.foam += .52f * (noise () - ear.foam);
        ear.water += .082f * (ear.foam - ear.water);
        const auto river = level (s.river) *
                           (.27f * ear.water + .094f * ear.foam) *
                           (1.f + .13f * swell);
        // Leave the low wash audible through timber and under branches.
        ear.lee += .024f * (wind - ear.lee);
        ear.behind += .04f * (river - ear.behind);
        const auto wash =
          std::lerp (
            wind, .32f * ear.lee, s.wind_shadow.numerical_value_in (one)) +
          std::lerp (
            river, .38f * ear.behind, s.river_shadow.numerical_value_in (one));
        ear.pop *= .993f;
        if (noise () > .9984f)
          ear.pop = .13f + .10f * noise ();
        const auto pan = (.064f + ear.pop) * noise ();
        frame[i] = std::clamp (
          bed * (wash + song * (i ? .54f : 1.f)) + level (s.horn) * horn +
            echo + level (s.diesel) * engine + level (s.sizzle) * pan,
          -1.f,
          1.f);
      }
    }
  }
}
