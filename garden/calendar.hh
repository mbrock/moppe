#pragma once

#include <moppe/shared/daylight.hh>

#include <chrono>
#include <string>
#include <string_view>

namespace moppe::garden {
  using Date = std::chrono::sys_days;
  inline constexpr const char* month_labels[] = { "Jan", "Feb", "Mar", "Apr",
                                                  "May", "Jun", "Jul", "Aug",
                                                  "Sep", "Oct", "Nov", "Dec" };
  std::string iso (Date date);
  Date date_from (std::string_view text);
  Date study_date (Date, unsigned month);
  game::CivilClock civil_clock (const std::string&);
  std::string clock_name (game::CivilClock);
  std::string clock_label (game::CivilClock);

  // The plants use a temperate calendar with midsummer in June. Only the
  // illustration and deciduous cover follow this phase. Solar calculations,
  // photographs and labels always use the local civil date.
  struct Season {
    Season (Date civil, degrees_t latitude);
    Date phase;
    unsigned month () const {
      return unsigned (std::chrono::year_month_day (phase).month ());
    }
    bool in_leaf () const {
      return month () >= 5 && month () <= 10;
    }
  };
}
