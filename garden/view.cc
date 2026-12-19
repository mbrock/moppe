#include "view.hh"

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  direction_t Frame::ray (points_t x, points_t y) const {
    return unit_direction (normalized (forward * points_value (focal) +
                                       right * points_value (x - .5f * width) +
                                       up * points_value (.5f * height - y)));
  }

  std::optional<Vec2> Frame::screen (position_t point) const {
    const auto offset = position_value (point) - position_value (eye);
    const auto depth = dot (forward, offset);
    if (depth < .15f)
      return {};
    return Vec2 (
      points_value (width * .5f + focal * dot (offset, right) / depth),
      points_value (height * .5f - focal * dot (offset, up) / depth));
  }

  render::FrameParams Frame::params (const game::SkyReading& sky,
                                     seconds_t time) const {
    render::FrameParams fp {};
    auto origin = position_value (eye);
    fp.view = Mat4::look_at (origin, origin + forward * 32.f, up);
    fp.proj = Mat4::perspective_reversed (
      2.f * std::atan (scalar_value (.5f * height / focal)) * u::rad,
      scalar_value (width / height),
      render::camera_near_m,
      render::camera_far_m);
    fp.camera_pos = eye;
    fp.cam_forward = unit_direction (forward);
    fp.cam_up = unit_direction (up);
    fp.cam_right = unit_direction (right);
    fp.elapsed = time;
    fp.clear_color = sky.horizon;
    fp.fog_scale = .00086f / u::m;
    fp.sun_dir = sky.light;
    fp.sky_sun_dir = sky.sun;
    fp.sky_moon_dir = sky.moon;
    fp.sky_pole = sky.pole;
    fp.sky_turn = sky.turn;
    fp.moonlight = sky.moonlight;
    fp.sun_diffuse = sky.light_diffuse;
    fp.sun_specular = sky.light_specular;
    // Warm indirect light reflected by the street and neighbouring masonry.
    // Keep twilight and night, and the direct-light study, independent.
    const auto bounce =
      std::clamp ((direction_value (sky.sun)[1] + .025f) / .42f, 0.f, 1.f);
    fp.ambient = mix_display (
      sky.ambient, { .53f, .55f, .59f }, bounce * blend_weight[one]);
    fp.cloud_cover = .08f * proportion[one];
    fp.lens_flare = false;
    fp.bloom = false;
    fp.auto_exposure = false;
    fp.exposure_bias = 1.06f * scale_factor[one];
    return fp;
  }

  void View::go (const Survey& site, Mode next) {
    mode = next;
    if (layer == Layer::aerial || layer == Layer::drone)
      layer = Layer::terrain;
    heading = 0.f * u::deg;
    pitch = -90.f * u::deg;
    target = plan_position (6.6f, -.3f);
    distance = 276.f * u::m;
    switch (next) {
    case Mode::garden:
      target = site.spawn ();
      distance = 7.4f * u::m;
      heading = -6.f * u::deg;
      pitch = -27.f * u::deg;
      break;
    case Mode::plan: {
      // Frame the entire cadastral outline between the controls. Keep the
      // street gate clear of the taller date and time strip at the bottom.
      if (site.parcel.empty ())
        break;
      const auto outline = site.parcel.bounds ();
      const auto span = std::max (outline.width (), outline.depth ());
      target = outline.centre () + plan_displacement ({}, span * .039f);
      distance = span / (.655f * 2.f *
                         std::tan (radians_in (radians_t (10.f * u::deg))));
      break;
    }
    case Mode::orbit:
      orbit_height = .45f * u::m;
      distance = 85.f * u::m;
      heading = -24.f * u::deg;
      pitch = -44.f * u::deg;
      target = plan_position (4.8f, 4.f);
      break;
    case Mode::walk:
      target =
        site.parcel.gate () + plan_displacement (.12f * u::m, -2.05f * u::m);
      heading = 3.f * u::deg;
      pitch = -5.f * u::deg;
      break;
    case Mode::district:
      if (layer == Layer::routes)
        layer = Layer::terrain;
      target = plan_position (28.f, -16.f);
      distance = 355.f * u::m;
      heading = -11.f * u::deg;
      pitch = -58.f * u::deg;
      break;
    case Mode::scan:
      target = site.scan_focus;
      distance = 13.f * u::m;
      pitch = -42.f * u::deg;
      heading = -39.f * u::deg;
      layer = Layer::terrain;
      break;
    }
    if (!site.local_plot ())
      return;
    if (on_foot ()) {
      if (mode == Mode::garden)
        pitch = -16.f * u::deg;
      target = site.spawn ();
      auto aim = site.parcel.bounds ().centre () - target;
      if (length (aim) < .1f * u::m)
        aim = target - site.parcel.gate ();
      heading = degrees_t (
        std::atan2 (meters_value (x_of (aim)), -meters_value (z_of (aim))) *
        u::rad);
    } else if (mode == Mode::orbit || mode == Mode::district) {
      auto outline = site.parcel.bounds ();
      target = outline.centre ();
      distance = std::max (outline.width (), outline.depth ()) *
                 (mode == Mode::orbit ? 1.48f : 2.3f);
    }
  }

  void View::date (Date value) {
    day = value;
    visibility.foliage = summer_foliage (value);
  }

  Frame View::frame (const Survey& s, int w, int h) const {
    const auto yaw = radians_in (radians_t (heading));
    const auto tilt = radians_in (radians_t (pitch));
    const float sn = std::sin (yaw), cs = std::cos (yaw);
    const auto flat = Vec3 (sn, 0, -cs), right = Vec3 (cs, 0, sn);
    const auto dir =
      normalized (flat * std::cos (tilt) + Vec3 (0, std::sin (tilt), 0));
    const auto up = cross (right, dir);
    const bool walk = mode == Mode::walk;
    const bool garden = mode == Mode::garden;
    const auto fov = (mode == Mode::plan ? 20.f
                      : walk             ? 69.f
                      : garden           ? 52.f
                                         : 49.f) *
                     u::deg;
    const auto height = mode == Mode::orbit ? orbit_height
                                            : (walk     ? 1.62f
                                               : garden ? 1.1f
                                                        : .45f) *
                                                u::m;
    auto focus = s.on_ground (target, height);
    if (garden)
      focus = moved (focus, along (unit_direction (flat), distance * .185f));
    const auto eye =
      walk ? focus : moved (focus, along (unit_direction (-dir), distance));
    return { eye,
             focus,
             dir,
             right,
             up,
             display_points (w),
             display_points (h),
             .5f * display_points (h) /
               std::tan (radians_in (radians_t (fov)) * .5f) };
  }

  void View::look (float dx, float dy) {
    if (mode == Mode::plan)
      return;
    heading += dx * .23f * u::deg;
    const bool walk = mode == Mode::walk;
    pitch = std::clamp (pitch + dy * (walk ? -.19f : .19f) * u::deg,
                        -89.5f * u::deg,
                        (walk ? 83.f : -4.f) * u::deg);
  }

  void View::pan (const Survey& site, meters_t right, meters_t ahead) {
    const auto angle = radians_in (radians_t (heading));
    const float c = std::cos (angle), s = std::sin (angle);
    auto step =
      plan_displacement (right * c + ahead * s, right * s - ahead * c);
    auto candidate = target + step;
    if (!on_foot () && site.ground.back ().sample (candidate)) {
      target = candidate;
    }
  }

  void View::lift (meters_t change) {
    if (mode == Mode::orbit)
      orbit_height =
        std::clamp (orbit_height + change, meters_t {}, max_height);
  }

  void View::zoom (scale_factor_t factor) {
    if (mode != Mode::walk) {
      distance = std::clamp (distance * factor.numerical_value_in (one),
                             (mode == Mode::plan     ? 4.5f
                              : mode == Mode::garden ? 2.5f
                              : mode == Mode::orbit  ? .48f
                                                     : 1.4f) *
                               u::m,
                             (mode == Mode::district ? 4700.f
                              : mode == Mode::garden ? 34.f
                                                     : 1400.f) *
                               u::m);
    }
  }
}
