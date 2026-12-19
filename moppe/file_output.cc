#include <moppe/file_output.hh>

#include <random>
#include <string>
#include <system_error>
#include <utility>

namespace moppe::files {
  namespace fs = std::filesystem;

  namespace {
    // UWP can refuse access to an existing ancestor. Avoid walking
    // above a writable directory when creating missing parents.
    void create_missing_directories (const fs::path& directory) {
      std::error_code error;
      if (fs::create_directory (directory, error) || !error)
        return;
      const auto parent = directory.parent_path ();
      if (!parent.empty () && parent != directory)
        create_missing_directories (parent);
      fs::create_directory (directory);
    }

    [[noreturn]] void write_error (const fs::path& path) {
      throw fs::filesystem_error (
        "write file", path, std::make_error_code (std::errc::io_error));
    }
  }

  StagingDirectory::StagingDirectory (const fs::path& destination) {
    const auto parent = destination.parent_path ();
    if (!parent.empty ())
      create_missing_directories (parent);
    std::random_device random;
    for (;;) {
      // A suffix on a long world name can exceed a component limit.
      m_path = parent / (".moppe-partial-" + std::to_string (random ()) + '-' +
                         std::to_string (random ()));
      std::error_code error;
      if (fs::create_directory (m_path, error))
        break;
      if (error)
        throw fs::filesystem_error ("create output directory", m_path, error);
    }
  }

  StagingDirectory::~StagingDirectory () {
    std::error_code ignored;
    if (!m_keep)
      fs::remove_all (m_path, ignored);
  }

  AtomicOutput::AtomicOutput (fs::path target, std::ios::openmode mode)
      : m_target (std::move (target)), m_stage (m_target),
        m_stream (m_stage.path () / "output", mode) {
    if (!m_stream)
      write_error (m_target);
  }

  void AtomicOutput::publish () {
    m_stream.close ();
    if (!m_stream)
      write_error (m_target);
    fs::rename (m_stage.path () / "output", m_target);
  }
}
