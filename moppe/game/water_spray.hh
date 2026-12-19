#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <vector>

namespace moppe::game {
  enum class SpraySource { cannon, bucket };

  struct WaterSplash {
    enum class Kind { mist, droplet, steam };
    position_t position {};
    velocity_t velocity {};
    seconds_t age {};
    seconds_t lifetime {};
    meters_t radius {};
    Kind kind = Kind::mist;
  };

  void advance_splashes (std::vector<WaterSplash>& splashes,
                         SpraySource source,
                         seconds_t dt,
                         direction_t wind);

  // The pump emits one packet per pulse. The bucket emits a row of
  // columns. Make room for a whole step before either starts pushing,
  // so a full curtain moves its surviving tail only once.
  template <class Packet>
  std::size_t prepare_spray (std::vector<Packet>& packets,
                             std::size_t limit,
                             std::size_t columns,
                             seconds_t& elapsed,
                             seconds_t dt,
                             seconds_t interval) {
    // Both sources bound their step to 100 ms. Keep repeated subtraction
    // so the remainder and pulse count match even on a tick boundary.
    assert (dt >= seconds_t {} && dt <= .1f * u::s && interval > seconds_t {});
    elapsed += dt;
    std::size_t pulses = 0;
    while (elapsed >= interval) {
      elapsed -= interval;
      ++pulses;
    }
    const auto count = pulses * columns;
    assert (count <= limit);
    if (count) {
      packets.reserve (limit);
      const auto keep = std::min (packets.size (), limit - count);
      if (keep < packets.size ())
        packets.erase (packets.begin (), packets.end () - keep);
    }
    return pulses;
  }
}
