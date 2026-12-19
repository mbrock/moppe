#pragma once

#include <algorithm>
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
}
