#pragma once

#include <moppe/render/surface_detail.hh>

#include <span>

namespace moppe::render {
  // Fill the square interior of a repeating material tile. Samples are
  // at texel centres. The atlas supplies padding, slopes and mip levels.
  void weave_tile (SurfaceDetail kind, std::span<SurfaceTexel> tile, int size);
}
