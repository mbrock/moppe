#include <moppe/game/ice_trail.hh>

#include <moppe/game/avatar.hh>
#include <moppe/game/dust.hh>
#include <moppe/render/draw.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    // Cutting across the grain throws bright facets out of the turn.
    // In a stop the shavings fan out ahead of the leading skate.
    void shave_ice (Dust& dust,
                    position_t at,
                    direction_t forward,
                    direction_t right,
                    proportion_t pressure,
                    control_signal_t outside,
                    proportion_t brake) {
      const auto force = pressure.numerical_value_in (one);
      const auto stop = brake.numerical_value_in (one);
      const auto side = outside.numerical_value_in (one);
      const velocity_t plume =
        velocity (direction_value (right) * ((1.1f + 2.8f * force) * side) +
                  direction_value (forward) * (4.1f * stop - .64f) +
                  Vec3 (0, .56f + 1.68f * force, 0));
      Dust::Style style;
      style.powder = true;
      style.size = (.058f + .13f * force) * u::m;
      style.lifetime = (.34f + .29f * force) * u::s;
      style.spread = (.48f + .65f * force) * one;
      style.downward_acceleration =
        4.8f * isq::acceleration[u::m / pow<2> (u::s)];
      dust.emit (at,
                 .65f * plume,
                 force > .65f ? 2 : 1,
                 DisplayColor (.91f, .97f, 1.f),
                 style);
      style.size = (.006f + .008f * force) * u::m;
      style.lifetime = .55f * u::s;
      style.spread *= 1.6f;
      style.flake = true;
      style.downward_acceleration =
        10.1f * isq::acceleration[u::m / pow<2> (u::s)];
      dust.emit (at, plume, 3 + int (5 * force), DisplayColor (1, 1, 1), style);
    }
  }

  // The normal walker contact shadows are drawn on the land before the
  // lake covers it. Put these directly on the ice after the water pass.
  void draw_skate_shadow (render::DrawList& dl,
                          const WalkerPose& pose,
                          meters_t level) {
    const auto clearance = std::max (meters_t {}, y_of (pose.position) - level);
    if (clearance > 2.4f * u::m)
      return;
    render::DrawState draw;
    draw.blend = true;
    draw.cull = draw.depth_write = false;
    dl.state (draw);
    dl.push ();
    dl.translate (at_height (plan (pose.position), level + .005f * u::m));
    dl.lit (false);
    dl.begin (render::Prim::Triangles);
    const auto soften = [&] (position_t centre,
                             direction_t along_blade,
                             meters_t width,
                             meters_t radius,
                             proportion_t opacity) {
      const auto& f = direction_value (along_blade);
      const auto forward = unit_direction (normalized (Vec3 (f[0], 0, f[2])));
      const auto side =
        unit_direction (cross (Vec3 (0, 1, 0), direction_value (forward)));
      const auto ink = DisplayColor (.032f, .09f, .168f);
      const auto rim = [&] (int j) {
        const auto angle = j * (PI2 / 12.f) * u::rad;
        dl.vertex (centre + quantity_cast<isq::position_vector> (
                              along (side, width * libm::sin (angle)) +
                              along (forward, radius * libm::cos (angle))));
      };
      for (int j = 0; j < 12; ++j) {
        dl.color (ink, opacity);
        dl.vertex (centre);
        dl.color (ink, proportion_t {});
        rim (j);
        rim (j + 1);
      }
    };
    const auto fade = 1.f - scalar_value (clearance / (2.4f * u::m));
    soften ({},
            pose.heading,
            .54f * u::m,
            .67f * u::m,
            (.29f * fade) * proportion[one]);
    if (pose.grounded) {
      WalkerPose local = pose;
      local.position = {};
      for (const auto& blade : skate_blades (local)) {
        const auto centre =
          blade.contact + quantity_cast<isq::position_vector> (
                            along (blade.sole, .054f * u::m));
        const auto floor = at_height (plan (centre), 0.f * u::m);
        soften (floor,
                blade.sole,
                .112f * u::m,
                .236f * u::m,
                (blade.down ? .39f : .11f) * proportion[one]);
        if (blade.down)
          soften (floor,
                  blade.sole,
                  .032f * u::m,
                  .158f * u::m,
                  .58f * proportion[one]);
      }
    }
    dl.end ();
    dl.lit (true);
    dl.pop ();
  }

  void IceTrail::lift () {
    m_last = {};
  }

  void IceTrail::cut (const WalkerPose& pose, play_time_t now, Dust& dust) {
    if (!pose.grounded || !pose.runners.skating () || pose.swimming ||
        !(pose.stride_speed > .22f * u::m / u::s)) {
      lift ();
      return;
    }
    const auto age = now - m_when;
    if (age < duration_t {} || age > .16 * u::s)
      lift ();
    // Bound the density and particle rate at high simulation frequencies.
    // Sample by distance at low speed so a stationary turn never sprays.
    if ((m_last[0] || m_last[1]) && age < .024 * u::s)
      return;
    const auto blades = skate_blades (pose);
    const auto edge = skate_edge (pose.stride_speed, pose.turn_speed);
    const auto right =
      unit_direction (cross (Vec3 (0, 1, 0), direction_value (pose.heading)));
    const auto pace =
      std::min (1.f, scalar_value (pose.stride_speed / (5.f * u::m / u::s)));
    const auto stop = pose.runners.brake.numerical_value_in (one);
    const auto bank = edge.numerical_value_in (one);
    for (int i = 0; i != 2; ++i) {
      auto& last = m_last[i];
      if (!blades[i].down) {
        last.reset ();
        continue;
      }
      const auto at = blades[i].contact;
      if (last) {
        const auto distance = length (plan (at) - plan (*last));
        if (distance < .104f * u::m)
          continue;
        if (distance < 1.3f * u::m &&
            abs (y_of (at) - y_of (*last)) < .044f * u::m) {
          const int side = i ? 1 : -1;
          const auto carve = std::max (0.f, -side * bank);
          const auto push =
            std::max (0.f,
                      side * dot (direction_value (blades[i].sole),
                                  direction_value (right)));
          const auto force =
            pace * std::min (1.f, stop + .83f * carve + .50f * push);
          const auto pressure = force * proportion[one];
          Scratch line { *last, at, now, pressure };
          if (m_cuts.size () < limit)
            m_cuts.push_back (line);
          else
            m_cuts[m_next] = line;
          m_next = (m_next + 1) % limit;
          if (force > .145f) {
            shave_ice (
              dust,
              at,
              pose.heading,
              right,
              pressure,
              (side * (1.f - stop) - .47f * pose.runners.stop_side () * stop) *
                control_signal[one],
              pose.runners.brake);
          }
        }
      }
      last = at;
    }
    m_when = now;
  }

  bool IceTrail::visible (play_time_t now) const {
    return !m_cuts.empty () && now - m_when < lifetime;
  }

  void IceTrail::draw (render::DrawList& dl, play_time_t now) const {
    if (!visible (now))
      return;
    render::DrawState draw;
    draw.blend = true;
    draw.cull = draw.depth_write = false;
    dl.state (draw);
    dl.begin (render::Prim::Triangles);
    dl.normal (unit_direction (Vec3 (0, 1, 0)));
    for (const Scratch& line : m_cuts) {
      const auto age = now - line.when;
      if (age < duration_t {} || age >= lifetime)
        continue;
      const auto pressure = line.pressure.numerical_value_in (one);
      const auto fade =
        static_cast<float> (1.0 - (age / lifetime).numerical_value_in (one));
      const auto delta = displacement_value (line.to - line.from);
      const auto side = normalized (cross (Vec3 (0, 1, 0), delta));
      const auto half = side * (.008f + .012f * pressure);
      const Vec3 rise (0, .008f, 0);
      // A fine glint along the inner edge and a diffuse scrape along
      // the outer one. A stroke seen nearly edge-on must stay faint.
      dl.push ();
      dl.translate (line.from);
      const auto opacity = (.52f + .23f * pressure) * fade;
      const auto put = [&] (const Vec3& p, float coverage) {
        dl.color (DisplayColor (.78f, .93f, 1.f), opacity * coverage);
        dl.vertex (p + rise);
      };
      for (int sign : { -1, 1 }) {
        const auto edge = (sign < 0 ? -1.f : 1.8f) * half;
        put ({}, 1.f);
        put (edge, 0.f);
        put (delta, 1.f);
        put (delta, 1.f);
        put (edge, 0.f);
        put (delta + edge, 0.f);
      }
      dl.pop ();
    }
    dl.end ();
  }
}
