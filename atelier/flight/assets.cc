#include <moppe/environment.hh>
#include <moppe/platform/platform.hh>

#include <filesystem>
#include <string>

namespace moppe::platform {
  // Desktop developer build. Resolve the same hiker Arrow bundles from
  // the source tree even when the atelier starts in a build directory.
  std::string asset_path (const std::string& relative) {
    if (const char* base = environment ("MOPPE_ASSETS")) {
      auto path = std::filesystem::path (base) / relative;
      if (std::filesystem::exists (path))
        return path.string ();
    }
    return (std::filesystem::path (FLIGHT_ASSETS) / relative).string ();
  }
}
