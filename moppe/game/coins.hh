#pragma once

#include <string>

namespace moppe::game {
  inline std::string balance (int coins) {
    if (coins < 100)
      return std::to_string (coins) + (coins == 1 ? " coin" : " coins");
    return "$" + std::to_string (coins / 100) +
           (coins % 100 < 10 ? ".0" : ".") + std::to_string (coins % 100);
  }
}
