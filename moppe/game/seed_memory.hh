#ifndef MOPPE_GAME_SEED_MEMORY_HH
#define MOPPE_GAME_SEED_MEMORY_HH

#include <moppe/shared/world.hh>
#include <moppe/terrain/world_recipe.hh>

namespace moppe::game {
  // An ordinary launch returns to the world you last played rather than a new
  // one. The memory is stable across builds and keyed by generation profile
  // and resolution; the finished-world cache validates the complete recipe.
  void remember_seed (const WorldParams& world,
                      terrain::TerrainGenerationProfile profile,
                      int seed);

  // Preserve a saved seed, then try the land shipped for this exact
  // recipe, falling back to a fresh seed for an unpackaged world.
  int select_launch_seed (const WorldParams& world,
                          terrain::TerrainGenerationProfile profile,
                          int saved,
                          int fresh);

  // Called only when the launch has not already selected a seed.
  int remembered_seed (const WorldParams& world,
                       terrain::TerrainGenerationProfile profile);

  // Drop obsolete build-keyed terrain, seed, and finished-world caches left by
  // older versions. Keep current and newer default worlds and all named ones.
  void prune_obsolete_terrain_caches ();
}

#endif
