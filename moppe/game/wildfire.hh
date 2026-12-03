#ifndef MOPPE_GAME_WILDFIRE_HH
#define MOPPE_GAME_WILDFIRE_HH

#include <moppe/game/frame_view.hh>
#include <moppe/game/wildfire_sync.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::game {
  // One forest tree (or dry brush spot) caught in a woodland fire.
  struct BurningTree {
    position_t root {};
    direction_t axis = unit_direction (Vec3 (0, 1, 0));
    meters_t height = 14.0f * u::m;
    meters_t clear = 3.5f * u::m;
    meters_t radius = 0.22f * u::m;
    // Live combustion state (all in 0..1).
    proportion_t intensity = 0.0f * proportion[one];
    proportion_t fuel = 1.0f * proportion[one];
    proportion_t wetness = 0.0f * proportion[one];
    proportion_t steam = 0.0f * proportion[one];
    proportion_t char_mark = 0.0f * proportion[one];
    std::uint32_t seed = 0;
  };

  // Centroid of an active burning stand, for the map, waymarks, and distant
  // smoke columns.
  struct WildfireCluster {
    position_t center {};
    proportion_t peak_intensity = 0.0f * proportion[one];
    std::size_t burning_trees = 0;
  };

  // Dynamic woodland fires anchored to real forest trees: wind-driven spread,
  // radiant crown growth, charring, water cooling, steam bursts, firelight,
  // volumetric flames, rising embers, and towering convective smoke plumes.
  class WildfireSystem {
  public:
    static constexpr std::size_t max_trees = 48;

    void clear () {
      m_trees.clear ();
      m_spread_clock = 0.0f * u::s;
      m_extinguished_total = 0;
      m_just_extinguished = false;
    }

    // Seeds natural forest fire outbreaks in dry wooded stands near the
    // trailhead and further out in the valley.
    void seed_outbreaks (const WorldGround& ground,
                         const mov::TrunkField& trunks,
                         const position_t& spawn,
                         std::uint32_t world_seed);

    // Ignites up to `count` dry forest trees near `near_at` (used for demos
    // and tests; falls back to brush spots if no trunks stand there).
    std::size_t ignite_near (const WorldGround& ground,
                             const mov::TrunkField& trunks,
                             const position_t& near_at,
                             meters_t search_radius,
                             std::size_t count);

    // Advances combustion, wetness evaporation, steam decay, and wind-driven
    // spread to neighbouring dry trees.
    void step (seconds_t dt,
               seconds_t time,
               const WorldGround& ground,
               const mov::TrunkField& trunks);

    // Applies a water impact at `impact` of splash radius `radius` and cooling
    // strength `amount`. Returns the resulting steam intensity (0..1) when
    // water strikes active flames or hot coals.
    proportion_t douse (const position_t& impact,
                        meters_t radius,
                        proportion_t amount,
                        const plan_extent_t& period);

    // Feeds flickering orange firelight from the nearest intense blaze into
    // `frame.lighting`.
    void light_scene (FrameView& frame,
                      seconds_t time,
                      const plan_extent_t& period) const;

    // Draws charred ground soot, glowing ember beds, and scorched glowing
    // bark collars into the solid world draw list.
    void draw_char_and_embers (render::DrawList& dl,
                               const position_t& camera,
                               seconds_t time,
                               const plan_extent_t& period) const;

    // Draws convective smoke plumes, billowing steam, volumetric flames, heat
    // halos, and rising glowing embers.
    void draw_flames_and_smoke (render::Renderer& renderer,
                                const position_t& camera,
                                proportion_t daylight,
                                seconds_t time,
                                const plan_extent_t& period) const;

    const std::vector<BurningTree>& trees () const noexcept {
      return m_trees;
    }

    std::size_t active_count () const noexcept;
    std::size_t extinguished_total () const noexcept {
      return m_extinguished_total;
    }

    // True once when the last burning tree of a fire is put out.
    bool take_extinguished_notice () noexcept {
      const bool v = m_just_extinguished;
      m_just_extinguished = false;
      return v;
    }

    // Prevailing wind driving flame lean, ember drift, and fire spread.
    direction_t wind_direction (seconds_t time) const;

    // Groups currently burning trees into distinct fire outbreaks for HUD
    // waymarks and map markers.
    std::vector<WildfireCluster>
    active_clusters (const plan_extent_t& period) const;

    // Compact snapshot of every tracked burning or charred tree for
    // multiplayer CRDT gossip.
    std::vector<WildfireTreeSnapshot> snapshot () const;

    // Convergently merges remote wildfire state: union of tracked trees
    // (capped at `max_trees`), min(fuel), max(wetness), max(char_mark),
    // min(intensity), and monotone extinguished latch.
    void merge_remote (std::span<const WildfireTreeSnapshot> remote,
                       const plan_extent_t& period,
                       const mov::TrunkField* trunks = nullptr);

  private:
    bool already_tracked (const position_t& root,
                          const plan_extent_t& period) const;

    std::vector<BurningTree> m_trees;
    seconds_t m_spread_clock = 0.0f * u::s;
    std::size_t m_extinguished_total = 0;
    bool m_just_extinguished = false;
  };
}

#endif
