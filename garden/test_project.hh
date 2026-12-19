#pragma once

#include <chrono>
#include <filesystem>
#include <stdexcept>

namespace moppe::garden {
  struct ScratchLayouts {
    std::filesystem::path directory;
    ScratchLayouts () {
      auto stamp =
        std::chrono::steady_clock::now ().time_since_epoch ().count ();
      directory = std::filesystem::temp_directory_path () /
                  ("test-garden-layouts-" + std::to_string (stamp));
      if (!std::filesystem::create_directory (directory))
        throw std::runtime_error ("Temporary project already exists");
    }
    ~ScratchLayouts () {
      std::error_code ec;
      std::filesystem::remove_all (directory, ec);
    }
  };
}
