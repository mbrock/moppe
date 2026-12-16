#ifndef MOPPE_GAME_WORLD_RASTERS_HH
#define MOPPE_GAME_WORLD_RASTERS_HH

#include <moppe/game/generated_world.hh>
#include <moppe/game/relief_map.hh>

#include <algorithm>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace moppe::game {
  // The interactive map and the offline baker must request the same
  // sheet. Roads, buildings and other vectors are drawn on top at runtime.
  inline ReliefMap base_relief (const GeneratedWorld& world,
                                RasterFiles files) {
#ifdef __EMSCRIPTEN__
    constexpr int limit = 2048;
    // Skip even the field hashes if the browser store isn't ready.
    if (!files.empty () &&
        !EM_ASM_INT (
          { return Module['moppeOpenRelief'](UTF8ToString ($0)); },
          files.bundled.c_str ()))
      files = {};
#else
    constexpr int limit = 4096;
#endif
    auto sheet = paint_relief_map (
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
#ifdef __EMSCRIPTEN__
    if (!files.empty ())
      EM_ASM (
        { Module['moppeCloseRelief'](UTF8ToString ($0), UTF8ToString ($1)); },
        files.bundled.c_str (),
        files.cache.c_str ());
#endif
    return sheet;
  }
}

#endif
