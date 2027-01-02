// The day and its weather over the active world: the clock's pace
// (MOPPE_DAY) and first hour (MOPPE_CLOCK), the sky read from the almanac
// for the hour, and the weather following the clock from spell to spell
// unless MOPPE_WEATHER holds one kind. A launch that names a sun height
// without asking for a day keeps the fixed sun it was made under.
#ifndef MOPPE_GAME_SKY_CLOCK_HH
#define MOPPE_GAME_SKY_CLOCK_HH

#include <moppe/game/game_state.hh>
#include <moppe/game/weather.hh>
#include <moppe/shared/daylight.hh>

#include <cstdint>
#include <optional>

namespace moppe::game {
  class SkyClock {
  public:
    // `sun_height` is the authored sun a held sky keeps.
    explicit SkyClock (proportion_t sun_height);

    struct Day {
      // Hours of the clock per second of play.
      day_pace_t pace {};
      // Whether the sky follows the clock, or holds the authored sun.
      bool turning = false;
      std::optional<hours_t> first_hour;
    };

    bool flurries () const noexcept {
      return m_flurries && !m_rain_override;
    }

    const Day& day () const noexcept {
      return m_day;
    }

    // The sky as last read.
    const SkyReading& sky () const noexcept {
      return m_sky;
    }

    // A new world's day: its weather from its seed, and the clock set to
    // the first hour.
    void begin (GameLogicState& logic, std::uint32_t seed);
    void next_season (const GameLogicState& logic);
    GameDate date_at (clock_time_t at) const;
    bool summer_outing = false;

    // The clouds, the weather, the sky, and the fog at `total_time` into
    // play, written into the logic. Weather remains part of the world
    // while actors are paused.
    void update (GameLogicState& logic, seconds_t total_time);

    // The spell at an absolute world hour, without advancing the clock.
    std::optional<SkyKind> forecast (clock_time_t at) const;

    // Live director overrides (studio_control.hh): jump the solar clock,
    // freeze or resume diurnal turning, and optionally pin weather or direct
    // mist/cloud/rain/wetness values.
    void set_clock_hour (GameLogicState& logic, hours_t hour, bool freeze);
    std::optional<SkyKind> held_weather () const {
      return m_held_sky;
    }
    void set_weather_override (std::optional<SkyKind> kind);
    void set_atmosphere_override (std::optional<proportion_t> mist,
                                  std::optional<cloud_cover_t> clouds,
                                  std::optional<scale_factor_t> rain,
                                  std::optional<proportion_t> wetness = {});

  private:
    // The weather at the logic's hour. Composed views, whose day does not
    // turn, keep the drifting sky they were made under.
    Weather read_weather (const GameLogicState& logic);

    void read_sky (const GameLogicState& logic);

    proportion_t m_sun_height;
    Almanac m_almanac;
    GameDate m_start_date;
    bool m_seasonal_weather = false;
    Day m_day;
    day_pace_t m_running_pace = m_day.pace;
    std::optional<SkyKind> m_held_sky;
    std::optional<proportion_t> m_mist_override;
    std::optional<cloud_cover_t> m_clouds_override;
    std::optional<scale_factor_t> m_rain_override;
    std::optional<proportion_t> m_wetness_override;
    // Looking ahead only extends the cache of deterministic spells.
    mutable std::optional<WeatherTimeline> m_weather_timeline;
    std::optional<SkyKind> m_logged_sky;
    bool m_flurries = false;
    SkyReading m_sky;
  };
}

#endif
