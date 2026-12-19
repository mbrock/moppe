#pragma once

#include <algorithm>
#include <stdexcept>
#include <string>

namespace moppe::garden {
  // Project folders and layout filenames have the same portable rules.
  inline bool valid_title (const std::string& value) {
    return !value.empty () && value.size () <= 48 && value.front () != '.' &&
           value.front () != ' ' && value.back () != ' ' &&
           value.back () != '.' &&
           value.find_first_of ("/\\:<>\"|?*") == std::string::npos &&
           std::ranges::none_of (
             value, [] (unsigned char c) { return c < 32 || c == 127; });
  }

  inline void check_name (const std::string& value) {
    if (!valid_title (value))
      throw std::invalid_argument (
        "Choose a short name without paths or dots at the ends.");
  }
}
