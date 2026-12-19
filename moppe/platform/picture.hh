#pragma once

#include <cstdint>
#include <filesystem>
#include <future>
#include <vector>

namespace moppe::platform {
  // A top-down, tightly packed 8-bit RGB image. Neither the file name
  // nor embedded camera or location metadata is part of the picture.
  struct Picture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgb;
  };

  // Desktop tools. Start on the main thread. A cancelled dialog returns
  // an empty path. Its completion owns no reference to the calling app.
  std::future<std::filesystem::path> choose_picture ();
  Picture read_picture (const std::filesystem::path&);
}
