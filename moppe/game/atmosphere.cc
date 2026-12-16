#include <moppe/game/atmosphere.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>
#include <concepts>

namespace moppe::game {
  static auto atmosphere_noise (std::uint32_t& seed) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (seed >> 8) * 0x1p-23f - 1.f;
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
