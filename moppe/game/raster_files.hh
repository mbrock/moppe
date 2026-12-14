#ifndef MOPPE_GAME_RASTER_FILES_HH
#define MOPPE_GAME_RASTER_FILES_HH

#include <string>

namespace moppe::game {
  // The host can replace the cache entry. A packaged copy is read-only
  // and must pass exactly the same input and pixel checks.
  struct RasterFiles {
    std::string cache;
    std::string bundled;

    bool empty () const {
      return cache.empty () && bundled.empty ();
    }
  };

  RasterFiles world_raster_files (const std::string& name);
}

#endif
