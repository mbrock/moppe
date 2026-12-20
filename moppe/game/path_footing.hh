#pragma once

#include <moppe/carpentry/brygga.hh>
#include <moppe/mov/road_top.hh>

namespace moppe::game::market {
  // A trail cut into a bank can carry a separate ribbon some distance
  // above the fine triangles. Set a post on the same tread as a boot.
  inline carpentry::Sounding path_footing (const terrain::RoadSurface* roads,
                                           plan_position_t q,
                                           carpentry::Sounding h) {
    if (!roads || !roads->nearest (q).benched)
      return h;
    const auto top = mov::road_top (roads, q, h.surface);
    return { top, top };
  }
}
