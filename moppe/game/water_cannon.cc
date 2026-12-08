#include <moppe/game/water_cannon.hh>

#include <moppe/game/sprites.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace water_cannon_parts {
      constexpr std::size_t max_packets = 280;
      constexpr std::size_t max_splashes = 380;
      constexpr seconds_t emit_interval = 0.0075f * u::s;

      proportion_t next_share (std::uint32_t& state) noexcept {
        state = state * 1664525u + 1013904223u;
        return (static_cast<float> ((state >> 8) & 0x00ffffffu) /
                static_cast<float> (0x01000000u)) *
               proportion[one];
      }

      position_t shift (const position_t& p, const displacement_t& d) {
        return p + quantity_cast<isq::position_vector> (d);
      }

      void emit_puff (render::DrawList& dl,
                      const position_t& camera,
                      const position_t& center,
                      meters_t radius,
                      DisplayColor color,
                      proportion_t alpha) {
        const displacement_t to_cam =
          quantity_cast<isq::displacement> (camera - center);
        const meters_t dist = to_cam.magnitude ();
        if (dist < 0.01f * u::m || alpha <= 0.003f * proportion[one])
          return;
        const direction_t view = direction_of (to_cam);
        const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const direction_t raw_right = unit_direction (
          cross (direction_value (world_up), direction_value (view)));
        const direction_t right =
          length2 (direction_value (raw_right)) < 1e-5f
            ? unit_direction (Vec3 (1.0f, 0.0f, 0.0f))
            : unit_direction (normalized (direction_value (raw_right)));
        const direction_t up = unit_direction (
          cross (direction_value (view), direction_value (right)));
        const displacement_t r_vec = along (right, radius);
        const displacement_t u_vec = along (up, radius);
        dl.color (color, alpha);
        dl.uv (0.0f, 0.0f);
        dl.vertex (position_value (shift (center, -r_vec - u_vec)));
        dl.uv (1.0f, 0.0f);
        dl.vertex (position_value (shift (center, r_vec - u_vec)));
        dl.uv (1.0f, 1.0f);
        dl.vertex (position_value (shift (center, r_vec + u_vec)));
        dl.uv (0.0f, 1.0f);
        dl.vertex (position_value (shift (center, -r_vec + u_vec)));
      }

      void emit_jet_segment (render::DrawList& dl,
                             const position_t& camera,
                             const position_t& a,
                             const position_t& b,
                             meters_t r_a,
                             meters_t r_b,
                             DisplayColor col_a,
                             DisplayColor col_b,
                             proportion_t alpha_a,
                             proportion_t alpha_b) {
        const displacement_t seg = quantity_cast<isq::displacement> (b - a);
        if (seg.magnitude () < 0.005f * u::m)
          return;
        const position_t mid = shift (a, seg * 0.5f);
        const displacement_t view =
          quantity_cast<isq::displacement> (camera - mid);
        direction_t side = unit_direction (
          cross (displacement_value (seg), displacement_value (view)));
        if (length2 (direction_value (side)) < 1e-6f)
          side = unit_direction (
            cross (displacement_value (seg), Vec3 (0.0f, 1.0f, 0.0f)));
        if (length2 (direction_value (side)) < 1e-6f)
          return;
        side = unit_direction (normalized (direction_value (side)));
        const displacement_t sa = along (side, r_a);
        const displacement_t sb = along (side, r_b);
        dl.color (col_a, alpha_a);
        dl.uv (0.0f, 0.5f);
        dl.vertex (position_value (shift (a, -sa)));
        dl.uv (1.0f, 0.5f);
        dl.vertex (position_value (shift (a, sa)));
        dl.color (col_b, alpha_b);
        dl.uv (1.0f, 0.5f);
        dl.vertex (position_value (shift (b, sb)));
        dl.uv (0.0f, 0.5f);
        dl.vertex (position_value (shift (b, -sb)));
      }
    }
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
        .position = shift (at, displacement (Vec3 (0.0f, 0.14f, 0.0f))),
        .velocity = velocity (Vec3 (speed_value (spd) * libm::cos (ang),
                                    speed_value (up),
                                    speed_value (spd) * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.42f + 0.36f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.10f + 0.09f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .steam = false,
        .droplet = true,
      });
    }
    // Fine foaming spray mist cloud at impact.
    if (m_splashes.size () < max_splashes) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      m_splashes.push_back ({
        .position = shift (at, displacement (Vec3 (0.0f, 0.38f, 0.0f))),
        .velocity = velocity (
          Vec3 (1.6f * libm::cos (ang),
                1.4f + 1.6f * next_share (m_rng).numerical_value_in (one),
                1.6f * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.70f + 0.45f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.95f + 0.70f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .steam = false,
        .droplet = false,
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
          .position = shift (at, displacement (Vec3 (0.0f, 0.45f, 0.0f))),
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
          .steam = true,
          .droplet = false,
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
    WaterSource source;
    source.spraying = equip.spraying;
    if (equip.spraying)
      source.nozzle = fire_truck_nozzle_pose (truck_pose, equip);
    source.carrier_velocity = truck_velocity;
    source.muzzle_speed = muzzle_speed;
    source.stream_scale = 1.0f * scale_factor[one];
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
      source.spraying &&
      std::isfinite (position_value (source.nozzle.origin)[0]) &&
      std::isfinite (position_value (source.nozzle.origin)[1]) &&
      std::isfinite (position_value (source.nozzle.origin)[2]) &&
      std::isfinite (direction_value (source.nozzle.direction)[0]) &&
      std::isfinite (direction_value (source.nozzle.direction)[1]) &&
      std::isfinite (direction_value (source.nozzle.direction)[2]) &&
      std::isfinite (velocity_value (source.carrier_velocity)[0]) &&
      std::isfinite (velocity_value (source.carrier_velocity)[1]) &&
      std::isfinite (velocity_value (source.carrier_velocity)[2]) &&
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
      m_emit_accum += step_dt;
      while (m_emit_accum >= emit_interval) {
        m_emit_accum -= emit_interval;
        if (m_packets.size () >= max_packets)
          m_packets.erase (m_packets.begin ());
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
      const position_t next_p = shift (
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
          .steam = false,
          .droplet = true,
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

    std::size_t splash_write = 0;
    for (std::size_t read = 0; read < m_splashes.size (); ++read) {
      WaterSplash& s = m_splashes[read];
      s.age += step_dt;
      if (s.age >= s.lifetime)
        continue;
      const scale_factor_t step_s = dt_s;
      velocity_t v = s.velocity;
      if (s.droplet) {
        v = (v + velocity (Vec3 (
                   0.0f, -9.81f * step_s.numerical_value_in (one), 0.0f))) *
            (1.0f - std::min (0.95f, 0.55f * step_s.numerical_value_in (one)));
      } else if (s.steam) {
        v =
          (v +
           velocity (
             Vec3 (static_cast<float> (direction_value (wind_dir)[0]) * 1.8f,
                   1.5f,
                   static_cast<float> (direction_value (wind_dir)[2]) * 1.8f) *
             step_s.numerical_value_in (one))) *
          (1.0f - std::min (0.95f, 0.72f * step_s.numerical_value_in (one)));
      } else {
        v = (v + velocity (Vec3 (
                   0.0f, -1.1f * step_s.numerical_value_in (one), 0.0f))) *
            (1.0f - std::min (0.95f, 1.35f * step_s.numerical_value_in (one)));
      }
      s.position = shift (
        s.position,
        displacement (velocity_value (v) * step_s.numerical_value_in (one)));
      s.velocity = v;
      if (splash_write != read)
        m_splashes[splash_write] = s;
      ++splash_write;
    }
    m_splashes.resize (splash_write);
  }

  void WaterCannon::draw (render::Renderer& renderer,
                          const position_t& camera,
                          proportion_t daylight,
                          seconds_t time) const {
    using namespace water_cannon_parts;
    if (m_packets.empty () && m_splashes.empty ())
      return;
    // Keep glistening foam clearly legible at twilight/night under moonlight
    // and firelight, not crushed to flat dark grey.
    const proportion_t lit_level = 0.55f * proportion[one] + 0.45f * daylight;
    const scale_factor_t lv =
      lit_level.numerical_value_in (one) * scale_factor[one];

    const render::Texture* disc = soft_disc_texture (renderer);
    static render::DrawList dl;
    dl.clear ();
    render::DrawState blend;
    blend.blend = true;
    blend.depth_write = false;
    blend.cull = false;
    dl.state (blend);
    dl.lit (false);
    dl.fogged (true);
    dl.set_texture (disc);
    dl.begin (render::Prim::Quads);

    // Layer 1: Coherent aqua-cyan pressurized core + frothy whitewater sheath.
    for (std::size_t i = 1; i < m_packets.size (); ++i) {
      const WaterPacket& a = m_packets[i - 1];
      const WaterPacket& b = m_packets[i];
      if (a.stream_id != b.stream_id || b.seq != a.seq + 1)
        continue;
      const displacement_t seg =
        quantity_cast<isq::displacement> (a.position - b.position);
      const meters_t seg_len = seg.magnitude ();
      if (seg_len < 0.01f * u::m || seg_len > 2.60f * u::m)
        continue;
      // When the turret slews quickly, adjacent packets separate laterally
      // from their flight vector; break the coherent tube smoothly into spray
      // puffs on extreme kinks while preserving wavy arcs when bouncing on
      // the pogo stick.
      const speed_t spd_a =
        length (velocity_value (a.velocity)) * (u::m / u::s);
      const direction_t seg_dir = direction_of (seg);
      const direction_t vel_dir =
        spd_a > 0.1f * (u::m / u::s)
          ? unit_direction (velocity_value (a.velocity) *
                            (1.0f / speed_value (spd_a)))
          : seg_dir;
      const proportion_t align =
        std::clamp ((scalar_product (direction_value (seg_dir),
                                     direction_value (vel_dir)) -
                     0.10f) /
                      0.45f,
                    0.0f,
                    1.0f) *
        proportion[one];
      if (align <= 0.02f * proportion[one])
        continue;

      const proportion_t ta =
        std::clamp (seconds_value (a.age) / 1.5f, 0.0f, 1.0f) * proportion[one];
      const proportion_t tb =
        std::clamp (seconds_value (b.age) / 1.5f, 0.0f, 1.0f) * proportion[one];
      const scale_factor_t fa = ta.numerical_value_in (one) * scale_factor[one];
      const scale_factor_t fb = tb.numerical_value_in (one) * scale_factor[one];
      const scale_factor_t coh =
        align.numerical_value_in (one) * scale_factor[one];
      const scale_factor_t pulse_a =
        (0.84f + 0.16f * std::sin (seconds_value (time) * 42.0f -
                                   static_cast<float> (a.seq) * 0.80f)) *
        scale_factor[one];
      const scale_factor_t pulse_b =
        (0.84f + 0.16f * std::sin (seconds_value (time) * 42.0f -
                                   static_cast<float> (b.seq) * 0.80f)) *
        scale_factor[one];

      // Wide foaming mist envelope tearing off the pressurized stream.
      const meters_t outer_a = (0.13f + 0.78f * fa.numerical_value_in (one)) *
                               a.width_scale.numerical_value_in (one) * u::m;
      const meters_t outer_b = (0.13f + 0.78f * fb.numerical_value_in (one)) *
                               b.width_scale.numerical_value_in (one) * u::m;
      const DisplayColor mist_col (0.76f * lv.numerical_value_in (one),
                                   0.92f * lv.numerical_value_in (one),
                                   1.00f * lv.numerical_value_in (one));
      emit_jet_segment (dl,
                        camera,
                        a.position,
                        b.position,
                        outer_a,
                        outer_b,
                        mist_col,
                        mist_col,
                        (0.46f * coh.numerical_value_in (one) *
                         (1.0f - 0.42f * fa.numerical_value_in (one)) *
                         pulse_a.numerical_value_in (one)) *
                          proportion[one],
                        (0.46f * coh.numerical_value_in (one) *
                         (1.0f - 0.42f * fb.numerical_value_in (one)) *
                         pulse_b.numerical_value_in (one)) *
                          proportion[one]);

      // Crisp translucent aqua-white pressurized core that atomizes downrange.
      const meters_t core_a = (0.07f + 0.24f * fa.numerical_value_in (one)) *
                              a.width_scale.numerical_value_in (one) * u::m;
      const meters_t core_b = (0.07f + 0.24f * fb.numerical_value_in (one)) *
                              b.width_scale.numerical_value_in (one) * u::m;
      const DisplayColor core_a_col (
        std::min (1.0f,
                  (0.64f + 0.32f * fa.numerical_value_in (one)) *
                    lv.numerical_value_in (one) *
                    pulse_a.numerical_value_in (one)),
        std::min (1.0f,
                  (0.88f + 0.11f * fa.numerical_value_in (one)) *
                    lv.numerical_value_in (one) *
                    pulse_a.numerical_value_in (one)),
        std::min (1.0f,
                  1.00f * lv.numerical_value_in (one) *
                    pulse_a.numerical_value_in (one)));
      const DisplayColor core_b_col (
        std::min (1.0f,
                  (0.64f + 0.32f * fb.numerical_value_in (one)) *
                    lv.numerical_value_in (one) *
                    pulse_b.numerical_value_in (one)),
        std::min (1.0f,
                  (0.88f + 0.11f * fb.numerical_value_in (one)) *
                    lv.numerical_value_in (one) *
                    pulse_b.numerical_value_in (one)),
        std::min (1.0f,
                  1.00f * lv.numerical_value_in (one) *
                    pulse_b.numerical_value_in (one)));
      emit_jet_segment (dl,
                        camera,
                        a.position,
                        b.position,
                        core_a,
                        core_b,
                        core_a_col,
                        core_b_col,
                        (0.88f * coh.numerical_value_in (one) *
                         (1.0f - 0.55f * fa.numerical_value_in (one))) *
                          proportion[one],
                        (0.88f * coh.numerical_value_in (one) *
                         (1.0f - 0.55f * fb.numerical_value_in (one))) *
                          proportion[one]);
    }

    // Layer 2: Aerated foaming breakup puffs expanding along the arc.
    for (std::size_t i = 0; i < m_packets.size (); i += 2) {
      const WaterPacket& pkt = m_packets[i];
      if (pkt.age < 0.04f * u::s)
        continue;
      const proportion_t t =
        std::clamp (seconds_value (pkt.age) / 1.5f, 0.0f, 1.0f) *
        proportion[one];
      const scale_factor_t tv = t.numerical_value_in (one) * scale_factor[one];
      const meters_t r = (0.20f + 0.88f * tv.numerical_value_in (one)) *
                         pkt.width_scale.numerical_value_in (one) * u::m;
      const DisplayColor spray (0.82f * lv.numerical_value_in (one),
                                0.94f * lv.numerical_value_in (one),
                                1.00f * lv.numerical_value_in (one));
      emit_puff (dl,
                 camera,
                 pkt.position,
                 r,
                 spray,
                 (0.40f * (1.0f - 0.40f * tv.numerical_value_in (one))) *
                   proportion[one]);
    }

    // Layer 3: Glistening splash droplets, spray mist, and rising steam.
    for (const WaterSplash& s : m_splashes) {
      if (!(s.lifetime > 0.0f * u::s))
        continue;
      const proportion_t p =
        std::clamp ((s.age / s.lifetime).numerical_value_in (one), 0.0f, 1.0f) *
        proportion[one];
      const scale_factor_t pv = p.numerical_value_in (one) * scale_factor[one];
      if (s.droplet) {
        const meters_t r =
          s.radius * (1.0f - 0.40f * pv.numerical_value_in (one));
        const DisplayColor drop (0.86f * lv.numerical_value_in (one),
                                 0.96f * lv.numerical_value_in (one),
                                 1.00f * lv.numerical_value_in (one));
        emit_puff (dl,
                   camera,
                   s.position,
                   r,
                   drop,
                   (0.92f * (1.0f - pv.numerical_value_in (one))) *
                     proportion[one]);
      } else if (s.steam) {
        const meters_t r =
          s.radius * (0.60f + 1.45f * std::sqrt (pv.numerical_value_in (one)));
        const DisplayColor steam (0.94f * lv.numerical_value_in (one),
                                  0.95f * lv.numerical_value_in (one),
                                  0.97f * lv.numerical_value_in (one));
        emit_puff (dl,
                   camera,
                   s.position,
                   r,
                   steam,
                   (0.72f * std::sin (pv.numerical_value_in (one) * PI)) *
                     proportion[one]);
      } else {
        const meters_t r =
          s.radius * (0.70f + 1.15f * pv.numerical_value_in (one));
        const DisplayColor mist (0.80f * lv.numerical_value_in (one),
                                 0.93f * lv.numerical_value_in (one),
                                 1.00f * lv.numerical_value_in (one));
        emit_puff (dl,
                   camera,
                   s.position,
                   r,
                   mist,
                   (0.52f * (1.0f - pv.numerical_value_in (one)) *
                    (1.0f - 0.25f * pv.numerical_value_in (one))) *
                     proportion[one]);
      }
    }

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    if (!dl.empty ())
      renderer.draw_list (dl, 0x3400);
  }
}
