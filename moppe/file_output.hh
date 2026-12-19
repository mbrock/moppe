#pragma once

#include <filesystem>
#include <fstream>

namespace moppe::files {
  // A unique sibling directory keeps concurrent writers independent
  // while allowing a same-volume rename to publish files or whole trees.
  class StagingDirectory {
  public:
    explicit StagingDirectory (const std::filesystem::path& destination);
    StagingDirectory (const StagingDirectory&) = delete;
    StagingDirectory& operator= (const StagingDirectory&) = delete;
    ~StagingDirectory ();

    const std::filesystem::path& path () const {
      return m_path;
    }
    void keep () {
      m_keep = true;
    }
    void discard () {
      m_keep = false;
    }

  private:
    std::filesystem::path m_path;
    bool m_keep = false;
  };

  // Readers see the previous file until the stream closes successfully.
  // Destroying an unfinished output removes just this writer's files.
  class AtomicOutput {
  public:
    explicit AtomicOutput (std::filesystem::path target,
                           std::ios::openmode mode = std::ios::out);
    std::ostream& stream () {
      return m_stream;
    }
    void publish ();

  private:
    std::filesystem::path m_target;
    StagingDirectory m_stage;
    std::ofstream m_stream;
  };
}
