#pragma once

#include <moppe/shared/sand_play_detail.hh>

namespace moppe::game::sand::detail {
  // A linkage point in the vertical plane of the arm. Positive x is
  // forward, turning positive curls a point above the pivot backwards.
  struct Link {
    meters_t x, y;
    Link rotated (radians_t angle) const {
      const auto c = libm::cos (angle), s = libm::sin (angle);
      return { x * c - y * s, x * s + y * c };
    }
    Link operator+ (Link q) const {
      return { x + q.x, y + q.y };
    }
    Link operator- (Link q) const {
      return { x - q.x, y - q.y };
    }
    Link operator* (scale_factor_t s) const {
      return { x * s.numerical_value_in (one), y * s.numerical_value_in (one) };
    }
  };

  struct Mechanism {
    Link pin, elbow, nose, rocker, bearing;
    Link handle[2], grip[2];
    radians_t curl;
    Link bucket (Link profile) const {
      return nose + (profile - Link { .786f * m, .129f * m }).rotated (curl);
    }
    Link teeth () const {
      return bucket ({ .738f * m, .015f * m });
    }
  };

  inline const auto axle = plan_position (-.617f, -.161f);
  constexpr auto saddle = .278f * m;
  constexpr auto left = -.72f * u::rad;
  constexpr auto right = 1.27f * u::rad;
  constexpr auto reach = .755f * m;
  constexpr auto catch_radius = .70f * m;
  constexpr auto journey = 1.6f * u::s;
  inline plan_position_t tower (int i) {
    return plan_position (.59f, (i - 1) * .245f);
  }

  // The natural version adds a narrow skirt beyond the working columns.
  constexpr int apron = 10;
  constexpr int width = columns + 2 * apron, height_rows = rows + 2 * apron;
  inline std::size_t sample (int i, int j) {
    return static_cast<std::size_t> ((j + apron) * width + i + apron);
  }
  inline meters_t floor (const SandPlay& play, std::size_t k) {
    if (!play.natural || play.turf.empty ())
      return base;
    return play.turf[sample (k % columns, k / columns)] + .002f * m;
  }
  struct SandSkin {
    meters_t height;
    proportion_t fade;
  };
  SandSkin patch (int i, int j);
  meters_t spindle (const SandPlay&);
  AvatarSkeleton catcher (const SandPlay&, const KalnaSite&, RigaFrame&);
  Mechanism mechanism (radians_t boom, radians_t curl);
  std::array<position_t, 4> targets (const SandPlay&, const KalnaSite&);
  plan_position_t swing (radians_t angle, meters_t radius);
  inline bool lined_up (const SandPlay& p) {
    return length (p.bucket.at - swing (p.digger.bearing, catch_radius)) <
           opening;
  }
  cubic_meters_t brush (SandPlay&, plan_position_t, cubic_meters_t, bool dig);
  void digger_step (SandPlay&, seconds_t);
  void steer (SandPlay&, points_t x, points_t y, points_t w, points_t h);
  void trigger (SandPlay&, bool primary, bool down);
  void wheel (SandPlay&, WheelTravel ticks);
  std::string_view digger_hint (const SandPlay&);
  void ground_patch (render::DrawList&, const SandPlay&, bool close);
  void draw_digger (render::DrawList&,
                    const SandPlay&,
                    bool casting,
                    render::Renderer*);
}
