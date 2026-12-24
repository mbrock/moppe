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

  attenuation_t View::haze (const Survey& site) const {
    if (mode == Mode::plan || mode == Mode::scan)
      return {};
    if (mode == Mode::district)
      return .00018f / u::m;
    attenuation_t density = .00086f / u::m;
    if (!site.ground.empty ()) {
      // At distance * scale = 1.75 the renderer has blended fully into
      // the sky. Use the nearest edge of the outer survey to keep a long
      // view across open fields without exposing the end of the ground.
      const auto& g = site.ground.back ();
      const auto centre = site.parcel.bounds ().centre ();
      const auto a = centre - g.first;
      const auto b = g.point (g.width - 1, g.height - 1) - centre;
      const auto reach = std::min ({ x_of (a), z_of (a), x_of (b), z_of (b) });
      if (reach > meters_t {})
        density = std::min<attenuation_t> (density, 1.75f / reach);
    }
    if (mode == Mode::orbit && !site.source.kalna && distance > meters_t {})
      density = std::min<attenuation_t> (density, .085f / distance);
    return density;
  }

  render::FrameParams Frame::params (const game::SkyReading& sky,
                                     seconds_t time,
                                     attenuation_t haze) const {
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
    fp.fog_scale = haze;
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

  scale_factor_t panel_scale (points_t width, points_t height) {
    return std::min ({ 1.15f,
                       points_value (width) / 1140.f,
                       points_value (height) / 704.f }) *
           scale_factor[one];
  }

  void View::follow (const Survey& site) {
    distance = 7.4f * u::m;
    pitch = (mode == Mode::walk   ? -5.f
             : !site.source.kalna ? -12.f
                                  : -27.f) *
            u::deg;
  }

  void View::go (const Survey& site, Mode next, int w, int h) {
    mode = next;
    whole_plot =
      mode == Mode::plan || (mode == Mode::orbit && !site.source.kalna);
    if (layer == Layer::aerial || layer == Layer::drone)
      layer = Layer::terrain;
    heading = 0.f * u::deg;
    pitch = -90.f * u::deg;
    target = plan_position (6.6f, -.3f);
    distance = 276.f * u::m;
    switch (next) {
    case Mode::garden:
      target = site.spawn ();
      follow (site);
      heading = -6.f * u::deg;
      break;
    case Mode::plan:
      break;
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
      follow (site);
      break;
    case Mode::district:
      if (routes ())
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
    if (whole_plot)
      return fit (site, w, h);
    if (on_foot () && site.arrival) {
      target = site.spawn ();
      heading = site.arrival->heading;
      if (mode == Mode::garden) {
        pitch = site.arrival->pitch;
        distance = site.arrival->distance;
      }
      return;
    }
    if (site.source.kalna)
      return;
    if (on_foot ()) {
      target = site.spawn ();
      // Enter along the approach from the gate. The bounding-box centre
      // need not lie on the property (for instance on an L-shaped lot).
      auto aim = target - site.parcel.gate ();
      if (length (aim) < .1f * u::m)
        aim = site.parcel.bounds ().centre () - target;
      heading = degrees_t (
        std::atan2 (meters_value (x_of (aim)), -meters_value (z_of (aim))) *
        u::rad);
    } else if (mode == Mode::district) {
      auto outline = site.parcel.bounds ();
      target = outline.centre ();
      distance = std::max (outline.width (), outline.depth ()) * 2.3f;
    }
  }

  void View::fit (const Survey& site, int w, int h) {
    if (!whole_plot || site.parcel.empty () || w <= 0 || h <= 0)
      return;
    const auto box = site.parcel.bounds ();
    target = box.centre ();
    // Keep the near corners above the time strip. In an oblique view
    // these are much nearer to the eye than the far side of the plot.
    if (mode == Mode::plan)
      target += plan_displacement ({}, box.depth () * .039f);
    else {
      const auto shift = std::max (box.width (), box.depth ()) * .13f;
      target -= plan (along (spatial::bearing (heading), shift));
    }
    // A survey can end only a metre beyond a long, narrow plot.
    target = site.ground.back ().limit (target);
    const auto f = frame (site, w, h);
    const auto scale = panel_scale (f.width, f.height).numerical_value_in (one);
    const auto side =
      sun_card ? .45f * f.width : .5f * f.width - 279.f * u::pt * scale;
    const auto top = .5f * f.height - 98.f * u::pt * scale;
    const auto bottom = .5f * f.height - 141.f * u::pt * scale;
    // Solve the perspective projection inequalities for the boom length
    // with the same basis and focal length that draw and pick the land.
    distance = 4.5f * u::m;
    auto include = [&] (position_t p) {
      auto offset = displacement_value (p - f.focus);
      const auto x = dot (offset, f.right);
      const auto y = dot (offset, f.up);
      const auto z = dot (offset, f.forward);
      auto ratio = std::max (std::abs (x) * scalar_value (f.focal / side),
                             std::abs (y) *
                               scalar_value (f.focal / (y < 0 ? bottom : top)));
      distance = std::max (distance, (ratio - z) * u::m);
    };
    for (auto v : site.parcel.corners ())
      include (site.on_ground (v));
    for (const auto& b : site.buildings) {
      if (!site.parcel.contains (plan (b.frame.at)))
        continue;
      for (int i : { -1, 1 })
        for (int j : { -1, 0, 1 })
          include (b.frame.world (displacement (
            i * b.width / 2, j ? b.eaves : b.eaves + b.rise, j * b.depth / 2)));
    }
  }

  void View::date (const Survey& site, Date value) {
    day = value;
    visibility.foliage = Season (value, site.latitude).in_leaf ();
  }

  Frame View::frame (const Survey& s, int w, int h) const {
    const direction_t flat = spatial::bearing (heading);
    const auto right = -direction_value (spatial::left_of (flat));
    const auto dir = normalized (direction_value (flat) * moppe::cos (pitch) +
                                 Vec3 (0, moppe::sin (pitch), 0));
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
    auto focus = on_foot ()
                   ? at_height (target, s.walking_level (target) + height)
                   : s.on_ground (target, height);
    if (garden)
      focus = moved (focus, flat, distance * .185f);
    const auto eye =
      walk ? focus : moved (focus, unit_direction (-dir), distance);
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

  void View::look (points_t dx, points_t dy) {
    if (mode == Mode::plan)
      return;
    whole_plot = false;
    heading += points_value (dx) * .23f * u::deg;
    const bool walk = mode == Mode::walk;
    pitch =
      std::clamp (pitch + points_value (dy) * (walk ? -.19f : .19f) * u::deg,
                  -89.5f * u::deg,
                  (walk ? 83.f : -4.f) * u::deg);
  }

  void View::pan (const Survey& site, meters_t right, meters_t ahead) {
    const auto forward = spatial::bearing (heading);
    const auto step =
      plan (along (forward, ahead) - along (spatial::left_of (forward), right));
    auto candidate = target + step;
    if (!on_foot () && site.ground.back ().sample (candidate)) {
      whole_plot = false;
      target = candidate;
    }
  }

  void View::lift (meters_t change) {
    whole_plot = false;
    if (mode == Mode::orbit)
      orbit_height =
        std::clamp (orbit_height + change, meters_t {}, max_height);
  }

  void View::zoom (scale_factor_t factor) {
    if (mode != Mode::walk) {
      whole_plot = false;
      distance =
        std::clamp (distance * factor.numerical_value_in (one),
                    (mode == Mode::plan     ? 4.5f
                     : mode == Mode::garden ? 2.5f
                     : mode == Mode::orbit  ? .48f
                                            : 1.4f) *
                      u::m,
                    (mode == Mode::district || mode == Mode::plan ? 4700.f
                     : mode == Mode::garden                       ? 34.f
                                                                  : 1400.f) *
                      u::m);
    }
  }
}
