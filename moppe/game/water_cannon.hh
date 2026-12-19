#ifndef MOPPE_GAME_WATER_CANNON_HH
#define MOPPE_GAME_WATER_CANNON_HH

#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/renderer.hh>

#include <cstdint>
#include <vector>

namespace moppe::game {
  // One ballistic packet in the high-pressure water jet.
  struct WaterPacket {
    position_t position {};
    velocity_t velocity {};
    seconds_t age = 0.0f * u::s;
    seconds_t lifetime = 2.6f * u::s;
    scale_factor_t width_scale = 1.0f * scale_factor[one];
    std::uint32_t stream_id = 0;
    std::uint32_t seq = 0;
  };

  // Emission parameters for a water nozzle (roof monitor or handheld hose).
  struct WaterSource {
    bool spraying = false;
    NozzlePose nozzle {};
    velocity_t carrier_velocity {};
    speed_t muzzle_speed = 38.0f * (u::m / u::s);
    scale_factor_t stream_scale = 1.0f * scale_factor[one];
  };

  // A splashing water droplet or billowing mist puff spawned on impact.
  struct WaterSplash {
    position_t position {};
    velocity_t velocity {};
    seconds_t age = 0.0f * u::s;
    seconds_t lifetime = 0.7f * u::s;
    meters_t radius = 0.25f * u::m;
    bool steam = false;
    bool droplet = false;
  };

  // High-pressure fire-truck roof water cannon: smooth turret tracking,
  // ballistic water stream with air drag, ground/tree impact splashes, fire
  // extinguishment, and layered jet/mist/droplet rendering.
  class WaterCannon {
  public:
    static constexpr speed_t muzzle_speed = 38.0f * (u::m / u::s);
    static constexpr speed_t hose_muzzle_speed = 29.0f * (u::m / u::s);

    void clear () {
      m_packets.clear ();
      m_splashes.clear ();
      m_emit_accum = 0.0f * u::s;
      m_stream_id = 1;
      m_seq = 0;
      m_was_spraying = false;
    }

    // Slews the roof monitor smoothly toward the driver's desired yaw/pitch.
    static void aim (FireTruckEquip& equip,
                     radians_t target_yaw,
                     inclination_t target_pitch,
                     seconds_t dt);

    // Emits new water packets from any pressurized nozzle (roof monitor or
    // handheld fire hose), integrates ballistic motion, resolves terrain/fire
    // impacts, and cools wildfires.
    void step (seconds_t dt,
               seconds_t time,
               const WaterSource& source,
               const WorldGround& ground,
               WildfireSystem& wildfire);

    // Convenience overload for the fire truck's roof water cannon.
    void step (seconds_t dt,
               seconds_t time,
               const CarPose& truck_pose,
               const velocity_t& truck_velocity,
               const FireTruckEquip& equip,
               const WorldGround& ground,
               WildfireSystem& wildfire);

    // Draws the coherent high-pressure core stream ribbon, aerated spray
    // envelope, and glistening impact droplets & mist.
    void draw (render::Renderer& renderer,
               const position_t& camera,
               proportion_t daylight,
               seconds_t time,
               std::uint64_t motion_id = 0) const;

    const std::vector<WaterPacket>& packets () const noexcept {
      return m_packets;
    }

    const std::vector<WaterSplash>& splashes () const noexcept {
      return m_splashes;
    }

  private:
    void spawn_impact (const position_t& at,
                       const velocity_t& incoming,
                       proportion_t steam_burst);

    std::vector<WaterPacket> m_packets;
    std::vector<WaterSplash> m_splashes;
    seconds_t m_emit_accum = 0.0f * u::s;
    std::uint32_t m_stream_id = 1;
    std::uint32_t m_seq = 0;
    std::uint32_t m_rng = 0x51a54a11u;
    bool m_was_spraying = false;
  };
}

#endif
