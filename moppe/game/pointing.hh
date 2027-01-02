#ifndef MOPPE_GAME_POINTING_HH
#define MOPPE_GAME_POINTING_HH

#include <moppe/game/frame_view.hh>
#include <moppe/render/renderer.hh>

#include <cmath>
#include <optional>
#include <utility>

namespace moppe::game {
  struct WorldGround;
  struct HammockTree;
  struct Doing;
  struct AvatarCustomization;
  struct PointPlay;
}

namespace moppe::game::pointing_detail {
  struct Travel {
    Travel (Doing mode, const AvatarCustomization& avatar);
    scale_factor_t size;
    meters_t radius, horizon, ray_limit, spacing;
    void detour (PointPlay& play,
                 position_t start,
                 position_t end,
                 position_t next,
                 meters_t reach,
                 bool guiding) const;
  };

  meters_t gap (position_t a, position_t b);
  position_t offset (position_t a, displacement_t d);
  bool clear (const WorldGround&,
              position_t a,
              position_t b,
              meters_t radius,
              grade_t limit = .77f * grade[one],
              scale_factor_t size = 1.f * scale_factor[one]);

  // The unjittered projection shared by picking, HUD strokes and the
  // scripted pointer. Layout and hits are in logical display points.
  struct Lens {
    const FrameCamera& camera;
    points_t cx, cy, focal;
    direction_t right, up, ahead;
    Lens (const FrameCamera& c, render::Renderer& r)
        : camera (c), cx (.5f * r.width_pts () * u::pt),
          cy (.5f * r.height_pts () * u::pt),
          focal (cy /
                 std::tan (.5f * c.field_of_view.numerical_value_in (u::rad))),
          right (unit_direction (
            Vec3 (c.view.at (0, 0), c.view.at (1, 0), c.view.at (2, 0)))),
          up (unit_direction (
            Vec3 (c.view.at (0, 1), c.view.at (1, 1), c.view.at (2, 1)))),
          ahead (c.frame_forward) {}

    direction_t ray (points_t x, points_t y) const {
      return unit_direction (
        normalized (direction_value (ahead) +
                    direction_value (right) * scalar_value ((x - cx) / focal) +
                    direction_value (up) * scalar_value ((cy - y) / focal)));
    }
    std::optional<std::pair<points_t, points_t>> project (position_t at) const {
      const auto d = position_value (at) - position_value (camera.position);
      const auto z = dot (d, direction_value (ahead));
      if (z <= .1f)
        return {};
      return std::pair { cx + focal * (dot (d, direction_value (right)) / z),
                         cy - focal * (dot (d, direction_value (up)) / z) };
    }
  };

  // Both the painted preview and the second click hit the marked trunk.
  int pointed_partner (const Lens& lens,
                       points_t x,
                       points_t y,
                       const HammockTree& tree);
}

#endif
