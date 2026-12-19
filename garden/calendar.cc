#include "calendar.hh"

#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace moppe::garden {
  std::string iso (Date date) {
    auto civil = std::chrono::year_month_day (date);
    char str[24];
    std::snprintf (str,
                   sizeof str,
                   "%04d-%02u-%02u",
                   int (civil.year ()),
                   unsigned (civil.month ()),
                   unsigned (civil.day ()));
    return str;
  }

  Date date_from (std::string_view text) {
    if (auto date = game::civil_date (text))
      return *date;
    throw std::invalid_argument ("Expected a civil date YYYY-MM-DD");
  }

  Date study_date (Date date, unsigned month) {
    const auto year = std::chrono::year_month_day (date).year ();
    return year / std::chrono::month (month) / 21;
  }

  std::string clock_label (game::CivilClock clock) {
    if (!clock.fixed_offset)
      return "Rīga time";
    const auto offset =
      std::lround (clock.fixed_offset->numerical_value_in (si::hour) * 60);
    if (!offset)
      return "UTC";
    char text[24];
    auto minutes = std::abs (offset);
    std::snprintf (text,
                   sizeof text,
                   "UTC%c%02ld:%02ld",
                   offset < 0 ? '-' : '+',
                   minutes / 60,
                   minutes % 60);
    return text;
  }

  Season::Season (Date civil, degrees_t latitude) : phase (civil) {
    if (latitude >= degrees_t {})
      return;
    using namespace std::chrono;
    auto shifted = year_month_day (civil) + months (6);
    if (!shifted.ok ())
      shifted = shifted.year () / shifted.month () / last;
    phase = shifted;
  }
}
