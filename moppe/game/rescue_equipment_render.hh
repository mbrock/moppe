#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game {
  class FireHose;
  struct BucketPose;

  void draw_heli_bucket (render::DrawList&, const BucketPose&);
  void draw_fire_hose (render::DrawList&, const FireHose&, bool spraying);
  void draw_fire_nozzle (render::DrawList&,
                         const position_t& grip,
                         const direction_t& aim,
                         bool spraying);
}
