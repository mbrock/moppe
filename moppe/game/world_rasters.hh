#ifndef MOPPE_GAME_WORLD_RASTERS_HH
#define MOPPE_GAME_WORLD_RASTERS_HH

#include <moppe/game/generated_world.hh>
#include <moppe/game/relief_map.hh>

#include <algorithm>

namespace moppe::game {
  // The interactive map and the offline baker must request the same
  // sheet. Roads, buildings and other vectors are drawn on top at runtime.
  inline ReliefMap base_relief (const GeneratedWorld& world,
                                const RasterFiles& files) {
#ifdef __EMSCRIPTEN__
    constexpr int limit = 2048;
#else
    constexpr int limit = 4096;
#endif
    return paint_relief_map (
      world.surface (),
      world.readings (),
      world.water_surface (),
      world.rivers (),
      world.trails (),
      world.roads (),
      terrain::surface_elevation_point (world.params ().water_level),
      std::min (limit, 2 * world.recipe ().resolution ()),
      nullptr,
      { .include_vectors = false,
        .include_contours = true,
        .include_grid = false },
      files);
  }
}

#endif
