#ifndef MOPPE_GAME_BRIDGE_RENDER_HH
#define MOPPE_GAME_BRIDGE_RENDER_HH

#include <moppe/game/build_steps.hh>
#include <moppe/game/trail_bridges.hh>
#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/terrain/roads.hh>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace moppe::game {
  struct MarketDay;

  // Read against the original verge, in the same order as the other
  // roadside craft. Paint after we know what has grown over the walk.
  struct TrailBlaze {
    SiteFrame stake;
    scale_factor_t shade;
    bool kept;
  };

  // Tiered road & trail crossings (terrain::RoadBridge), bog duckboard
  // boardwalks (spänger) on wet trails, galvanized guardrails, and Swedish
  // roadside craft (highway snow-marker poles, carved granite kilometer
  // milestones, and hiking trail blaze stakes). Each bridge, boardwalk run,
  // and roadside furniture chunk is baked into a distance-culled mesh drawn
  // at its image nearest the camera.
  class BridgeSurface {
  public:
    using TrailTest = std::function<bool (plan_position_t)>;
    // Returns water surface elevation when a trail crosses open or flowing
    // water, or std::nullopt on dry ground.
    using StreamWaterQuery = TrailBridges::Water;

    std::shared_ptr<const TrailBridges> trail_bridges () const {
      return m_trails;
    }

    // Advance on the render thread between survey frames. The inputs
    // are borrowed until the last batch, which returns true.
    BuildSteps begin_rebuild (render::Renderer& renderer,
                              const map::SurfaceGeometry& surface,
                              const terrain::RoadNetwork& roads,
                              const terrain::RoadSurface& road_surface,
                              StreamWaterQuery stream_water = {},
                              std::span<const terrain::DownhillRun> runs = {},
                              std::vector<TrailBlaze>* later = nullptr);
    BuildSteps paint_trails (render::Renderer&,
                             std::span<const TrailBlaze>,
                             const MarketDay* = nullptr);
    void rebuild (render::Renderer& renderer,
                  const map::SurfaceGeometry& surface,
                  const terrain::RoadNetwork& roads,
                  const terrain::RoadSurface& road_surface,
                  const StreamWaterQuery& stream_water = {});
    // Lay duckboards only after the yards, farms and tracks are known.
    // Test the bog at trail samples and the clearings at plank scale.
    void lay_boardwalks (render::Renderer& renderer,
                         const map::SurfaceGeometry& surface,
                         const terrain::RoadNetwork& roads,
                         const TrailTest& is_bog,
                         const TrailTest& cleared);
    // Append once to the new field after paint_trails and lay_boardwalks.
    // Road decks and guardrails are already owned by GroundPatch.
    void append_obstacles (mov::TrunkField& field) const;
    void clear ();
    void draw (render::Renderer& renderer, const position_t& camera) const;
    void ground_contacts (std::vector<render::GroundContact>& contacts,
                          position_t eye) const;
    // Warm amber twilight halos on major Highway & CountryRoad bridge ends.
    void draw_glows (render::Renderer& renderer,
                     const position_t& camera,
                     proportion_t daylight,
                     seconds_t time) const;

    std::size_t bridge_count () const noexcept {
      return m_bridge_count;
    }
    std::size_t lantern_count () const noexcept {
      return m_lanterns.size ();
    }
    std::size_t boardwalk_count () const noexcept {
      return m_boardwalks.size ();
    }
    std::size_t furniture_count () const noexcept {
      return m_furniture_count;
    }
    std::size_t culvert_count () const noexcept {
      return m_culvert_count;
    }

  private:
    struct Builder;
    struct FineParts;
    struct Bridge {
      render::MeshPtr mesh;
      // The mesh's origin, inside the period, at height zero.
      plan_position_t centre;
      // How far off it is still drawn.
      meters_t reach = 2500.0f * u::m;
      // The members too fine to read from farther than `detail_reach`,
      // made into `detail` only while the camera is about that close.
      std::shared_ptr<const FineParts> fine {};
      meters_t detail_reach {};
      mutable render::MeshPtr detail {};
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
    // The baked decks borrow this relief tile.
    render::TexturePtr m_timber;
    std::shared_ptr<TrailBridges> m_trails;
    std::vector<Bridge> m_bridges;
    std::vector<Bridge> m_boardwalks;
    std::vector<mov::SolidBox> m_roadside_boxes, m_boardwalk_boxes;
    std::vector<GuardrailChunk> m_guardrail_chunks;
    std::vector<position_t> m_lanterns;
    std::vector<render::GroundContact> m_footings;
    meters_t m_footing_reach {};
    std::size_t m_bridge_count = 0;
    std::size_t m_furniture_count = 0;
    std::size_t m_culvert_count = 0;
    const terrain::RoadSurface* m_road_surface = nullptr;
    plan_extent_t m_period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };
}

#endif
