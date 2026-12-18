#ifndef MOPPE_GAME_WATER_PRESENTATION_HH
#define MOPPE_GAME_WATER_PRESENTATION_HH

#include <moppe/game/shore_surf.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/watercourse.hh>

#include <span>

namespace moppe::game {
  // The dry patch mask and the coast can be read away from the render
  // thread. Only the uploads borrow a renderer and its staging buffers.
  struct WaterPresentation {
    render::OceanSetup ocean;
    ShoreSurf surf;
    void upload_levels (render::Renderer&, const terrain::WaterSheets&) const;
    void upload_flow (render::Renderer&, const terrain::WaterSheets&) const;
  };
  WaterPresentation
  prepare_water (const terrain::WaterSheets& water,
                 std::span<const terrain::SurfaceElevation> ground,
                 meters_t water_datum,
                 const spatial_extent_t& world_extent);

  // Present the typed water bundle and coarse ocean mesh. The bundle is
  // borrowed for the call; each texture writes its final bytes directly into
  // backend staging storage.
  // The ground under it says which terrain patches are dry.
  void upload_water (render::Renderer& renderer,
                     const terrain::WaterSheets& water,
                     std::span<const terrain::SurfaceElevation> ground,
                     meters_t water_datum,
                     const spatial_extent_t& world_extent);
}

#endif
