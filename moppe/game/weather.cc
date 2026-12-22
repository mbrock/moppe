#include <moppe/game/weather.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    constexpr std::array<const char*, 7> names { "clear", "fair",    "overcast",
                                                 "mist",  "drizzle", "rain",
                                                 "storm" };

    std::uint64_t mix_bits (std::uint64_t x) {
      x += 0x9e3779b97f4a7c15ull;
      x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
      x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
      return x ^ (x >> 31);
    }

    using clock_hours_t = quantity<si::hour, double>;
    using roll_t = quantity<proportion[one], double>;
    using weight_t = quantity<blend_weight[one], double>;
    constexpr clock_hours_t weather_day = 24.0 * si::hour;

    // A number in [0, 1) for this seed, index, and question.
    roll_t roll (std::uint64_t seed, std::uint64_t index, std::uint64_t what) {
      return (double (mix_bits (seed ^ mix_bits (index * 8 + what)) >> 11) *
              0x1.0p-53) *
             proportion[one];
    }

    // How long a spell of each kind lasts, at least and at most.
    struct Span {
      clock_hours_t least, most;
    };
    Span span_of (SkyKind kind) {
      switch (kind) {
      case SkyKind::clear:
        return { 4.0 * si::hour, 10.0 * si::hour };
      case SkyKind::fair:
        return { 4.0 * si::hour, 9.0 * si::hour };
      case SkyKind::overcast:
        return { 3.0 * si::hour, 7.0 * si::hour };
      case SkyKind::mist:
        return { 3.0 * si::hour, 4.5 * si::hour };
      case SkyKind::drizzle:
        return { 3.0 * si::hour, 5.0 * si::hour };
      case SkyKind::rain:
        return { 3.0 * si::hour, 4.5 * si::hour };
      case SkyKind::storm:
        return { 3.0 * si::hour, 3.5 * si::hour };
      }
      return { 4.0 * si::hour, 8.0 * si::hour };
    }

    // How long the sky takes to turn into a spell of this kind.
    clock_hours_t change_hours (SkyKind kind) {
      switch (kind) {
      case SkyKind::storm:
        return 1.0 * si::hour;
      case SkyKind::mist:
        return 1.5 * si::hour;
      default:
        return 2.0 * si::hour;
      }
    }

    // What follows a spell, weighed by the hour the next begins at:
    // rain comes only out of an overcast, thunder mostly by night, and
    // mist mostly toward dawn after a clear night.
    SkyKind next_kind (SkyKind kind, clock_hours_t clock, roll_t dice) {
      const bool night = clock >= 19.0 * si::hour || clock < 4.0 * si::hour;
      const bool dawn = clock >= 2.0 * si::hour && clock < 7.5 * si::hour;
      std::array<weight_t, 7> weight {};
      auto set = [&] (SkyKind to, weight_t w) { weight[std::size_t (to)] = w; };
      constexpr auto bw = blend_weight[one];
      switch (kind) {
      case SkyKind::clear:
        set (SkyKind::clear, 3.0 * bw);
        set (SkyKind::fair, 5.0 * bw);
        set (SkyKind::mist, (dawn ? 4.0 : 0.0) * bw);
        break;
      case SkyKind::fair:
        set (SkyKind::clear, 4.0 * bw);
        set (SkyKind::fair, 2.5 * bw);
        set (SkyKind::overcast, 3.0 * bw);
        set (SkyKind::mist, (dawn ? 1.5 : 0.0) * bw);
        break;
      case SkyKind::overcast:
        set (SkyKind::fair, 4.0 * bw);
        set (SkyKind::overcast, 1.2 * bw);
        set (SkyKind::mist, (dawn ? 1.5 : 0.3) * bw);
        set (SkyKind::drizzle, 1.6 * bw);
        set (SkyKind::rain, (night ? 1.6 : 0.9) * bw);
        break;
      case SkyKind::mist:
        set (SkyKind::clear, 3.0 * bw);
        set (SkyKind::fair, 3.0 * bw);
        set (SkyKind::overcast, 1.0 * bw);
        set (SkyKind::drizzle, 0.5 * bw);
        break;
      case SkyKind::drizzle:
        set (SkyKind::overcast, 3.0 * bw);
        set (SkyKind::drizzle, 0.5 * bw);
        set (SkyKind::rain, 0.7 * bw);
        set (SkyKind::mist, 1.0 * bw);
        break;
      case SkyKind::rain:
        set (SkyKind::overcast, 3.0 * bw);
        set (SkyKind::drizzle, 1.0 * bw);
        set (SkyKind::storm, (night ? 4.0 : 0.4) * bw);
        break;
      case SkyKind::storm:
        // A storm clears the air.
        set (SkyKind::rain, 1.0 * bw);
        set (SkyKind::overcast, 1.5 * bw);
        set (SkyKind::fair, 2.0 * bw);
        break;
      }
      weight_t total = 0.0 * bw;
      for (weight_t w : weight)
        total += w;
      weight_t left = dice.numerical_value_in (one) * total;
      for (std::size_t i = 0; i < weight.size (); ++i) {
        left -= weight[i];
        if (left < 0.0 * bw && weight[i] > 0.0 * bw)
          return SkyKind (i);
      }
      return SkyKind::fair;
    }

    blend_weight_t smooth (proportion_t progress) {
      const proportion_t t =
        std::clamp (progress, 0.0f * proportion[one], 1.0f * proportion[one]);
      return (t * t * (3.0f * proportion[one] - 2.0f * t))
               .numerical_value_in (one) *
             blend_weight[one];
    }
  }

  const char* sky_kind_name (SkyKind kind) {
    const std::size_t idx = std::size_t (kind);
    return idx < names.size () ? names[idx] : "fair";
  }

  std::optional<SkyKind> sky_kind_named (std::string_view name) {
    for (std::size_t i = 0; i < names.size (); ++i)
      if (name == names[i])
        return SkyKind (i);
    return std::nullopt;
  }

  Weather weather_of (SkyKind kind) {
    constexpr auto cc = cloud_cover[one];
    constexpr auto sf = scale_factor[one];
    constexpr auto bw = blend_weight[one];
    constexpr auto pr = proportion[one];
    switch (kind) {
    case SkyKind::clear:
      return { .cloud_floor = 0.0f * cc, .cloud_ceiling = 0.3f * cc };
    case SkyKind::fair:
      return { .cloud_floor = 0.2f * cc, .cloud_ceiling = 0.72f * cc };
    case SkyKind::overcast:
      return { .cloud_floor = 0.82f * cc,
               .fog_density = 1.5f * sf,
               .fog_tint = { 0.72f, 0.75f, 0.78f },
               .fog_tint_amount = 0.5f * bw,
               .sunlight = 0.45f * sf,
               .skylight = 1.6f * sf,
               .wetness = 0.2f * pr };
    case SkyKind::mist:
      return { .cloud_floor = 0.35f * cc,
               .cloud_ceiling = 0.72f * cc,
               .fog_density = 1.55f * sf,
               .fog_tint = { 0.78f, 0.82f, 0.86f },
               .fog_tint_amount = 0.42f * bw,
               .sunlight = 0.78f * sf,
               .skylight = 1.45f * sf,
               .mist = 1.0f * pr,
               .wetness = 0.8f * pr };
    case SkyKind::drizzle:
      return { .cloud_floor = 0.94f * cc,
               .fog_density = 2.2f * sf,
               .fog_tint = { 0.64f, 0.68f, 0.70f },
               .fog_tint_amount = 0.85f * bw,
               .sunlight = 0.25f * sf,
               .skylight = 1.9f * sf,
               .mist = 0.6f * pr,
               .rain = 1.0f * sf,
               .wetness = 0.75f * pr };
    case SkyKind::rain:
      return { .cloud_floor = 0.97f * cc,
               .fog_density = 2.7f * sf,
               .fog_tint = { 0.55f, 0.59f, 0.62f },
               .fog_tint_amount = 0.9f * bw,
               .sunlight = 0.14f * sf,
               .skylight = 1.75f * sf,
               .mist = 0.5f * pr,
               .rain = 1.8f * sf,
               .wetness = 1.0f * pr };
    case SkyKind::storm:
      return { .cloud_floor = 1.0f * cc,
               .fog_density = 2.5f * sf,
               .fog_tint = { 0.34f, 0.37f, 0.42f },
               .fog_tint_amount = 0.95f * bw,
               .sunlight = 0.05f * sf,
               .skylight = 1.25f * sf,
               .mist = 0.3f * pr,
               .rain = 2.5f * sf,
               .lightning = 1.0f * pr,
               .wetness = 1.0f * pr };
    }
    return {};
  }

  Weather
  mix_weather (const Weather& a, const Weather& b, blend_weight_t weight) {
    if (!std::isfinite (weight.numerical_value_in (one)))
      weight = 0.0f * blend_weight[one];
    weight =
      std::clamp (weight, 0.0f * blend_weight[one], 1.0f * blend_weight[one]);
    auto lerp = [weight] (auto x, auto y) {
      return x + (y - x) * weight.numerical_value_in (one);
    };
    return {
      .cloud_floor = lerp (a.cloud_floor, b.cloud_floor),
      .cloud_ceiling = lerp (a.cloud_ceiling, b.cloud_ceiling),
      .fog_density = lerp (a.fog_density, b.fog_density),
      // A tint only matters as far as it is applied, so blend it
      // by how much each side applies.
      .fog_tint = mix_display (
        a.fog_tint_amount > 0.0f * blend_weight[one] ? a.fog_tint : b.fog_tint,
        b.fog_tint_amount > 0.0f * blend_weight[one] ? b.fog_tint : a.fog_tint,
        weight),
      .fog_tint_amount = lerp (a.fog_tint_amount, b.fog_tint_amount),
      .sunlight = lerp (a.sunlight, b.sunlight),
      .skylight = lerp (a.skylight, b.skylight),
      .mist = lerp (a.mist, b.mist),
      .rain = lerp (a.rain, b.rain),
      .lightning = lerp (a.lightning, b.lightning),
      .wetness = lerp (a.wetness, b.wetness)
    };
  }

  // The first spell is fair and lasts the first morning, which the
  // opening is authored under. The salt is chosen for the default world
  // (seed 123): a clear first night, rain the second evening, and mist
  // the dawn after.
  WeatherTimeline::WeatherTimeline (std::uint32_t seed)
      : m_seed (mix_bits (seed ^ 0x2u)),
        m_spells { { clock_time (0.0), SkyKind::fair },
                   { clock_time (12.5), SkyKind::fair } } {
    m_spells[1].kind =
      next_kind (SkyKind::fair, 12.5 * si::hour, roll (m_seed, 1, 0));
  }

  std::size_t WeatherTimeline::spell_at (clock_time_t hours) {
    if (!std::isfinite ((hours - first_midnight).numerical_value_in (si::hour)))
      hours = clock_time (0.0);
    // Cap absurd future horizons so a bogus timestamp never exhausts memory.
    hours = std::clamp (hours, clock_time (0.0), clock_time (24.0 * 36500.0));
    while (m_spells.back ().start <= hours) {
      const std::size_t i = m_spells.size () - 1;
      const Spell& last = m_spells.back ();
      const Span span = span_of (last.kind);
      const clock_time_t start =
        last.start + span.least +
        (span.most - span.least) * roll (m_seed, i, 1).numerical_value_in (one);
      m_spells.push_back (
        { start,
          next_kind (last.kind,
                     fmod (start - first_midnight, weather_day),
                     roll (m_seed, i + 1, 0)) });
    }
    const auto after = std::upper_bound (
      m_spells.begin (),
      m_spells.end (),
      hours,
      [] (clock_time_t h, const Spell& s) { return h < s.start; });
    return after == m_spells.begin ()
             ? 0u
             : std::size_t (after - m_spells.begin ()) - 1u;
  }

  SkyKind WeatherTimeline::kind_at (clock_time_t hours) {
    return m_spells[spell_at (hours)].kind;
  }

  Weather WeatherTimeline::at (clock_time_t hours) {
    const std::size_t i = spell_at (hours);
    const Spell& now = m_spells[i];
    const Weather to = weather_of (now.kind);
    if (i == 0)
      return to;
    const clock_time_t clamped =
      std::isfinite ((hours - first_midnight).numerical_value_in (si::hour))
        ? std::max (hours, clock_time (0.0))
        : clock_time (0.0);
    const blend_weight_t t =
      smooth (float (((clamped - now.start) / change_hours (now.kind))
                       .numerical_value_in (one)) *
              proportion[one]);
    Weather sky = mix_weather (weather_of (m_spells[i - 1].kind), to, t);
    // Puddles halve every two hours once the rain that filled them is over.
    // A day later even a storm's are gone, so a few spells back is enough.
    constexpr clock_hours_t halving = 2.0 * si::hour;
    for (std::size_t back = 1; back <= std::min<std::size_t> (i, 6); ++back) {
      const std::size_t past = i - back;
      const proportion_t left =
        float (std::exp2 (-((clamped - m_spells[past + 1].start) / halving)
                             .numerical_value_in (one))) *
        proportion[one];
      sky.wetness =
        std::max (sky.wetness,
                  quantity_cast<proportion> (
                    left * weather_of (m_spells[past].kind).wetness));
    }
    return sky;
  }

  proportion_t lightning_flash (proportion_t lightning, play_time_t now) {
    if (!std::isfinite (lightning.numerical_value_in (one)) ||
        lightning <= 0.01f * proportion[one])
      return 0.0f * proportion[one];
    const duration_t elapsed = now - play_began;
    if (!std::isfinite (elapsed.numerical_value_in (si::second)))
      return 0.0f * proportion[one];
    // At most one strike in each second and a half, more of them the
    // fiercer the storm: some one every nine seconds at its height.
    constexpr duration_t slot_seconds = 1.5 * si::second;
    const std::int64_t slot = static_cast<std::int64_t> (
      std::floor ((elapsed / slot_seconds).numerical_value_in (one)));
    const std::uint64_t index = static_cast<std::uint64_t> (slot);
    constexpr std::uint64_t seed = 0x7b0a5e11ull;
    if (roll (seed, index, 0) >
        0.16 * double (lightning.numerical_value_in (one)) * proportion[one])
      return 0.0f * proportion[one];
    const duration_t since =
      elapsed -
      (static_cast<double> (slot) * slot_seconds +
       0.6 * si::second * roll (seed, index, 1).numerical_value_in (one));
    if (since < 0.0 * si::second)
      return 0.0f * proportion[one];
    // A stroke flickers: a first flash and a return or two after it.
    const roll_t strength =
      (0.3 + 0.7 * roll (seed, index, 2).numerical_value_in (one)) *
      proportion[one];
    const std::array<duration_t, 3> at {
      0.0 * si::second,
      (0.06 + 0.06 * roll (seed, index, 3).numerical_value_in (one)) *
        si::second,
      (0.2 + 0.15 * roll (seed, index, 4).numerical_value_in (one)) *
        si::second,
    };
    const std::array<roll_t, 3> bright {
      1.0 * proportion[one],
      0.55 * proportion[one],
      (roll (seed, index, 5) > 0.45 * proportion[one] ? 0.8 : 0.0) *
        proportion[one],
    };
    constexpr auto decay_rate = 16.0 / si::second;
    roll_t flash = 0.0 * proportion[one];
    for (std::size_t k = 0; k < at.size (); ++k)
      if (since >= at[k])
        flash +=
          bright[k] *
          std::exp (-((since - at[k]) * decay_rate).numerical_value_in (one));
    return float (std::min (1.0,
                            strength.numerical_value_in (one) *
                              flash.numerical_value_in (one))) *
           proportion[one];
  }
}
