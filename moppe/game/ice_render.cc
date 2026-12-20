#include <moppe/game/effects_render.hh>

#include <moppe/game/ice_trail.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/avatar.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  // The normal walker contact shadows are drawn on the land before the
  // lake covers it. Put these directly on the ice after the water pass.
  void draw_skate_shadow (render::DrawList& dl,
                          const WalkerPose& pose,
                          meters_t level) {
    const auto clearance = std::max (meters_t {}, y_of (pose.position) - level);
    if (clearance > 2.4f * u::m)
      return;
    const render::DrawList::Object shadow (dl);
    render::DrawState draw;
    draw.blend = true;
    draw.cull = draw.depth_write = false;
    dl.state (draw);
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
        dl.vertex (centre +
                   as_move (along (side, width * libm::sin (angle)) +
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
          blade.contact + as_move (along (blade.sole, .054f * u::m));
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
  }

  void draw_ice_trail (render::DrawList& dl,
                       const IceTrail& trail,
                       play_time_t now) {
    if (!trail.visible (now))
      return;
    const render::DrawList::Object scratches (dl);
    render::DrawState draw;
    draw.blend = true;
    draw.cull = draw.depth_write = false;
    dl.state (draw);
    dl.begin (render::Prim::Triangles);
    dl.normal (unit_direction (Vec3 (0, 1, 0)));
    for (const auto& line : trail.scratches ()) {
      const auto age = now - line.when;
      if (age < duration_t {} || age >= IceTrail::lifetime)
        continue;
      const auto pressure = line.pressure.numerical_value_in (one);
      const auto fade = static_cast<float> (
        1.0 - (age / IceTrail::lifetime).numerical_value_in (one));
      const displacement_t delta = line.to - line.from;
      const auto side =
        direction_of (displacement (z_of (delta), {}, -x_of (delta)));
      const auto half = along (side, (.008f + .012f * pressure) * u::m);
      const auto rise = displacement ({}, .008f * u::m, {});
      // A fine glint along the inner edge and a diffuse scrape along
      // the outer one. A stroke seen nearly edge-on must stay faint.
      dl.push ();
      dl.translate (line.from);
      const auto opacity = (.52f + .23f * pressure) * fade;
      const auto put = [&] (const displacement_t& p, proportion_t coverage) {
        dl.color (DisplayColor (.78f, .93f, 1.f), opacity * coverage);
        dl.vertex (p + rise);
      };
      for (int sign : { -1, 1 }) {
        const auto edge = (sign < 0 ? -1.f : 1.8f) * half;
        put ({}, 1.f * proportion[one]);
        put (edge, {});
        put (delta, 1.f * proportion[one]);
        put (delta, 1.f * proportion[one]);
        put (edge, {});
        put (delta + edge, {});
      }
      dl.pop ();
    }
    dl.end ();
  }
}
