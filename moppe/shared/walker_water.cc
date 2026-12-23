#include <moppe/mov/box3d_vec.hh>
#include <moppe/shared/walker.hh>
#include <moppe/shared/water_column.hh>

// A surveyed garden uses Walker without Moppe's streamed ground patches.
// Keep the world-backed water readings in their own archive member.
namespace moppe::game {
  WaterColumn::WaterColumn (const map::SurfaceGeometry& ground,
                            terrain::WaterView water,
                            position_t at)
      : WaterColumn (ground, water, at, [&] {
          const auto* cache = mov::attached_refinement (ground);
          return cache ? cache->sample_height (plan (at)) : std::nullopt;
        }()) {}

  meters_t still_water_at (const WorldParams& world,
                           const map::SurfaceGeometry& surface,
                           terrain::WaterView water,
                           const position_t& at) {
    return WaterColumn (surface, water, at).still (world.water_level);
  }

  terrain::SeaWaves water_waves_at (const map::SurfaceGeometry& surface,
                                    terrain::WaterView water,
                                    const position_t& at,
                                    play_time_t time) {
    return WaterColumn (surface, water, at).waves (time);
  }

  meters_t water_surface_at (const WorldParams& world,
                             const map::SurfaceGeometry& surface,
                             terrain::WaterView water,
                             const position_t& at,
                             play_time_t time) {
    const WaterColumn column (surface, water, at);
    return column.still (world.water_level) + column.waves (time).height;
  }
}
