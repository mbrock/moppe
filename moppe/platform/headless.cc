// Local files for headless tests, offline tools and Flight.
#include <moppe/environment.hh>
#include <moppe/platform/platform.hh>

#include <filesystem>
#include <string>

namespace moppe::platform {
  std::string cache_path (const std::string&) {
    return {};
  }

  std::string asset_path (const std::string& relative) {
    if (const char* base = environment ("MOPPE_ASSETS")) {
      const auto path = std::filesystem::path (base) / relative;
      if (std::filesystem::exists (path))
        return path.string ();
    }
    if (std::filesystem::exists (relative))
      return relative;
    return (std::filesystem::path (MOPPE_SOURCE_DIR) / relative).string ();
  }
}
