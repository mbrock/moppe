#pragma once

#include <moppe/frame_workers.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/fine_terrain_cache.hh>

#include <map>

namespace moppe::game {
  class GeneratedWorld;
  struct PlacesPlan;
  namespace cliff {
    struct Build;
  }

  class CliffTiles {
  public:
    void stream (render::Renderer&,
                 mov::TrunkField&,
                 const GeneratedWorld&,
                 const PlacesPlan&,
                 const terrain::FineTerrainCache&,
                 position_t eye,
                 position_t rider,
                 FrameWorkers::Batch&,
                 bool prime);
    void draw (render::Renderer&, position_t eye) const;

  private:
    struct Tile {
      terrain::FineTerrainSnapshot::HeightRevision ground;
      position_t origin {};
      render::MeshPtr mesh;
      std::shared_ptr<cliff::Build> pending;
    };
    std::map<std::uint64_t, Tile> m_tiles;
    plan_extent_t m_period {};
    std::array<int, 4> m_focus {};
    std::uint64_t m_revision = 0;
  };
}
