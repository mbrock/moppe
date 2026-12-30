#include <moppe/shared/daylight.hh>

#include <tests/test.hh>

#include <cmath>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (riga_dates_follow_the_gregorian_calendar) {
  for (auto date : { "",
                     "0000-01-01",
                     "2024-06-00",
                     "2024-13-01",
                     "2024-02-30",
                     "2026-02-29",
                     "2024-2-29",
                     "20O6-09-10",
                     "2024/03/01",
                     "2026-04-04Z",
                     "2026-04-1x" })
    MOPPE_CHECK (!Almanac::riga (date));
  const auto leap = Almanac::riga ("2024-02-29");
  const auto march = Almanac::riga ("2024-03-01");
  MOPPE_CHECK (leap && march);
  const auto next = leap->at (clock_time (36));
  MOPPE_CHECK (next.day == 1);
  MOPPE_CHECK_NEAR (dot (direction_value (next.sun),
                         direction_value (march->at (clock_time (12)).sun)),
                    1.f,
                    1.e-6f);
}

MOPPE_TEST (riga_sun_casts_a_northward_shadow_at_local_solar_noon) {
  const auto june = Almanac::riga ("2026-06-21");
  const auto december = Almanac::riga ("2026-12-21");
  MOPPE_CHECK (june && december);
  const auto summer = june->at (clock_time (13.42));
  const auto winter = december->at (clock_time (12.36));
  for (const auto& sky : { summer, winter }) {
    const auto sun = direction_value (sky.sun);
    MOPPE_CHECK_NEAR (sun[0], 0.f, .005f);
    MOPPE_CHECK (sun[2] > .54f);
    MOPPE_CHECK_NEAR (dot (sun, direction_value (sky.light)), 1.f, 1.e-5f);
  }
  // 56.5 and 9.6 degrees above the horizon.
  MOPPE_CHECK_NEAR (direction_value (summer.sun)[1], .834f, .003f);
  MOPPE_CHECK_NEAR (direction_value (winter.sun)[1], .167f, .003f);
  MOPPE_CHECK (direction_value (june->at (clock_time (9)).sun)[0] > .6f);
  MOPPE_CHECK (direction_value (june->at (clock_time (18)).sun)[0] < -.6f);
  MOPPE_CHECK (direction_value (june->at (clock_time (21)).sun)[1] > .04f);
  MOPPE_CHECK (direction_value (december->at (clock_time (17)).sun)[1] < 0.f);
}

MOPPE_TEST (riga_solar_noon_moves_with_the_latvian_clock) {
  // At 13:00 local time the sun is west of south during standard time
  // and east of south in summer. The March/October switch is on Sunday.
  const auto east = [] (const char* start, double hour) {
    return direction_value (
      Almanac::riga (start)->at (clock_time (hour)).sun)[0];
  };
  MOPPE_CHECK (east ("2026-03-28", 13) < -.08f);
  MOPPE_CHECK (east ("2026-03-28", 37) > .10f);
  MOPPE_CHECK (east ("2026-10-24", 13) > .015f);
  MOPPE_CHECK (east ("2026-10-24", 37) < -.17f);
}

MOPPE_TEST (christmas_eve_has_the_latest_sunrise_and_earliest_sunset) {
  const Almanac sky;
  const auto crossing = [&] (GameDate date, bool morning) {
    clock_time_t low = clock_time (morning ? 0 : 12);
    clock_time_t high = low + 12.0 * u::h;
    for (int i = 0; i < 20; ++i) {
      const clock_time_t hour = low + (high - low) / 2;
      const auto sun = sky.at (hour, date).sun;
      if ((direction_value (sun)[1] > 0) == morning)
        high = hour;
      else
        low = hour;
    }
    return high;
  };
  const auto eve = GameDate::from_month_day (12, 24);
  const auto dawn = crossing (eve, true), dusk = crossing (eve, false);
  MOPPE_CHECK (dawn > clock_time (8) && dusk < clock_time (16));
  for (int day = 1; day < 360; ++day) {
    MOPPE_CHECK (crossing (eve.after (day), true) < dawn);
    MOPPE_CHECK (crossing (eve.after (day), false) > dusk);
  }
  const auto june = GameDate::from_month_day (6, 24);
  MOPPE_CHECK (crossing (june, true) < clock_time (4));
  MOPPE_CHECK (crossing (june, false) > clock_time (20));
}

MOPPE_TEST (the_full_moon_climbs_higher_in_winter) {
  const Almanac sky;
  // Five days after the opening waxing gibbous, near midnight.
  const auto winter =
    sky.at (clock_time (120), GameDate::from_month_day (12, 24));
  const auto summer =
    sky.at (clock_time (120), GameDate::from_month_day (6, 24));
  MOPPE_CHECK (winter.moon_phase > .99f * proportion[one]);
  MOPPE_CHECK (summer.moon_phase > .99f * proportion[one]);
  MOPPE_CHECK (direction_value (winter.moon)[1] > .75f);
  MOPPE_CHECK (direction_value (summer.moon)[1] < .2f);
}

MOPPE_TEST (the_day_passes_through_the_authored_sun) {
  // The sun the game was always lit by is this latitude's equinox sun at
  // a quarter past nine.
  const Almanac almanac;
  const float clock = almanac.clock_for_sun_height (0.62f * proportion[one])
                        .numerical_value_in (si::hour);
  MOPPE_CHECK_NEAR (clock, 9.2f, 0.1f);
  const SkyReading sky = almanac.at (clock_time (clock));
  const Vec3 authored =
    direction_value (authored_sun_direction (0.62f * proportion[one]));
  for (int axis = 0; axis < 3; ++axis)
    MOPPE_CHECK_NEAR (direction_value (sky.sun)[axis], authored[axis], 2e-4f);
  MOPPE_CHECK_NEAR (sky.sun_height.numerical_value_in (one), 0.62f, 1e-3f);
  // By day the sun is the key light, at its authored strength.
  MOPPE_CHECK_NEAR (
    dot (direction_value (sky.light), direction_value (sky.sun)), 1.0f, 1e-5f);
  MOPPE_CHECK_NEAR (sky.daylight.numerical_value_in (one), 1.0f, 1e-5f);
  MOPPE_CHECK (sky.moonlight == 0.0f * proportion[one]);
  const SkyReading held = almanac.held (0.62f * proportion[one]);
  MOPPE_CHECK_NEAR (held.light_diffuse.red, sky.light_diffuse.red, 1e-4f);
  MOPPE_CHECK_NEAR (held.ambient.blue, sky.ambient.blue, 1e-4f);
}

MOPPE_TEST (the_sun_rises_in_the_east_and_sets_in_the_west) {
  const Almanac almanac;
  // East is +X and south +Z: an equinox sun rises due east at six,
  // stands in the south at noon, and sets due west at eighteen.
  const SkyReading dawn = almanac.at (clock_time (6.0));
  MOPPE_CHECK_NEAR (direction_value (dawn.sun)[0], 1.0f, 1e-4f);
  MOPPE_CHECK_NEAR (direction_value (dawn.sun)[1], 0.0f, 1e-4f);
  const SkyReading noon = almanac.at (clock_time (12.0));
  MOPPE_CHECK_NEAR (direction_value (noon.sun)[0], 0.0f, 1e-4f);
  MOPPE_CHECK (direction_value (noon.sun)[2] > 0.8f);
  MOPPE_CHECK_NEAR (direction_value (noon.sun)[1],
                    std::cos (radians_value (almanac.latitude ())),
                    1e-4f);
  const SkyReading dusk = almanac.at (clock_time (18.0));
  MOPPE_CHECK_NEAR (direction_value (dusk.sun)[0], -1.0f, 1e-4f);
  // The pole stands in the north at the latitude's height, and the days
  // repeat.
  MOPPE_CHECK (direction_value (noon.pole)[2] < 0.0f);
  MOPPE_CHECK_NEAR (direction_value (noon.pole)[1],
                    std::sin (radians_value (almanac.latitude ())),
                    1e-5f);
  const SkyReading tomorrow = almanac.at (clock_time (36.0));
  MOPPE_CHECK (tomorrow.day == 1);
  MOPPE_CHECK_NEAR (tomorrow.clock.numerical_value_in (si::hour), 12.0f, 1e-4f);
  MOPPE_CHECK_NEAR (
    direction_value (tomorrow.sun)[2], direction_value (noon.sun)[2], 1e-5f);
}

MOPPE_TEST (the_moon_lights_the_night) {
  const Almanac almanac;
  // The first evening's moon is up and nearly full; it is the key light,
  // from above the horizon, cool and far weaker than the sun.
  const SkyReading night = almanac.at (clock_time (22.0));
  MOPPE_CHECK (night.daylight == 0.0f * proportion[one]);
  MOPPE_CHECK (direction_value (night.sun)[1] < -0.2f);
  MOPPE_CHECK (direction_value (night.moon)[1] > 0.3f);
  MOPPE_CHECK (night.moon_phase > 0.6f * proportion[one]);
  MOPPE_CHECK (night.moonlight > 0.4f * proportion[one]);
  MOPPE_CHECK_NEAR (
    dot (direction_value (night.light), direction_value (night.moon)),
    1.0f,
    1e-5f);
  MOPPE_CHECK (night.light_diffuse.blue > night.light_diffuse.red);
  const SkyReading day = almanac.at (clock_time (12.0));
  MOPPE_CHECK (night.light_diffuse.green < 0.7f * day.light_diffuse.green);
  MOPPE_CHECK (night.ambient.green < day.ambient.green);

  // It has set before dawn, leaving the dark to the stars; whatever lights
  // the world never shines from below it.
  const SkyReading small_hours = almanac.at (clock_time (28.5));
  MOPPE_CHECK (direction_value (small_hours.moon)[1] < 0.0f);
  MOPPE_CHECK (small_hours.moonlight == 0.0f * proportion[one]);
  MOPPE_CHECK (small_hours.light_diffuse.green < 0.01f);
  for (double hour = 0.0; hour < 48.0; hour += 0.25) {
    const SkyReading sky = almanac.at (clock_time (hour));
    MOPPE_CHECK (direction_value (sky.light)[1] > 0.05f);
    MOPPE_CHECK_NEAR (length (direction_value (sky.light)), 1.0f, 1e-4f);
  }
}

MOPPE_TEST (the_light_changes_hands_without_a_jump) {
  // Through dusk the key light fades to nothing before it becomes the
  // moon's, so no frame sees it leap.
  const Almanac almanac;
  SkyReading before = almanac.at (clock_time (17.0));
  for (double hour = 17.0; hour < 20.0; hour += 1.0 / 240.0) {
    const SkyReading sky = almanac.at (clock_time (hour));
    MOPPE_CHECK (
      std::fabs (sky.light_diffuse.green - before.light_diffuse.green) < 0.02f);
    if (dot (direction_value (sky.light), direction_value (before.light)) <
        0.99f)
      MOPPE_CHECK (sky.light_diffuse.green < 0.02f);
    before = sky;
  }

  // Non-finite timestamps or held sun heights produce finite unit directions.
  const SkyReading nan_sky =
    almanac.at (clock_time (std::numeric_limits<double>::quiet_NaN ()));
  const SkyReading nan_held =
    almanac.held (std::numeric_limits<float>::quiet_NaN () * proportion[one]);
  MOPPE_CHECK (std::isfinite (direction_value (nan_sky.sun)[1]));
  MOPPE_CHECK (std::isfinite (direction_value (nan_held.sun)[1]));
  MOPPE_CHECK_NEAR (length (direction_value (nan_held.light)), 1.0f, 1e-4f);
}

MOPPE_TEST (local_solar_clock_accepts_fixed_fractional_offsets) {
  const auto day = *civil_date ("2026-06-21");
  const auto east =
    Almanac::local (day, 42.f * u::deg, 82.5f * u::deg, { 5.5f * si::hour });
  const auto zero =
    Almanac::local (day, 42.f * u::deg, 0.f * u::deg, { hours_t {} });
  for (int h : { 6, 12, 18, 24 * 180 + 12 }) {
    const auto a = east.at (clock_time (h));
    const auto b = zero.at (clock_time (h));
    MOPPE_CHECK_NEAR (
      dot (direction_value (a.sun), direction_value (b.sun)), 1.f, 1.e-6f);
  }
}
