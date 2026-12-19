#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <sstream>
#include <string>

namespace moppe::garden {
  // Accept a decimal comma on keyboards where it is the default.
  inline std::optional<float> decimal (std::string text) {
    std::ranges::replace (text, ',', '.');
    std::istringstream input (text);
    float value;
    std::string extra;
    if (!(input >> value) || input >> extra || !std::isfinite (value))
      return {};
    return value;
  }
}
