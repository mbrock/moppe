#pragma once

#include <array>
#include <cstddef>

namespace moppe::game {
  struct CityStyle {
    enum Item : std::size_t { maples, flowers, lights, count };
    static constexpr std::array<int, count> prices { 1, 2, 3 };
    static constexpr std::array<const char*, count> names { "Golden maples",
                                                            "Window gardens",
                                                            "Ice-blue lamps" };
    std::array<bool, count> owned {}, active {};

    void toggle (std::size_t item, int& coins) {
      if (item >= count)
        return;
      if (!owned[item]) {
        if (coins < prices[item])
          return;
        coins -= prices[item];
        owned[item] = true;
      }
      active[item] = !active[item];
    }
  };
}
