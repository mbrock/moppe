#include <moppe/work_cache.hh>

#include <tests/test.hh>

#include <array>
#include <filesystem>
#include <fstream>
#include <string>

using moppe::WorkCache;
using moppe::WorkKey;

MOPPE_TEST (work_cache_keeps_results_until_an_input_changes) {
  const auto path =
    (std::filesystem::temp_directory_path () / "moppe-work-test.bin").string ();
  std::filesystem::remove (path);
  int runs = 0;
  const auto launch = [&] (const char* name, std::uint32_t version, float x) {
    WorkCache cache;
    cache.open (path);
    WorkKey key (name, version);
    key.mix (x);
    const float result = cache.recall<1> (key, [&] {
      ++runs;
      return std::array { x * 2 };
    })[0];
    cache.save ();
    return result;
  };
  MOPPE_CHECK (launch ("berth", 1, 3.f) == 6.f);
  MOPPE_CHECK (launch ("berth", 1, 3.f) == 6.f);
  MOPPE_CHECK (runs == 1);
  MOPPE_CHECK (launch ("berth", 1, 4.f) == 8.f);
  MOPPE_CHECK (launch ("berth", 2, 3.f) == 6.f);
  MOPPE_CHECK (launch ("spot", 1, 3.f) == 6.f);
  MOPPE_CHECK (runs == 4);
  // Adding work does not lose what was there.
  MOPPE_CHECK (launch ("berth", 1, 3.f) == 6.f);
  MOPPE_CHECK (runs == 4);

  // A damaged file is an empty one, and is replaced.
  std::filesystem::resize_file (path, std::filesystem::file_size (path) - 1);
  MOPPE_CHECK (launch ("berth", 1, 3.f) == 6.f);
  MOPPE_CHECK (runs == 5);
  MOPPE_CHECK (launch ("berth", 1, 3.f) == 6.f);
  MOPPE_CHECK (runs == 5);
  std::filesystem::remove (path);
}
