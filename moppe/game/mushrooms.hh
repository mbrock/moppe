#ifndef MOPPE_GAME_MUSHROOMS_HH
#define MOPPE_GAME_MUSHROOMS_HH

#include <moppe/game/basket.hh>
#include <moppe/game/forest.hh>
#include <moppe/game/forest_plan.hh>
#include <moppe/map/surface.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/torus.hh>
#include <moppe/terrain/watercourse.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace moppe::game {
  // How done a mushroom is over the fire (quantities.hh's doneness).
  using doneness_t = quantity<doneness[one], float>;

  // Height as drawn at unit scale, for fitting a portion in the pan.
  meters_t mushroom_stature (MushroomKind kind);

  // What a walker calls it, singular and plural.
  const char* mushroom_name (MushroomKind kind);
  const char* mushroom_plural (MushroomKind kind);
  // Fly agaric is admired, not picked.
  bool mushroom_edible (MushroomKind kind);

  // One mushroom standing on the forest floor. `base` is where its stem
  // enters the ground on the periodic torus; `scale` multiplies its
  // kind's ordinary height.
  struct MushroomSite {
    terrain::torus_position_t base {};
    scale_factor_t scale = 1.0f * scale_factor[one];
    heading_t yaw = 0.0f * heading[si::radian];
    // How far it leans from upright, and which way.
    inclination_t lean = 0.0f * inclination[si::radian];
    heading_t lean_toward = 0.0f * heading[si::radian];
    std::uint32_t seed = 0;
    MushroomKind kind = MushroomKind::chanterelle;
    // How long over a fire: none raw, one fried golden brown, two burnt
    // black.
    doneness_t cooked = 0.0f * doneness[one];
    bool operator== (const MushroomSite&) const = default;
  };

  struct MushroomPlan {
    std::vector<MushroomSite> sites;
    // The world's extent in x and z, which the sites wrap round; zero for
    // none.
    spatial_extent_t period {};
  };

  // A few of the trees host a group of mushrooms in an arc around the
  // trunk, more of them near the trailhead so the first walk finds some.
  // None grow in the trail's tread, the home base, or water.
  [[nodiscard]] MushroomPlan
  plan_mushrooms (const ForestPlan& forest,
                  const map::SurfaceGeometry& surface,
                  const map::SurfaceReadings& readings,
                  const terrain::WaterSheets& water,
                  std::uint32_t seed,
                  meters_t sea_level,
                  const position_t& trailhead);

  // Records one mushroom into `list` at `at` in world space, or as
  // planned in the base copy of the torus. The basket, the pan, and the
  // picking animation pass their own world-space `at`.
  void draw_mushroom (render::DrawList& list,
                      const MushroomSite& site,
                      const position_t& at,
                      bool close = false);
  void draw_mushroom (render::DrawList& list, const MushroomSite& site);

  // The planned mushrooms on the ground: meshes built tile by tile as the
  // player comes near, rebuilt when one of theirs is picked.
  class MushroomPatch {
  public:
    void rebuild (MushroomPlan plan);

    // Initialize lazy per-tile streaming from tile-local forest trees,
    // priming around `focus` so spawn and foraging scripts find mushrooms
    // immediately without retaining whole-world mushroom vectors.
    void begin_streaming (const ForestStreamContext& forest_ctx,
                          std::uint32_t seed,
                          meters_t sea_level,
                          const position_t& trailhead,
                          const position_t& focus,
                          const ForestLandscape* forest = nullptr);

    // Stream mushroom tiles in around `focus` and evict distant tiles while
    // retaining metadata for any picked mushrooms in `m_picked_sites`.
    void update_streaming (const position_t& focus, bool prime = false);

    bool streaming () const noexcept {
      return m_streaming;
    }

    std::size_t mushroom_count () const noexcept {
      return m_streaming ? m_resident_sites.size () : m_plan.sites.size ();
    }

    bool has_site (std::uint32_t index) const noexcept;
    bool is_picked (std::uint32_t index) const;
    const MushroomSite& site (std::uint32_t index) const;

    // The mushroom a walker standing at `feet` and facing `heading` would
    // reach for, if any lies within arm's reach and unpicked.
    std::optional<std::uint32_t>
    within_reach (const position_t& feet, const direction_t& heading) const;

    // The unpicked mushroom nearest `at`, horizontally, within `within`,
    // passing over those in `skip`.
    std::optional<std::uint32_t>
    nearest (const position_t& at,
             meters_t within,
             std::span<const std::uint32_t> skip = {}) const;

    // Every unpicked mushroom within `within` of `at`, horizontally.
    std::vector<std::uint32_t> within (const position_t& at,
                                       meters_t within) const;

    // Brings the ground in line with the basket: anything it holds is no
    // longer standing, and anything only an earlier basket held (one
    // restored from a checkpoint) grows again.
    void follow (const Basket& basket);

    // Someone else picked this one: it no longer stands, though no
    // basket here holds it.
    void take (std::uint32_t index);

    // Where mushroom `index` stands, at the copy of the world nearest
    // `reference`: a walker past the seam sees the ones beyond it.
    position_t base_near (std::uint32_t index,
                          const position_t& reference) const;

    void ground_contacts (std::vector<render::GroundContact>& contacts,
                          position_t eye) const;

    void draw (render::Renderer& renderer,
               const position_t& camera,
               bool shadows = false);

  private:
    struct TileMesh {
      render::MeshPtr mesh;
      bool dirty = true;
      // The envelope includes picked mushrooms so restoring a basket
      // never needs to recompute it. Refit when sites move, enter or leave.
      struct Heights {
        meters_t low, high;
      };
      std::optional<Heights> heights;
      void sites_changed () {
        heights.reset ();
        dirty = true;
      }
    };

    std::uint64_t tile_key (int x, int z) const;
    int tile_x (meters_t x) const;
    int tile_z (meters_t z) const;
    TileMesh* mesh_at (const terrain::torus_position_t& at);

    // Reconcile just the sites that changed under this forest tile.
    void remove_site (std::uint32_t id);
    void
    load_forest_tile (int wx, int wz, const terrain::FineTerrainSnapshot* fine);
    void evict_forest_tile (int wx, int wz);

    struct Focus {
      int x, z;
      std::uint64_t revision;
      bool operator== (const Focus&) const = default;
    };
    std::optional<Focus> m_settled;
    bool m_streaming = false;
    ForestStreamContext m_forest_ctx {};
    const ForestLandscape* m_forest = nullptr;
    std::uint32_t m_stream_seed = 0;
    meters_t m_sea_level = 0.0f * u::m;
    position_t m_trailhead {};
    int m_forest_tiles_x = 0;
    int m_forest_tiles_z = 0;
    struct LoadedForestTile {
      std::vector<std::uint32_t> ids;
      // fine_ground_signature when it was planned.
      terrain::FineTerrainSnapshot::HeightRevision fine_ground {};
    };
    std::unordered_map<std::uint64_t, LoadedForestTile> m_loaded_forest_tiles;
    std::unordered_map<std::uint32_t, MushroomSite> m_resident_sites;
    std::unordered_map<std::uint32_t, MushroomSite> m_picked_sites;
    std::unordered_set<std::uint32_t> m_picked_ids;
    MushroomPlan m_plan;
    // The tiles' size and how many there are to the world (none counted
    // when the plan does not wrap).
    meters_t m_tile_x = 16.0f * si::metre;
    meters_t m_tile_z = 16.0f * si::metre;
    int m_tiles_x = 0;
    int m_tiles_z = 0;
    std::vector<bool> m_picked;
    // The basket's picks as last followed.
    std::vector<std::uint32_t> m_followed;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> m_tiles;
    // Only recently visible tiles; empty meshes stay cached too.
    std::unordered_map<std::uint64_t, TileMesh> m_meshes;
  };
}

#endif
