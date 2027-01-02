#include <moppe/environment.hh>
#include <moppe/game/sky_clock.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/shared/play_season.hh>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string_view>

namespace moppe::game {
  namespace {
    hours_t first_light (GameDate date) {
      // Follow the shortening autumn morning from September to November.
      // At midwinter the sun barely clears the trees even at noon.
      switch (date.season ()) {
      case Season::Spring:
        return 9.f * si::hour;
      case Season::Summer:
        return 7.f * si::hour;
      case Season::Autumn:
        return 7.f * si::hour + (date.index - 180) * .05f * si::hour;
      case Season::Winter:
        return 11.5f * si::hour;
      }
    }

    std::optional<SkyKind> seasonal_sky (Season season) {
      if (season == Season::Summer || season == Season::Winter)
        return SkyKind::clear;
      return std::nullopt;
    }

    SkyClock::Day plan_day () {
      SkyClock::Day day;
      const char* minutes = moppe::environment ("MOPPE_DAY");
      const char* hour = moppe::environment ("MOPPE_CLOCK");
      if (hour) {
        const hours_t parsed = static_cast<float> (::atof (hour)) * si::hour;
        if (std::isfinite (parsed.numerical_value_in (si::hour)))
          day.first_hour =
            std::clamp (parsed, 0.0f * si::hour, 24.0f * si::hour);
      }
      const quantity<si::minute, float> length =
        (minutes ? (float)::atof (minutes) : 48.0f) * si::minute;
      if (std::isfinite (length.numerical_value_in (si::minute)) &&
          length > 0.0f * si::minute)
        day.pace = 24.0 / (60.0 * length.numerical_value_in (si::minute)) *
                   (si::hour / si::second);
      day.turning = day.pace > day_pace_t {} || day.first_hour.has_value ();
      return day;
    }
  }

  SkyClock::SkyClock (proportion_t sun_height)
      : m_sun_height (sun_height), m_start_date (play_date ()),
        m_day (plan_day ()) {
    if (const char* date = moppe::environment ("MOPPE_RIGA_DATE")) {
      if (auto local = Almanac::riga (date)) {
        m_almanac = *local;
        if (!m_day.first_hour)
          m_day.first_hour = 12.f * si::hour;
        m_day.turning = true;
        std::cerr << "moppe: Riga sunlight from " << date << " local time\n";
      } else {
        std::cerr << "moppe: invalid MOPPE_RIGA_DATE, expected YYYY-MM-DD"
                     " (using seasonal sunlight)\n";
      }
    }
    m_sky = m_almanac.held (m_sun_height);
    if (const char* name = moppe::environment ("MOPPE_WEATHER");
        name && std::string_view (name) != "changing") {
      m_held_sky = sky_kind_named (name);
      if (!m_held_sky)
        std::cerr << "moppe: weather: no kind named " << name
                  << "; the weather changes" << std::endl;
    }
    m_seasonal_weather = !moppe::environment ("MOPPE_WEATHER");
    // After the rain: puddles under whatever sky is held.
    if (const char* wet = moppe::environment ("MOPPE_WETNESS"))
      m_wetness_override =
        std::clamp (std::strtof (wet, nullptr), 0.0f, 1.0f) * proportion[one];
  }

  void SkyClock::begin (GameLogicState& logic, std::uint32_t seed) {
    m_start_date = play_date ();
    m_weather_timeline.emplace (seed);
    m_logged_sky.reset ();
    const auto start =
      m_day.turning ? m_day.first_hour.value_or (first_light (m_start_date))
                    : m_almanac.clock_for_sun_height (m_sun_height);
    logic.m_day_hours = clock_time (start.numerical_value_in (si::hour));
    read_sky (logic);
    if (m_day.turning)
      std::cerr << "moppe: the day begins at "
                << m_sky.clock.numerical_value_in (si::hour) << " h and takes "
                << (m_day.pace > day_pace_t {}
                      ? 24.0 / (60.0 * m_day.pace.numerical_value_in (
                                         si::hour / si::second))
                      : 0.0)
                << " minutes" << std::endl;
  }

  GameDate SkyClock::date_at (clock_time_t at) const {
    if (summer_outing)
      return GameDate::from_month_day (7, 15);
    return m_start_date.after (
      int (std::floor (hours_since_midnight (at) / 24.)));
  }

  void SkyClock::next_season (const GameLogicState& logic) {
    const auto today = date_at (logic.m_day_hours);
    m_start_date = m_start_date.after (90 - today.index % 90);
  }

  void SkyClock::update (GameLogicState& logic, seconds_t total_time) {
    read_sky (logic);
    const seconds_t safe_time =
      std::isfinite (seconds_value (total_time)) ? total_time : 0.0f * u::s;
    // The phase of a slow drift of the clouds, at `rate` a second.
    const auto phase = [safe_time] (per_second_t rate) {
      return (safe_time * rate).numerical_value_in (one);
    };
    cloud_cover_t cloudiness =
      (std::sin (phase (0.0003f / si::second)) * 0.4f + 0.5f +
       0.3f * std::pow (std::sin (phase (0.0008f / si::second)), 2.0f) +
       std::sin (phase (0.02f / si::second)) * 0.05f) *
      cloud_cover[one];
    Weather weather = read_weather (logic);
    // Sun on wet ground after the thaw, warm haze over summer meadows.
    // Let both burn off by noon, without changing directed skies.
    if (m_seasonal_weather && m_day.turning && !m_day.first_hour &&
        m_sky.day == 0) {
      const auto morning = band (12.f * u::h, 9.f * u::h, m_sky.clock);
      const auto season = date_at (logic.m_day_hours).season ();
      if (season == Season::Spring)
        weather.wetness = std::max (weather.wetness, .55f * morning);
      if (season == Season::Summer)
        weather.mist = .22f * morning;
    }
    cloudiness =
      std::clamp (cloudiness, weather.cloud_floor, weather.cloud_ceiling);
    if (m_clouds_override)
      cloudiness = *m_clouds_override;
    logic.m_cloudiness = cloudiness;

    // Open skies let the ground cool overnight. Use the rising sun rather
    // than a fixed hour so dew and valley fog follow the moving sunrise.
    if (m_day.turning &&
        date_at (logic.m_day_hours).season () != Season::Winter) {
      const auto sun = direction_value (m_sky.sun);
      const auto cooling =
        smoothstep (0.f, .4f, sun[0]) *
        (1.f - smoothstep (.3f, .85f, cloudiness.numerical_value_in (one)));
      const proportion_t dew = .26f * cooling *
                               (1.f - smoothstep (.02f, .30f, sun[1])) *
                               proportion[one];
      weather.wetness = std::max (weather.wetness, dew);
      // The valleys clear before the ground dries. Recent rain leaves
      // enough water for a thicker bank of mist.
      const auto dawn = smoothstep (-.22f, -.04f, sun[1]) *
                        (1.f - smoothstep (.01f, .16f, sun[1]));
      weather.mist = std::max (weather.mist, cooling * dawn * weather.wetness);
    }
    if (m_mist_override)
      weather.mist = *m_mist_override;
    if (m_rain_override)
      weather.rain = *m_rain_override;
    if (m_wetness_override)
      weather.wetness = *m_wetness_override;
    logic.m_weather = weather;

    // Fog stays mostly sky-blue. Directional warmth is added in the
    // shaders only when looking toward the sun.
    logic.m_sun_above_horizon =
      std::max (0.f, direction_value (m_sky.sun)[1]) * proportion[one];
    // By night the haze keeps the sky's own dark blue, and an overcast
    // greys only as far as there is light to grey it.
    const scale_factor_t lit =
      (0.12f + 0.88f * m_sky.daylight.numerical_value_in (one)) *
      scale_factor[one];
    logic.m_fog = mix_display (
      mix_display (m_sky.horizon,
                   scale_display (DisplayColor (0.90f, 0.94f, 1.0f), lit),
                   0.18f * blend_weight[one]),
      scale_display (weather.fog_tint, lit),
      weather.fog_tint_amount);
  }

  std::optional<SkyKind> SkyClock::forecast (clock_time_t at) const {
    const auto held =
      m_seasonal_weather ? seasonal_sky (date_at (at).season ()) : m_held_sky;
    if (held || !m_day.turning || !m_weather_timeline)
      return held;
    return m_weather_timeline->kind_at (at);
  }

  Weather SkyClock::read_weather (const GameLogicState& logic) {
    if (m_held_sky)
      return weather_of (*m_held_sky);
    if (!m_day.turning || !m_weather_timeline)
      return {};
    const SkyKind kind = m_weather_timeline->kind_at (logic.m_day_hours);
    if (kind != m_logged_sky) {
      m_logged_sky = kind;
      std::cerr << "moppe: weather: " << sky_kind_name (kind) << " from "
                << std::fmod (hours_since_midnight (logic.m_day_hours), 24.0)
                << " h" << std::endl;
    }
    return m_weather_timeline->at (logic.m_day_hours);
  }

  void
  SkyClock::set_clock_hour (GameLogicState& logic, hours_t hour, bool freeze) {
    if (!std::isfinite (hour.numerical_value_in (si::hour)))
      return;
    logic.m_day_hours = clock_time (hour.numerical_value_in (si::hour));
    m_day.turning = true;
    if (freeze)
      m_day.pace = day_pace_t {};
    else if (m_day.pace <= day_pace_t {})
      m_day.pace = m_running_pace > day_pace_t {}
                     ? m_running_pace
                     : (24.0 / (60.0 * 48.0)) * (si::hour / si::second);
    read_sky (logic);
  }

  void SkyClock::set_weather_override (std::optional<SkyKind> kind) {
    m_seasonal_weather = false;
    m_flurries = false;
    m_held_sky = kind;
  }

  void SkyClock::set_atmosphere_override (std::optional<proportion_t> mist,
                                          std::optional<cloud_cover_t> clouds,
                                          std::optional<scale_factor_t> rain,
                                          std::optional<proportion_t> wetness) {
    m_mist_override = mist;
    m_clouds_override = clouds;
    m_rain_override = rain;
    m_wetness_override = wetness;
  }

  void SkyClock::read_sky (const GameLogicState& logic) {
    const auto date = date_at (logic.m_day_hours);
    if (m_seasonal_weather) {
      m_flurries = date.season () == Season::Winter;
      m_held_sky = seasonal_sky (date.season ());
    }
    m_sky = m_day.turning ? m_almanac.at (logic.m_day_hours, date)
                          : m_almanac.held (m_sun_height);
    // The yard can be entirely under the canopy. Fill the shade from
    // the open sky and, in winter, from the snow. Keep the sun low and
    // let the ordinary light take over in the afternoon.
    if (m_seasonal_weather && m_day.turning && !m_day.first_hour &&
        m_sky.day == 0) {
      const auto fill = m_flurries ? DisplayColor (.94f, .96f, 1.f)
                                   : DisplayColor (.65f, .69f, .76f);
      const auto morning = band (16.f * u::h, 13.f * u::h, m_sky.clock);
      const auto weight = portion (m_sky.daylight, morning);
      m_sky.ambient =
        mix_display (m_sky.ambient,
                     fill,
                     weight.numerical_value_in (one) * blend_weight[one]);
    }
  }
}
