#pragma once

#include <moppe/game/target_range.hh>
#include <moppe/mov/trunk_field.hh>

namespace moppe::game {
  // Match the fixed assemblies in tools/figure/target_range.py. The dial
  // switches to its resting footprint at impact, not once per animation frame.
  inline void range_obstacles (mov::TrunkField& field,
                               std::uint64_t key,
                               const TargetRange& range) {
    std::vector<mov::SolidBox> boxes;
    const auto put = [&] (position_t p,
                          displacement_t offset,
                          spatial_extent_t half,
                          bool floor = false) {
      boxes.push_back ({ .center = p + as_move (offset),
                         .half_extents = half,
                         .walkable_floor = floor });
    };
    put (range.line,
         displacement ({ 0, .045f, 0 }),
         spatial_extent_in_metres ({ 2, .045f, .9f }),
         true);
    for (int i = 0; i < 8; ++i) {
      const auto p = range.props[i];
      if (i >= 5) {
        if (!range.down[i])
          put (p, {}, spatial_extent_in_metres ({ .58f, .58f, .58f }));
        continue;
      }
      put (p,
           displacement ({ 0, -.9f, .94f }),
           spatial_extent_in_metres ({ 1.26f, 2.1f, .12f }));
      put (p,
           displacement ({ 0, 0, .60f }),
           spatial_extent_in_metres ({ .86f, .86f, .24f }));
      put (p,
           displacement ({ 0, -1.76f, .095f }),
           spatial_extent_in_metres ({ .082f, 1.23f, .084f }));
      if (range.down[i])
        put (p,
             displacement ({ 0, -.74f, .74f }),
             spatial_extent_in_metres ({ .74f, .12f, .74f }));
      else
        put (p, {}, spatial_extent_in_metres ({ .74f, .74f, .12f }));
    }
    field.set_tile_boxes (key, boxes);
  }

  // Cast to the near face, leaving room for the sight probe itself.
  inline bool range_visible (const mov::TrunkField& field,
                             position_t eye,
                             position_t centre,
                             bool chest) {
    const auto ray = centre - eye;
    const auto depth = chest ? TargetRange::crate : .12f * u::m;
    const auto side = chest ? TargetRange::crate : .74f * u::m;
    const auto reach = std::max ({ abs (x_of (ray)) / (side + .025f * u::m),
                                   abs (y_of (ray)) / (side + .025f * u::m),
                                   abs (z_of (ray)) / (depth + .025f * u::m) });
    return scalar_value (reach) <= 1.f ||
           field.cast_mover (eye,
                             {},
                             {},
                             .02f * u::m,
                             ray * (1.f - 1.f / scalar_value (reach))) >=
             1.f * proportion[one];
  }
}
