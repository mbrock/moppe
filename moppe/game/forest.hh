#ifndef MOPPE_GAME_FOREST_HH
#define MOPPE_GAME_FOREST_HH

#include <moppe/game/forest_plan.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace moppe::game {
  // How tall a planned tree stands.
  meters_t tree_height (const ForestSite& site) noexcept;

  // Presentation owner for the global population. The game keeps typed sites;
  // the renderer keeps compact GPU instances and decides projected detail.
  // No complete tree mesh is retained on the CPU.
  class ForestLandscape {
  public:
    void rebuild (render::Renderer& renderer,
                  const map::SurfaceGeometry& surface,
                  const map::SurfaceReadings& readings,
                  const terrain::WaterSheets& water,
                  std::uint32_t seed);
    void rebuild (render::Renderer& renderer, const ForestPlan& plan);
    void draw (render::Renderer& renderer) const;

    std::size_t tree_count () const noexcept {
      return m_tree_count;
    }

    std::size_t resident_bytes () const noexcept {
      return m_resident_bytes;
    }

    // Trunk colliders matching the presented trees.
    const spatial::LargeVector<mov::Trunk>& trunks () const noexcept {
      return m_trunks;
    }

    // Collision ownership moves to TrunkField once places are built.
    void release_trunks () {
      spatial::LargeVector<mov::Trunk> ().swap (m_trunks);
    }

    // How thickly fallen leaves cover the ground at a place, from zero to
    // one: the turned leaf area of the broadleaves standing around it.
    proportion_t litter_at (const plan_position_t& at) const;

  private:
    std::size_t m_tree_count = 0;
    std::size_t m_resident_bytes = 0;
    spatial::LargeVector<mov::Trunk> m_trunks;
    std::vector<std::uint8_t> m_litter;
    std::uint32_t m_litter_size = 0;
    spatial_extent_t m_period {};
  };
}

#endif
