#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game::camp_parts {
  // A capped round bar for camp equipment, inside a triangle batch.
  void tube (render::DrawList&,
             const position_t&,
             const position_t&,
             meters_t radius,
             int sides);
}
