// Platform hooks for test builds on hosts without an Apple platform layer,
// such as Linux development machines.
#include "moppe/platform/platform.hh"

#include <cstdlib>
#include <filesystem>
#include <string>

namespace moppe {
  namespace platform {
    std::string cache_path (const std::string&) {
      return {};
    }

    std::string asset_path (const std::string& relative) {
      if (const char* base = std::getenv ("MOPPE_ASSETS")) {
        std::string p = std::string (base) + "/" + relative;
        if (std::filesystem::exists (p))
          return p;
      }
      if (std::filesystem::exists (relative))
        return relative;
#ifdef MOPPE_TEST_SOURCE_DIR
      {
        std::string p = std::string (MOPPE_TEST_SOURCE_DIR) + "/" + relative;
        if (std::filesystem::exists (p))
          return p;
      }
#endif
      return relative;
    }
  }
}
