// Bake just the derived maps shipped alongside an existing CPU world.
// Use the game's site planner and play-field compaction. No GPU is needed.
#include <moppe/game/forest.hh>
#include <moppe/game/place_names.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/game/world_places.hh>
#include <moppe/game/world_rasters.hh>
#include <moppe/terrain/readings.hh>

#include <filesystem>
#include <iostream>
#include <stdexcept>

int main (int argc, char** argv) {
  using namespace moppe;
  using namespace moppe::game;
  try {
    if (argc != 3)
      throw std::invalid_argument ("usage: world-raster-bake WORLD OUTPUT");
    const auto id = read_world_cache_identity (argv[1]);
    if (!id)
      throw std::runtime_error ("cannot read world identity");
    WorldParams params;
    params.map_size = id->extent;
    params.resolution = id->resolution;
    const auto recipe = terrain::make_world_recipe (id->extent,
                                                    id->resolution,
                                                    terrain::Seed { id->seed },
                                                    params.water_level,
                                                    id->profile);
    auto world =
      try_load_world_cache (params, recipe, argv[1], WorldCacheLoadMode::Play);
    if (!world)
      throw std::runtime_error ("cannot load the finished world");
    const std::filesystem::path output = argv[2];
    std::filesystem::create_directories (output);
    const auto relief = (output / "relief.bin").string ();
    const auto stand = (output / "stand.bin").string ();

    const auto sea = terrain::surface_elevation_point (params.water_level);
    mov::TrunkField trunks;
    const WorldGround ground { params,
                               *world,
                               trunks,
                               terrain::measure_climatic_relief (
                                 world->surface (), sea) };
    GameSession session (params, world->surface ());
    const auto names = name_places (world->roads (), id->seed);
    const auto routes = name_route_places (
      world->route_graph (), world->roads (), names, id->seed);
    WorldPlaces places;
    places.plan (
      ground, session, id->seed, names, ground.trail_spawn (), routes);
    if (!places.earthworks.empty ())
      world->apply_earthworks (places.earthworks);

    (void)base_relief (*world, { .cache = relief });
    world->enter_play_fields (/*fingerprint=*/true);
    (void)synthesize_global_stand (
      *world, id->seed ^ 0xa34c91e5U, &places.layout, { .cache = stand });
    if (!std::filesystem::is_regular_file (relief) ||
        !std::filesystem::is_regular_file (stand))
      throw std::runtime_error ("could not write both maps");
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "world-raster-bake: " << e.what () << '\n';
    return -1;
  }
}
