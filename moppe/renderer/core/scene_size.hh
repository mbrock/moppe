#pragma once

#include <moppe/render/display_scale.hh>
#include <moppe/render/dynamic_resolution.hh>
#include <moppe/renderer/core/resources.hh>

namespace moppe::nhal::core {
  using render::DisplayScale;

  // The full scene allocation and the active rectangle inside it. Only the
  // latter follows GPU load, so a change of step never reallocates targets.
  struct SceneSize {
    std::uint32_t cap_width, cap_height, width, height;
    bool denoise = false;
  };

  inline scale_factor_t scene_scale (const render::FrameParams& params,
                                     render::Viewport view,
                                     DisplayScale display) {
    constexpr auto unit = scale_factor[one];
    const scale_factor_t point_relative =
      (1.f / std::max (1.f, display.numerical_value_in (u::px / u::pt))) * unit;
    const double pixels = double (view.width) * view.height;
    const scale_factor_t affordable =
      params.scene_megapixel_budget > 0 && pixels > 0
        ? float (std::sqrt (params.scene_megapixel_budget * 1.e6 / pixels)) *
            unit
        : 1.f * unit;
    const scale_factor_t scale =
      params.render_scale_override > 0.f * unit
        ? params.render_scale_override
        : params.scene_scale *
            std::min (point_relative, affordable).numerical_value_in (one);
    return isfinite (scale) ? std::clamp (scale, .25f * unit, 1.f * unit)
                            : 1.f * unit;
  }

  inline void hold_frame_rate (render::DynamicResolution& dynamic,
                               Device& device,
                               frequency_t target,
                               proportion_t minimum_share) {
    if (!isfinite (target) || target <= 0.f * u::Hz) {
      dynamic = {};
      return;
    }
    quantity<si::milli<si::second>, double> elapsed {};
    for (const PassTiming& pass : device.pass_timings ())
      elapsed += pass.milliseconds * si::milli<si::second>;
    const seconds_t refresh =
      seconds (float (device.next_frame_timing ().refresh_seconds));
    const seconds_t period = 1.f / target;
    // Round the accumulated milliseconds to float before converting to seconds.
    const seconds_t gpu = seconds (
      float (elapsed.numerical_value_in (si::milli<si::second>)) * .001f);
    dynamic.observe (gpu,
                     isfinite (refresh) ? std::max (period, refresh) : period,
                     minimum_share);
  }

  inline SceneSize scene_size (render::DynamicResolution& dynamic,
                               Device& device,
                               const render::FrameParams& params,
                               render::Viewport view,
                               DisplayScale display,
                               bool temporal,
                               bool denoise = false) {
    const scale_factor_t scale = scene_scale (params, view, display);
    const auto capacity = [scale] (std::uint32_t output) {
      const pixels_t extent =
        float (output) * u::px * scale.numerical_value_in (one);
      return std::max (1u, std::uint32_t (std::lround (pixels_value (extent))));
    };
    const auto cap_width = capacity (view.width);
    const auto cap_height = capacity (view.height);
    // A denoising scaler needs the full input allocation. Changing
    // dimensions per step would rebuild it and discard its history.
    // Stay adaptive when the actual scale exceeds the effect's limits.
    const TemporalSize size { cap_width, cap_height, view.width, view.height };
    if (denoise && device.supports_temporal_denoise (size))
      return { cap_width, cap_height, cap_width, cap_height, true };
    std::uint32_t min_width = 1, min_height = 1;
    proportion_t minimum_share = float (render::DynamicResolution::fewest) /
                                 float (render::DynamicResolution::steps) *
                                 proportion[one];
    minimum_share = std::max (minimum_share, params.minimum_scene_share);
    if (temporal) {
      // Stay within MetalFX's max scale so the resolve never oscillates
      // between hardware and shader as the dynamic share changes.
      const scale_factor_t limit =
        device.temporal_scale_max () * scale_factor[one];
      if (limit >= 1.f * scale_factor[one] &&
          float (view.width) / cap_width * scale_factor[one] <= limit &&
          float (view.height) / cap_height * scale_factor[one] <= limit) {
        const auto min_even = [limit] (std::uint32_t out, std::uint32_t cap) {
          const auto raw = std::uint32_t (
            std::ceil (double (out) / limit.numerical_value_in (one)));
          return std::clamp (raw < cap ? ((raw + 1u) & ~1u) : cap, 1u, cap);
        };
        min_width = min_even (view.width, cap_width);
        min_height = min_even (view.height, cap_height);
        const proportion_t floor = std::max (float (min_width) / cap_width,
                                             float (min_height) / cap_height) *
                                   proportion[one];
        minimum_share = std::max (minimum_share, floor);
      }
    }
    hold_frame_rate (dynamic, device, params.frame_rate_target, minimum_share);
    const auto active = [share = dynamic.share ()] (std::uint32_t cap,
                                                    std::uint32_t minimum) {
      if (cap < 2u)
        return cap;
      const pixels_t extent =
        float (cap) * u::px * share.numerical_value_in (one);
      const auto rounded = std::uint32_t (std::lround (pixels_value (extent)));
      return rounded >= cap ? cap : std::max ({ minimum, 2u, rounded & ~1u });
    };
    return { cap_width,
             cap_height,
             active (cap_width, min_width),
             active (cap_height, min_height) };
  }
}
