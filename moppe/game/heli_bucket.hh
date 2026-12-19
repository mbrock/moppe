#ifndef MOPPE_GAME_HELI_BUCKET_HH
#define MOPPE_GAME_HELI_BUCKET_HH

#include <moppe/game/blob_shadow.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <array>
#include <cstdint>
#include <vector>

namespace moppe::game {
  // One heavy falling parcel in the helicopter's aerial water drop curtain.
  struct BucketWaterDrop {
    position_t position {};
    velocity_t velocity {};
    seconds_t age = 0.0f * u::s;
    seconds_t lifetime = 4.5f * u::s;
    meters_t radius = 0.55f * u::m;
    std::uint32_t drop_id = 0;
    std::uint32_t column = 0;
    std::uint32_t seq = 0;
  };

  // A splash droplet, foaming spray cloud, or rising steam puff from dipping
  // the bucket in water or dropping water onto burning trees.
  struct BucketWaterSplash {
    position_t position {};
    velocity_t velocity {};
    seconds_t age = 0.0f * u::s;
    seconds_t lifetime = 0.9f * u::s;
    meters_t radius = 0.35f * u::m;
    bool steam = false;
    bool droplet = false;
  };

  // Outcome of one helicopter water bucket simulation step, used by the
  // helicopter's flight computer and HUD.
  struct HeliBucketStep {
    position_t bucket_position {};
    force_t hook_pull = force (Vec3 ());
    meters_t hang = 0.0f * u::m;
    proportion_t fill = 0.0f * proportion[one];
    bool scooping = false;
    bool dumping = false;
  };

  // Helicopter firefighting water bucket ("Bambi Bucket") slung beneath the
  // belly hook on a steel cable: dips into open lakes, rivers, or sea to scoop
  // up water, swings under its carried water weight, and opens its bottom dump
  // valve to cascade a wide extinguishing curtain over forest fires.
  class HeliBucket {
  public:
    static constexpr meters_t cable_length = 6.2f * u::m;
    static constexpr meters_t bridle_height = 1.45f * u::m;
    static constexpr meters_t bucket_height = 1.28f * u::m;
    static constexpr meters_t top_radius = 0.88f * u::m;
    static constexpr meters_t bottom_radius = 0.52f * u::m;
    static constexpr meters_t total_hang =
      cable_length + bridle_height + bucket_height * 0.5f;
    static constexpr kilograms_t empty_mass = 60.0f * u::kg;
    static constexpr kilograms_t water_capacity_mass = 680.0f * u::kg;
    static constexpr seconds_t fill_duration = 1.35f * u::s;
    static constexpr seconds_t dump_duration = 1.45f * u::s;

    void clear () {
      m_active = false;
      m_deployed = false;
      m_scooping = false;
      m_dumping = false;
      m_fill = 0.0f * proportion[one];
      m_line_out = 0.0f * u::m;
      m_bucket_pos = position (Vec3 ());
      m_bucket_vel = velocity (Vec3 ());
      m_bucket_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      m_hook_pos = position (Vec3 ());
      m_ring_pos = position (Vec3 ());
      m_drops.clear ();
      m_splashes.clear ();
      m_emit_accum = 0.0f * u::s;
      m_scoop_fx_accum = 0.0f * u::s;
      m_drip_accum = 0.0f * u::s;
      m_drop_id = 1;
      m_seq = 0;
      m_was_dumping = false;
    }

    // Teleports the bucket directly under `hook` with an initial fill level
    // (used for demos and tests).
    void place (const position_t& hook,
                const velocity_t& heli_velocity,
                proportion_t initial_fill,
                bool dumping = false);

    // Advances the slung bucket physics, water dipping/scooping, bottom-valve
    // water drop curtain, terrain/water splashes, and wildfire dousing.
    HeliBucketStep step (seconds_t dt,
                         seconds_t time,
                         bool deployed,
                         bool dumping_requested,
                         const position_t& hook,
                         const velocity_t& heli_velocity,
                         const WorldGround& ground,
                         WildfireSystem& wildfire);

    // Draws the steel sling cable, 6-line spreader bridle, rescue-orange
    // Bambi bucket, bottom dump sock, and shimmering water inside the rim.
    void draw_solid (render::DrawList& dl,
                     BlobShadow* blob,
                     const map::SurfaceGeometry* surface) const;

    // Draws falling aerial water-bomb curtains, foaming rain veil, scoop
    // splashes, and billowing fire steam clouds.
    void draw_water (render::Renderer& renderer,
                     const position_t& camera,
                     proportion_t daylight,
                     seconds_t time,
                     std::uint64_t motion_id = 0) const;

    bool active () const noexcept {
      return m_active;
    }

    proportion_t fill () const noexcept {
      return m_fill;
    }

    void sync_fill (proportion_t fill) noexcept {
      m_fill =
        std::clamp (fill, 0.0f * proportion[one], 1.0f * proportion[one]);
    }

    bool scooping () const noexcept {
      return m_scooping;
    }

    bool dumping () const noexcept {
      return m_dumping;
    }

    position_t position_of_bucket () const noexcept {
      return m_bucket_pos;
    }

    const std::vector<BucketWaterDrop>& drops () const noexcept {
      return m_drops;
    }

    const std::vector<BucketWaterSplash>& splashes () const noexcept {
      return m_splashes;
    }

  private:
    void spawn_scoop_splash (const position_t& surface_pos,
                             const velocity_t& bucket_vel);
    void spawn_drop_impact (const position_t& at,
                            const velocity_t& incoming,
                            proportion_t steam_burst);

    bool m_active = false;
    bool m_deployed = false;
    bool m_scooping = false;
    bool m_dumping = false;
    proportion_t m_fill = 0.0f * proportion[one];
    meters_t m_line_out = 0.0f * u::m;
    position_t m_hook_pos {};
    position_t m_ring_pos {};
    position_t m_bucket_pos {};
    velocity_t m_bucket_vel {};
    direction_t m_bucket_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    std::vector<BucketWaterDrop> m_drops;
    std::vector<BucketWaterSplash> m_splashes;
    seconds_t m_emit_accum = 0.0f * u::s;
    seconds_t m_scoop_fx_accum = 0.0f * u::s;
    seconds_t m_drip_accum = 0.0f * u::s;
    std::uint32_t m_drop_id = 1;
    std::uint32_t m_seq = 0;
    std::uint32_t m_rng = 0xba3b1701u;
    bool m_was_dumping = false;
  };
}

#endif
