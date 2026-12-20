#ifndef MOPPE_GAME_GRASS_FLOORS_HH
#define MOPPE_GAME_GRASS_FLOORS_HH

#include <moppe/render/renderer.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>

namespace moppe::game {
  // The foot of a long wall can be closer than the centre of a small
  // building. Rank by distance to the actual edge and keep the choices
  // stable as the camera orbits the player.
  class GrassFloors {
  public:
    GrassFloors (render::UndergrowthParams& grass,
                 const position_t& eye,
                 const plan_extent_t& period)
        : m_grass (grass), m_eye (eye), m_period (period) {
      const plan_position_t subject = terrain::nearest_image (
        plan (grass.interaction_position), plan (eye), period);
      m_focus =
        length (subject - plan (eye)) < 36.f * u::m ? subject : plan (eye);
      m_nearest.fill (150.f * u::m);
    }

    void add (const position_t& at,
              const direction_t& forward,
              meters_t hx,
              meters_t hz,
              meters_t margin = {},
              meters_t shift = {}) {
      const position_t here = terrain::nearest_image (at, m_eye, m_period);
      const plan_displacement_t to_focus = m_focus - plan (here);
      // Distant farms need no frame or exact distance.
      const meters_t bound = m_nearest.back () + hx + hz + abs (shift);
      const auto near_bounds = [&] (plan_displacement_t d) {
        return abs (x_of (d)) <= bound && abs (z_of (d)) <= bound;
      };
      // The observer can be standing under one roof and watching a
      // person in the square. Keep that floor too. A high orbit sees
      // the same choices throughout its sweep.
      const plan_displacement_t to_eye = plan (m_eye) - plan (here);
      const bool at_floor =
        abs (y_of (m_eye) - y_of (here)) < 3.2f * u::m && near_bounds (to_eye);
      if (!near_bounds (to_focus) && !at_floor)
        return;
      const auto& f = direction_value (forward);
      const direction_t flat =
        f[0] * f[0] + f[2] * f[2] > 1e-6f
          ? unit_direction (normalized (Vec3 (f[0], 0.f, f[2])))
          : unit_direction (Vec3 (0, 0, 1));
      const auto& z = direction_value (flat);
      const auto distance = [&] (plan_displacement_t delta) {
        const auto across = x_of (delta) * z[2] - z_of (delta) * z[0];
        const auto ahead = x_of (delta) * z[0] + z_of (delta) * z[2] - shift;
        return hypot (std::max (meters_t {}, abs (across) - hx),
                      std::max (meters_t {}, abs (ahead) - hz));
      };
      auto d = distance (to_focus);
      if (at_floor)
        d = std::min (d, distance (to_eye) + .1f * u::m);
      if (d >= m_nearest.back ())
        return;
      auto& floors = m_grass.floors;
      auto i = floors.size () - 1;
      while (i && d < m_nearest[i - 1]) {
        m_nearest[i] = m_nearest[i - 1];
        floors[i] = floors[i - 1];
        --i;
      }
      m_nearest[i] = d;
      floors[i] = { .centre = here + quantity_cast<isq::position_vector> (
                                       along (flat, shift)),
                    .along = unit_direction (Vec3 (z[2], 0.f, -z[0])),
                    .half_x = hx,
                    .half_z = hz,
                    .margin = margin };
    }

  private:
    render::UndergrowthParams& m_grass;
    position_t m_eye;
    plan_extent_t m_period;
    plan_position_t m_focus;
    std::array<meters_t, render::UndergrowthParams::floor_count> m_nearest;
  };
}

#endif
