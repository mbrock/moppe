#ifndef MOPPE_GAME_RASTER_CACHE_HH
#define MOPPE_GAME_RASTER_CACHE_HH

#include <moppe/file_output.hh>
#include <moppe/game/raster_files.hh>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>

#include <third_party/box3d/src/rapidhash.h>

namespace moppe::game {
  // One replaceable entry per kind of derived map. Supply its version,
  // dimensions and inputs, and the expected sizes of all output planes.
  // Never use file data as a length. On a miss repaint every plane.
  struct RasterCache {
    RasterFiles files;
    std::vector<std::uint64_t> key;

    template <class Range>
    static std::uint64_t digest (const Range& data) {
      if (data.empty ())
        return 0;
      return rapidhash (data.data (), data.size () * sizeof (data[0]));
    }

    bool load (std::initializer_list<std::span<std::uint8_t>> planes) const {
      return (!files.cache.empty () && read (files.cache, planes)) ||
             (!files.bundled.empty () && read (files.bundled, planes));
    }

    bool read (const std::string& path,
               std::initializer_list<std::span<std::uint8_t>> planes) const {
      std::ifstream in (path, std::ios::binary);
      std::vector<std::uint64_t> header (key.size ());
      if (!in.read (reinterpret_cast<char*> (header.data ()),
                    header.size () * sizeof (header[0])) ||
          header != key)
        return false;
      for (const auto plane : planes) {
        std::uint64_t checksum;
        if (!in.read (reinterpret_cast<char*> (plane.data ()), plane.size ()) ||
            !in.read (reinterpret_cast<char*> (&checksum), sizeof checksum) ||
            checksum != digest (plane))
          return false;
      }
      return in.peek () == std::char_traits<char>::eof ();
    }

    void
    save (std::initializer_list<std::span<const std::uint8_t>> planes) const {
      const auto& path = files.cache;
      if (path.empty ())
        return;
      try {
        moppe::files::AtomicOutput entry (path, std::ios::binary);
        auto& out = entry.stream ();
        out.write (reinterpret_cast<const char*> (key.data ()),
                   key.size () * sizeof (key[0]));
        for (const auto plane : planes) {
          const auto checksum = digest (plane);
          out.write (reinterpret_cast<const char*> (plane.data ()),
                     plane.size ());
          out.write (reinterpret_cast<const char*> (&checksum),
                     sizeof checksum);
        }
        entry.publish ();
      } catch (const std::system_error&) {
        // A read-only or full cache still leaves the painted map usable.
      }
    }
  };
}

#endif
