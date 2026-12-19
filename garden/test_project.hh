#pragma once

#include <moppe/file_output.hh>

namespace moppe::garden {
  struct ScratchLayouts {
    files::StagingDirectory storage { std::filesystem::temp_directory_path () /
                                      "test-garden" };
    const std::filesystem::path& directory = storage.path ();
  };
}
