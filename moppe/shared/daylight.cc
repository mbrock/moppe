#include <moppe/shared/daylight.hh>

#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace moppe::game {
  namespace {
    // The authored sun's azimuth, from +Z (south) toward +X (east), and
    // the pi its elevation was always computed with.
    constexpr radians_t authored_azimuth = 0.8f * u::rad;
    constexpr radians_t art_pi = 3.14159f * u::rad;
    constexpr proportion_t authored_height = 0.62f * proportion[one];
    constexpr radians_t day_tau = 6.2831853f * u::rad;

    // The moon rides a little north of the equinox sun, and starts the
    // first day waxing gibbous: up through the evening and down by half
    // past two, so a night has both a moonlit half and a dark one.
    constexpr radians_t moon_declination = 0.07f * u::rad;
    constexpr radians_t first_elongation = 2.09f * u::rad;
    constexpr radians_t elongation_per_day = 0.2128f * u::rad; // 29.5-day month
    constexpr hours_t noon = 12.0f * si::hour;
    constexpr hours_t whole_day = 24.0f * si::hour;

    radians_t elevation_for (proportion_t sun_height) {
      return (sun_height.numerical_value_in (one) - 0.5f) * art_pi;
    }

    // Both EU transitions occur at 01:00 UTC. The dial visits each
    // local hour once, keeping the first occurrence of a repeated hour.
    hours_t
    eu_offset (std::chrono::sys_days date, hours_t hour, hours_t standard) {
      using namespace std::chrono;
      const auto y = year_month_day (date).year ();
      const sys_days spring = y / March / Sunday[last];
      const sys_days autumn = y / October / Sunday[last];
      const auto plus_one = standard + 1.f * si::hour;
      const bool summer =
        (date > spring || (date == spring && hour >= plus_one)) &&
        (date < autumn || (date == autumn && hour < plus_one + 1.f * si::hour));
      return summer ? plus_one : standard;
    }

    struct SolarAngles {
      radians_t hour_angle;
      radians_t declination;
    };

    // NOAA's fractional-year approximation. The equation of time and
    // the difference between civil and solar meridians both matter to
    // which beds get afternoon sun. See docs/features.md for sources.
    SolarAngles solar_angles (std::chrono::sys_days date,
                              hours_t hour,
                              radians_t longitude,
                              CivilClock clock) {
      using namespace std::chrono;
      const auto y = year_month_day (date).year ();
      const auto day = date - sys_days (y / January / 1);
      const auto from_noon = (hour - noon) / whole_day;
      const auto phase = day_tau * ((static_cast<float> (day.count ()) +
                                     from_noon.numerical_value_in (one)) /
                                    (y.is_leap () ? 366.f : 365.f));
      const auto c1 = libm::cos (phase), s1 = libm::sin (phase);
      const auto c2 = libm::cos (2 * phase), s2 = libm::sin (2 * phase);
      const auto c3 = libm::cos (3 * phase), s3 = libm::sin (3 * phase);
      const auto equation = 229.18f *
                            (.000075f + .001868f * c1 - .032077f * s1 -
                             .014615f * c2 - .040849f * s2) *
                            si::minute;
      const auto declination =
        (.006918f - .399912f * c1 + .070257f * s1 - .006758f * c2 +
         .000907f * s2 - .002697f * c3 + .001480f * s3) *
        u::rad;
      const auto solar = hour - clock.offset (date, hour) + hours_t (equation);
      const auto rotation =
        ((solar - noon) / whole_day).numerical_value_in (one) * day_tau;
      return { rotation + longitude, declination };
    }
  }

  proportion_t daylight_for_elevation (float sine) {
    return smoothstep (-0.08f, 0.18f, sine) * proportion[one];
  }

  proportion_t golden_light_for_elevation (float sine) {
    return daylight_for_elevation (sine) *
           (1.0f - smoothstep (0.08f, 0.34f, sine));
  }

  direction_t authored_sun_direction (proportion_t sun_height) {
    const radians_t elevation = elevation_for (sun_height);
    return unit_direction (
      Vec3 (libm::cos (elevation) * libm::sin (authored_azimuth),
            libm::sin (elevation),
            libm::cos (elevation) * libm::cos (authored_azimuth)));
  }

  // With the pole due north, the equinox sun passes through the authored
  // direction where the pole is square to it:
  // cos(lat) cos(e) cos(pi - a) + sin(lat) sin(e) = 0.
  Almanac::Almanac ()
      : m_latitude (std::atan (libm::cos (authored_azimuth) /
                               libm::tan (elevation_for (authored_height))) *
                    u::rad) {}

  hours_t CivilClock::offset (std::chrono::sys_days day, hours_t hour) const {
    if (fixed_offset)
      return *fixed_offset;
    return eu_offset (
      day, hour, (zone == Zone::stockholm ? 1.f : 2.f) * si::hour);
  }

  std::optional<std::chrono::sys_days> civil_date (std::string_view date) {
    if (date.size () != 10 || date[4] != '-' || date[7] != '-')
      return std::nullopt;
    const auto number = [] (std::string_view part) {
      unsigned value = 0;
      const auto* end = part.data () + part.size ();
      const auto [pos, error] = std::from_chars (part.data (), end, value);
      return error == std::errc {} && pos == end ? value : 0u;
    };
    const auto y = number (date.substr (0, 4));
    const auto m = number (date.substr (5, 2));
    const auto d = number (date.substr (8));
    const auto start = std::chrono::year (static_cast<int> (y)) / m / d;
    if (!y || !start.ok ())
      return std::nullopt;
    return std::chrono::sys_days (start);
  }

  std::optional<Almanac> Almanac::riga (std::string_view date,
                                        degrees_t latitude,
                                        degrees_t longitude) {
    if (auto start = civil_date (date))
      return local (*start, latitude, longitude, {});
    return std::nullopt;
  }

  Almanac Almanac::local (std::chrono::sys_days start,
                          degrees_t latitude,
                          degrees_t longitude,
                          CivilClock clock) {
    Almanac result;
    result.m_latitude = radians_t (latitude);
    result.m_longitude = radians_t (longitude);
    result.m_start = start;
    result.m_clock = clock;
    return result;
  }

  // A body at an hour angle (zero on the meridian, negative in the
  // morning) and declination: south is +Z, east +X.
  direction_t Almanac::body (radians_t hour_angle,
                             radians_t declination) const {
    const direction_t pole = unit_direction (
      Vec3 (0.0f, libm::sin (m_latitude), -libm::cos (m_latitude)));
    const direction_t meridian = unit_direction (
      Vec3 (0.0f, libm::cos (m_latitude), libm::sin (m_latitude)));
    const direction_t east = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    return unit_direction (
      normalized (direction_value (pole) * libm::sin (declination) +
                  (direction_value (meridian) * libm::cos (hour_angle) -
                   direction_value (east) * libm::sin (hour_angle)) *
                    libm::cos (declination)));
  }

  hours_t Almanac::clock_for_sun_height (proportion_t sun_height) const {
    if (!std::isfinite (sun_height.numerical_value_in (one)))
      sun_height = authored_height;
    const radians_t hour_offset =
      std::acos (std::clamp (libm::sin (elevation_for (sun_height)) /
                               libm::cos (m_latitude),
                             -1.0f,
                             1.0f)) *
      u::rad;
    return noon - (hour_offset / day_tau).numerical_value_in (one) * whole_day;
  }

  void Almanac::light (SkyReading& sky) const {
    const proportion_t sine = direction_value (sky.sun)[1] * proportion[one];
    const proportion_t daylight =
      daylight_for_elevation (sine.numerical_value_in (one));
    sky.daylight = daylight;
    const proportion_t golden =
      golden_light_for_elevation (sine.numerical_value_in (one));
    const radians_t elev_angle =
      std::asin (std::clamp (sine.numerical_value_in (one), -1.0f, 1.0f)) *
      u::rad;
    sky.sun_height =
      (0.5f + (elev_angle / art_pi).numerical_value_in (one)) * proportion[one];

    // The sun's light fades out through civil twilight; the moon's rises
    // as the sky darkens, by how much of its face is lit.
    const scale_factor_t sun_strength =
      (0.10f + 0.98f * daylight.numerical_value_in (one)) *
      smoothstep (-0.12f, -0.04f, sine.numerical_value_in (one)) *
      scale_factor[one];
    sky.moonlight = sky.moon_phase.numerical_value_in (one) *
                    smoothstep (-0.02f, 0.14f, direction_value (sky.moon)[1]) *
                    (1.0f - daylight.numerical_value_in (one)) *
                    proportion[one];
    // These are display values; the renderer's linear light is their 2.2
    // power, so the full moon is about a quarter of the sun -- far more
    // than life, as a film's night is, so the woods can still be walked.
    const scale_factor_t moon_strength =
      0.58f * sky.moonlight.numerical_value_in (one) * scale_factor[one];

    const DisplayColor warm (1.0f, 0.60f, 0.30f);
    const DisplayColor ivory (1.0f, 0.99f, 0.96f);
    const DisplayColor silver (0.56f, 0.70f, 1.0f);
    // The stronger of the two is the key light, less the other, so the
    // light passes through nothing as the key changes hands.
    const bool sunlit = sun_strength >= moon_strength;
    const scale_factor_t strength = abs (sun_strength - moon_strength);
    const direction_t chosen = sunlit ? sky.sun : sky.moon;
    const direction_t lifted = unit_direction (normalized (
      Vec3 (direction_value (chosen)[0],
            std::max (static_cast<float> (direction_value (chosen)[1]), 0.06f),
            direction_value (chosen)[2])));
    sky.light = lifted;
    const blend_weight_t golden_blend =
      golden.numerical_value_in (one) * blend_weight[one];
    const blend_weight_t daylight_blend =
      daylight.numerical_value_in (one) * blend_weight[one];
    sky.light_diffuse = scale_display (
      sunlit ? mix_display (ivory, warm, golden_blend) : silver, strength);
    sky.light_specular =
      sunlit ? scale_display (
                 mix_display (DisplayColor (0.92f, 0.95f, 1.0f),
                              DisplayColor (1.0f, 0.86f, 0.70f),
                              golden_blend),
                 (0.15f + 0.85f * daylight.numerical_value_in (one)) *
                   smoothstep (-0.12f, -0.04f, sine.numerical_value_in (one)) *
                   scale_factor[one])
             : scale_display (silver, 1.2f * moon_strength);

    // The sky's fill: crisp alpine blue by day, and at night a deep blue
    // that the moon lifts a little.
    const DisplayColor day (0.35f, 0.44f, 0.56f);
    const DisplayColor night =
      scale_display (DisplayColor (0.18f, 0.24f, 0.40f),
                     (0.80f + 0.30f * sky.moonlight.numerical_value_in (one)) *
                       scale_factor[one]);
    sky.ambient = mix_display (night, day, daylight_blend);

    const DisplayColor day_horizon (0.55f, 0.68f, 0.84f);
    const DisplayColor night_horizon (0.035f, 0.045f, 0.09f);
    const DisplayColor warm_horizon (0.92f, 0.58f, 0.32f);
    sky.horizon =
      mix_display (mix_display (night_horizon, day_horizon, daylight_blend),
                   warm_horizon,
                   0.16f * golden_blend);
  }

  SkyReading Almanac::at (clock_time_t when,
                          std::optional<GameDate> date) const {
    const quantity<si::hour, double> hours =
      std::isfinite ((when - first_midnight).numerical_value_in (si::hour))
        ? when - first_midnight
        : 0.0 * si::hour;
    constexpr quantity<si::hour, double> day_hours = 24.0 * si::hour;
    const int days = static_cast<int> (
      std::floor ((hours / day_hours).numerical_value_in (one)));
    SkyReading sky;
    sky.clock = static_cast<float> (
                  (hours - day_hours * days).numerical_value_in (si::hour)) *
                si::hour;
    sky.day = days;
    auto [hour_angle, declination] =
      m_start
        ? solar_angles (*m_start + std::chrono::days (days),
                        sky.clock,
                        m_longitude,
                        m_clock)
        : SolarAngles {
            ((sky.clock - noon) / whole_day).numerical_value_in (one) * day_tau,
            {}
          };
    const radians_t elongation =
      first_elongation +
      elongation_per_day *
        static_cast<float> ((hours / day_hours).numerical_value_in (one));
    radians_t lunar_tilt = moon_declination;
    if (date && !m_start) {
      // One degree per game day, with the lowest arc on Christmas Eve.
      constexpr auto shortest = GameDate::from_month_day (12, 24);
      const radians_t phase = (date->index - shortest.index) * 1.f * u::deg;
      declination = -23.44f * libm::cos (phase) * u::deg;
      // The moon follows approximately the same tilted path as the sun.
      // A full moon is half a turn ahead, high on winter nights.
      lunar_tilt = -23.44f * libm::cos (phase + elongation) * u::deg;
    }
    sky.sun = body (hour_angle, declination);
    sky.moon = body (hour_angle - elongation, lunar_tilt);
    const auto alignment =
      dot (direction_value (sky.sun), direction_value (sky.moon));
    sky.moon_phase =
      0.5f * (1.f - std::clamp (alignment, -1.f, 1.f)) * proportion[one];
    sky.pole = unit_direction (
      Vec3 (0.0f, libm::sin (m_latitude), -libm::cos (m_latitude)));
    sky.turn = hour_angle;
    light (sky);
    return sky;
  }

  SkyReading Almanac::held (proportion_t sun_height) const {
    if (!std::isfinite (sun_height.numerical_value_in (one)))
      sun_height = authored_height;
    SkyReading sky = at (clock_time (
      clock_for_sun_height (sun_height).numerical_value_in (si::hour)));
    sky.sun = authored_sun_direction (sun_height);
    light (sky);
    return sky;
  }
}
