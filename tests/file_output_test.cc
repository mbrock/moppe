#include <moppe/file_output.hh>
#include <moppe/game/raster_cache.hh>

#include <tests/test.hh>

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace moppe::files {
  namespace fs = std::filesystem;
  namespace {
    std::string contents (const fs::path& path) {
      std::ifstream in (path, std::ios::binary);
      return std::string (std::istreambuf_iterator<char> (in), {});
    }

    MOPPE_TEST (file_output_overlapping_writers_publish_whole_files) {
      StagingDirectory root (fs::temp_directory_path () / "test");
      const auto target = root.path () / "Līva" / "design.garden";
      {
        AtomicOutput first (target);
        first.stream () << "draft";
        MOPPE_CHECK (!fs::exists (target));
        {
          AtomicOutput second (target);
          second.stream () << "saved";
          second.publish ();
        }
        MOPPE_CHECK (contents (target) == "saved");
        first.stream () << " completed";
        MOPPE_CHECK (contents (target) == "saved");
        first.publish ();
      }
      MOPPE_CHECK (contents (target) == "draft completed");
      MOPPE_CHECK (
        std::distance (fs::directory_iterator (target.parent_path ()),
                       fs::directory_iterator ()) == 1);
    }

    MOPPE_TEST (file_output_failure_keeps_previous_file_and_cleans_up) {
      StagingDirectory root (fs::temp_directory_path () / "test");
      const auto target = root.path () / "map";
      std::ofstream (target) << "previous";
      {
        AtomicOutput abandon (target);
        abandon.stream () << "discarded";
      }
      MOPPE_CHECK (contents (target) == "previous");
      bool failed = false;
      try {
        AtomicOutput damaged (target);
        damaged.stream () << "partial";
        damaged.stream ().setstate (std::ios::badbit);
        damaged.publish ();
      } catch (const fs::filesystem_error&) {
        failed = true;
      }
      MOPPE_CHECK (failed && contents (target) == "previous");
      fs::remove (target);
      fs::create_directory (target);
      std::ofstream (target / "keep") << "still here";
      failed = false;
      try {
        AtomicOutput occupied (target);
        occupied.stream () << "cannot replace a directory";
        occupied.publish ();
      } catch (const fs::filesystem_error&) {
        failed = true;
      }
      MOPPE_CHECK (failed && contents (target / "keep") == "still here");
      MOPPE_CHECK (std::distance (fs::directory_iterator (root.path ()),
                                  fs::directory_iterator ()) == 1);
    }

    MOPPE_TEST (file_output_rasters_remain_optional_and_check_all_planes) {
      StagingDirectory root (fs::temp_directory_path () / "test");
      const auto entry = root.path () / "tiles";
      game::RasterCache raster { { entry.string (), {} }, { 42, 2, 2 } };
      using Plane = std::array<std::uint8_t, 4>;
      Plane a { 0, 10, 13, 255 }, b { 13, 42, 0, 7 };
      Plane x {}, y {};
      raster.save ({ a, b });
      MOPPE_CHECK (raster.load ({ x, y }) && x == a && y == b);
      fs::resize_file (entry, fs::file_size (entry) - 1);
      MOPPE_CHECK (!raster.load ({ x, y }));
      // A regular file where a parent would be is a cache miss.
      raster.files.cache = (entry / "missing").string ();
      raster.save ({ a, b });
      MOPPE_CHECK (!raster.load ({ x, y }));
    }
  }
}
