#ifndef MOPPE_GAME_WILDFIRE_HH
#define MOPPE_GAME_WILDFIRE_HH

#include <moppe/game/frame_view.hh>
#include <moppe/game/game_clock.hh>
#include <moppe/game/wildfire_sync.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace moppe::game {
  struct PostGraph;

  struct FireAccess {
    const PostGraph& graph;
    plan_position_t garage;
  };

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
    // Keep a radar lock tied to this stand as other stands burn out.
    std::uint32_t anchor_seed = 0;
    position_t center {};
    proportion_t peak_intensity = 0.0f * proportion[one];
    std::size_t burning_trees = 0;
  };

  // Dynamic woodland fires anchored to real forest trees: wind-driven spread,
  // radiant crown growth, charring, water cooling, steam bursts, firelight,
  // volumetric flames, rising embers, and towering convective smoke plumes.
  class WildfireSystem {
  public:
    // History and co-op snapshots retain charred trees as well as live ones.
    static constexpr std::size_t max_trees = 256;

    void clear () {
      m_trees.clear ();
      m_spread_clock = 0.0f * u::s;
      m_spread_cursor = 0;
      m_spread_limit = max_trees;
      m_extinguished_total = 0;
      m_just_extinguished = false;
      m_ambient = false;
      m_current_day = 0;
      m_days_elapsed = 0;
      m_last_fire_day = 0;
      m_daily_outbreak_notice = 0;
    }

    // Find one dry stand within driving distance of the trailhead.
    void seed_outbreaks (const WorldGround& ground,
                         const mov::TrunkField& trunks,
                         const position_t& spawn,
                         std::uint32_t world_seed,
                         clock_time_t day_hours = clock_time (9.0),
                         std::optional<FireAccess> access = {});

    // At most one new outbreak, after a whole day without an active fire.
    // Sleeping or advancing the clock never queues missed outbreaks.
    std::size_t advance_day (clock_time_t day_hours,
                             const WorldGround& ground,
                             const mov::TrunkField& trunks);

    // Ignites up to `count` dry forest trees near `near_at` (used for demos
    // and tests; falls back to brush spots if no trunks stand there).
    std::size_t ignite_near (const WorldGround& ground,
                             const mov::TrunkField& trunks,
                             const position_t& near_at,
                             meters_t search_radius,
                             std::size_t count);

    // The active trunk closest to a hose or monitor sightline within
    // spraying distance, in the unwrapped frame of the person aiming.
    std::optional<position_t> sight (position_t from,
                                     direction_t look,
                                     plan_extent_t period,
                                     magnitude_t minimum_alignment) const;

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
                                const FrameView& frame,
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

    // Returns how many new daily outbreaks just broke out, then clears it.
    std::size_t take_new_outbreaks_notice () noexcept {
      const std::size_t n = m_daily_outbreak_notice;
      m_daily_outbreak_notice = 0;
      return n;
    }

    int days_elapsed () const noexcept {
      return m_days_elapsed;
    }

    // Prevailing wind driving flame lean, ember drift, and fire spread.
    static direction_t wind_direction (seconds_t time);

    // Even if each tree burns on its own, a survey always fits. Its
    // span lasts until the caller uses the same storage again.
    using Survey = std::array<WildfireCluster, max_trees>;
    std::span<const WildfireCluster>
    active_clusters (const plan_extent_t& period, Survey& survey) const;
    std::size_t active_cluster_count (const plan_extent_t& period) const;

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
    std::size_t ignite_trunks_only (const WorldGround& ground,
                                    const mov::TrunkField& trunks,
                                    const position_t& near_at,
                                    meters_t search_radius,
                                    std::size_t count);
    bool seed_stand (const WorldGround& ground,
                     const mov::TrunkField& trunks,
                     std::optional<FireAccess> access = {});
    void prune_extinguished (std::size_t slots_needed);
    void check_extinguished (std::size_t previous_total);

    std::vector<BurningTree> m_trees;
    seconds_t m_spread_clock = 0.0f * u::s;
    std::size_t m_spread_cursor = 0;
    std::size_t m_spread_limit = max_trees;
    std::size_t m_extinguished_total = 0;
    bool m_just_extinguished = false;
    bool m_ambient = false;
    position_t m_anchor {};
    std::uint32_t m_world_seed = 0;
    int m_current_day = 0;
    int m_days_elapsed = 0;
    int m_last_fire_day = 0;
    std::size_t m_daily_outbreak_notice = 0;
  };
}

#endif
