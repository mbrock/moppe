#pragma once

#include <moppe/platform/picture.hh>

#include <bit>
#include <fstream>
#include <stdexcept>

namespace moppe::garden {
  static_assert (std::endian::native == std::endian::little);

  class SurveyFile {
  public:
    explicit SurveyFile (const std::filesystem::path& path)
        : m_path (path), m_file (path, std::ios::binary) {
      if (!m_file)
        throw std::runtime_error ("Cannot open " + path.string ());
    }

    template <class T>
    T take () {
      T t;
      read (&t, sizeof t);
      return t;
    }

    void read (void* data, std::size_t n) {
      if (!m_file.read (static_cast<char*> (data), n))
        throw std::runtime_error ("Short file " + m_path.string ());
    }

    // Check lengths before allocating, including for removable drives.
    void require (std::uint64_t total) const {
      if (total > 512ull * 1024 * 1024 ||
          std::filesystem::file_size (m_path) != total)
        throw std::runtime_error ("Bad survey file " + m_path.string ());
    }

    platform::Picture picture (std::uint64_t prefix = 0,
                               std::uint64_t max_pixels = 16384ull * 16384) {
      platform::Picture p { take<int> (), take<int> (), {} };
      if (p.width < 1 || p.width > 16384 || p.height < 1 || p.height > 16384 ||
          1ull * p.width * p.height > max_pixels)
        throw std::runtime_error ("Invalid survey image");
      auto n = 3ull * p.width * p.height;
      require (prefix + 8 + n);
      p.rgb.resize (n);
      read (p.rgb.data (), n);
      return p;
    }

  private:
    std::filesystem::path m_path;
    std::ifstream m_file;
  };

}
