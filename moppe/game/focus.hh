#ifndef MOPPE_GAME_FOCUS_HH
#define MOPPE_GAME_FOCUS_HH

#include <moppe/game/frame_view.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  struct CloseUp {
    FrameCameraReading camera;
    FrameDepthOfField lens;
  };

  // Rotate about the optical centre and change focal length. Never pull
  // the camera through a wall to get a closer look. Solve yaw and pitch
  // for an off-axis subject so that the dial has a place beside it (or
  // above it on a tall display). Keep the horizon level throughout.
  inline CloseUp close_up (FrameCameraReading camera,
                           position_t subject,
                           aspect_ratio_t aspect,
                           scale_factor_t magnification,
                           proportion_t amount) {
    const auto t = amount.numerical_value_in (one);
    const auto delta =
      position_value (subject) - position_value (camera.position);
    const auto range = length (delta);
    if (t <= 0.f || range < .25f)
      return { camera, {} };
    const auto ray = delta / range;
    const auto h = std::hypot (ray[0], ray[2]);
    const auto ratio = aspect.numerical_value_in (one);
    const auto zoom = magnification.numerical_value_in (one);
    const auto half = camera.field_of_view.numerical_value_in (u::rad) * .5f;
    const auto scale = std::tan (half) / zoom;
    const auto x = ratio < 1.f ? 0.f : -.334f * std::min (ratio, 2.4f) * scale;
    const auto y = ratio < 1.f ? -.345f * scale : .052f * scale;
    const auto n = std::sqrt (1.f + x * x + y * y);
    const auto turn =
      libm::asin (std::clamp (-x / (std::max (h, .001f) * n), -.95f, .95f));
    const auto pitch =
      libm::atan2 (ray[1], h * libm::cos (turn)) - libm::atan2 (y, 1.f);
    const direction_t vertical = unit_direction (Vec3 (0, 1, 0));
    const auto& up = direction_value (vertical);
    const auto level = h > .01f
                         ? Vec3 (ray[0], 0.f, ray[2]) / h
                         : normalized (cross (up,
                                              Vec3 (camera.view.at (0, 0),
                                                    camera.view.at (1, 0),
                                                    camera.view.at (2, 0))));
    const auto bearing =
      level * libm::cos (turn) + cross (level, up) * libm::sin (turn);
    const auto aim =
      bearing * std::max (.016f, libm::cos (pitch)) + up * libm::sin (pitch);
    const auto f =
      normalized (direction_value (camera.forward) * (1.f - t) + aim * t);
    camera.forward = unit_direction (f);
    const auto& eye = position_value (camera.position);
    camera.view = Mat4::look_at (eye, eye + f * 64.f, up);
    const auto focal = 1.f + (zoom - 1.f) * t;
    camera.field_of_view =
      (2.f * std::atan (std::tan (half) / focal) * u::rad).in (u::deg);
    return { camera,
             { .focus_distance = std::max (.35f, dot (delta, f)) * u::m,
               .max_blur = (5.8f * t) * u::pt,
               .near_strength = .69f * amount,
               .far_strength = .88f * amount } };
  }
}

#endif
