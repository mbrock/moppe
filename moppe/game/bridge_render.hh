#ifndef MOPPE_GAME_BRIDGE_RENDER_HH
#define MOPPE_GAME_BRIDGE_RENDER_HH

#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/roads.hh>

#include <vector>

namespace moppe::game {
  // The roads' timber. Their bridges (terrain::RoadBridge) as trestles: a
  // plank deck between kerbs and railings on two stringers, trestles
  // standing in the river every dozen metres or so, and a stone abutment
  // at each end. Along the paved lanes, the guardrails the road surface
  // lays where the ground drops away (terrain::Guardrail): a galvanized
  // W-beam on posts, its ends turned down into the ground. Each bridge,
  // and each stretch of guardrail, is one mesh, drawn at its image
  // nearest the camera.
  class BridgeSurface {
  public:
    void rebuild (render::Renderer& renderer,
                  const map::SurfaceGeometry& surface,
                  const terrain::RoadNetwork& roads,
                  const terrain::RoadSurface& road_surface);
    void clear ();
    void draw (render::Renderer& renderer, const position_t& camera) const;

  private:
    struct Bridge {
      render::MeshPtr mesh;
      // The mesh's origin, inside the period, at height zero.
      plan_position_t centre;
      // How far off it is still drawn.
      meters_t reach = 2500.0f * u::m;
    };
    struct GuardrailChunk {
      std::size_t run_index = 0;
      std::size_t first = 0;
      std::size_t last = 0;
      std::uint32_t seed = 0;
      plan_position_t centre {};
      mutable render::MeshPtr mesh;
    };
    void add_guardrails (const terrain::RoadSurface& roads);
    render::MeshPtr build_guardrail_chunk (render::Renderer& renderer,
                                           const GuardrailChunk& chunk) const;
    std::vector<Bridge> m_bridges;
    std::vector<GuardrailChunk> m_guardrail_chunks;
    const terrain::RoadSurface* m_road_surface = nullptr;
    plan_extent_t m_period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };
}

#endif
