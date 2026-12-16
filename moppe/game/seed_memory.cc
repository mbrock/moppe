#include <moppe/game/land.hh>
#include <moppe/game/seed_memory.hh>
#include <moppe/game/world_cache.hh>

#include <moppe/platform/platform.hh>

#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>

namespace moppe::game {
  namespace {
    std::string last_seed_path (const WorldParams& world,
                                terrain::TerrainGenerationProfile profile) {
      std::ostringstream name;
      name << "world-seed-" << terrain::profile_id (profile) << '-'
           << world.resolution << ".txt";
      return platform::cache_path (name.str ());
    }
  }

  void remember_seed (const WorldParams& world,
                      terrain::TerrainGenerationProfile profile,
                      int seed) {
    std::ofstream output (last_seed_path (world, profile));
    if (output)
      output << seed << '\n';
  }

  int select_launch_seed (const WorldParams& world,
                          terrain::TerrainGenerationProfile profile,
                          int saved,
                          int fresh) {
    if (saved >= 0)
      return saved;
    // The distributed land uses the same seed as multiplayer and
    // captures. Check the recipe hash, including extent and water level,
    // before preferring it to a new world.
    constexpr int start = 123;
    const auto recipe = terrain::make_world_recipe (world.map_size,
                                                    world.resolution,
                                                    terrain::Seed { start },
                                                    world.water_level,
                                                    profile);
    const auto asset = "worlds/" + land_file_name (recipe);
    return platform::has_asset (asset) ? start : fresh;
  }

  int remembered_seed (const WorldParams& world,
                       terrain::TerrainGenerationProfile profile) {
    std::ifstream input (last_seed_path (world, profile));
    int seed = -1;
    if (!(input >> seed))
      seed = -1;
    return select_launch_seed (
      world, profile, seed, static_cast<int> (::time (0) & 0x7fffffff));
  }

  void prune_obsolete_terrain_caches () {
    const std::string build_id = platform::executable_build_id ();
    std::error_code iter_error;
    const std::filesystem::path root (platform::cache_path (""));
    const std::string current_land =
      "land-v" + std::to_string (LAND_VERSION) + "-";
    std::filesystem::directory_iterator it (root, iter_error);
    const std::filesystem::directory_iterator end;
    for (; !iter_error && it != end; it.increment (iter_error)) {
      const std::filesystem::directory_entry& entry = *it;
      const std::string name = entry.path ().filename ().string ();
      std::error_code stat_error;
      const bool is_file = entry.is_regular_file (stat_error);
      if (stat_error)
        continue;
      const bool is_dir = !is_file && entry.is_directory (stat_error);
      if (stat_error)
        continue;
      // Land files replaced the per-build terrain caches; land from an
      // older LAND_VERSION is another world's.
      const bool terrain_file =
        is_file &&
        (name.starts_with ("terrain-") ||
         (name.starts_with ("land-v") && !name.starts_with (current_land)));
      const bool legacy_seed = is_file && name.starts_with ("last-seed-");
      if (is_dir && name.starts_with ("world-default-")) {
        prune_default_world_cache (entry);
        continue;
      }
      const bool legacy_automatic_world = is_dir &&
                                          name.starts_with ("world-") &&
                                          !name.starts_with ("world-key-");
      std::error_code remove_error;
      if (terrain_file || legacy_seed)
        std::filesystem::remove (entry.path (), remove_error);
      else if (legacy_automatic_world &&
               name.find (build_id) == std::string::npos)
        std::filesystem::remove_all (entry.path (), remove_error);
    }
  }
}
