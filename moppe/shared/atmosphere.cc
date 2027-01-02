#include <moppe/gfx/signal.hh>
#include <moppe/shared/atmosphere.hh>

#include <algorithm>
#include <cmath>
#include <concepts>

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

  namespace {
    constexpr auto eighth_samples = static_cast<unsigned> (
      platform::Audio::rate * riga::beat.numerical_value_in (u::s) / 2);
    constexpr auto record_samples = 8 * 8 * eighth_samples;
  }

  void Atmosphere::Decks::mix (std::span<Stereo> frames,
                               Sound& now,
                               const Soundscape& target) {
    constexpr auto floor = .0001f * proportion[one];
    const auto age = target.set_age;
    const bool audible = now.gain > floor;
    if (!audible && target.decks.gain <= floor)
      return;
    if (age >= seconds_t {} &&
        (seen < seconds_t {} || age < seen || !audible)) {
      // Entering earshot halfway through a set, find the current bar.
      const auto seconds = std::fmod (
        seconds_value (age), static_cast<float> (record_samples) / rate);
      clock = static_cast<unsigned> (seconds * rate) % record_samples;
      previous = {};
      seed = 0x98ef1a79;
    }
    seen = age;
    const auto goal = target.decks.gain;
    for (auto& frame : frames) {
      now.gain += (goal - now.gain) / (rate * (goal > now.gain ? .055f : .07f));
      now.pan += (target.decks.pan - now.pan) / (rate * .05f);
      if (now.gain <= floor && goal <= floor) {
        now = {};
        return;
      }
      const auto dry = sample ();
      muffled += .034f * (dry - muffled);
      const auto mono = (target.underwater ? .38f * muffled : dry) *
                        now.gain.numerical_value_in (one);
      const auto pan = .83f * now.pan.numerical_value_in (one);
      for (int i = 0; i < 2; ++i)
        frame[i] = std::clamp (
          frame[i] + mono * std::sqrt (1.f + (i ? pan : -pan)), -1.f, 1.f);
    }
  }

  // Close sounds from the loose fittings in the garden. The same
  // independent sample clock drives squeaks, pebbles and sand grains.
  void Atmosphere::Garden::mix (std::span<Stereo> frames,
                                YardSound& now,
                                const YardSound& target) {
    constexpr auto floor = .0001f * proportion[one];
    const auto level = [] (const YardSound& a) {
      return std::max ({ a.hinge, a.impact, a.slide, a.gravel, a.grains });
    };
    if ((target.source.gain <= floor || level (target) <= floor) &&
        (now.source.gain <= floor || level (now) <= floor))
      return;
    const auto follow = [] (auto& current, auto goal) {
      current += (goal - current) / (rate * (goal > current ? .007f : .046f));
      return current.numerical_value_in (one);
    };
    for (auto& frame : frames) {
      const auto gain = follow (now.source.gain, target.source.gain);
      const auto pan = .82f * follow (now.source.pan, target.source.pan);
      const auto hinge = follow (now.hinge, target.hinge);
      const auto strike = follow (now.impact, target.impact);
      const auto gravel = follow (now.gravel, target.gravel);
      const auto slide = follow (now.slide, target.slide);
      const auto grains = follow (now.grains, target.grains);
      const auto grain = atmosphere_noise (seed);
      rumble += .025f * (grain - rumble);
      flutter += .0013f * (grain - flutter);
      // A tiny catch on the axle on each turn. The two leaves of the
      // store have a higher, irregular metal-on-metal rasp.
      cycle += PI2 / rate * (1.58f * gravel) * u::rad;
      if (cycle >= PI2 * u::rad)
        cycle -= PI2 * u::rad;
      const auto dry = libm::cos (cycle);
      const auto drag = std::max (0.f, (dry - .82f) * 5.55f);
      pitch += .014f * (flutter - pitch);
      squeak += PI2 / rate * (526.f + 305.f * hinge + 332.f * pitch) * u::rad;
      if (squeak >= PI2 * u::rad)
        squeak -= PI2 * u::rad;
      const auto rasp = .028f * (hinge + .51f * drag * gravel) *
                        (libm::sin (squeak) + .28f * libm::sin (squeak * 2.f));
      const auto knock =
        strike * (.22f * shell.pass (grain, 126.f * u::Hz, .13f) +
                  .089f * steel.pass (grain, 770.f * u::Hz, .19f));
      const auto road =
        gravel *
        (.20f * rumble + .043f * board.pass (grain, 234.f * u::Hz, .52f));
      const auto scrub = (.087f * slide + .061f * grains + .021f * gravel) *
                         grit.pass (grain, 1560.f * u::Hz, 1.21f);
      const auto shot = grain > .969f ? grain - previous : 0.f;
      const auto pail = grains * .107f * rim.pass (shot, 2430.f * u::Hz, .40f);
      previous = grain;
      const auto mono = gain * (knock + rasp + road + scrub + pail);
      for (int i = 0; i < 2; ++i)
        frame[i] = std::clamp (
          frame[i] + mono * std::sqrt (1.f + (i ? pan : -pan)), -1.f, 1.f);
    }
  }

  // The hiss at the trigger and the splashes where the arc lands
  // occupy different positions. A tapped tub resonates at a rising
  // pitch as the pocket of air over the surface grows shallower.
  void Atmosphere::Watering::mix (std::span<Stereo> frames,
                                  WateringSound& now,
                                  const WateringSound& target) {
    constexpr auto floor = .00008f * proportion[one];
    const auto audible = [&] (const WateringSound& a) {
      return std::max ({ a.nozzle.gain, a.tap.gain, a.splash.gain }) > floor;
    };
    if (!audible (target) && !audible (now))
      return;
    const auto follow = [] (auto& current, auto goal) {
      current += (goal - current) / (rate * (goal > current ? .009f : .057f));
      return current.numerical_value_in (one);
    };
    for (auto& frame : frames) {
      if (!audible (target) && !audible (now)) {
        now = {};
        return;
      }
      const auto pressure = follow (now.nozzle.gain, target.nozzle.gain);
      const auto pan = .87f * follow (now.nozzle.pan, target.nozzle.pan);
      const auto falling = follow (now.tap.gain, target.tap.gain);
      const auto tap = .87f * follow (now.tap.pan, target.tap.pan);
      const auto full = follow (now.basin, target.basin);
      const auto landing = follow (now.splash.gain, target.splash.gain);
      const auto hit = .87f * follow (now.splash.pan, target.splash.pan);
      const auto air = atmosphere_noise (seed);
      const auto patter = atmosphere_noise (seed);
      rush += .23f * (air - rush);
      wash += .006f * (patter - wash);
      droplet *= .983f;
      if (patter > .981f)
        droplet = .25f + .72f * atmosphere_noise (seed);
      const auto spray_hiss =
        pressure *
        (.032f * (air - rush) + .056f * jet.pass (air, 3230.f * u::Hz, 1.37f));
      const auto trickle =
        falling *
        (.092f * rush + .068f * bubble.pass (air, 1120.f * u::Hz, .89f) +
         (full > .01f ? .127f : .053f) *
           basin.pass (droplet, (349.f + 273.f * full) * u::Hz, .227f));
      const auto scatter =
        landing *
        (.103f * wash +
         .075f * spray.pass (patter * (.87f + droplet), 1840.f * u::Hz, .9f));
      for (int i = 0; i < 2; ++i) {
        const auto side = i ? 1.f : -1.f;
        const auto water = spray_hiss * std::sqrt (1.f + side * pan) +
                           trickle * std::sqrt (1.f + side * tap) +
                           scatter * std::sqrt (1.f + side * hit);
        frame[i] = std::clamp (frame[i] + water, -1.f, 1.f);
      }
    }
  }

  Atmosphere::Sample Atmosphere::Decks::sample () {
    // An eight-bar dub loop. Short offbeat chords over a picked bass,
    // a falling-pitch kick, and an open hat at the end of each phrase.
    constexpr std::array<frequency_t, 8> fundamental {
      55.f * u::Hz, 55.f * u::Hz, 73.416f * u::Hz, 65.406f * u::Hz,
      55.f * u::Hz, 55.f * u::Hz, 49.f * u::Hz,    41.203f * u::Hz
    };
    constexpr std::array<Sample, 8> bass { 1, 0, 0, 1.5f, 1, 2, 0, 1.5f };
    const auto eighth = clock / eighth_samples;
    const auto index = eighth % 8;
    const auto bar = eighth / 8;
    const auto frame = clock % eighth_samples;
    const auto t = static_cast<Sample> (frame) / rate;
    clock = (clock + 1) % record_samples;
    const auto root = fundamental[bar].numerical_value_in (u::Hz);
    const auto attack = std::min (1.f, t * 610.f);
    constexpr auto eighth_time = static_cast<Sample> (eighth_samples) / rate;
    const auto env = attack * std::min (1.f, (eighth_time - t) * 90.f);
    const auto noise = atmosphere_noise (seed);

    const auto hat =
      (noise - previous) * .032f * std::exp (-(index == 7 ? 17.f : 64.f) * t);
    previous = noise;
    Sample rhythm = hat;
    if (index == 0 || index == 4 || (index == 3 && bar % 2))
      rhythm +=
        .20f * std::exp (-16.f * t) *
        std::sin (PI2 * (51.f * t + 2.8f * (1.f - std::exp (-54.f * t))));
    if (index == 2 || index == 6 || (bar == 7 && index == 7))
      rhythm +=
        std::exp (-21.f * t) *
        (.105f * noise +
         .067f *
           std::sin (PI2 * (184.f * t + .34f * (1.f - std::exp (-246.f * t)))));
    const auto phase = PI2 * root * t;
    const auto note = phase * bass[index];
    const auto pluck =
      std::exp (-6.f * t) *
      (.109f * std::sin (note) + .051f * std::sin (note * 2.f) +
       .022f * std::sin (note * 3.f) + .011f * std::sin (note * 5.f));
    // Clipped fifths and a quiet dotted-eighth repeat in the gaps.
    const auto chop = [&] (Sample age) {
      const auto x = PI2 * root * age;
      const auto raw = std::sin (x * 4.f) + .85f * std::sin (x * 6.01f) +
                       .62f * std::sin (x * 8.04f) +
                       .37f * std::sin (x * 12.06f);
      return (raw / (.26f + std::abs (raw))) * std::exp (-16.f * age);
    };
    const auto repeat = t - .5f * eighth_time;
    const auto guitar = index % 2    ? .111f * chop (t)
                        : repeat > 0 ? .045f * chop (repeat)
                                     : 0.f;
    return env * (rhythm + pluck + guitar);
  }

  void Atmosphere::Soles::follow (BootSound boots) {
    // The animation plants the left foot at zero and the right at
    // half a stride. Sample the crossing once, even if an audio buffer
    // is much shorter than a game frame. Never invent a strike on seek.
    const int side = boots.phase >= .5f * proportion[one];
    if (support >= 0 && side != support && boots.strength > proportion_t {}) {
      age = 0;
      weight = boots.strength.numerical_value_in (one) *
               (1.f + .055f * atmosphere_noise (seed));
      hard = boots.hardness.numerical_value_in (one);
      fall = 1.f;
      roll = 0.f;
    }
    support = side;
  }

  Atmosphere::Sample Atmosphere::Soles::sample () {
    if (age >= rate / 5)
      return 0.f;
    // The heel excites a low thump. As the sole rolls onto the toe,
    // grit outlasts the impact on soft ground.
    const auto air = atmosphere_noise (seed);
    const auto impulse = age++ == 0 ? 14.f : 0.f;
    const auto thump = heel.pass (impulse + air * fall,
                                  (82.f + 45.f * hard) * u::Hz,
                                  .24f + .24f * (1.f - hard));
    roll += .00063f * (fall - roll);
    fall *= .99915f;
    const auto grains = grit.pass (air, (940.f + 1580.f * hard) * u::Hz, .79f);
    return weight *
           (.82f * thump +
            (.15f * fall * hard + (.84f - .51f * hard) * roll) * grains);
  }

  Atmosphere::Sample
  Atmosphere::SingleCylinder::sample (const BikeSound& bike) {
    // One exhaust pulse every two revolutions. Keep the pressure
    // waveform short enough to excite the pipe above the fundamental.
    // Even the 24th harmonic at full throttle stays below 1.8 kHz.
    const auto load = bike.throttle.numerical_value_in (one);
    const auto road = bike.speed.numerical_value_in (one);
    const auto slip = bike.scrub.numerical_value_in (one);
    const auto hz =
      (14.f + 46.f * road + 11.f * load) * (1.f + .14f * fluctuation) * u::Hz;
    cycle += (PI2 / rate) * hz.numerical_value_in (u::Hz) * u::rad;
    if (cycle >= PI * u::rad) {
      // Vary the next combustion at the quiet point between pulses.
      cycle -= PI2 * u::rad;
      fluctuation = .06f * atmosphere_noise (seed);
    }
    const auto opening = .5f + .5f * libm::cos (cycle);
    const auto cube = opening * opening * opening;
    const auto air = atmosphere_noise (seed);
    const auto six = cube * cube;
    const auto short_pulse = six * six;
    const auto pulse =
      short_pulse * short_pulse * (1.f + fluctuation + .14f * air);
    dc += .0013f * (pulse - dc);
    const auto note = .52f * (pulse - dc) +
                      .53f * chamber.pass (pulse, 138.f * u::Hz, .51f) +
                      .42f * pipe.pass (pulse, 282.f * u::Hz, .43f);
    return (.066f + .08f * road + .15f * load) * note +
           (.048f * road + .13f * slip) * tyre.pass (air, 1280.f * u::Hz, .88f);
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

  namespace {
    // An original Christmas waltz. Six eighths to a bar, 90 beats/minute.
    // Numbers are scale degrees from C5, zero leaves the last bell ringing.
    auto christmas_waltz (int sample) {
      constexpr int eighth = platform::Audio::rate / 3;
      constexpr int melody[][6] = {
        { 3, 0, 5, 0, 8, 7 }, { 6, 0, 5, 0, 3, 0 }, { 4, 0, 6, 5, 4, 3 },
        { 2, 0, 0, 0, 5, 0 }, { 3, 0, 5, 0, 8, 9 }, { 10, 0, 8, 0, 6, 0 },
        { 5, 0, 4, 3, 2, 0 }, { 1, 0, 0, 0, 0, 0 }, { 6, 0, 8, 0, 10, 0 },
        { 9, 0, 7, 0, 5, 0 }, { 8, 0, 7, 6, 5, 3 }, { 4, 0, 0, 0, 3, 2 },
        { 3, 0, 5, 0, 8, 7 }, { 6, 0, 4, 0, 6, 0 }, { 5, 4, 3, 0, 2, 0 },
        { 1, 0, 0, 0, 0, 0 }
      };
      constexpr int chords[][3] = {
        { 1, 3, 5 }, { 6, 8, 10 }, { 4, 6, 8 }, { 5, 7, 9 }
      };
      constexpr int harmony[] = {
        0, 1, 2, 3, 0, 2, 3, 0, 1, 3, 0, 2, 0, 2, 3, 0
      };
      constexpr frequency_t notes[] = { {},
                                        523.25f * u::Hz,
                                        587.33f * u::Hz,
                                        659.26f * u::Hz,
                                        698.46f * u::Hz,
                                        783.99f * u::Hz,
                                        880.f * u::Hz,
                                        987.77f * u::Hz,
                                        1046.5f * u::Hz,
                                        1174.66f * u::Hz,
                                        1318.51f * u::Hz };
      const auto bar = sample / (6 * eighth);
      const auto slot = sample / eighth % 6;
      const auto& chord = chords[harmony[bar]];
      const auto tone = [] (frequency_t pitch, int age, seconds_t decay) {
        const auto t = age * (1.f / platform::Audio::rate) * u::s;
        const auto phase = PI2 * scalar_value (pitch * t);
        const auto envelope = std::min (1.f, seconds_value (t) * 150.f) *
                              std::exp (-scalar_value (t / decay));
        return envelope * (std::sin (phase) + .24f * std::sin (2.003f * phase) +
                           .085f * std::sin (4.09f * phase));
      };
      auto sound =
        .052f * tone (notes[chord[0]] / 4, sample % (6 * eighth), .41f * u::s);
      if (slot >= 2) {
        const auto age = sample % (2 * eighth);
        for (int n : { 1, 2 })
          sound += .021f * tone (notes[chord[n]] / 2, age, .135f * u::s);
        const auto jingle = age * (1.f / platform::Audio::rate) * u::s;
        sound += .009f * std::exp (-seconds_value (jingle) * 31.f) *
                 (std::sin (PI2 * scalar_value (jingle * (4240.f * u::Hz))) +
                  std::sin (PI2 * scalar_value (jingle * (5530.f * u::Hz))));
      }
      for (int i = 0; i < 5; ++i) {
        const auto beat = (sample / eighth + 96 - i) % 96;
        if (const int note = melody[beat / 6][beat % 6])
          sound +=
            .066f *
            tone (notes[note], sample % eighth + i * eighth, .29f * u::s);
      }
      return sound;
    }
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
    for (int i = 0; i < 5; ++i) {
      const auto& bell = target.bells[i];
      if (bell.age < .18f * u::s && bell.age < s.bells[i].age) {
        s.bells[i].source = bell.source;
        m_ring[i] = 2 * rate;
      }
      s.bells[i].age = bell.age;
    }
    if (target.arrival && !s.arrival)
      m_chime = 0;
    s.arrival = target.arrival;
    if (target.cork && !s.cork)
      m_cork = 0;
    s.cork = target.cork;
    if (target.wagtail.gain > proportion_t {} &&
        s.wagtail.gain == proportion_t {})
      m_tsi_litt = 0;
    s.wagtail = target.wagtail;
    m_voice.follow (target.body);
    m_soles.follow (target.boots);
    for (auto& frame : frames) {
      Sample chime {};
      Stereo bells {};
      for (int i = 0; i < 5; ++i) {
        if (!m_ring[i])
          continue;
        // D major pentatonic, a short steel attack and two slightly
        // mistuned partials that beat against the long bronze tail.
        constexpr frequency_t pitch[] = { 293.66f * u::Hz,
                                          329.63f * u::Hz,
                                          369.99f * u::Hz,
                                          440.f * u::Hz,
                                          493.88f * u::Hz };
        const auto age = (2 * rate - m_ring[i]--) * sample;
        const auto t = seconds_value (age);
        const auto phase = PI2 * (pitch[i] * age).numerical_value_in (one);
        const auto& at = s.bells[i].source;
        const auto strike =
          .17f * at.gain.numerical_value_in (one) * std::min (1.f, 400.f * t) *
          std::exp (-3.3f * t) *
          (std::sin (phase) + .38f * std::sin (phase * 2.006f) +
           .22f * std::sin (phase * 3.98f) +
           .6f * std::exp (-50.f * t) * std::sin (phase * 6.72f));
        const auto pan = at.pan.numerical_value_in (one);
        bells[0] += strike * (1.f - pan);
        bells[1] += strike * (1.f + pan);
      }
      if (target.carol > proportion_t {} || s.carol > proportion_t {}) {
        follow (s.carol, target.carol, .09f * u::s);
        chime = christmas_waltz (m_carol) * s.carol.numerical_value_in (one);
        if (++m_carol == 32 * rate)
          m_carol = 0;
        if (target.carol == proportion_t {} &&
            s.carol < .0001f * proportion[one]) {
          s.carol = {};
          m_carol = 0;
        }
      }
      // Two strikes a fifth apart. Let the second ring out across
      // audio buffers, independently of the simulation's frame rate.
      if (m_chime < rate) {
        const auto age = m_chime++ * sample;
        const auto bell = [] (frequency_t pitch, seconds_t t) -> Sample {
          if (t < seconds_t {})
            return {};
          const auto phase = PI2 * (pitch * t).numerical_value_in (one);
          const auto x = seconds_value (t);
          return .13f * std::min (1.f, 180.f * x) * std::exp (-8.f * x) *
                 (std::sin (phase) + .24f * std::sin (2.01f * phase));
        };
        chime +=
          bell (660.f * u::Hz, age) + bell (990.f * u::Hz, age - .15f * u::s);
      }
      if (m_cork < rate) {
        const auto t = seconds_value (m_cork++ * sample);
        // A short falling pop followed by the much longer fizz.
        chime += .37f * std::exp (-31.f * t) *
                   std::sin (PI2 * (505.f * t - 1350.f * t * t)) +
                 noise () * (.23f * std::exp (-155.f * t) +
                             .068f * std::exp (-3.7f * t));
      }
      // Tsi-litt: a thin rising pickup, a gap, then a falling slur.
      Sample pied {};
      if (m_tsi_litt < rate / 4) {
        const auto age = m_tsi_litt++ * sample;
        const bool second = age >= .092f * u::s;
        const auto t =
          second ? (age - .092f * u::s) / (.135f * u::s) : age / (.064f * u::s);
        const auto x = scalar_value (t);
        if (x < 1.f) {
          const auto hz = second ? 6280.f - 2640.f * x : 4330.f + 1430.f * x;
          const auto phase = cycle (m_wagtail, hz * u::Hz);
          pied = .041f * std::sin (PI * x) *
                 (std::sin (phase) + .15f * std::sin (2 * phase));
        }
      }
      const auto move = [&] (Sound& sound, Sound goal, seconds_t tail) {
        follow (
          sound.gain, goal.gain, goal.gain > sound.gain ? .055f * u::s : tail);
        follow (sound.pan, goal.pan, .05f * u::s);
      };
      move (s.river, target.river, .22f * u::s);
      move (s.whistle, target.whistle, .04f * u::s);
      move (s.tea, target.tea, .012f * u::s);
      move (s.cher, target.cher, .016f * u::s);
      move (s.scold, target.scold, .009f * u::s);
      move (s.trumpet, target.trumpet, .09f * u::s);
      follow (s.pipe.gain,
              target.pipe.gain,
              target.pipe.gain > s.pipe.gain ? .009f * u::s : .021f * u::s);
      follow (s.pipe.pan, target.pipe.pan, .025f * u::s);
      if (target.pipe.gain > proportion_t {}) {
        follow (s.pipe_age, target.pipe_age, .012f * u::s);
        s.pipe_answer = target.pipe_answer;
      }
      follow (s.twitter.gain, target.twitter.gain, .008f * u::s);
      follow (s.twitter.pan, target.twitter.pan, .024f * u::s);
      move (s.quack, target.quack, .012f * u::s);
      move (s.rasp, target.rasp, .032f * u::s);
      move (s.spray, target.spray, .045f * u::s);
      follow (s.quack_pitch, target.quack_pitch, .012f * u::s);
      move (s.wings, target.wings, .045f * u::s);
      move (s.sandpiper, target.sandpiper, .035f * u::s);
      move (s.horn, target.horn, .37f * u::s);
      move (s.diesel, target.diesel, .16f * u::s);
      move (s.bike.pipe, target.bike.pipe, .13f * u::s);
      move (s.sizzle, target.sizzle, .12f * u::s);
      move (s.fire, target.fire, .29f * u::s);
      move (s.stones, target.stones, .12f * u::s);
      const auto fire =
        s.fire.gain > .0001f * proportion[one] ? m_fireside.fire () : Stereo {};
      const auto steam = m_fireside.steam (target.steam_age);
      move (s.wearer, target.wearer, .07f * u::s);
      const auto body = m_voice.sample (target.body) + m_soles.sample ();
      Sample bike {};
      if (s.bike.pipe.gain > .0001f * proportion[one]) {
        follow (s.bike.throttle, target.bike.throttle, .065f * u::s);
        follow (s.bike.speed, target.bike.speed, .125f * u::s);
        follow (s.bike.scrub, target.bike.scrub, .038f * u::s);
        bike = m_single.sample (s.bike);
      }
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
      const auto whistle = cycle (
        m_whistle,
        (1960.f + 490.f * s.whistle.gain.numerical_value_in (one)) * u::Hz);
      const auto trumpet = cycle (
        m_trumpet,
        (590.f + 86.f * s.trumpet.gain.numerical_value_in (one)) * u::Hz);
      const auto calls =
        .026f * std::sin (whistle + .2f * std::sin (2 * whistle));
      const auto brass =
        .045f * (std::sin (trumpet) + .66f * std::sin (3 * trumpet));
      // A hard consonant, a fast upsweep and a hooked, ringing vowel.
      auto kleep = 0.f;
      if (s.pipe.gain > .0001f * proportion[one]) {
        const auto x = seconds_value (s.pipe_age);
        const auto pitch = (1450.f + 990.f * smoothstep (0.f, .045f, x) -
                            580.f * smoothstep (.105f, .2f, x)) *
                           u::Hz;
        const auto a = cycle (m_pipe, pitch * (s.pipe_answer ? .91f : 1.f));
        kleep = .079f * (std::sin (a) + .34f * std::sin (2 * a) +
                         .11f * std::sin (3 * a));
      }
      // Shape the short sweeps at sample rate, independent of frame rate.
      auto twitter = 0.f;
      if (target.twitter.gain == proportion_t {} || target.vit != s.vit) {
        m_chirp = {};
        s.vit = target.vit;
      }
      if (target.twitter.gain > proportion_t {}) {
        constexpr int notes[] = { 2250, 2860, 2510, 0, 3180, 2760, 2420, 2610 };
        const auto beat = scalar_value (m_chirp / (.101f * u::s));
        const int n = int (beat);
        if (n < (s.vit ? 1 : 8)) {
          const auto t = beat - n;
          const auto arc = std::sin (PI * t);
          const auto hz = s.vit ? 2400.f + 1950.f * t - 820.f * t * t
                                : notes[n] + 720.f * arc - 520.f * t;
          if (notes[n]) {
            const auto tone = cycle (m_twitter, hz * u::Hz);
            twitter = .038f * arc * arc *
                      (std::sin (tone) + .21f * std::sin (2 * tone));
          }
        }
        m_chirp += sample;
      }
      // A reedy buzz through two nasal formants. The reply is breathier.
      const auto q = cycle (m_quack, s.quack_pitch);
      const auto rasp = cycle (m_rasp, 197.f * u::Hz);
      const auto quack = .047f * (std::sin (q) + 1.2f * std::sin (2 * q) +
                                  .9f * std::sin (3 * q + .65f * std::sin (q)) +
                                  .55f * std::sin (6 * q));
      // Two clear pitches with a bright overtone. The alarm is a train
      // of rasping, down-swept pulses rather than another pure whistle.
      const auto tea = cycle (m_tea, 3740.f * u::Hz);
      const auto cher = cycle (m_cher, 2630.f * u::Hz);
      const auto rattle = cycle (m_rattle, 34.f * u::Hz);
      const auto chatter =
        cycle (m_scold, (3430.f + 940.f * std::cos (rattle)) * u::Hz);
      const auto scold =
        .017f * (1.f + std::sin (rattle)) *
        std::sin (chatter + .86f * std::sin (2.f * chatter + rattle));
      // Three falling whistles, each starting lower. Keep the pitch
      // independent of distance as the bird crosses the stereo field.
      Sample piping {};
      if (target.sandpiper.gain > proportion_t {}) {
        constexpr auto spacing = .18f * u::s;
        if (m_piping < 3 * spacing) {
          const auto note = int (scalar_value (m_piping / spacing));
          const auto t = std::min (
            1.f, scalar_value ((m_piping - note * spacing) / (.128f * u::s)));
          const auto envelope = std::sin (PI * t);
          const auto pitch = (4080.f - 235.f * note - 940.f * t * t) * u::Hz;
          piping =
            .058f * envelope * envelope * std::sin (cycle (m_wee, pitch));
          m_piping += sample;
        }
      } else
        m_piping = {};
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
          level (s.whistle) * calls + level (s.trumpet) * brass +
          level (s.wagtail) * pied + level (s.pipe) * kleep +
          level (s.twitter) * twitter +
          level (s.quack) * quack * (1.f + .65f * ear.air) +
          level (s.rasp) * .034f * (std::sin (rasp) + 3.f * ear.air) +
          level (s.spray) * .4f * (ear.foam - ear.water) +
          level (s.tea) * .034f * (std::sin (tea) + .14f * std::sin (2 * tea)) +
          level (s.cher) * .039f *
            (std::sin (cher) + .21f * std::sin (2 * cher)) +
          level (s.scold) * scold + level (s.sandpiper) * piping +
          level (s.wings) * .28f * (ear.air - ear.bass) +
          bed * (wash + song * (i ? .54f : 1.f)) + level (s.horn) * horn +
          echo + level (s.diesel) * engine + level (s.bike.pipe) * bike +
          level (s.sizzle) * pan + level (s.fire) * fire[i] +
          level (s.stones) * steam[i];
        ear.submerged += .029f * (environment - ear.submerged);
        const auto bed_level = std::lerp (environment,
                                          .38f * ear.submerged,
                                          m_immersed.numerical_value_in (one));
        frame[i] = std::clamp (
          bed_level + level (s.wearer) * body + chime + bells[i], -1.f, 1.f);
      }
    }
    m_decks.mix (frames, s.decks, target);
    m_garden.mix (frames, s.yard, target.yard);
    m_watering.mix (frames, s.watering, target.watering);
    m_sauna.mix (frames, s.sauna, target.sauna);
  }

  bool Atmosphere::Bathhouse::Cue::start (seconds_t age, Sound source) {
    // Listen can run faster or slower than the device. Start once, only
    // on a fresh action. Loading an old save shouldn't replay the strike.
    const bool fresh = seen < seconds_t {} || age < seen;
    seen = age;
    if (!fresh || age < seconds_t {} || age > .24f * u::s ||
        source.gain <= proportion_t {})
      return false;
    tick = 0;
    return true;
  }

  template <typename T>
  static auto
  audio_slide (T& x, T y, platform::Audio::Stereo::value_type speed) {
    x += speed * (y - x);
    // Retire inaudible feedback before long quiet spells hit denormals.
    if constexpr (std::same_as<T, proportion_t>) {
      if (x < 1e-14f * proportion[one])
        x = {};
    } else if (std::abs (x) < 1e-14f)
      x = {};
    return x;
  }

  auto Atmosphere::Bathhouse::noise () -> Sample {
    return atmosphere_noise (seed);
  }

  auto Atmosphere::Bathhouse::contacts () -> Contacts {
    if (latch.tick < 0 && axe.tick < 0 && log.tick < 0 && tread.tick < 0)
      return {};
    // An impact excites a low wooden body and a short, harder rim.
    // A catch, falling split or log rubbing the iron makes later impacts.
    const auto wood = [&] (Timber& w,
                           frequency_t body,
                           frequency_t rim,
                           Sample strike,
                           Sample drag,
                           Sample decay) {
      if (++w.tick >= rate / 2)
        w.tick = -1;
      if (strike > 0) {
        w.speed += (.10f + .03f * noise ()) * strike;
        w.ring += (.042f + .017f * noise ()) * strike;
        w.click = .18f * strike;
        w.grain = .31f * strike;
      }
      const auto rub = w.grain + drag;
      const auto k = PI2 * scalar_value (body * u::s) / rate;
      const auto h = PI2 * scalar_value (rim * u::s) / rate;
      w.body += k * (1.f + rub) * w.speed;
      w.speed = .9974f * w.speed - k * w.body + .011f * rub * noise ();
      w.edge += h * w.ring;
      w.ring =
        decay * w.ring - h * w.edge + .33f * (1.f - decay) * rub * noise ();
      w.click = w.click > 1e-9f ? w.click * .99f : 0.f;
      w.grain *= .9989f;
      const auto hit = noise ();
      const auto scrape = noise ();
      return w.body + w.edge + w.click * hit +
             rub * (1.43f * box + .54f * (flame - box)) +
             drag * (.14f * scrape + .27f * dust);
    };

    constexpr auto at = [] (seconds_t t) {
      return int (seconds_value (t) * rate + .5f);
    };
    auto tap = 0.f, chop = 0.f, fuel = 0.f;
    if (latch.tick >= 0) {
      // A pair of clicks from the catch, then an uneven hinge creak.
      // On the return stroke the door closes against the jamb.
      const auto n = latch.tick;
      const auto travel = std::min (n, rate / 3) * (3.f / rate);
      const auto grip =
        std::sin (PI * travel) * std::clamp (.73f + 184.f * flare, 0.f, 1.42f);
      if (noise () > 1.f - 352.f * grip / rate)
        latch.ring += .023f * grip;
      const auto pitch =
        (opening ? 341.f + 182.f * travel : 482.f - 210.f * travel) +
        7400.f * flare;
      const auto twist = n == 0 ? .56f : n == at (.0425f * u::s) ? .41f : 0.f;
      const auto close = n == 0                   ? .18f
                         : n == at (.305f * u::s) ? .95f
                         : n == at (.331f * u::s) ? .45f
                                                  : 0.f;
      tap = wood (latch,
                  91.f * u::Hz,
                  pitch * u::Hz,
                  opening ? twist : close,
                  .036f * grip,
                  .9918f);
    }
    if (axe.tick >= 0) {
      const auto n = axe.tick;
      const auto rip = 1.f - smoothstep (320, 4200, n);
      if (noise () > 1.f - 210.f * rip / rate)
        axe.click = .122f * rip;
      const auto cut = n == 0                     ? 1.12f
                       : n == at (.0185f * u::s)  ? .56f
                       : n == at (.17458f * u::s) ? .42f
                                                  : 0.f;
      chop = wood (axe, 143.f * u::Hz, 732.f * u::Hz, cut, .144f * rip, .986f);
    }
    if (log.tick >= 0) {
      const auto n = log.tick;
      const auto land = n == 0                   ? .31f
                        : n == at (.072f * u::s) ? .46f
                        : n == at (.177f * u::s) ? .56f
                                                 : 0.f;
      fuel = wood (log,
                   181.f * u::Hz,
                   1365.f * u::Hz,
                   land,
                   .075f * (1.f - smoothstep (2100, 8600, n)),
                   .9984f);
    }
    auto boot = 0.f;
    if (tread.tick >= 0) {
      const auto n = tread.tick;
      const auto sole = n == 0 ? .29f : n == at (.037f * u::s) ? .14f : 0.f;
      boot = wood (tread,
                   timber_pitch,
                   443.f * u::Hz,
                   sole,
                   .019f * (1.f - smoothstep (270, 3810, n)),
                   .988f);
    }
    return { tap, chop, fuel, boot };
  }

  auto Atmosphere::Bathhouse::ladle () -> Ladle {
    // The stream hits first. Trapped bubbles rise in pitch as they
    // shrink. Hotter stones turn more of it into a swelling, noisy jet
    // that spreads out overhead and loses brightness as it dies away.
    if (water.tick < 0)
      return {};
    auto stones = 0.f;
    const auto t = water.tick++ * (1.f / rate);
    if (water.tick == 3 * rate)
      water.tick = -1;
    const auto stream =
      smoothstep (0, .04f, t) * (1.f - smoothstep (.21f, .54f, t));
    const auto rate_of_drops =
      108.f * stream + 18.f * (1.f - smoothstep (.31f, .92f, t));
    if (t == 0 || noise () > 1.f - rate_of_drops / rate) {
      auto& drop = drops[next++ % drops.size ()];
      drop.phase = {};
      const auto size = .5f + .5f * noise ();
      drop.pitch = (390.f + 1380.f * size * size) * u::Hz;
      drop.level =
        (.053f - .017f * size) * (1.f - .6f * steam) * (.72f + .28f * stream);
    }
    for (auto& d : drops) {
      if (d.level < 1e-5f)
        continue;
      d.phase += d.pitch * (PI2 / rate) * u::s * u::rad;
      if (d.phase > PI2 * u::rad)
        d.phase -= PI2 * u::rad;
      d.pitch *= 1.00019f;
      d.level *= .9978f;
      stones += d.level * std::sin (radians_value (d.phase));
    }
    audio_slide (foam, noise (), .57f);
    audio_slide (pour, foam, .16f);
    audio_slide (air, pour, .052f);
    audio_slide (surge, pour, .0014f);
    const auto jet =
      smoothstep (.038f, .23f, t) * (1.f - smoothstep (.24f, 1.11f, t));
    const auto tail = 1.f - smoothstep (.29f, 2.95f, t);
    const auto cloud = steam * smoothstep (.08f, .38f, t) * tail * tail;
    const auto pressure = std::clamp (1.f + 16.f * surge, .41f, 1.48f);
    stones +=
      stream * pressure * (.138f * (pour - air) + .023f * foam) +
      steam * jet * pressure * (.128f * (foam - pour) + .192f * (pour - air)) +
      cloud * (.075f * pour + .076f * air);
    return { stones, cloud };
  }

  void Atmosphere::Bathhouse::mix (std::span<Stereo> frames,
                                   SaunaSound& now,
                                   const SaunaSound& goal) {
    const bool idle = remaining == 0;
    if (water.start (goal.water_age, goal.stove)) {
      steam = goal.steam.numerical_value_in (one);
      remaining = 4 * rate;
    }
    const bool swung = latch.start (goal.door_age, goal.door);
    const bool split = axe.start (goal.split_age, goal.block);
    const bool loaded = log.start (goal.load_age, goal.stove);
    const auto foot = tread.start (goal.step_age, Sound { goal.room, {} });
    if (foot)
      timber_pitch = (121.f + 14.f * noise ()) * u::Hz;
    if (swung)
      opening = goal.opening;
    const bool nearby =
      goal.room > proportion_t {} ||
      (goal.stove.gain > proportion_t {} &&
       (goal.fire > proportion_t {} || goal.embers > proportion_t {}));
    if (swung || split || loaded || foot)
      remaining = std::max (remaining, std::size_t (rate));
    if (!nearby && !remaining)
      return;

    // After leaving, let any current cue and the room ring out. There
    // is no per-sample work in the rest of the world.
    if (!nearby)
      frames = frames.first (std::min (frames.size (), remaining));
    remaining -= std::min (frames.size (), remaining);
    if (nearby)
      remaining = std::max (remaining, std::size_t (rate));

    const auto stereo = [] (Sound sound) {
      const auto pan = .85f * sound.pan.numerical_value_in (one);
      const auto gain = sound.gain.numerical_value_in (one);
      return Stereo { gain * std::sqrt (1.f - pan),
                      gain * std::sqrt (1.f + pan) };
    };
    const auto firebox = stereo (goal.stove), hinge = stereo (goal.door);
    const auto stump = stereo (goal.block);
    if (idle) {
      stove = firebox;
      door = hinge;
      block = stump;
    }

    for (auto& frame : frames) {
      const auto room =
        audio_slide (now.room, goal.room, .0003f).numerical_value_in (one);
      const auto heat =
        audio_slide (now.heat, goal.heat, .00015f).numerical_value_in (one);
      const auto fire =
        audio_slide (now.fire, goal.fire, .0004f).numerical_value_in (one);
      const auto embers =
        audio_slide (now.embers, goal.embers, .0003f).numerical_value_in (one);

      // Pressure swells under the grate. Live resin gives sharp, sparse
      // snaps. A few quieter ticks outlast the flame in the spent coals.
      const auto wind = noise ();
      audio_slide (flare, wind, .000093f);
      audio_slide (flame, wind, .12f);
      audio_slide (box, flame, .017f);
      audio_slide (draft, box, .002f);
      const auto burn = std::clamp (1.f + 45.f * flare, .46f, 1.6f);
      // noise() is uniform on [-1, 1). Scale the threshold per second.
      const auto pops = fire * 2.95f + .84f * embers;
      if (noise () > 1.f - 2.f * pops * burn / rate) {
        const auto size = .5f + .5f * noise ();
        coal = (.068f * fire + .04f * embers) * (.18f + size * size);
        snap = 2.4f * coal;
      }
      if (noise () > 1.f - coal * 2800.f / rate)
        snap = 1.2f * coal * (.52f + .48f * noise ());
      snap = snap > 1e-6f ? snap * .987f : 0.f;
      coal = coal > 1e-6f ? coal * .99925f : 0.f;
      audio_slide (dust, noise (), .53f);
      audio_slide (chip, noise (), .2f);
      const auto firewood =
        fire * burn * (.246f * (box - draft) + .028f * (flame - box)) +
        .023f * embers * (flame - draft) + snap * (.50f * dust + 1.16f * chip) +
        coal * (.16f * (dust - chip) + .62f * (flame - box));

      const auto [tap, chop, fuel, boot] = contacts ();
      const auto [stones, cloud] = ladle ();

      // Soft soles against the treads, a cloth rustle on the same
      // noise stream. The stove loses its sharp attacks through CLT.
      const auto fabric =
        audio_slide (now.cloth, goal.cloth, .0008f).numerical_value_in (one);
      const auto screen = audio_slide (now.partition, goal.partition, .00023f)
                            .numerical_value_in (one);
      const auto wool = fabric *
                        (.033f * (flame - box) + .008f * (chip - dust)) *
                        std::clamp (1.f + 46.f * flare, .3f, 1.32f);
      const auto direct = firewood + fuel + stones;
      const auto muffled = audio_slide (baffle, direct, .041f);
      const auto stove_sound = std::lerp (direct, .42f * muffled, screen);

      // Short, unequal paths through the wood room. The cross-coupled,
      // damped returns are a rotation scaled below unity. Outside sounds
      // come through the wall as a much lower, softer wash.
      const auto tap_at = [&] (unsigned back, int ear) {
        return walls[(cursor - back) & (walls.size () - 1)][ear];
      };
      audio_slide (damp[0], tap_at (541, 0), .31f);
      audio_slide (damp[1], tap_at (797, 1), .31f);
      for (int i = 0; i < 2; ++i) {
        audio_slide (stove[i], firebox[i], .0009f);
        audio_slide (door[i], hinge[i], .0009f);
        audio_slide (block[i], stump[i], .0009f);
        audio_slide (breath[i], noise (), .011f);
        audio_slide (hiss[i], noise (), .34f);
        const auto dry =
          stove[i] * stove_sound + door[i] * tap + block[i] * chop +
          room * (boot + wool) +
          (1.f - screen) *
            (room * heat * .115f * breath[i] +
             cloud * (.072f * stove[i] + .063f * room) * hiss[i]);
        const auto reflection = .17f * tap_at (i ? 277 : 211, 1 - i) -
                                .11f * tap_at (373, i) +
                                .12f * tap_at (619, 1 - i) + .39f * damp[i];
        walls[cursor][i] = dry + .46f * (damp[1] + (i ? -damp[0] : damp[0]));
        const auto low = audio_slide (outside[i], frame[i], .055f);
        const auto exterior = std::lerp (frame[i], .29f * low, .96f * room);
        const auto mix = exterior + dry + (.22f + .78f * room) * reflection;
        // Smooth knee at .84 when actions coincide with a passing ferry.
        const auto peak = std::abs (mix);
        frame[i] =
          peak < .84f ? mix : std::copysign (1.f - .0256f / (peak - .68f), mix);
      }
      cursor = (cursor + 1) & (walls.size () - 1);
    }
  }
}
