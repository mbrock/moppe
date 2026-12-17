#include <moppe/game/terrain.hh>
#include <moppe/site/wiki/simulation.hh>
#include <tests/recording_renderer.hh>

#include <algorithm>

namespace moppe::site {
  void rings (const Lanes& controls, Trace& samples) {
    // Repeat a single flat chunk with metre spacing. A wide orthographic
    // view keeps the rings behind the camera in the draw list too.
    constexpr int side = render::terrain_chunk_cells;
    constexpr int patch = render::terrain_patch_cells;
    game::WorldParams world;
    world.resolution = side;
    world.map_size = spatial_extent_in_metres (Vec3 (side, 1, side));
    map::SurfaceGeometry flat (
      terrain::TerrainDomain (side, side, world.map_size));
    std::ranges::fill (spatial::get<terrain::surface_elevation> (flat),
                       terrain::surface_elevation_point (0 * u::m));
    test::RecordingRenderer recorder;
    game::Terrain land;
    land.setup (recorder, flat, world, {});
    Mat4 view;
    view.set (0, 0, 1.0f / 2048);
    view.set (1, 1, 0);
    view.set (2, 1, 1.0f / 1024);
    land.render (recorder,
                 position (Vec3 (controls[0], controls[1], 0)),
                 view,
                 4000 * u::m);

    // One lookup per patch, retaining the size of its actual draw.
    constexpr int width = 4096 / patch, height = 2048 / patch;
    samples.resize (width * height);
    for (const auto& draw : recorder.terrain_chunks) {
      const int left = (draw.x0 + int (draw.offset_x)) / patch + width / 2;
      const int top = (draw.z0 + int (draw.offset_z)) / patch + height / 2;
      const int span = draw.cells / patch;
      for (int z = std::max (0, top); z < std::min (height, top + span); ++z)
        for (int x = std::max (0, left); x < std::min (width, left + span); ++x)
          samples[z * width + x] = { float (draw.lod), float (draw.cells) };
    }
  }
}
