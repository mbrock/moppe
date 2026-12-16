#include <moppe/game/atmosphere.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  // State variable band-pass with trapezoidal integration. The centres
  // are far below Nyquist so the small-angle tuning is sufficient here.
  Atmosphere::Sample
  Atmosphere::Band::pass (Sample x, frequency_t centre, Sample damping) {
    const auto g = PI * centre.numerical_value_in (u::Hz) / rate;
    const auto a = (mid + g * (x - low)) / (1.f + g * (g + damping));
    const auto b = low + g * a;
    mid = 2.f * a - mid;
    low = 2.f * b - low;
    return a;
  }

  namespace {
    auto atmosphere_noise (std::uint32_t& seed) {
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      return (seed >> 8) * 0x1p-23f - 1.f;
    }
  }

  Atmosphere::Sample Atmosphere::Voice::noise () {
    return atmosphere_noise (seed);
  }

  void Atmosphere::Voice::follow (const BodyPose& p) {
    if (!p.active || phase == p.heart_phase)
      return;
    // Two short, differently damped closures, following the actual
    // heartbeat. Never start another beat while the game is paused.
    constexpr auto second = .40f * proportion[one];
    if (age < rate / 6) {
      if (p.heart_phase < phase)
        knock = 1.f;
      else if (phase < second && p.heart_phase >= second)
        snap = 1.f;
    }
    if (p.breath_phase < breath_phase) {
      colour = noise ();
      volume = .82f + .245f * noise ();
      release = .47f + .49f * noise ();
      pace = noise ();
    }
    breath_phase = p.breath_phase;
    phase = p.heart_phase;
    age = 0;
  }

  Atmosphere::Sample Atmosphere::Voice::sample (const BodyPose& p) {
    if (age == rate)
      return {};
    ++age;
    const bool live = p.active && age <= rate / 7;
    const auto follow = [live, &p] (Sample& state, Sample target) {
      // Keep the passage of air audible for a short tail. Dives close
      // the airway faster than the ordinary end of a breath.
      const auto speed = p.held || target > state ? .00135f : .00048f;
      state += speed * ((live ? target : 0.f) - state);
    };
    // Inward air has a brighter edge. Outward air colours the lower
    // throat. The mouth opens through effort and on the first gasp.
    const auto depth = p.depth.numerical_value_in (one);
    const auto gasp = p.gasp.numerical_value_in (one);
    const auto tension = p.tension.numerical_value_in (one);
    const auto arousal = p.arousal.numerical_value_in (one);
    const auto air = p.held ? 0.f : depth * depth;
    const auto filling = p.inhale.numerical_value_in (one);
    const auto emptying = p.exhale.numerical_value_in (one);
    const auto lift = p.breath.numerical_value_in (one);
    const auto onset = .91f + .91f * pace * (lift - .35f);
    follow (intake, air * filling * (onset + .73f * gasp));
    follow (outflow, air * emptying * (1.06f - .29f * lift + .15f * colour));
    follow (open, .63f * depth + .29f * gasp + .18f * lift);
    follow (strain, p.held ? 0.f : tension);
    follow (strength,
            .001f + .038f * arousal + .014f * tension + .016f * air +
              (p.held ? .057f : 0.f));

    // Irregular flutter in the air column and slow shifts in resonance.
    tremor += .005f * (noise () - tremor);
    drift += .00053f * (noise () - drift);
    const auto ebb = 1.f + std::clamp (2.f * drift, -.07f, .07f);
    const auto flow =
      volume * (1.f + std::clamp (3.f * tremor + 4.f * drift, -.32f, .32f));
    follow (fullness, lift);

    // The vocal folds catch briefly on forceful releases and gasps.
    // Differentiate an asymmetric, mostly open glottal cycle. Keep both
    // periodicity and vibration strength irregular from cycle to cycle.
    const auto catch_weight = std::clamp (
      (release + .6f * gasp + .33f * tension) *
        (outflow * (2.15f * fullness - .27f) + intake * (.15f + .5f * gasp)),
      0.f,
      1.f);
    rough += .0017f * (noise () - rough);
    const auto pitch =
      (74.f + 49.f * fullness + 23.f * strain + 12.f * colour + 220.f * rough) *
      vibrato * u::Hz;
    glottis += pitch.numerical_value_in (u::Hz) / rate;
    if (glottis >= 1.f) {
      glottis -= 1.f;
      vibrato = 1.f + .078f * noise ();
      vibration = (.72f + .28f * noise ()) * catch_weight;
    }
    const auto cycle =
      glottis < .54f ? glottis / .54f : (glottis - .54f) / .30f;
    const auto fold = cycle >= 1.f ? 0.f
                                   : (glottis < .54f ? .55f : -1.f) * 4.f *
                                       cycle * (1.f - cycle);
    voice += .06f * (fold * vibration - voice);
    friction += .144f * (noise () - friction);
    air_column +=
      .14f * ((1.f + .94f * voice) * friction + .31f * voice - air_column);
    const auto part =
      .83f * open + .275f * intake + .24f * colour + .23f * fullness;
    const auto low =
      throat.pass (air_column,
                   (265.f + 345.f * part + 19.f * fullness) * ebb * u::Hz,
                   .298f + .28f * release);
    const auto mid =
      mouth.pass (air_column,
                  (1130.f + 365.f * part - 235.f * outflow) * ebb * u::Hz,
                  .21f + .15f * release);
    const auto high =
      nose.pass (air_column, (2210.f + 410.f * part) * ebb * u::Hz, .29f);
    const auto breath =
      flow * (intake * (.12f * low + .18f * mid + .15f * high) +
              outflow * (.207f * low + .098f * mid + .073f * high));

    // A little fabric noise, mostly on strained intakes.
    rustle += .36f * (air_column - rustle);
    const auto cloth = .036f * strain * std::abs (tremor * 18.f) *
                       (intake + .35f * outflow) * (air_column - rustle);

    // A muted, woody pair of transients, most present below water.
    const auto thud =
      chest.pass (knock * (.88f + 2.4f * noise ()) + .23f * snap,
                  (58.f + 11.f * open) * ebb * u::Hz,
                  .34f);
    const auto tick =
      valve.pass ((.36f * knock + snap) * (.8f + 1.95f * noise ()),
                  (122.f + 21.f * open) * ebb * u::Hz,
                  .36f);
    const auto sub =
      tissue.pass ((.85f * knock + .45f * snap) * (.7f + 2.f * noise ()),
                   (35.f + 6.f * open) * ebb * u::Hz,
                   .35f);
    knock *= .9978f;
    snap *= .993f;
    return breath + cloth + strength * (thud + .59f * tick + .71f * sub);
  }

  Atmosphere::Sample Atmosphere::Fireside::noise () {
    return atmosphere_noise (seed);
  }

  // Locally generated pressure waves share a coherent centre in both ears.
  // The air around them diffuses a little of the higher frequencies.
  Atmosphere::Stereo Atmosphere::Fireside::fire () {
    const auto grain = noise ();
    drift += .00011f * (grain - drift);
    roar += .012f * (grain - roar);
    crack *= .995f;
    if (noise () > .99963f)
      crack = .055f + .048f * noise ();
    fizz += .55f * (grain - fizz);
    const auto timber = log.pass (crack * grain, 940.f * u::Hz, .47f);
    const auto centre = (.16f + 4.4f * drift) * roar +
                        (.004f + .42f * crack) * fizz + .76f * timber;
    const auto spread = (.0008f + .11f * crack) * noise ();
    return { centre + spread, centre - spread };
  }

  Atmosphere::Stereo Atmosphere::Fireside::steam (seconds_t age) {
    // At 30 Hz a pour starts and stops in just 18 updates. Run the
    // acoustics continuously between those updates, including the tail
    // when the game clock stops.
    if (age != previous) {
      previous = age;
      since = age;
    }
    if (since < -.24f * u::s || since > 4.f * u::s)
      return {};
    const auto t = seconds_value (since);
    since += (1.f / rate) * u::s;
    const auto stream =
      smoothstep (-.24f, -.19f, t) * (1.f - smoothstep (.21f, .36f, t));
    const auto rain =
      smoothstep (0.f, .015f, t) * (1.f - smoothstep (.39f, .77f, t));
    const auto hot =
      smoothstep (0.f, .09f, t) * (.73f * (1.f - smoothstep (.29f, 1.7f, t)) +
                                   .27f * (1.f - smoothstep (.38f, 3.9f, t)));

    // Air gulping into the canteen. Short slugs of water trap bubbles
    // against the stones. Each one rings a little higher as it shrinks.
    const auto grain = noise ();
    const auto glug =
      stream * (.65f + .27f * std::sin (47.f * t + .8f * std::sin (31.f * t)));
    const auto pour =
      bottle.pass (glug * grain, (413.f + 72.f * glug) * u::Hz, .24f);
    auto strike = 0.f;
    if (noise () > 1.f - .0064f * rain - .00019f * hot - .003f * glug) {
      strike = .132f + .102f * noise ();
      pitch = (1100.f + 510.f * noise () - 230.f * glug) * u::Hz;
    }
    pitch += .00039f * (1980.f * u::Hz - pitch);
    const auto drop = bubble.pass (strike, pitch, .068f);

    // Low rush at first contact, then a thinning, airy veil of steam.
    boiling += .002f * (grain - boiling);
    const auto rush = water.pass (grain, (620.f + 230.f * rain) * u::Hz, .59f);
    const auto mist = vapour.pass (grain, (1860.f + 830.f * hot) * u::Hz, .85f);
    const auto centre = .058f * pour + .009f * glug * grain + drop +
                        (.041f * rain + .031f * hot) * rush +
                        (.066f + .37f * boiling) * hot * (mist + .19f * grain);
    const auto spread =
      .030f * hot * spray.pass (noise (), 2780.f * u::Hz, .94f);
    return { centre + spread, centre - spread };
  }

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
    const auto noise = [&] { return atmosphere_noise (m_seed); };
    const auto cycle = [sample] (radians_t& phase, frequency_t frequency) {
      phase += PI2 * u::rad * (frequency * sample).numerical_value_in (one);
      if (phase >= PI2 * u::rad)
        phase -= PI2 * u::rad;
      return radians_value (phase);
    };
    auto& s = m_now;
    m_voice.follow (target.body);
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
      move (s.fire, target.fire, .29f * u::s);
      move (s.stones, target.stones, .12f * u::s);
      const auto fire =
        s.fire.gain > .0001f * proportion[one] ? m_fireside.fire () : Stereo {};
      const auto steam = m_fireside.steam (target.steam_age);
      move (s.wearer, target.wearer, .07f * u::s);
      const auto body = m_voice.sample (target.body);
      follow (m_immersed,
              target.underwater ? 1.f * proportion[one] : proportion_t {},
              .045f * u::s);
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
        const auto environment =
          bed * (wash + song * (i ? .54f : 1.f)) + level (s.horn) * horn +
          echo + level (s.diesel) * engine + level (s.sizzle) * pan +
          level (s.fire) * fire[i] + level (s.stones) * steam[i];
        ear.submerged += .029f * (environment - ear.submerged);
        const auto bed_level = std::lerp (environment,
                                          .38f * ear.submerged,
                                          m_immersed.numerical_value_in (one));
        frame[i] = std::clamp (bed_level + level (s.wearer) * body, -1.f, 1.f);
      }
    }
  }
}
