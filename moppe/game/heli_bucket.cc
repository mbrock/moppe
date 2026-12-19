#include <moppe/game/heli_bucket.hh>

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
    namespace heli_bucket_parts {
      constexpr int physics_substeps = 4;
      constexpr std::size_t max_drops = 360;
      constexpr std::size_t max_splashes = 420;
      constexpr seconds_t drop_emit_interval = 0.016f * u::s;
      constexpr meters_t min_scoop_depth = 0.25f * u::m;
      constexpr speed_t reel_out_speed = 6.5f * (u::m / u::s);
      constexpr speed_t reel_in_speed = 7.5f * (u::m / u::s);

      using spatial::moved;

    }
  }

  void HeliBucket::place (const position_t& hook,
                          const velocity_t& heli_velocity,
                          proportion_t initial_fill,
                          bool dumping) {
    using namespace heli_bucket_parts;
    if (!spatial::finite (hook) || !spatial::finite (heli_velocity))
      return;
    m_active = true;
    m_deployed = true;
    m_fill = std::isfinite (initial_fill.numerical_value_in (one))
               ? std::clamp (
                   initial_fill, 0.0f * proportion[one], 1.0f * proportion[one])
               : 0.0f * proportion[one];
    m_dumping = dumping && m_fill > 0.01f * proportion[one];
    m_scooping = false;
    m_line_out = cable_length;
    m_hook_pos = hook;
    m_ring_pos = moved (
      hook, displacement (Vec3 (0.0f, -meters_value (cable_length), 0.0f)));
    m_bucket_pos = moved (
      hook, displacement (Vec3 (0.0f, -meters_value (total_hang), 0.0f)));
    m_bucket_vel = heli_velocity;
    m_bucket_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
  }

  void HeliBucket::spawn_scoop_splash (const position_t& surface_pos,
                                       const velocity_t& bucket_vel) {
    using namespace heli_bucket_parts;
    const speed_t h_spd = libm::hypot (
      static_cast<float> (velocity_value (bucket_vel)[0]) * (u::m / u::s),
      static_cast<float> (velocity_value (bucket_vel)[2]) * (u::m / u::s));
    for (int i = 0; i < 6 && m_splashes.size () < max_splashes; ++i) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      const meters_t ring_r =
        (0.70f + 0.45f * next_share (m_rng).numerical_value_in (one)) * u::m;
      const speed_t radial =
        (2.4f + 3.2f * next_share (m_rng).numerical_value_in (one)) *
          (u::m / u::s) +
        h_spd * 0.25f;
      const speed_t up_spd =
        (2.2f + 3.4f * next_share (m_rng).numerical_value_in (one)) *
        (u::m / u::s);
      m_splashes.push_back ({
        .position =
          moved (surface_pos,
                 displacement (Vec3 (meters_value (ring_r) * libm::cos (ang),
                                     0.12f,
                                     meters_value (ring_r) * libm::sin (ang)))),
        .velocity = velocity (Vec3 (speed_value (radial) * libm::cos (ang),
                                    speed_value (up_spd),
                                    speed_value (radial) * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.45f + 0.40f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.16f + 0.14f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .kind = WaterSplash::Kind::droplet,
      });
    }
    // Whitewater foam collar puff on the lake surface around the floating rim.
    if (m_splashes.size () < max_splashes) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      m_splashes.push_back ({
        .position =
          moved (surface_pos,
                 displacement (Vec3 (
                   0.85f * libm::cos (ang), 0.14f, 0.85f * libm::sin (ang)))),
        .velocity = velocity (
          Vec3 (2.2f * libm::cos (ang),
                0.9f + 0.8f * next_share (m_rng).numerical_value_in (one),
                2.2f * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.55f + 0.35f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.55f + 0.40f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .kind = WaterSplash::Kind::mist,
      });
    }
  }

  void HeliBucket::spawn_drop_impact (const position_t& at,
                                      const velocity_t& incoming,
                                      proportion_t steam_burst) {
    using namespace heli_bucket_parts;
    const speed_t speed =
      std::min (18.0f * (u::m / u::s),
                length (velocity_value (incoming)) * 0.42f * (u::m / u::s));
    for (int i = 0; i < 4 && m_splashes.size () < max_splashes; ++i) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      const speed_t spd =
        (3.2f + 6.2f * next_share (m_rng).numerical_value_in (one)) *
          (u::m / u::s) +
        speed * 0.28f;
      const speed_t up_spd =
        (2.8f + 5.2f * next_share (m_rng).numerical_value_in (one)) *
        (u::m / u::s);
      m_splashes.push_back ({
        .position = moved (at, displacement (Vec3 (0.0f, 0.20f, 0.0f))),
        .velocity = velocity (Vec3 (speed_value (spd) * libm::cos (ang),
                                    speed_value (up_spd),
                                    speed_value (spd) * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.45f + 0.42f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.14f + 0.12f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .kind = WaterSplash::Kind::droplet,
      });
    }
    // Airy foaming spray burst on ground / canopy impact.
    if (m_splashes.size () < max_splashes) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      m_splashes.push_back ({
        .position = moved (at, displacement (Vec3 (0.0f, 0.45f, 0.0f))),
        .velocity = velocity (
          Vec3 (2.6f * libm::cos (ang),
                1.4f + 1.4f * next_share (m_rng).numerical_value_in (one),
                2.6f * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.65f + 0.45f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.70f + 0.50f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .kind = WaterSplash::Kind::mist,
      });
    }
    // Wispy white steam clouds when aerial drop hits burning forest.
    if (steam_burst > 0.04f * proportion[one]) {
      const int n = steam_burst > 0.45f * proportion[one] ? 2 : 1;
      for (int i = 0; i < n && m_splashes.size () < max_splashes; ++i) {
        const radians_t ang =
          (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
        const speed_t spr =
          (1.2f + 2.2f * next_share (m_rng).numerical_value_in (one)) *
          (u::m / u::s);
        m_splashes.push_back ({
          .position = moved (at, displacement (Vec3 (0.0f, 0.55f, 0.0f))),
          .velocity = velocity (
            Vec3 (speed_value (spr) * libm::cos (ang),
                  2.6f + 2.8f * next_share (m_rng).numerical_value_in (one),
                  speed_value (spr) * libm::sin (ang))),
          .age = 0.0f * u::s,
          .lifetime =
            (1.25f + 0.85f * next_share (m_rng).numerical_value_in (one)) *
            u::s,
          .radius =
            (0.85f + 0.65f * steam_burst.numerical_value_in (one)) * u::m,
          .kind = WaterSplash::Kind::steam,
        });
      }
    }
  }

  HeliBucketStep HeliBucket::step (seconds_t dt,
                                   seconds_t time,
                                   bool deployed,
                                   bool dumping_requested,
                                   const position_t& hook,
                                   const velocity_t& heli_velocity,
                                   const WorldGround& ground,
                                   WildfireSystem& wildfire) {
    using namespace heli_bucket_parts;
    HeliBucketStep out;
    if (!(dt > 0.0f * u::s) || !std::isfinite (seconds_value (dt)) ||
        !std::isfinite (seconds_value (time)) || !spatial::finite (hook) ||
        !spatial::finite (heli_velocity)) {
      if (m_active) {
        out.bucket_position = m_bucket_pos;
        out.hang = deployed ? m_line_out + bridle_height + bucket_height * 0.5f
                            : 0.0f * u::m;
        out.fill = m_fill;
        out.scooping = m_scooping;
        out.dumping = m_dumping;
      }
      return out;
    }
    const seconds_t step_dt = std::min (dt, 0.1f * u::s);
    const plan_extent_t period = ground.period ();
    const direction_t wind_dir = wildfire.wind_direction (time);
    const scale_factor_t dt_s = seconds_value (step_dt) * scale_factor[one];

    m_hook_pos = hook;
    m_deployed = deployed;

    if (deployed) {
      if (!m_active) {
        m_active = true;
        m_line_out = 0.6f * u::m;
        m_bucket_pos =
          moved (hook,
                 displacement (Vec3 (0.0f,
                                     -(0.6f + meters_value (bridle_height) +
                                       0.5f * meters_value (bucket_height)),
                                     0.0f)));
        m_bucket_vel = heli_velocity;
        m_bucket_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      }
      m_line_out =
        std::min (cable_length, m_line_out + reel_out_speed * step_dt);
    } else if (m_active) {
      m_dumping = false;
      m_scooping = false;
      m_fill = 0.0f * proportion[one];
      m_line_out = std::max (0.0f * u::m, m_line_out - reel_in_speed * step_dt);
      if (m_line_out <= 0.05f * u::m)
        m_active = false;
    }

    if (m_active) {
      const meters_t tether_len =
        m_line_out + bridle_height + bucket_height * 0.5f;
      // Re-seat cleanly beneath the belly hook after a teleport or torus shift.
      if (!(quantity_cast<isq::displacement> (m_bucket_pos - hook)
              .magnitude () <= tether_len + 25.0f * u::m)) {
        m_bucket_pos = moved (
          hook, displacement (Vec3 (0.0f, -meters_value (tether_len), 0.0f)));
        m_bucket_vel = heli_velocity;
        m_bucket_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      }
      const kilograms_t total_mass =
        empty_mass +
        kilograms_t (quantity_cast<isq::mass> (water_capacity_mass * m_fill));
      const seconds_t sub_dt = step_dt / static_cast<float> (physics_substeps);
      const scale_factor_t sub_s = seconds_value (sub_dt) * scale_factor[one];

      bool dipped_this_step = false;
      position_t scoop_surface_pos = m_bucket_pos;
      force_t pull_accum = force (Vec3 ());

      for (int s = 0; s < physics_substeps; ++s) {
        // Gravity + aerodynamic drag (empty canvas catches more wind than a
        // heavy full water bucket).
        const velocity_t rel_v =
          m_bucket_vel - velocity (direction_value (wind_dir) * 2.5f);
        const speed_t rel_spd = length (velocity_value (rel_v)) * (u::m / u::s);
        const damping_t air_drag_rate =
          ((0.18f + 0.55f * (1.0f - m_fill.numerical_value_in (one))) *
           (1.0f + 0.08f * speed_value (rel_spd))) /
          u::s;
        m_bucket_vel =
          m_bucket_vel +
          velocity (
            Vec3 (0.0f, -9.81f * sub_s.numerical_value_in (one), 0.0f)) -
          velocity (
            velocity_value (rel_v) *
            std::min (0.85f,
                      (air_drag_rate * sub_dt).numerical_value_in (one)));

        // Water dipping check in open (unfrozen) lakes, rivers, and sea.
        const plan_position_t bp = plan (m_bucket_pos);
        const meters_t water_y =
          terrain::surface_elevation_value (ground.still_water (bp)) * u::m;
        const meters_t depth =
          ground.water_depth (bp).numerical_value_in (u::m) * u::m;
        const bool open_water =
          depth > min_scoop_depth && !ground.frozen_water (bp);
        const meters_t bucket_bottom =
          static_cast<float> (position_value (m_bucket_pos)[1]) * u::m -
          bucket_height * 0.5f;

        if (open_water && bucket_bottom <= water_y + 0.18f * u::m) {
          dipped_this_step = true;
          scoop_surface_pos = position (
            Vec3 (static_cast<float> (position_value (m_bucket_pos)[0]),
                  meters_value (water_y),
                  static_cast<float> (position_value (m_bucket_pos)[2])));
          // Strong water drag + buoyancy keeps the floating collar skimming
          // near the lake surface rather than plunging straight to the bed.
          const meters_t submerge = std::clamp (
            water_y + 0.18f * u::m - bucket_bottom, 0.0f * u::m, bucket_height);
          const proportion_t wet_frac =
            (meters_value (submerge) / meters_value (bucket_height)) *
            proportion[one];
          const metres_per_second_squared_t buoy =
            (15.5f * wet_frac.numerical_value_in (one)) *
            (u::m / pow<2> (u::s));
          m_bucket_vel =
            m_bucket_vel +
            velocity (Vec3 (0.0f,
                            buoy.numerical_value_in (u::m / pow<2> (u::s)) *
                              sub_s.numerical_value_in (one),
                            0.0f));
          const proportion_t water_damp =
            std::min (0.90f, 5.2f * sub_s.numerical_value_in (one)) *
            proportion[one];
          m_bucket_vel =
            m_bucket_vel * (1.0f - water_damp.numerical_value_in (one));
        }

        // Advance position.
        m_bucket_pos = moved (m_bucket_pos,
                              displacement (velocity_value (m_bucket_vel) *
                                            sub_s.numerical_value_in (one)));

        // Solid ground contact so the bucket rests naturally on terrain if
        // the helicopter lands or flies very low over dry land.
        const meters_t ground_after =
          terrain::surface_elevation_value (
            ground.elevation (plan (m_bucket_pos))) *
          u::m;
        const meters_t min_center_y = ground_after + bucket_height * 0.52f;
        if (static_cast<float> (position_value (m_bucket_pos)[1]) * u::m <
            min_center_y) {
          Vec3 p = position_value (m_bucket_pos);
          p[1] = meters_value (min_center_y);
          m_bucket_pos = position (p);
          Vec3 v = velocity_value (m_bucket_vel);
          if (v[1] < 0.0f)
            v[1] = 0.0f;
          const proportion_t slide_damp =
            std::min (0.95f, 6.0f * sub_s.numerical_value_in (one)) *
            proportion[one];
          v[0] *= 1.0f - slide_damp.numerical_value_in (one);
          v[2] *= 1.0f - slide_damp.numerical_value_in (one);
          m_bucket_vel = velocity (v);
        }

        // Taut steel cable constraint from the belly hook to the bucket.
        const displacement_t from_hook =
          quantity_cast<isq::displacement> (m_bucket_pos - hook);
        const meters_t dist = from_hook.magnitude ();
        if (dist > tether_len && dist > 1e-4f * u::m) {
          const direction_t dir = direction_of (from_hook);
          const position_t constrained = moved (hook, along (dir, tether_len));
          const velocity_t vel_before = m_bucket_vel;
          m_bucket_pos = constrained;
          const velocity_t rel_hook_v = m_bucket_vel - heli_velocity;
          const speed_t radial_out =
            scalar_product (velocity_value (rel_hook_v),
                            direction_value (dir)) *
            (u::m / u::s);
          if (radial_out > 0.0f * (u::m / u::s)) {
            m_bucket_vel = m_bucket_vel - velocity (direction_value (dir) *
                                                    speed_value (radial_out));
          }
          // Tension force pulling DOWN on the helicopter's belly hook =
          // weight along the cable + radial impulse stopping stretch, clamped
          // so sudden maneuvers stay rock-solid.
          const velocity_t dv = m_bucket_vel - vel_before;
          const newtons_t imp_n =
            std::clamp (kilograms_value (total_mass) *
                          std::max (0.0f,
                                    -scalar_product (velocity_value (dv),
                                                     direction_value (dir))) /
                          std::max (1e-4f, sub_s.numerical_value_in (one)),
                        0.0f,
                        14000.0f) *
            u::N;
          const newtons_t static_n =
            std::max (0.0f, -static_cast<float> (direction_value (dir)[1])) *
            kilograms_value (total_mass) * 9.81f * u::N;
          const newtons_t tension =
            std::min (14000.0f * u::N, std::max (static_n, imp_n));
          // Force applied ON the helicopter (directed from hook toward bucket).
          pull_accum = pull_accum +
                       force (direction_value (dir) * newtons_value (tension));
        }
      }

      const force_t avg_pull =
        pull_accum * (1.0f / static_cast<float> (physics_substeps));

      // Align bucket axis smoothly along the shroud bridle toward the hook.
      const displacement_t to_hook =
        quantity_cast<isq::displacement> (hook - m_bucket_pos);
      const direction_t cable_up = to_hook.magnitude () > 0.05f * u::m
                                     ? direction_of (to_hook)
                                     : unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const proportion_t align_k =
        std::min (1.0f, 8.0f * dt_s.numerical_value_in (one)) * proportion[one];
      const Vec3 blended_up =
        direction_value (m_bucket_up) *
          (1.0f - align_k.numerical_value_in (one)) +
        direction_value (cable_up) * align_k.numerical_value_in (one);
      m_bucket_up =
        unit_direction (length2 (blended_up) > 1e-6f ? normalized (blended_up)
                                                     : Vec3 (0.0f, 1.0f, 0.0f));
      m_ring_pos =
        moved (m_bucket_pos,
               along (m_bucket_up, bucket_height * 0.5f + bridle_height));

      // Scoop water automatically when dipped into open water and not dumping.
      m_dumping =
        deployed && dumping_requested && m_fill > 0.005f * proportion[one];
      m_scooping = deployed && dipped_this_step && !m_dumping;

      if (m_scooping) {
        if (m_fill < 1.0f * proportion[one]) {
          m_fill = std::min (
            1.0f * proportion[one],
            m_fill + (seconds_value (step_dt) / seconds_value (fill_duration)) *
                       proportion[one]);
        }
        m_scoop_fx_accum += step_dt;
        while (m_scoop_fx_accum >= 0.045f * u::s) {
          m_scoop_fx_accum -= 0.045f * u::s;
          spawn_scoop_splash (scoop_surface_pos, m_bucket_vel);
        }
      } else {
        m_scoop_fx_accum = 0.0f * u::s;
      }

      // Subtle trailing droplets dripping from a full bucket in flight.
      if (deployed && !m_scooping && !m_dumping &&
          m_fill > 0.15f * proportion[one]) {
        m_drip_accum += step_dt;
        if (m_drip_accum >= 0.09f * u::s) {
          m_drip_accum = 0.0f * u::s;
          if (m_splashes.size () < max_splashes) {
            const radians_t ang =
              (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
            const position_t bottom =
              moved (m_bucket_pos, along (m_bucket_up, -bucket_height * 0.55f));
            m_splashes.push_back ({
              .position = moved (bottom,
                                 displacement (Vec3 (0.35f * libm::cos (ang),
                                                     0.0f,
                                                     0.35f * libm::sin (ang)))),
              .velocity = m_bucket_vel + velocity (Vec3 (0.0f, -1.6f, 0.0f)),
              .age = 0.0f * u::s,
              .lifetime = 0.75f * u::s,
              .radius = 0.11f * u::m,
              .kind = WaterSplash::Kind::droplet,
            });
          }
        }
      }

      // Open bottom dump valve: drain water and cascade wide water columns.
      if (m_dumping) {
        if (!m_was_dumping) {
          ++m_drop_id;
          m_seq = 0;
          m_emit_accum = drop_emit_interval;
        }
        m_fill = std::max (
          0.0f * proportion[one],
          m_fill - (seconds_value (step_dt) / seconds_value (dump_duration)) *
                     proportion[one]);
        const position_t valve =
          moved (m_bucket_pos, along (m_bucket_up, -bucket_height * 0.58f));
        const auto [side_a, side_b] = spatial::cross_section (m_bucket_up);
        const auto pulses = prepare_spray (m_drops,
                                           max_drops,
                                           drop_columns,
                                           m_emit_accum,
                                           step_dt,
                                           drop_emit_interval);
        for (std::size_t pulse = 0; pulse < pulses; ++pulse) {
          const std::uint32_t seq_now = m_seq++;
          for (std::size_t c = 0; c < drop_columns; ++c) {
            const radians_t ang =
              ((static_cast<float> (c) / static_cast<float> (drop_columns)) *
                 PI2 +
               (next_share (m_rng).numerical_value_in (one) - 0.5f) * 0.45f) *
              u::rad;
            const meters_t offset_r =
              (c == 0 ? 0.08f
                      : 0.24f +
                          0.18f * next_share (m_rng).numerical_value_in (one)) *
              u::m;
            const direction_t radial =
              unit_direction (direction_value (side_a) * libm::cos (ang) +
                              direction_value (side_b) * libm::sin (ang));
            const position_t origin = moved (valve, along (radial, offset_r));
            const speed_t spread =
              (0.7f + 1.3f * next_share (m_rng).numerical_value_in (one)) *
              (u::m / u::s);
            const speed_t down_spd =
              (6.2f + 3.2f * next_share (m_rng).numerical_value_in (one)) *
              (u::m / u::s);
            const velocity_t launch =
              m_bucket_vel +
              velocity (direction_value (radial) * speed_value (spread) -
                        direction_value (m_bucket_up) * speed_value (down_spd));
            m_drops.push_back ({
              .position = origin,
              .velocity = launch,
              .age = 0.0f * u::s,
              .lifetime = 4.6f * u::s,
              .radius =
                (0.30f + 0.14f * next_share (m_rng).numerical_value_in (one)) *
                u::m,
              .drop_id = m_drop_id,
              .column = static_cast<std::uint32_t> (c),
              .seq = seq_now,
            });
          }
        }
        if (m_fill <= 0.005f * proportion[one]) {
          m_fill = 0.0f * proportion[one];
          m_dumping = false;
        }
      } else {
        m_emit_accum = 0.0f * u::s;
      }
      m_was_dumping = m_dumping;

      out.bucket_position = m_bucket_pos;
      out.hook_pull = avg_pull;
      out.hang = deployed ? tether_len : 0.0f * u::m;
      out.fill = m_fill;
      out.scooping = m_scooping;
      out.dumping = m_dumping;
    } else {
      m_was_dumping = false;
      m_emit_accum = 0.0f * u::s;
    }

    // Integrate falling aerial water-bomb curtain parcels.
    std::size_t drop_write = 0;
    for (std::size_t read = 0; read < m_drops.size (); ++read) {
      BucketWaterDrop& d = m_drops[read];
      d.age += step_dt;
      if (d.age >= d.lifetime)
        continue;
      const speed_t spd = length (velocity_value (d.velocity)) * (u::m / u::s);
      // Real Bambi bucket drops plunge quickly as a heavy liquid cascade while
      // shearing off frothy spray mist in the slipstream and wind.
      const scale_factor_t drag =
        std::min (0.35f,
                  0.011f * speed_value (spd) * dt_s.numerical_value_in (one)) *
        scale_factor[one];
      const velocity_t wind_g = velocity (
        Vec3 (static_cast<float> (direction_value (wind_dir)[0]) * 2.2f,
              -9.81f,
              static_cast<float> (direction_value (wind_dir)[2]) * 2.2f) *
        dt_s.numerical_value_in (one));
      d.velocity = d.velocity * (1.0f - drag.numerical_value_in (one)) + wind_g;
      d.position = moved (d.position,
                          displacement (velocity_value (d.velocity) *
                                        dt_s.numerical_value_in (one)));

      // Shed crisp falling water droplets and fine slipstream mist along fall.
      if (d.age > 0.10f * u::s && m_splashes.size () < max_splashes &&
          next_share (m_rng) < 0.11f * proportion[one]) {
        const radians_t ang =
          (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
        const bool is_drop = next_share (m_rng) < 0.65f * proportion[one];
        m_splashes.push_back ({
          .position = d.position,
          .velocity = velocity (
            velocity_value (d.velocity) * (is_drop ? 0.78f : 0.42f) +
            Vec3 (2.8f * libm::cos (ang), 0.4f, 2.8f * libm::sin (ang))),
          .age = 0.0f * u::s,
          .lifetime = (is_drop ? 0.65f : 0.50f) * u::s,
          .radius = (is_drop ? 0.13f : 0.62f) * u::m,
          .kind =
            is_drop ? WaterSplash::Kind::droplet : WaterSplash::Kind::mist,
        });
      }

      // Mid-air crown dousing as the water curtain pours through burning trees.
      const proportion_t crown_steam = wildfire.douse (
        d.position,
        7.5f * u::m,
        (0.55f * dt_s.numerical_value_in (one)) * proportion[one],
        period);
      if (crown_steam > 0.10f * proportion[one] &&
          next_share (m_rng) < 0.22f * proportion[one])
        spawn_drop_impact (d.position, d.velocity, crown_steam);

      // Ground / lake surface impact.
      const plan_position_t dp = plan (d.position);
      const meters_t ground_y =
        terrain::surface_elevation_value (ground.elevation (dp)) * u::m;
      const meters_t water_y =
        terrain::surface_elevation_value (ground.still_water (dp)) * u::m;
      const meters_t surface_y = std::max (ground_y, water_y);
      const meters_t drop_y = y_of (d.position);
      if (drop_y <= surface_y + 0.12f * u::m) {
        const position_t hit = at_height (dp, surface_y + 0.08f * u::m);
        const proportion_t steam =
          wildfire.douse (hit, 9.5f * u::m, 0.22f * proportion[one], period);
        if (next_share (m_rng) < 0.48f * proportion[one] ||
            steam > 0.05f * proportion[one])
          spawn_drop_impact (hit, d.velocity, steam);
        continue;
      }
      if (drop_write != read)
        m_drops[drop_write] = d;
      ++drop_write;
    }
    m_drops.resize (drop_write);

    // Integrate splashes, mist clouds, and rising steam bursts.
    advance_splashes (m_splashes, SpraySource::bucket, step_dt, wind_dir);

    return out;
  }
}
