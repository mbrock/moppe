#pragma once

#include <moppe/shared/site_frame.hh>

#include <cstddef>
#include <optional>

namespace moppe::render {
  class DrawList;
  class Renderer;
}

namespace moppe::garden {
  enum class Ride { car, bike, horse };

  // Ground is under the axle midpoint or the horse's back. Signed travel
  // keeps the wheels and stride in phase through stops and reversals.
  void draw_ride (render::Renderer&,
                  render::DrawList&,
                  Ride,
                  const game::SiteFrame& ground,
                  direction_t vertical,
                  radians_t steer,
                  meters_t travelled,
                  speed_t speed,
                  seconds_t now,
                  std::optional<std::size_t> avatar);
}
