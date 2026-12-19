#pragma once

#include <moppe/render/draw.hh>

namespace moppe::game::mesh_primitives {
  // A quad in the current sprite batch. Callers supply half-axes so
  // a rotating chip, lamp and falling drop can share the same UVs.
  inline void emit_sprite (render::DrawList& dl,
                           position_t centre,
                           displacement_t x,
                           displacement_t y) {
    dl.uv (0, 0);
    dl.vertex (centre - as_move (x + y));
    dl.uv (1, 0);
    dl.vertex (centre + as_move (x - y));
    dl.uv (1, 1);
    dl.vertex (centre + as_move (x + y));
    dl.uv (0, 1);
    dl.vertex (centre + as_move (y - x));
  }

  inline void emit_disc (render::DrawList& dl,
                         const direction_t& normal,
                         const position_t& center,
                         meters_t radius,
                         DisplayColor color,
                         proportion_t alpha) {
    if (alpha <= .003f * proportion[one])
      return;
    const auto& view = direction_value (normal);
    const auto raw = cross (Vec3 (0, 1, 0), view);
    const direction_t right = length2 (raw) < 1e-5f
                                ? unit_direction (Vec3 (1, 0, 0))
                                : unit_direction (normalized (raw));
    const auto up = unit_direction (cross (view, direction_value (right)));
    dl.color (color, alpha);
    emit_sprite (dl, center, along (right, radius), along (up, radius));
  }

  inline void emit_halo (render::DrawList& dl,
                         const position_t& camera,
                         const position_t& center,
                         meters_t radius,
                         DisplayColor color,
                         proportion_t alpha) {
    const displacement_t to_cam = camera - center;
    if (to_cam.magnitude () >= .01f * u::m)
      emit_disc (dl, direction_of (to_cam), center, radius, color, alpha);
  }

  struct RibbonEnd {
    position_t at;
    meters_t radius;
    DisplayColor colour;
    proportion_t opacity;
  };

  // A short streak follows the line between two moving particles.
  // Sample the diameter of the soft disc across its width. End-on, pick
  // a stable transverse axis even for a vertical stream.
  inline void emit_ribbon (render::DrawList& dl,
                           position_t camera,
                           const RibbonEnd& a,
                           const RibbonEnd& b) {
    const displacement_t segment = b.at - a.at;
    if (segment.magnitude () < .005f * u::m)
      return;
    const auto mid = a.at + as_move (.5f * segment);
    const auto& v = displacement_value (segment);
    auto side = cross (v, displacement_value (camera - mid));
    if (length2 (side) < 1e-6f)
      side = cross (v, Vec3 (0, 1, 0));
    if (length2 (side) < 1e-6f)
      side = cross (v, Vec3 (1, 0, 0));
    const direction_t across = unit_direction (normalized (side));
    const auto da = as_move (along (across, a.radius));
    const auto db = as_move (along (across, b.radius));
    dl.color (a.colour, a.opacity);
    dl.uv (0, .5f);
    dl.vertex (a.at - da);
    dl.uv (1, .5f);
    dl.vertex (a.at + da);
    dl.color (b.colour, b.opacity);
    dl.uv (1, .5f);
    dl.vertex (b.at + db);
    dl.uv (0, .5f);
    dl.vertex (b.at - db);
  }
}
