#include <moppe/game/stars.hh>

#include <moppe/profile.hh>

#include <cmath>
#include <random>
#include <stdexcept>

namespace moppe {
  namespace game {
    Stars::Stars () : m_collected (0) {}

    Stars::State Stars::state () const {
      if (m_stars.size () > MAX_STARS)
        throw std::logic_error ("star set exceeds snapshot capacity");
      State result;
      result.count = m_stars.size ();
      result.collected = m_collected;
      result.last_position = m_last_pos;
      for (std::size_t i = 0; i < m_stars.size (); ++i)
        result.stars[i] = { m_stars[i].pos,
                            m_stars[i].phase,
                            m_stars[i].respawn };
      return result;
    }

    void Stars::restore (const State& state) {
      if (state.count != m_stars.size ())
        throw std::invalid_argument (
          "star state does not match the generated star set");
      m_collected = state.collected;
      m_last_pos = state.last_position;
      for (std::size_t i = 0; i < state.count; ++i) {
        m_stars[i].pos = state.stars[i].position;
        m_stars[i].phase = state.stars[i].phase;
        m_stars[i].respawn = state.stars[i].respawn;
      }
    }

    void Stars::generate (const map::SurfaceGeometry& surface,
                          const WorldParams& params,
                          int count) {
      MOPPE_PROFILE_ZONE ("Stars::generate");
      if (count < 0 || count > static_cast<int> (MAX_STARS))
        throw std::invalid_argument ("star count exceeds supported maximum");
      std::mt19937 rng (555);
      std::uniform_real_distribution<float> u (0.0f, 1.0f);
      m_period = plan_extent (surface.domain ().period_x (),
                              surface.domain ().period_z ());
      const meters_t period_x = x_of (m_period);
      const meters_t period_z = z_of (m_period);
      m_collected = 0;

      m_stars.clear ();
      const int max_attempts = std::max (count * 256, 4096);
      for (int attempts = 0; static_cast<int> (m_stars.size ()) < count &&
                             attempts < max_attempts;
           ++attempts) {
        const plan_position_t spot =
          plan_position (period_x * u (rng), period_z * u (rng));

        const meters_t ground =
          terrain::surface_elevation_value (
            spatial::sample<terrain::surface_elevation> (
              surface, at_height (spot, 0.0f * moppe::u::m))) *
          moppe::u::m;
        if (ground < params.water_level + 2.0f * moppe::u::m)
          continue; // land only

        // Every fourth star hangs high up: jump-jet territory
        const bool high = (m_stars.size () % 4 == 0);
        const meters_t lift =
          high ? (14.0f + 8.0f * u (rng)) * moppe::u::m : 2.5f * moppe::u::m;
        const position_t at = at_height (spot, ground + lift);
        Star s { .home = at,
                 .pos = at,
                 .phase = 360.0f * u (rng) * moppe::u::deg,
                 .respawn = 0.0f * moppe::u::s };
        m_stars.push_back (s);
      }
    }

    int Stars::update (const position_t& vehicle_at,
                       play_time_t,
                       seconds_t interval) {
      if (!std::isfinite (seconds_value (interval)) || interval < 0.0f * u::s ||
          !std::isfinite (position_value (vehicle_at)[0]) ||
          !std::isfinite (position_value (vehicle_at)[1]) ||
          !std::isfinite (position_value (vehicle_at)[2]))
        return 0;
      const meters_t period_x = x_of (m_period);
      const meters_t period_z = z_of (m_period);
      const auto wrapped_delta = [&] (const position_t& star_at) {
        const displacement_t raw =
          quantity_cast<isq::displacement> (star_at - vehicle_at);
        return displacement (
          terrain::minimum_image_delta (x_of (raw), period_x),
          y_of (raw),
          terrain::minimum_image_delta (z_of (raw), period_z));
      };
      int picked = 0;
      for (size_t i = 0; i < m_stars.size (); ++i) {
        Star& s = m_stars[i];
        if (s.respawn > 0.0f * u::s) {
          s.respawn -= interval;
          if (s.respawn <= 0.0f * u::s)
            s.pos = s.home;
          continue;
        }
        displacement_t delta = wrapped_delta (s.pos);
        const meters_t distance = magnitude (delta);
        if (distance < 22.0f * u::m && distance > 0.001f * u::m) {
          // Once noticed, a star spirals into the rider. Attraction ramps up
          // smoothly at the edge and wins over the orbit near collection.
          const proportion_t pull =
            (1.0f - (distance / (22.0f * u::m)).numerical_value_in (one)) *
            proportion[one];
          const proportion_t one_p = 1.0f * proportion[one];
          const blend_weight_t alpha = smoothing_alpha (
            (1.2f + 7.0f * (pull * pull).numerical_value_in (one)) / u::s,
            interval);
          const displacement_t tangent_raw =
            displacement (-z_of (delta), 0.0f * u::m, x_of (delta));
          const meters_t tangent_len = magnitude (tangent_raw);
          const displacement_t tangent_step =
            tangent_len > 0.01f * u::m
              ? along (direction_of (tangent_raw),
                       4.5f * (pull * (one_p - pull)).numerical_value_in (one) *
                         (u::m / u::s) * interval)
              : displacement (Vec3 ());
          s.pos = s.pos -
                  quantity_cast<isq::position_vector> (
                    delta * alpha.numerical_value_in (one)) +
                  quantity_cast<isq::position_vector> (tangent_step);
          s.phase +=
            interval *
            ((180.0f + 540.0f * pull.numerical_value_in (one)) * u::deg / u::s);
          delta = wrapped_delta (s.pos);
        }
        if (magnitude (delta) < 3.0f * u::m) {
          s.respawn = 60.0f * u::s; // comes back later
          ++m_collected;
          ++picked;
          m_last_pos = vehicle_at + quantity_cast<isq::position_vector> (delta);
        }
      }
      return picked;
    }

    void Stars::render (render::Renderer& r, const FrameEnv& env) {
      // One shared ring-and-core mesh and one halo mesh, baked on the
      // first frame; each visible star is then just two draw calls.
      if (!m_body) {
        render::DrawList dl;
        dl.lit (false);
        dl.color (1.0f, 0.85f, 0.15f);
        dl.torus (0.16f, 0.75f, 10, 18);
        dl.color (1.0f, 0.95f, 0.6f);
        dl.sphere (0.3f, 8, 8);
        m_body = r.create_mesh (dl);

        // A breathing additive halo turns each pickup into a beacon
        // (the bloom pass picks it up from far off); the per-star
        // pulse rides on the model matrix.
        dl.clear ();
        dl.lit (false);
        render::DrawState glow;
        glow.blend = true;
        glow.additive = true;
        glow.depth_write = false;
        dl.state (glow);
        dl.color (1.0f, 0.80f, 0.30f, 0.15f);
        dl.sphere (1.15f, 10, 8);
        m_halo = r.create_mesh (dl);
      }

      const direction_t y_axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t x_axis = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      constexpr meters_t draw_range = 900.0f * u::m;
      constexpr auto bob_rate = 2.0f * u::rad / u::s;
      constexpr auto spin_y_rate = 150.0f * u::deg / u::s;
      constexpr auto spin_x_rate = 95.0f * u::deg / u::s;
      for (size_t i = 0; i < m_stars.size (); ++i) {
        const Star& s = m_stars[i];
        if (s.respawn > 0.0f * u::s)
          continue;

        const position_t star_at =
          terrain::nearest_image (s.pos, env.camera_pos, m_period);
        const plan_displacement_t to_cam =
          plan (env.camera_pos) - plan (star_at);
        if (dot (to_cam, to_cam) > draw_range * draw_range)
          continue;

        const radians_t bob_phase =
          env.time * bob_rate + s.phase.numerical_value_in (u::deg) * u::rad;
        const position_t bobbed =
          star_at +
          quantity_cast<isq::position_vector> (displacement (
            0.0f * u::m, 0.35f * u::m * libm::sin (bob_phase), 0.0f * u::m));
        const Mat4 place = Mat4::translation (position_value (bobbed));
        r.draw_mesh (*m_body,
                     place *
                       Mat4::rotation (env.time * spin_y_rate + s.phase,
                                       direction_value (y_axis)) *
                       Mat4::rotation (env.time * spin_x_rate + 0.7f * s.phase,
                                       direction_value (x_axis)),
                     0x100000 + i * 2);

        const scale_factor_t pulse =
          (1.0f + 0.15f * libm::sin (bob_phase)) * scale_factor[one];
        const Vec3 pulse_vec (pulse.numerical_value_in (one),
                              pulse.numerical_value_in (one),
                              pulse.numerical_value_in (one));
        r.draw_mesh (
          *m_halo, place * Mat4::scaling (pulse_vec), 0x100001 + i * 2);
      }
    }
  }
}
