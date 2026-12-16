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

  // A near object can be visible on either side of the pack and
  // hidden right at the focus mark. Only move for an actual overlap.
  // Choose the side once, to avoid hunting as the hiker breathes.
  template <class Clear>
  displacement_t see_past_walker (position_t eye,
                                  position_t target,
                                  position_t feet,
                                  Clear clear) {
    const auto offset = target - eye;
    const auto span = length (plan (target) - plan (eye));
    if (span < 1.f * u::m || length (plan (target) - plan (feet)) > 2.7f * u::m)
      return {};
    const auto towards =
      direction_of (at_height (plan (target), y_of (eye)) - eye);
    const auto right = quantity_cast<direction> (
      cross (towards, unit_direction (Vec3 (0, 1, 0))));
    const auto along_ray = dot (feet - eye, towards);
    if (along_ray < meters_t {} || along_ray > span ||
        abs (dot (feet - eye, right)) >= .62f * u::m)
      return {};
    const auto elevation =
      y_of (eye) + (y_of (target) - y_of (eye)) *
                     (along_ray / span).numerical_value_in (one);
    if (elevation > y_of (feet) + 1.94f * u::m ||
        elevation < y_of (feet) - .08f * u::m)
      return {};
    const auto reach = std::min (span, 7.6f * u::m);
    const auto forward = offset * scalar_value (.32f * reach / span);
    for (auto side : { 1.f, -1.f, .58f, -.58f }) {
      const auto delta = forward + along (right, (.52f * side) * reach);
      const auto at = eye + quantity_cast<isq::position_vector> (delta);
      if (clear (eye, at) && clear (at, target))
        return delta;
    }
    return {};
  }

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
    const auto delta = position_value (subject) -
                       position_value (camera.position) -
                       displacement_value (camera.eye_residual);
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
    camera.view = Mat4::look_at (Vec3 (), f, up) * Mat4::translation (-eye);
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
