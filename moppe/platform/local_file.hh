#pragma once

#include <filesystem>
#include <future>
#include <memory>
#include <string>

namespace moppe::platform {
  // Desktop returns the original path. Web copies into temporary storage
  // for the lifetime of the selection. Neither owns the user's original.
  struct LocalFile {
    std::filesystem::path path, name;
    LocalFile () = default;
    LocalFile (const LocalFile&) = delete;
    ~LocalFile ();
  };

  using FileChoice = std::future<std::unique_ptr<LocalFile>>;

  // Start on the main thread. A cancelled dialog yields null. The filter
  // is a semicolon-separated list of extensions, without leading dots.
  FileChoice choose_file (std::string title,
                          std::string extensions,
                          std::size_t max_bytes);
  FileChoice choose_picture ();
}
