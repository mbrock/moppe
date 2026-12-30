#ifndef MOPPE_GAME_FOREST_HH
#define MOPPE_GAME_FOREST_HH

#include <moppe/game/forest_plan.hh>
#include <moppe/game/landscape_stream.hh>
#include <moppe/game/raster_files.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/season.hh>
#include <moppe/terrain/fine_terrain_cache.hh>

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace moppe::game {
  class GeneratedWorld;
  struct PlacesPlan;

  // How tall a planned tree stands.
  meters_t tree_height (const ForestSite& site) noexcept;

  // Elevation band over which broadleaves turn to autumn colour.
  struct AutumnBand {
    meters_t low = 0.0f * u::m;
    meters_t span = 1.0f * u::m;
    std::uint32_t width_laps = 1;
  };

  // Global stand rasters synthesized directly from surface readings once at
  // world activation so GI and distant canopy shading cover the whole world
  // regardless of which forest tiles are currently streamed in.
  struct GlobalStandRasters {
    std::vector<std::uint8_t> closure_rgba;
    std::uint32_t closure_size = 0;
    std::vector<std::uint8_t> species_rgba;
    std::uint32_t species_size = 0;
    std::vector<std::uint8_t> litter;
    std::uint32_t litter_size = 0;
    AutumnBand autumn {};
  };

  // Inputs for tile-local deterministic forest generation.
  struct ForestStreamContext {
    const GeneratedWorld* generated = nullptr;
    const PlacesPlan* places = nullptr;
    const terrain::FineTerrainCache* fine_terrain = nullptr;
    std::uint32_t seed = 0;
    meters_t spacing = 5.0f * u::m;
    bool operator== (const ForestStreamContext&) const = default;
  };

  int forest_tile_count (meters_t period);

  // Synthesize the global 1024^2 canopy closure & leaf litter sheets plus
  // analytic autumn elevation quantiles directly from world fields.
  [[nodiscard]] GlobalStandRasters
  synthesize_global_stand (const GeneratedWorld& generated,
                           std::uint32_t seed,
                           const PlacesPlan* places = nullptr,
                           const RasterFiles& files = {});

  // Plan and present one periodic forest tile deterministically using
  // micro-cell hashed proposals and 1-hop local Matérn-II thinning.
  // Output instances carry collision-free `id`s and exclude any felled IDs.
  void
  plan_forest_tile (const ForestStreamContext& ctx,
                    const AutumnBand& autumn,
                    int tiles_x,
                    int tiles_z,
                    int tx,
                    int tz,
                    const std::unordered_set<std::uint32_t>& felled_ids,
                    std::vector<render::ForestInstance>& out_instances,
                    std::vector<mov::Trunk>* out_trunks = nullptr,
                    const terrain::FineTerrainSnapshot* fine_snap = nullptr);

  // Presentation owner for the forest. Supports both whole-world rebuilds (for
  // small test fixtures) and extent-agnostic per-tile streaming.
  class ForestLandscape {
  public:
    void rebuild (render::Renderer& renderer,
                  const map::SurfaceGeometry& surface,
                  const map::SurfaceReadings& readings,
                  const terrain::WaterSheets& water,
                  std::uint32_t seed);
    void rebuild (render::Renderer& renderer, const ForestPlan& plan);

    // Initialize streaming mode: synthesizes global stand rasters once, sets
    // up the fixed-budget GPU block pool, and primes tiles around `focus`.
    void
    begin_streaming (render::Renderer& renderer,
                     const ForestStreamContext& ctx,
                     const position_t& focus,
                     mov::TrunkField& trunk_field,
                     const RasterFiles& files = {},
                     render::ContactView contacts = render::ContactView::off);

    // Advance tile streaming around `visual_focus` (camera) and
    // `physics_focus` (player/vehicle), evicting far tiles, loading near tiles
    // within a per-frame budget, and re-snapping tiles when fine terrain
    // refines under them.
    void update_streaming (render::Renderer& renderer,
                           const position_t& visual_focus,
                           const position_t& physics_focus,
                           mov::TrunkField& trunk_field,
                           bool teleport_cut = false,
                           FrameWorkers::Batch* batch = nullptr);

    const ForestStreamContext& stream_context () const {
      return m_ctx;
    }

    // The original trees around the player, if still available. Valid
    // until the next streaming update. An empty tile is a cache hit too.
    const std::vector<render::ForestInstance>* uncut_tile (
      int x, int z, terrain::FineTerrainSnapshot::HeightRevision ground) const;

    // Record a felled tree's stable ID so evicted/reloaded tiles never
    // resurrect it.
    void mark_felled (std::uint32_t tree_id);

    // Feed the local ray scene without changing physics residency.
    void cast_trunks (render::TrunkCasters& casters,
                      const mov::TrunkField& field,
                      const position_t& eye) const;

    void root_contacts (std::vector<render::GroundContact>& contacts,
                        const mov::TrunkField& field,
                        const position_t& eye) const;

    // The trunks of whole tiles, for a survey that asks about the same
    // trees many times over. Any number of threads can share one while
    // the fine terrain and the felled trees stay as they are.
    struct TrunkPlans {
      std::mutex mutex;
      std::unordered_map<std::uint64_t, std::vector<mov::Trunk>> tiles;
    };

    // Query trunks within `reach` of `centre` anywhere on the torus,
    // generating uncached tiles on demand. Only `plans` retains them.
    [[nodiscard]] std::vector<mov::Trunk>
    gather_trunks (const position_t& centre,
                   meters_t reach,
                   TrunkPlans* plans = nullptr) const;

    void draw (render::Renderer& renderer) const;

    bool streaming () const noexcept {
      return m_streaming;
    }

    std::size_t tree_count () const noexcept {
      return m_tree_count;
    }

    std::size_t resident_bytes () const noexcept {
      return m_resident_bytes + m_tiles.host_bytes ();
    }

    // Trunk colliders matching the presented trees (non-streaming path).
    const spatial::LargeVector<mov::Trunk>& trunks () const noexcept {
      return m_trunks;
    }

    // How thickly fallen leaves cover the ground at a place, from zero to
    // one: the turned leaf area of the broadleaves standing around it.
    proportion_t litter_at (const plan_position_t& at) const;

  private:
    void visit_standing (const mov::TrunkField& field,
                         const position_t& eye,
                         auto visit) const;

    bool m_streaming = false;
    std::optional<int> m_foliage_stage;
    RasterFiles m_stand_files;
    void refresh_stand (render::Renderer& renderer);
    ForestStreamContext m_ctx {};
    AutumnBand m_autumn {};
    int m_tiles_x = 0;
    int m_tiles_z = 0;
    LandscapeStream<render::ForestInstance> m_tiles;
    std::unordered_set<std::uint32_t> m_felled_ids;
    std::size_t m_tree_count = 0;
    std::size_t m_resident_bytes = 0;
    spatial::LargeVector<mov::Trunk> m_trunks;
    std::vector<std::uint8_t> m_litter;
    std::uint32_t m_litter_size = 0;
    spatial_extent_t m_period {};
  };
}

#endif
