#include <moppe/game/water_cannon.hh>

#include <moppe/game/fire_truck.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/shared/random.hh>
#include <moppe/spatial/finite.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace water_cannon_parts {
      constexpr std::size_t max_packets = 280;
      constexpr std::size_t max_splashes = 380;
      constexpr seconds_t emit_interval = 0.0075f * u::s;

      using spatial::moved;
    }
  }

  WaterSource WaterSource::monitor (const CarPose& truck,
                                    const FireTruckEquip& equip,
                                    velocity_t carrier) {
    return { .spraying = equip.spraying,
             .nozzle = equip.spraying ? fire_truck_nozzle_pose (truck, equip)
                                      : NozzlePose {},
             .carrier_velocity = carrier,
             .muzzle_speed = WaterCannon::muzzle_speed };
  }

  WaterSource WaterSource::handheld (const NozzlePose& tip,
                                     bool spraying,
                                     velocity_t carrier) {
    return { .spraying = spraying,
             .nozzle = tip,
             .carrier_velocity = carrier,
             .muzzle_speed = WaterCannon::hose_muzzle_speed,
             .stream_scale = .72f * scale_factor[one] };
  }

  std::optional<WaterCannon::Aim>
  WaterCannon::sight (const CarPose& truck,
                      const FireTruckEquip& equip,
                      const WildfireSystem& fire,
                      plan_extent_t period,
                      direction_t look,
                      magnitude_t minimum_alignment) {
    auto target = fire.sight (truck.position, look, period, minimum_alignment);
    if (!target)
      return std::nullopt;
    const auto delta = *target - truck.position;
    const auto distance = libm::hypot (x_of (delta), z_of (delta));
    // Air drag slows a 38 m/s packet on its way to the tree.
    const seconds_t flight = distance / (32.f * (u::m / u::s));
    const auto lift = 2.5f * u::m + .5f * standard_gravity * flight * flight;
    const auto tip = fire_truck_nozzle_pose (truck, equip);
    const auto to =
      displacement_t (*target - tip.origin) + displacement ({}, lift, {});
    const auto project = [&] (direction_t axis) {
      return dot (displacement_value (to), direction_value (axis)) * u::m;
    };
    const auto left = unit_direction (
      cross (direction_value (truck.up), direction_value (truck.forward)));
    const auto forward = project (truck.forward);
    const auto side = project (left);
    return Aim { -libm::atan2 (side, forward),
                 radians_value (libm::atan2 (project (truck.up),
                                             libm::hypot (side, forward))) *
                   inclination[u::rad] };
  }

  void WaterCannon::aim (FireTruckEquip& equip,
                         radians_t target_yaw,
                         inclination_t target_pitch,
                         seconds_t dt) {
    if (!(dt > 0.0f * u::s) || !std::isfinite (seconds_value (dt)) ||
        !std::isfinite (radians_value (target_yaw)) ||
        !std::isfinite (target_pitch.numerical_value_in (u::rad)))
      return;
    if (!std::isfinite (radians_value (equip.cannon_yaw)))
      equip.cannon_yaw = 0.0f * u::rad;
    if (!std::isfinite (equip.cannon_pitch.numerical_value_in (u::rad)))
      equip.cannon_pitch = 0.0f * inclination[u::rad];
    const inclination_t clamped_pitch = std::clamp (
      target_pitch, -0.22f * inclination[u::rad], 0.92f * inclination[u::rad]);
    const radians_t yaw_diff =
      std::remainder (radians_value (target_yaw - equip.cannon_yaw), PI2) *
      u::rad;
    const radians_t max_slew = (4.8f * seconds_value (dt)) * u::rad;
    const radians_t new_yaw =
      std::remainder (
        radians_value (equip.cannon_yaw +
                       std::clamp (yaw_diff, -max_slew, max_slew)),
        PI2) *
      u::rad;
    const radians_t pitch_diff =
      (clamped_pitch - equip.cannon_pitch).numerical_value_in (u::rad) * u::rad;
    const inclination_t new_pitch =
      equip.cannon_pitch +
      radians_value (std::clamp (pitch_diff, -max_slew, max_slew)) *
        inclination[u::rad];
    equip.cannon_yaw = new_yaw;
    equip.cannon_pitch = new_pitch;
  }

  void WaterCannon::spawn_impact (const position_t& at,
                                  const velocity_t& incoming,
                                  proportion_t steam_burst) {
    using namespace water_cannon_parts;
    const speed_t speed =
      std::min (18.0f * (u::m / u::s),
                length (velocity_value (incoming)) * 0.45f * (u::m / u::s));
    // Radial glistening splash droplets exploding outward from impact.
    for (int i = 0; i < 5 && m_splashes.size () < max_splashes; ++i) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      const speed_t spd =
        (2.8f + 5.6f * next_share (m_rng).numerical_value_in (one)) *
          (u::m / u::s) +
        speed * 0.28f;
      const speed_t up =
        (3.0f + 5.4f * next_share (m_rng).numerical_value_in (one)) *
        (u::m / u::s);
      m_splashes.push_back ({
        .position = moved (at, displacement (Vec3 (0.0f, 0.14f, 0.0f))),
        .velocity = velocity (Vec3 (speed_value (spd) * libm::cos (ang),
                                    speed_value (up),
                                    speed_value (spd) * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.42f + 0.36f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.10f + 0.09f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .kind = WaterSplash::Kind::droplet,
      });
    }
    // Fine foaming spray mist cloud at impact.
    if (m_splashes.size () < max_splashes) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      m_splashes.push_back ({
        .position = moved (at, displacement (Vec3 (0.0f, 0.38f, 0.0f))),
        .velocity = velocity (
          Vec3 (1.6f * libm::cos (ang),
                1.4f + 1.6f * next_share (m_rng).numerical_value_in (one),
                1.6f * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.70f + 0.45f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.95f + 0.70f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .kind = WaterSplash::Kind::mist,
      });
    }
    // Dense billowing white steam when water strikes active fire/embers.
    if (steam_burst > 0.05f * proportion[one]) {
      const int n = steam_burst > 0.45f * proportion[one] ? 3 : 2;
      for (int i = 0; i < n && m_splashes.size () < max_splashes; ++i) {
        const radians_t ang =
          (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
        const speed_t spr =
          (0.9f + 1.8f * next_share (m_rng).numerical_value_in (one)) *
          (u::m / u::s);
        m_splashes.push_back ({
          .position = moved (at, displacement (Vec3 (0.0f, 0.45f, 0.0f))),
          .velocity = velocity (
            Vec3 (speed_value (spr) * libm::cos (ang),
                  3.4f + 3.6f * next_share (m_rng).numerical_value_in (one),
                  speed_value (spr) * libm::sin (ang))),
          .age = 0.0f * u::s,
          .lifetime =
            (1.25f + 0.85f * next_share (m_rng).numerical_value_in (one)) *
            u::s,
          .radius =
            (1.30f + 1.25f * steam_burst.numerical_value_in (one)) * u::m,
          .kind = WaterSplash::Kind::steam,
        });
      }
    }
  }

  void WaterCannon::step (seconds_t dt,
                          seconds_t time,
                          const CarPose& truck_pose,
                          const velocity_t& truck_velocity,
                          const FireTruckEquip& equip,
                          const WorldGround& ground,
                          WildfireSystem& wildfire) {
    const auto source =
      WaterSource::monitor (truck_pose, equip, truck_velocity);
    step (dt, time, source, ground, wildfire);
  }

  void WaterCannon::step (seconds_t dt,
                          seconds_t time,
                          const WaterSource& source,
                          const WorldGround& ground,
                          WildfireSystem& wildfire) {
    using namespace water_cannon_parts;
    if (!(dt > 0.0f * u::s) || !std::isfinite (seconds_value (dt)) ||
        !std::isfinite (seconds_value (time)))
      return;
    const seconds_t step_dt = std::min (dt, 0.1f * u::s);
    const scale_factor_t dt_s = seconds_value (step_dt) * scale_factor[one];
    const plan_extent_t period = ground.period ();
    const direction_t wind_dir = wildfire.wind_direction (time);

    const bool valid_source =
      source.spraying && spatial::finite (source.nozzle.origin) &&
      spatial::finite (source.nozzle.direction) &&
      spatial::finite (source.carrier_velocity) &&
      std::isfinite (speed_value (source.muzzle_speed)) &&
      std::isfinite (source.stream_scale.numerical_value_in (one)) &&
      source.stream_scale > 0.0f * scale_factor[one];

    if (valid_source) {
      if (!m_was_spraying) {
        ++m_stream_id;
        m_seq = 0;
        m_emit_accum = emit_interval;
      }
      const NozzlePose& nozzle = source.nozzle;
      const auto pulses = prepare_spray (
        m_packets, max_packets, 1, m_emit_accum, step_dt, emit_interval);
      for (std::size_t pulse = 0; pulse < pulses; ++pulse) {
        const velocity_t jitter = velocity (
          Vec3 ((next_share (m_rng).numerical_value_in (one) - 0.5f) * 0.55f,
                (next_share (m_rng).numerical_value_in (one) - 0.5f) * 0.55f,
                (next_share (m_rng).numerical_value_in (one) - 0.5f) * 0.55f));
        const velocity_t launch = source.carrier_velocity +
                                  velocity (direction_value (nozzle.direction) *
                                            speed_value (source.muzzle_speed)) +
                                  jitter;
        m_packets.push_back ({
          .position = nozzle.origin,
          .velocity = launch,
          .age = 0.0f * u::s,
          .lifetime = 2.8f * u::s,
          .width_scale = source.stream_scale,
          .stream_id = m_stream_id,
          .seq = m_seq++,
        });
      }
    } else {
      m_emit_accum = 0.0f * u::s;
    }
    m_was_spraying = valid_source;

    std::size_t packet_write = 0;
    for (std::size_t read = 0; read < m_packets.size (); ++read) {
      WaterPacket& pkt = m_packets[read];
      pkt.age += step_dt;
      if (pkt.age >= pkt.lifetime)
        continue;
      const speed_t spd =
        length (velocity_value (pkt.velocity)) * (u::m / u::s);
      const scale_factor_t drag =
        std::min (0.5f,
                  0.013f * speed_value (spd) * dt_s.numerical_value_in (one)) *
        scale_factor[one];
      const velocity_t wind_gravity = velocity (
        Vec3 (static_cast<float> (direction_value (wind_dir)[0]) * 1.4f,
              -9.81f,
              static_cast<float> (direction_value (wind_dir)[2]) * 1.4f) *
        dt_s.numerical_value_in (one));
      const velocity_t next_v =
        pkt.velocity * (1.0f - drag.numerical_value_in (one)) + wind_gravity;
      const position_t next_p = moved (
        pkt.position,
        displacement (velocity_value (next_v) * dt_s.numerical_value_in (one)));
      pkt.position = next_p;
      pkt.velocity = next_v;

      // Shed fine aerodynamic spray droplets along the mid/late arc.
      if (pkt.age > 0.25f * u::s && m_splashes.size () < max_splashes &&
          next_share (m_rng) < 0.06f * proportion[one]) {
        const radians_t ang =
          (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
        m_splashes.push_back ({
          .position = pkt.position,
          .velocity = velocity (
            velocity_value (next_v) * 0.55f +
            Vec3 (2.2f * libm::cos (ang), 0.6f, 2.2f * libm::sin (ang))),
          .age = 0.0f * u::s,
          .lifetime = 0.35f * u::s,
          .radius = 0.08f * u::m,
          .kind = WaterSplash::Kind::droplet,
        });
      }

      // Mid-air crown fire dousing as the jet blasts through burning trees.
      const proportion_t crown_steam = wildfire.douse (
        pkt.position,
        3.6f * u::m,
        (0.75f * dt_s.numerical_value_in (one)) * proportion[one],
        period);
      if (crown_steam > 0.12f * proportion[one] &&
          next_share (m_rng) < 0.28f * proportion[one])
        spawn_impact (pkt.position, pkt.velocity, crown_steam);

      const plan_position_t pp = plan (next_p);
      const meters_t ground_y =
        terrain::surface_elevation_value (ground.elevation (pp)) * u::m;
      const meters_t water_y =
        terrain::surface_elevation_value (ground.still_water (pp)) * u::m;
      const meters_t surface_y = std::max (ground_y, water_y);
      const meters_t pkt_y = y_of (next_p);
      if (pkt_y <= surface_y + 0.08f * u::m) {
        const position_t hit = at_height (pp, surface_y + 0.05f * u::m);
        const proportion_t steam =
          wildfire.douse (hit, 4.8f * u::m, 0.14f * proportion[one], period);
        if (next_share (m_rng) < 0.60f * proportion[one] ||
            steam > 0.06f * proportion[one])
          spawn_impact (hit, pkt.velocity, steam);
        continue;
      }
      if (packet_write != read)
        m_packets[packet_write] = pkt;
      ++packet_write;
    }
    m_packets.resize (packet_write);

    advance_splashes (m_splashes, SpraySource::cannon, step_dt, wind_dir);
  }
}
