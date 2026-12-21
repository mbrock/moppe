#ifndef MOPPE_GAME_BOULDERS_HH
#define MOPPE_GAME_BOULDERS_HH

#include <moppe/game/landscape_stream.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/watercourse.hh>

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace moppe::game {
  class GeneratedWorld;
  struct PlacesPlan;
  struct RiverStones;
  // One stone, already settled into the ground. Loose stones have their
  // centre above ground. A bedded block exposes only its upper part, with
  // the long axis and mineral colour shared by its adjoining faces.
  struct BoulderSite {
    position_t centre {};
    terrain::TerrainNormal normal {};
    meters_t radius {};
    map::SurfaceMoisture moisture {};
    std::uint32_t seed = 0;
    // Collides whatever its size: a stone standing out of the water that a
    // walker may step onto.
    bool solid = false;
    render::RockBed bed {};
  };

  // Road cuts exclude rocks. A raised deck can leave room for the
  // riverbed below it, including stones a walker can stand on.
  bool boulder_clears_road (const BoulderSite& site,
                            const terrain::RoadSurface& roads);

  // A row of stepping stones across running water, from the dry ground on
  // one bank to the other's.
  struct StoneCrossing {
    position_t from {};
    position_t to {};
  };

  struct BoulderPlan {
    spatial::LargeVector<BoulderSite> sites;
    std::vector<StoneCrossing> crossings;
    spatial_extent_t period {};
  };

  // A boulder is broader than it is tall, and a third of its radius lies
  // buried, so the planner, the collider, and the shader agree on its shape.
  inline constexpr proportion_t boulder_squash = 0.7f * proportion[one];
  inline constexpr proportion_t boulder_burial = 0.3f * proportion[one];

  // Where the world's history would have left rock: talus on steep eroded
  // slopes, scree below cliffs, cobbles along still water, erratics on the
  // fells and jointed outcrops on dry rock ridges. Rocks are scarce on the
  // forest floor and in lush meadows and absent from the trail tread, the
  // home base, and deep water. A jittered lattice of candidates is thinned
  // by that rockiness and by low-frequency clustering, so rocks come in
  // groups, and larger rocks gather a few smaller ones around them. Running
  // water sorts its own stones by what it can move (river_stones.hh), and
  // those join the plan after the lattice's.
  [[nodiscard]] BoulderPlan plan_boulders (const map::SurfaceGeometry& surface,
                                           const map::SurfaceReadings& readings,
                                           const terrain::WaterSheets& water,
                                           const terrain::RiverNetwork& rivers,
                                           std::uint32_t seed,
                                           terrain::SurfaceElevation sea_level,
                                           meters_t land_relief);

  // Inputs for tile-local streaming boulder generation.
  struct BoulderStreamContext {
    const GeneratedWorld* generated = nullptr;
    const PlacesPlan* places = nullptr;
    const terrain::FineTerrainCache* fine_terrain = nullptr;
    std::uint32_t seed = 0;
    terrain::SurfaceElevation sea_level {};
    meters_t land_relief = 1.0f * u::m;
  };

  // Presentation owner for rocks: supports both whole-world rebuilds (for
  // small test fixtures) and extent-agnostic per-tile streaming.
  class BoulderLandscape {
  public:
    void rebuild (render::Renderer& renderer, const BoulderPlan& plan);

    // Bucket pre-planned river-channel stones into 128 m tiles before play
    // fields drop full hydrology/water columns.
    void set_river_stones (RiverStones river, spatial_extent_t period);

    // Initialize streaming mode: allocates the fixed GPU pool and primes
    // boulder tiles around `focus`.
    void begin_streaming (render::Renderer& renderer,
                          const BoulderStreamContext& ctx,
                          const position_t& focus,
                          mov::TrunkField& trunk_field);

    // Advance boulder tile streaming around camera (`visual_focus`) and
    // player/vehicle (`physics_focus`).
    void update_streaming (render::Renderer& renderer,
                           const position_t& visual_focus,
                           const position_t& physics_focus,
                           mov::TrunkField& trunk_field,
                           bool teleport_cut = false,
                           FrameWorkers::Batch* batch = nullptr);

    void draw (render::Renderer& renderer) const;

    bool streaming () const noexcept {
      return m_streaming;
    }

    std::size_t boulder_count () const noexcept {
      return m_boulder_count;
    }

    // Short buried capsules in the shape of the larger boulders and of the
    // solid stones in water. Stones a dirt bike simply rides over have none.
    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
    }

    // Collision ownership moves to TrunkField once obstacles are settled.
    void release_colliders () {
      std::vector<mov::Trunk> ().swap (m_colliders);
    }

  private:
    static std::uint64_t tile_key (int tx, int tz) noexcept {
      return (static_cast<std::uint64_t> (static_cast<std::uint32_t> (tx))
              << 32) |
             static_cast<std::uint32_t> (tz);
    }

    void
    plan_tile (int tx,
               int tz,
               std::vector<render::BoulderInstance>& out_instances,
               std::vector<mov::Trunk>* out_colliders,
               const terrain::FineTerrainSnapshot* fine_snap = nullptr) const;

    bool m_streaming = false;
    BoulderStreamContext m_ctx {};
    spatial_extent_t m_period {};
    int m_tiles_x = 0;
    int m_tiles_z = 0;
    std::unordered_map<std::uint64_t, std::vector<BoulderSite>> m_river_tiles;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>>
      m_tile_reaches;
    LandscapeStream<render::BoulderInstance> m_tiles;
    std::size_t m_boulder_count = 0;
    std::vector<mov::Trunk> m_colliders;
  };
}

#endif
