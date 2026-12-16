#ifndef MOPPE_GAME_WORLD_CACHE_HH
#define MOPPE_GAME_WORLD_CACHE_HH

#include <moppe/game/generated_world.hh>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace moppe::game {
  enum class WorldCacheMode { Reuse, Refresh, Disabled };

  // Full loads every cached field (for tests and flight/river openings that
  // query flood/drainage). Play skips generation-only hydrology/earthwork
  // grids that normal play never reads.
  enum class WorldCacheLoadMode { Full, Play };

  // The default namespace is stable across executable builds. The complete
  // recipe still selects the world, and the stored schema and recipe are
  // validated before reuse. A named namespace lets a developer keep an
  // additional independently refreshable world.
  struct WorldCacheConfig {
    WorldCacheMode mode = WorldCacheMode::Reuse;
    std::string key;
  };

  std::uint16_t world_cache_version () noexcept;

  void
  prune_default_world_cache (const std::filesystem::directory_entry& entry);

  std::string world_cache_name (const terrain::WorldRecipe& recipe,
                                const WorldCacheConfig& config);

  // Adjustable recipe fields. Local GPU generation also needs a backend key.
  std::string recipe_cache_identity (const terrain::WorldRecipe& recipe);

  // A small optional companion to a land file. Reject a survey for any
  // other recipe, version or input terrain and plan normally on a miss.
  void save_route_survey (const std::string& path,
                          const terrain::WorldRecipe& recipe,
                          const map::SurfaceGeometry& land,
                          const RouteSurvey& survey);

  std::optional<RouteSurvey>
  try_load_route_survey (const std::string& path,
                         const terrain::WorldRecipe& recipe,
                         const map::SurfaceGeometry& land);

  // A finished-world cache is a directory of typed Arrow fields plus compact
  // topology. It contains every renderer-free artifact GeneratedWorld owns.
  // An optional observer can copy a preview on the reader's thread
  // while the other files are still loading. Its borrow ends on return.
  // The rest of the cache can still fail validation.
  using SurfaceRead = std::function<void (const map::SurfaceGeometry&)>;
  std::unique_ptr<GeneratedWorld>
  try_load_world_cache (WorldParams params,
                        terrain::WorldRecipe recipe,
                        const std::string& directory,
                        WorldCacheLoadMode load_mode = WorldCacheLoadMode::Full,
                        const SurfaceRead& on_surface = {});

  void save_world_cache (const GeneratedWorld& world,
                         const std::string& directory);

  // Which world a cache directory holds, read from its header alone. A
  // package that ships a baked world lets this choose the default recipe;
  // the full recipe is still validated when the world loads.
  struct WorldCacheIdentity {
    spatial_extent_t extent;
    int resolution = 0;
    std::uint32_t seed = 0;
    terrain::TerrainGenerationProfile profile {};
  };

  std::optional<WorldCacheIdentity>
  read_world_cache_identity (const std::string& directory);
}

#endif
