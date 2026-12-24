#pragma once

#include "survey.hh"

#include <moppe/shared/indoor_view.hh>

namespace moppe::garden {
  std::optional<meters_t> hit_box (const game::SiteFrame&,
                                   position_t eye,
                                   direction_t ray,
                                   meters_t half_width,
                                   meters_t back,
                                   meters_t front,
                                   meters_t height);

  inline game::IndoorRoom room_for (const Platform& floor) {
    const auto frame = game::SiteFrame::at_height (floor.area.frame, floor.top);
    return { .centre = frame.at,
             .x = frame.across (),
             .half_x = floor.area.width / 2,
             .half_z = floor.area.depth / 2,
             .ceiling = 2.8f * u::m,
             .cutaway = true };
  }
}
