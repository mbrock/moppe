#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/utf8.hh>

#include <cmath>
#include <string>

namespace moppe::garden {
  constexpr auto snap_step = .25f * u::m;
  inline plan_position_t snapped (plan_position_t p) {
    auto nearest = [] (meters_t v) {
      return std::round (scalar_value (v / snap_step)) * snap_step;
    };
    return plan_position (nearest (x_of (p)), nearest (z_of (p)));
  }

  // Fields select their full contents on focus. Text input replaces
  // the selection before appending, and backspace clears it once.
  inline void type_into (std::string& value,
                         bool& replace,
                         std::string_view input,
                         size_t limit) {
    if (replace)
      value.clear ();
    replace = false;
    utf8::append_line (value, input, limit);
  }

  inline void erase_from (std::string& value, bool& replace) {
    if (replace)
      value.clear ();
    else
      utf8::pop (value);
    replace = false;
  }
}
