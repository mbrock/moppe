#pragma once

#include <moppe/shared/site_frame.hh>

#include <array>
#include <cstddef>
#include <optional>

namespace moppe::render {
  class DrawList;
  class Renderer;
}

namespace moppe::garden {
  enum class Ride { car, bike, horse };

  struct RunningGear {
    radians_t steer {}, spin {};
    std::array<meters_t, 4> drop {};
  };

  // Ground is under the axle midpoint or the horse's back.
  void draw_ride (render::Renderer&,
                  render::DrawList&,
                  Ride,
                  const game::SiteFrame& ground,
                  direction_t vertical,
                  const RunningGear& gear,
                  meters_t travelled,
                  speed_t speed,
                  seconds_t now,
                  std::optional<std::size_t> avatar);
}
