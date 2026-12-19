#pragma once

#include "survey.hh"

#include <moppe/game/indoor_view.hh>

namespace moppe::garden {
  inline game::ChaseCamera::Room room_for (const Platform& floor) {
    const auto frame = game::SiteFrame::at_height (floor.area.frame, floor.top);
    return { .centre = frame.at,
             .x = frame.across (),
             .half_x = floor.area.width / 2,
             .half_z = floor.area.depth / 2,
             .ceiling = 2.8f * u::m,
             .cutaway = true };
  }
}
