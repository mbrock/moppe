#include <moppe/game/sky_clock.hh>
#include <moppe/game/weather.hh>
#include <moppe/shared/play_season.hh>

#include <tests/test.hh>

#include <cmath>

using namespace moppe;
using namespace moppe::game;

namespace {
  bool weather_is_wet (SkyKind kind) {
    return kind == SkyKind::drizzle || kind == SkyKind::rain ||
           kind == SkyKind::storm;
  }
}

MOPPE_TEST (the_weather_turns_gradually_and_rains_now_and_then) {
  for (std::uint32_t seed : { 123u, 7u, 4096u }) {
    WeatherTimeline timeline (seed);
    // The opening is authored under the first morning's fair sky.
    MOPPE_CHECK (timeline.kind_at (clock_time (9.25)) == SkyKind::fair);
    double wet = 0.0, storm = 0.0, night_storm = 0.0, hours = 0.0;
    Weather before = timeline.at (clock_time (0.0));
    constexpr double step = 0.05;
    for (double h = step; h < 24.0 * 200.0; h += step) {
      const Weather now = timeline.at (clock_time (h));
      // No kind of sky comes on all at once.
      MOPPE_CHECK (abs (now.rain - before.rain) < 0.15f * scale_factor[one]);
      MOPPE_CHECK (abs (now.mist - before.mist) < 0.1f * proportion[one]);
      // The ground is wet while it rains, and dries slowly afterwards.
      MOPPE_CHECK (abs (now.wetness - before.wetness) < 0.1f * proportion[one]);
      MOPPE_CHECK (now.wetness >= 0.0f * proportion[one] &&
                   now.wetness <= 1.0f * proportion[one]);
      MOPPE_CHECK (now.rain < 1.0f * scale_factor[one] ||
                   now.wetness > 0.5f * proportion[one]);
      if (before.wetness > 0.2f * proportion[one])
        MOPPE_CHECK (now.wetness > 0.85f * before.wetness);
      MOPPE_CHECK (abs (now.sunlight - before.sunlight) <
                   0.05f * scale_factor[one]);
      before = now;
      const SkyKind kind = timeline.kind_at (clock_time (h));
      const double clock = std::fmod (h, 24.0);
      hours += step;
      wet += weather_is_wet (kind) ? step : 0.0;
      if (kind == SkyKind::storm) {
        storm += step;
        night_storm += clock >= 19.0 || clock < 5.0 ? step : 0.0;
      }
    }
    MOPPE_CHECK (wet / hours > 0.03 && wet / hours < 0.2);
    MOPPE_CHECK (storm > 0.0 && night_storm / storm > 0.5);
  }
  // The spells follow from the seed alone, however they are asked for.
  WeatherTimeline forward (123), backward (123);
  MOPPE_CHECK (backward.at (clock_time (24.0 * 30.0)).rain >=
               0.0f * scale_factor[one]);
  for (double h = 0.0; h < 24.0 * 30.0; h += 1.7)
    MOPPE_CHECK (forward.at (clock_time (h)).cloud_floor ==
                 backward.at (clock_time (h)).cloud_floor);
}

MOPPE_TEST (the_first_walk_stays_sunlit_even_near_the_solstice) {
  GameLogicState logic;
  SkyClock sky (.62f * proportion[one]);
  for (int index : { 0, 90, 180, 240, 269, 270, 293, 359 }) {
    const auto saved = active_date ().exchange (GameDate { index });
    sky.begin (logic, 123);
    active_date () = saved;
    for (int minute = 0; minute <= 3; ++minute) {
      sky.update (logic, minute * 60.f * u::s);
      MOPPE_CHECK (logic.m_sun_above_horizon > .05f * proportion[one]);
      MOPPE_CHECK (logic.m_weather.rain == scale_factor_t {});
      logic.m_day_hours += 60. * si::second * sky.day ().pace;
    }
  }
}

MOPPE_TEST (station_forecast_uses_world_hours_and_respects_held_skies) {
  GameLogicState logic;
  SkyClock sky (.62f * proportion[one]);
  sky.begin (logic, 123);
  sky.set_clock_hour (logic, 23.5f * u::h, false);
  sky.set_weather_override (std::nullopt);
  WeatherTimeline expected (123);
  for (clock_time_t at = logic.m_day_hours; at <= clock_time (29.5);
       at += 2.0 * u::h)
    MOPPE_CHECK (sky.forecast (at) == expected.kind_at (at));
  sky.set_weather_override (SkyKind::storm);
  MOPPE_CHECK (sky.forecast (clock_time (29.5)) == SkyKind::storm);
  MOPPE_CHECK (logic.m_day_hours == clock_time (23.5));
  MOPPE_CHECK (sky.sky ().clock == 23.5f * u::h);
}

MOPPE_TEST (summer_dawn_mist_clears_before_the_dew_dries) {
  GameLogicState logic;
  SkyClock sky (.62f * proportion[one]);
  sky.begin (logic, 123);
  sky.set_clock_hour (logic, 0.f * u::h, true);
  for (int i = 0; i < 4; ++i) {
    sky.next_season (logic);
    if (sky.date_at (logic.m_day_hours).season () == Season::Summer)
      break;
  }
  sky.set_weather_override (SkyKind::clear);
  const auto june24 = [&] (hours_t hour) {
    sky.set_clock_hour (logic, 23.f * 24.f * u::h + hour, true);
    sky.update (logic, seconds_t {});
    return logic.m_weather;
  };
  const auto dawn = june24 (2.7f * u::h);
  MOPPE_CHECK (dawn.mist > .2f * proportion[one]);
  MOPPE_CHECK (dawn.wetness > .2f * proportion[one]);
  const auto morning = june24 (4.8f * u::h);
  MOPPE_CHECK (morning.mist == proportion_t {});
  MOPPE_CHECK (morning.wetness > proportion_t {});
  MOPPE_CHECK (june24 (12.f * u::h).wetness == proportion_t {});
  MOPPE_CHECK (june24 (21.3f * u::h).mist == proportion_t {});
}

MOPPE_TEST (lightning_strikes_only_in_a_storm) {
  float calm = 0.0f, storm = 0.0f;
  for (double t = 0.0; t < 120.0; t += 1.0 / 60.0) {
    calm = std::max (calm,
                     lightning_flash (0.0f * proportion[one], play_time (t))
                       .numerical_value_in (one));
    storm = std::max (storm,
                      lightning_flash (1.0f * proportion[one], play_time (t))
                        .numerical_value_in (one));
  }
  MOPPE_CHECK (calm == 0.0f);
  MOPPE_CHECK (storm > 0.5f);

  // Non-finite inputs and out-of-range sky kinds fail closed without UB/OOM.
  WeatherTimeline timeline (123);
  const Weather nan_w =
    timeline.at (clock_time (std::numeric_limits<double>::quiet_NaN ()));
  const Weather inf_w =
    timeline.at (clock_time (std::numeric_limits<double>::infinity ()));
  MOPPE_CHECK (std::isfinite (nan_w.rain.numerical_value_in (one)));
  MOPPE_CHECK (std::isfinite (inf_w.rain.numerical_value_in (one)));
  MOPPE_CHECK (std::string_view (sky_kind_name (static_cast<SkyKind> (99))) ==
               "fair");
  MOPPE_CHECK (
    lightning_flash (std::numeric_limits<float>::quiet_NaN () * proportion[one],
                     play_time (1.0)) == 0.0f * proportion[one]);
  MOPPE_CHECK (
    lightning_flash (1.0f * proportion[one],
                     play_time (std::numeric_limits<double>::quiet_NaN ())) ==
    0.0f * proportion[one]);
}
