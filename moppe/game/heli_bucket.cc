#include <moppe/game/heli_bucket.hh>

#include <moppe/game/sprites.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace heli_bucket_parts {
      constexpr int physics_substeps = 4;
      constexpr int drop_columns = 6;
      constexpr std::size_t max_drops = 360;
      constexpr std::size_t max_splashes = 420;
      constexpr seconds_t drop_emit_interval = 0.016f * u::s;
      constexpr meters_t min_scoop_depth = 0.25f * u::m;
      constexpr speed_t reel_out_speed = 6.5f * (u::m / u::s);
      constexpr speed_t reel_in_speed = 7.5f * (u::m / u::s);

      proportion_t next_share (std::uint32_t& state) noexcept {
        state = state * 1664525u + 1013904223u;
        return (static_cast<float> ((state >> 8) & 0x00ffffffu) /
                static_cast<float> (0x01000000u)) *
               proportion[one];
      }

      position_t shift (const position_t& p, const displacement_t& d) {
        return p + quantity_cast<isq::position_vector> (d);
      }

      void build_basis (const direction_t& up,
                        direction_t& side_a,
                        direction_t& side_b) {
        const direction_t ref =
          std::abs (static_cast<float> (direction_value (up)[1])) < 0.92f
            ? unit_direction (Vec3 (0.0f, 1.0f, 0.0f))
            : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
        const Vec3 a_raw = cross (direction_value (ref), direction_value (up));
        side_a =
          unit_direction (length2 (a_raw) > 1e-6f ? normalized (a_raw)
                                                  : Vec3 (1.0f, 0.0f, 0.0f));
        side_b = unit_direction (
          cross (direction_value (up), direction_value (side_a)));
      }

      void draw_cable (render::DrawList& dl,
                       const position_t& from,
                       const position_t& to,
                       meters_t radius,
                       meters_t sag) {
        constexpr int pieces = 8;
        const displacement_t span_vec =
          quantity_cast<isq::displacement> (to - from);
        const meters_t span = span_vec.magnitude ();
        if (span < 0.005f * u::m)
          return;
        const direction_t axis = direction_of (span_vec);
        direction_t side_a, side_b;
        build_basis (axis, side_a, side_b);
        const direction_t faces[4] = { side_a, side_b, -side_a, -side_b };
        const auto point_at = [&] (int idx) {
          const proportion_t t =
            (static_cast<float> (idx) / static_cast<float> (pieces)) *
            proportion[one];
          const meters_t drop = sag * (4.0f * t.numerical_value_in (one) *
                                       (1.0f - t.numerical_value_in (one)));
          return shift (
            from,
            span_vec * t.numerical_value_in (one) -
              displacement (Vec3 (0.0f, meters_value (drop), 0.0f)));
        };
        for (int p = 0; p < pieces; ++p) {
          const position_t a = point_at (p);
          const position_t b = point_at (p + 1);
          for (int f = 0; f < 4; ++f) {
            const displacement_t o0 = along (faces[f], radius);
            const displacement_t o1 = along (faces[(f + 1) % 4], radius);
            const direction_t n = unit_direction (
              normalized (direction_value (faces[f]) +
                          direction_value (faces[(f + 1) % 4])));
            dl.normal (n);
            dl.vertex (shift (a, o0));
            dl.vertex (shift (b, o0));
            dl.vertex (shift (b, o1));
            dl.vertex (shift (a, o0));
            dl.vertex (shift (b, o1));
            dl.vertex (shift (a, o1));
          }
        }
      }

      void draw_frustum (render::DrawList& dl,
                         const position_t& base,
                         const direction_t& up,
                         meters_t r_bot,
                         meters_t r_top,
                         meters_t height,
                         int sides,
                         DisplayColor col_a,
                         DisplayColor col_b) {
        direction_t side_a, side_b;
        build_basis (up, side_a, side_b);
        const position_t top = shift (base, along (up, height));
        const meters_t dr = r_bot - r_top;
        const meters_t slope_len = libm::hypot (height, dr);
        const proportion_t nr =
          (slope_len > 1e-4f * u::m
             ? (height / slope_len).numerical_value_in (one)
             : 1.0f) *
          proportion[one];
        const proportion_t ny =
          (slope_len > 1e-4f * u::m ? (dr / slope_len).numerical_value_in (one)
                                    : 0.0f) *
          proportion[one];
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            (static_cast<float> (i) / static_cast<float> (sides) * PI2) *
            u::rad;
          const radians_t a1 =
            (static_cast<float> (i + 1) / static_cast<float> (sides) * PI2) *
            u::rad;
          const direction_t d0 =
            unit_direction (direction_value (side_a) * libm::cos (a0) +
                            direction_value (side_b) * libm::sin (a0));
          const direction_t d1 =
            unit_direction (direction_value (side_a) * libm::cos (a1) +
                            direction_value (side_b) * libm::sin (a1));
          const direction_t dm = unit_direction (
            normalized (direction_value (d0) + direction_value (d1)));
          const direction_t n = unit_direction (
            normalized (direction_value (dm) * nr.numerical_value_in (one) +
                        direction_value (up) * ny.numerical_value_in (one)));
          const position_t b0 = shift (base, along (d0, r_bot));
          const position_t b1 = shift (base, along (d1, r_bot));
          const position_t t0 = shift (top, along (d0, r_top));
          const position_t t1 = shift (top, along (d1, r_top));
          dl.color ((i & 1) == 0 ? col_a : col_b);
          dl.normal (n);
          dl.vertex (b0);
          dl.vertex (b1);
          dl.vertex (t1);
          dl.vertex (b0);
          dl.vertex (t1);
          dl.vertex (t0);
        }
      }

      void draw_disc (render::DrawList& dl,
                      const position_t& center,
                      const direction_t& up,
                      meters_t radius,
                      int sides,
                      DisplayColor color) {
        direction_t side_a, side_b;
        build_basis (up, side_a, side_b);
        dl.color (color);
        dl.normal (up);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            (static_cast<float> (i) / static_cast<float> (sides) * PI2) *
            u::rad;
          const radians_t a1 =
            (static_cast<float> (i + 1) / static_cast<float> (sides) * PI2) *
            u::rad;
          const direction_t d0 =
            unit_direction (direction_value (side_a) * libm::cos (a0) +
                            direction_value (side_b) * libm::sin (a0));
          const direction_t d1 =
            unit_direction (direction_value (side_a) * libm::cos (a1) +
                            direction_value (side_b) * libm::sin (a1));
          dl.vertex (center);
          dl.vertex (shift (center, along (d0, radius)));
          dl.vertex (shift (center, along (d1, radius)));
        }
      }

      void emit_puff (render::DrawList& dl,
                      const position_t& camera,
                      const position_t& center,
                      meters_t radius,
                      DisplayColor color,
                      proportion_t alpha) {
        const displacement_t to_cam =
          quantity_cast<isq::displacement> (camera - center);
        if (to_cam.magnitude () < 0.01f * u::m ||
            alpha <= 0.003f * proportion[one])
          return;
        const direction_t view = direction_of (to_cam);
        const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const Vec3 raw_r =
          cross (direction_value (world_up), direction_value (view));
        const direction_t right =
          unit_direction (length2 (raw_r) < 1e-5f ? Vec3 (1.0f, 0.0f, 0.0f)
                                                  : normalized (raw_r));
        const direction_t up = unit_direction (
          cross (direction_value (view), direction_value (right)));
        const displacement_t rv = along (right, radius);
        const displacement_t uv = along (up, radius);
        dl.color (color, alpha);
        dl.uv (0.0f, 0.0f);
        dl.vertex (shift (center, -rv - uv));
        dl.uv (1.0f, 0.0f);
        dl.vertex (shift (center, rv - uv));
        dl.uv (1.0f, 1.0f);
        dl.vertex (shift (center, rv + uv));
        dl.uv (0.0f, 1.0f);
        dl.vertex (shift (center, -rv + uv));
      }

      void emit_curtain_segment (render::DrawList& dl,
                                 const position_t& camera,
                                 const position_t& a,
                                 const position_t& b,
                                 meters_t ra,
                                 meters_t rb,
                                 DisplayColor ca,
                                 DisplayColor cb,
                                 proportion_t aa,
                                 proportion_t ab) {
        const displacement_t seg = quantity_cast<isq::displacement> (b - a);
        if (seg.magnitude () < 0.01f * u::m)
          return;
        const position_t mid = shift (a, seg * 0.5f);
        const displacement_t view =
          quantity_cast<isq::displacement> (camera - mid);
        Vec3 raw_side =
          cross (displacement_value (seg), displacement_value (view));
        if (length2 (raw_side) < 1e-6f)
          raw_side = cross (displacement_value (seg), Vec3 (1.0f, 0.0f, 0.0f));
        if (length2 (raw_side) < 1e-6f)
          return;
        const direction_t side = unit_direction (normalized (raw_side));
        const displacement_t sa = along (side, ra);
        const displacement_t sb = along (side, rb);
        dl.color (ca, aa);
        dl.uv (0.0f, 0.5f);
        dl.vertex (shift (a, -sa));
        dl.uv (1.0f, 0.5f);
        dl.vertex (shift (a, sa));
        dl.color (cb, ab);
        dl.uv (1.0f, 0.5f);
        dl.vertex (shift (b, sb));
        dl.uv (0.0f, 0.5f);
        dl.vertex (shift (b, -sb));
      }
    }
  }

  void HeliBucket::place (const position_t& hook,
                          const velocity_t& heli_velocity,
                          proportion_t initial_fill,
                          bool dumping) {
    using namespace heli_bucket_parts;
    if (!std::isfinite (position_value (hook)[0]) ||
        !std::isfinite (position_value (hook)[1]) ||
        !std::isfinite (position_value (hook)[2]) ||
        !std::isfinite (velocity_value (heli_velocity)[0]) ||
        !std::isfinite (velocity_value (heli_velocity)[1]) ||
        !std::isfinite (velocity_value (heli_velocity)[2]))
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
    m_ring_pos = shift (
      hook, displacement (Vec3 (0.0f, -meters_value (cable_length), 0.0f)));
    m_bucket_pos = shift (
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
          shift (surface_pos,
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
        .steam = false,
        .droplet = true,
      });
    }
    // Whitewater foam collar puff on the lake surface around the floating rim.
    if (m_splashes.size () < max_splashes) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      m_splashes.push_back ({
        .position =
          shift (surface_pos,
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
        .steam = false,
        .droplet = false,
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
        .position = shift (at, displacement (Vec3 (0.0f, 0.20f, 0.0f))),
        .velocity = velocity (Vec3 (speed_value (spd) * libm::cos (ang),
                                    speed_value (up_spd),
                                    speed_value (spd) * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.45f + 0.42f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.14f + 0.12f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .steam = false,
        .droplet = true,
      });
    }
    // Airy foaming spray burst on ground / canopy impact.
    if (m_splashes.size () < max_splashes) {
      const radians_t ang =
        (next_share (m_rng).numerical_value_in (one) * PI2) * u::rad;
      m_splashes.push_back ({
        .position = shift (at, displacement (Vec3 (0.0f, 0.45f, 0.0f))),
        .velocity = velocity (
          Vec3 (2.6f * libm::cos (ang),
                1.4f + 1.4f * next_share (m_rng).numerical_value_in (one),
                2.6f * libm::sin (ang))),
        .age = 0.0f * u::s,
        .lifetime =
          (0.65f + 0.45f * next_share (m_rng).numerical_value_in (one)) * u::s,
        .radius =
          (0.70f + 0.50f * next_share (m_rng).numerical_value_in (one)) * u::m,
        .steam = false,
        .droplet = false,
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
          .position = shift (at, displacement (Vec3 (0.0f, 0.55f, 0.0f))),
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
          .steam = true,
          .droplet = false,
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
        !std::isfinite (seconds_value (time)) ||
        !std::isfinite (position_value (hook)[0]) ||
        !std::isfinite (position_value (hook)[1]) ||
        !std::isfinite (position_value (hook)[2]) ||
        !std::isfinite (velocity_value (heli_velocity)[0]) ||
        !std::isfinite (velocity_value (heli_velocity)[1]) ||
        !std::isfinite (velocity_value (heli_velocity)[2])) {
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
          shift (hook,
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
        m_bucket_pos = shift (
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
        m_bucket_pos = shift (m_bucket_pos,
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
          const position_t constrained = shift (hook, along (dir, tether_len));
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
        shift (m_bucket_pos,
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
              shift (m_bucket_pos, along (m_bucket_up, -bucket_height * 0.55f));
            m_splashes.push_back ({
              .position = shift (bottom,
                                 displacement (Vec3 (0.35f * libm::cos (ang),
                                                     0.0f,
                                                     0.35f * libm::sin (ang)))),
              .velocity = m_bucket_vel + velocity (Vec3 (0.0f, -1.6f, 0.0f)),
              .age = 0.0f * u::s,
              .lifetime = 0.75f * u::s,
              .radius = 0.11f * u::m,
              .steam = false,
              .droplet = true,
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
          shift (m_bucket_pos, along (m_bucket_up, -bucket_height * 0.58f));
        direction_t side_a, side_b;
        build_basis (m_bucket_up, side_a, side_b);
        m_emit_accum += step_dt;
        while (m_emit_accum >= drop_emit_interval) {
          m_emit_accum -= drop_emit_interval;
          const std::uint32_t seq_now = m_seq++;
          for (int c = 0; c < drop_columns; ++c) {
            if (m_drops.size () >= max_drops)
              m_drops.erase (m_drops.begin ());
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
            const position_t origin = shift (valve, along (radial, offset_r));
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
      d.position = shift (d.position,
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
          .steam = false,
          .droplet = is_drop,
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
    std::size_t splash_write = 0;
    for (std::size_t read = 0; read < m_splashes.size (); ++read) {
      BucketWaterSplash& sp = m_splashes[read];
      sp.age += step_dt;
      if (sp.age >= sp.lifetime)
        continue;
      velocity_t v = sp.velocity;
      if (sp.droplet) {
        v = (v + velocity (
                   Vec3 (0.0f, -9.81f * dt_s.numerical_value_in (one), 0.0f))) *
            (1.0f - std::min (0.95f, 0.55f * dt_s.numerical_value_in (one)));
      } else if (sp.steam) {
        v =
          (v +
           velocity (
             Vec3 (static_cast<float> (direction_value (wind_dir)[0]) * 2.0f,
                   1.8f,
                   static_cast<float> (direction_value (wind_dir)[2]) * 2.0f) *
             dt_s.numerical_value_in (one))) *
          (1.0f - std::min (0.95f, 0.68f * dt_s.numerical_value_in (one)));
      } else {
        v = (v + velocity (
                   Vec3 (0.0f, -1.4f * dt_s.numerical_value_in (one), 0.0f))) *
            (1.0f - std::min (0.95f, 1.20f * dt_s.numerical_value_in (one)));
      }
      sp.position = shift (
        sp.position,
        displacement (velocity_value (v) * dt_s.numerical_value_in (one)));
      sp.velocity = v;
      if (splash_write != read)
        m_splashes[splash_write] = sp;
      ++splash_write;
    }
    m_splashes.resize (splash_write);

    return out;
  }

  void HeliBucket::draw_solid (render::DrawList& dl,
                               BlobShadow* blob,
                               const map::SurfaceGeometry* surface) const {
    using namespace heli_bucket_parts;
    if (!m_active)
      return;

    if (blob && surface)
      blob->draw (dl, *surface, m_bucket_pos, 1.35f * u::m);

    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);

    // 1. Main steel cargo cable from belly hook down to control head ring.
    const meters_t span =
      quantity_cast<isq::displacement> (m_hook_pos - m_ring_pos).magnitude ();
    const meters_t slack = std::max (0.0f * u::m, m_line_out - span);
    dl.color (DisplayColor (0.20f, 0.21f, 0.23f));
    draw_cable (dl,
                m_hook_pos,
                m_ring_pos,
                0.026f * u::m,
                std::min (0.45f * slack, 1.6f * u::m));

    // Heavy anodized steel swivel / control head at top of bridle.
    const position_t head_bot =
      shift (m_ring_pos, along (m_bucket_up, -0.14f * u::m));
    draw_frustum (dl,
                  head_bot,
                  m_bucket_up,
                  0.14f * u::m,
                  0.10f * u::m,
                  0.26f * u::m,
                  8,
                  DisplayColor (0.28f, 0.30f, 0.33f),
                  DisplayColor (0.22f, 0.24f, 0.27f));

    // Bucket geometry swells subtly when brimming with water.
    const float swell = 0.88f + 0.16f * m_fill.numerical_value_in (one);
    const meters_t r_top = top_radius * swell;
    const meters_t r_mid = top_radius * (0.94f * swell);
    const meters_t r_bot =
      bottom_radius * (0.94f + 0.08f * m_fill.numerical_value_in (one));
    const position_t bucket_bot =
      shift (m_bucket_pos, along (m_bucket_up, -bucket_height * 0.5f));
    const position_t bucket_mid =
      shift (bucket_bot, along (m_bucket_up, bucket_height * 0.45f));
    const position_t bucket_top =
      shift (bucket_bot, along (m_bucket_up, bucket_height));

    // 2. Six taut suspension shroud cables from the control head to the rim.
    direction_t side_a, side_b;
    build_basis (m_bucket_up, side_a, side_b);
    dl.color (DisplayColor (0.26f, 0.27f, 0.29f));
    for (int i = 0; i < 6; ++i) {
      const radians_t a = (static_cast<float> (i) / 6.0f * PI2) * u::rad;
      const direction_t radial =
        unit_direction (direction_value (side_a) * libm::cos (a) +
                        direction_value (side_b) * libm::sin (a));
      const position_t attach =
        shift (bucket_top, along (radial, r_top * 0.96f));
      draw_cable (dl, head_bot, attach, 0.015f * u::m, 0.0f * u::m);
    }

    // 3. Collapsible hi-vis rescue-orange Bambi Bucket shell (two-tier curved
    // profile with subtle vertical fabric pleat shading).
    const DisplayColor orange_hi (0.94f, 0.31f, 0.06f);
    const DisplayColor orange_lo (0.82f, 0.24f, 0.04f);
    draw_frustum (dl,
                  bucket_bot,
                  m_bucket_up,
                  r_bot,
                  r_mid,
                  bucket_height * 0.45f,
                  14,
                  orange_hi,
                  orange_lo);
    draw_frustum (dl,
                  bucket_mid,
                  m_bucket_up,
                  r_mid,
                  r_top,
                  bucket_height * 0.55f,
                  14,
                  orange_hi,
                  orange_lo);

    // High-visibility yellow safety band & dark cinch webbing strap around
    // belly.
    const position_t band_base =
      shift (bucket_bot, along (m_bucket_up, bucket_height * 0.56f));
    draw_frustum (dl,
                  band_base,
                  m_bucket_up,
                  r_mid * 1.015f,
                  r_top * 1.005f,
                  0.16f * u::m,
                  14,
                  DisplayColor (0.96f, 0.80f, 0.10f),
                  DisplayColor (0.88f, 0.72f, 0.08f));
    const position_t strap_base =
      shift (bucket_bot, along (m_bucket_up, bucket_height * 0.38f));
    draw_frustum (dl,
                  strap_base,
                  m_bucket_up,
                  r_mid * 0.99f,
                  r_mid * 1.015f,
                  0.09f * u::m,
                  14,
                  DisplayColor (0.14f, 0.15f, 0.16f),
                  DisplayColor (0.18f, 0.19f, 0.20f));

    // Rigid buoyancy float collar around the top rim.
    const position_t collar_bot =
      shift (bucket_top, along (m_bucket_up, -0.10f * u::m));
    draw_frustum (dl,
                  collar_bot,
                  m_bucket_up,
                  r_top * 1.05f,
                  r_top * 1.03f,
                  0.13f * u::m,
                  14,
                  DisplayColor (0.98f, 0.58f, 0.08f),
                  DisplayColor (0.92f, 0.50f, 0.06f));

    // Dark interior floor / shadow when empty, or shimmering deep aqua water
    // surface rising toward the rim as the bucket fills!
    if (m_fill > 0.03f * proportion[one]) {
      const float fill_f = m_fill.numerical_value_in (one);
      const meters_t water_h = bucket_height * (0.20f + 0.72f * fill_f);
      const meters_t water_r =
        r_bot + (r_top - r_bot) * (0.20f + 0.72f * fill_f) * 0.94f;
      draw_disc (dl,
                 shift (bucket_bot, along (m_bucket_up, water_h)),
                 m_bucket_up,
                 water_r,
                 14,
                 DisplayColor (0.16f, 0.54f, 0.68f));
    } else {
      draw_disc (dl,
                 shift (bucket_bot, along (m_bucket_up, 0.12f * u::m)),
                 m_bucket_up,
                 r_bot * 0.92f,
                 12,
                 DisplayColor (0.22f, 0.09f, 0.04f));
    }

    // 4. Bottom dump valve / rubber discharge sock (flares open when dumping!).
    const meters_t sock_len = m_dumping ? 0.52f * u::m : 0.34f * u::m;
    const meters_t sock_bot_r = m_dumping ? 0.44f * u::m : 0.22f * u::m;
    const position_t sock_bot =
      shift (bucket_bot, along (m_bucket_up, -sock_len));
    draw_frustum (dl,
                  sock_bot,
                  m_bucket_up,
                  sock_bot_r,
                  r_bot * 0.96f,
                  sock_len,
                  12,
                  DisplayColor (0.16f, 0.17f, 0.19f),
                  DisplayColor (0.12f, 0.13f, 0.15f));
    if (!m_dumping)
      draw_disc (dl,
                 sock_bot,
                 -m_bucket_up,
                 sock_bot_r,
                 12,
                 DisplayColor (0.12f, 0.13f, 0.14f));

    dl.end ();
    dl.state (render::DrawState ());
  }

  void HeliBucket::draw_water (render::Renderer& renderer,
                               const position_t& camera,
                               proportion_t daylight,
                               seconds_t time) const {
    using namespace heli_bucket_parts;
    if (m_drops.empty () && m_splashes.empty ())
      return;

    const proportion_t lit_level = 0.55f * proportion[one] + 0.45f * daylight;
    const float lv = lit_level.numerical_value_in (one);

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

    // Layer 1: Coherent cascading whitewater columns leaving the dump valve.
    for (std::size_t i = drop_columns; i < m_drops.size (); ++i) {
      const BucketWaterDrop& b = m_drops[i];
      const BucketWaterDrop& a = m_drops[i - drop_columns];
      if (a.drop_id != b.drop_id || a.column != b.column || b.seq != a.seq + 1)
        continue;
      const displacement_t seg =
        quantity_cast<isq::displacement> (a.position - b.position);
      const meters_t seg_len = seg.magnitude ();
      if (seg_len < 0.02f * u::m || seg_len > 3.6f * u::m)
        continue;
      const float fa = std::clamp (seconds_value (a.age) / 1.8f, 0.0f, 1.0f);
      const float fb = std::clamp (seconds_value (b.age) / 1.8f, 0.0f, 1.0f);
      const float pulse_a =
        0.86f + 0.14f * std::sin (seconds_value (time) * 26.0f -
                                  static_cast<float> (a.seq) * 0.7f +
                                  static_cast<float> (a.column) * 1.1f);
      const float pulse_b =
        0.86f + 0.14f * std::sin (seconds_value (time) * 26.0f -
                                  static_cast<float> (b.seq) * 0.7f +
                                  static_cast<float> (b.column) * 1.1f);
      const meters_t outer_a = (0.36f + 1.35f * fa) * u::m;
      const meters_t outer_b = (0.36f + 1.35f * fb) * u::m;
      const DisplayColor veil_col (0.74f * lv, 0.91f * lv, 1.00f * lv);
      emit_curtain_segment (
        dl,
        camera,
        a.position,
        b.position,
        outer_a,
        outer_b,
        veil_col,
        veil_col,
        (0.24f * (1.0f - 0.35f * fa) * pulse_a) * proportion[one],
        (0.24f * (1.0f - 0.35f * fb) * pulse_b) * proportion[one]);

      const meters_t core_a = (0.18f + 0.42f * fa) * u::m;
      const meters_t core_b = (0.18f + 0.42f * fb) * u::m;
      const DisplayColor core_col (std::min (1.0f, (0.60f + 0.34f * fa) * lv),
                                   std::min (1.0f, (0.87f + 0.11f * fa) * lv),
                                   std::min (1.0f, 1.00f * lv));
      emit_curtain_segment (dl,
                            camera,
                            a.position,
                            b.position,
                            core_a,
                            core_b,
                            core_col,
                            core_col,
                            (0.62f * (1.0f - 0.50f * fa)) * proportion[one],
                            (0.62f * (1.0f - 0.50f * fb)) * proportion[one]);
    }

    // Layer 2: Soft translucent rain-curtain mist tearing off the cascade.
    for (std::size_t i = 0; i < m_drops.size (); i += 2) {
      const BucketWaterDrop& d = m_drops[i];
      const float t = std::clamp (seconds_value (d.age) / 2.0f, 0.0f, 1.0f);
      const meters_t r = d.radius * (0.85f + 2.4f * t);
      const DisplayColor sheet (0.80f * lv, 0.94f * lv, 1.00f * lv);
      emit_puff (dl,
                 camera,
                 d.position,
                 r,
                 sheet,
                 (0.18f * (1.0f - 0.45f * t)) * proportion[one]);
    }

    // Layer 3: Lake scoop splashes, impact foaming spray, and rising steam.
    for (const BucketWaterSplash& s : m_splashes) {
      if (!(s.lifetime > 0.0f * u::s))
        continue;
      const float p =
        std::clamp ((s.age / s.lifetime).numerical_value_in (one), 0.0f, 1.0f);
      if (s.droplet) {
        const meters_t r = s.radius * (1.0f - 0.38f * p);
        const DisplayColor drop (0.88f * lv, 0.96f * lv, 1.00f * lv);
        emit_puff (dl,
                   camera,
                   s.position,
                   r,
                   drop,
                   (0.90f * (1.0f - p)) * proportion[one]);
      } else if (s.steam) {
        const meters_t r = s.radius * (0.55f + 0.85f * std::sqrt (p));
        const DisplayColor steam (0.95f * lv, 0.96f * lv, 0.98f * lv);
        emit_puff (dl,
                   camera,
                   s.position,
                   r,
                   steam,
                   (0.34f * std::sin (p * PI)) * proportion[one]);
      } else {
        const meters_t r = s.radius * (0.65f + 0.85f * p);
        const DisplayColor mist (0.82f * lv, 0.94f * lv, 1.00f * lv);
        emit_puff (dl,
                   camera,
                   s.position,
                   r,
                   mist,
                   (0.30f * (1.0f - p) * (1.0f - 0.25f * p)) * proportion[one]);
      }
    }

    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    if (!dl.empty ())
      renderer.draw_list (dl, 0x3410);
  }
}
