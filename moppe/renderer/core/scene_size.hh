#pragma once

#include <moppe/render/display_scale.hh>
#include <moppe/render/dynamic_resolution.hh>
#include <moppe/renderer/core/resources.hh>

namespace moppe::nhal::core {
  using render::DisplayScale;

  enum class ResolveMode { automatic, shader, hardware };

  // Ordinary desktop play alone combines an absolute render scale
  // with a live target. Explicit presets use a point-relative scale.
  // An explicit render scale or a capture sets the target to zero.
  inline bool automatic_play (const render::FrameParams& params,
                              ResolveMode resolve) {
    return resolve == ResolveMode::automatic &&
           params.frame_rate_target == 60.f * u::Hz &&
           params.render_scale_override > scale_factor_t {};
  }

  // Resizing the drawable retires its device scaler. Building a new
  // one in the middle of play can block the render thread for 130 ms.
  // Keep the portable resolve until the native drawable is restored.
  inline bool device_resolve (ResolveMode mode, scale_factor_t native_ratio) {
    return mode == ResolveMode::hardware ||
           (mode == ResolveMode::automatic &&
            native_ratio <= 1.f * scale_factor[one]);
  }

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
                               proportion_t minimum_share,
                               ResolveMode resolve,
                               bool adaptive) {
    if (!isfinite (target) || target <= 0.f * u::Hz) {
      dynamic = {};
      return;
    }
    static constexpr auto ms = si::milli<si::second>;
    quantity<ms, double> elapsed {}, scaler {};
    for (const PassTiming& pass : device.pass_timings ()) {
      const auto duration = pass.milliseconds * ms;
      elapsed += duration;
      if (resolve == ResolveMode::automatic && pass.temporal_scale)
        scaler += duration;
    }
    const seconds_t refresh =
      seconds (float (device.next_frame_timing ().refresh_seconds));
    const seconds_t period = 1.f / target;
    // Round the accumulated milliseconds to float before converting to seconds.
    const auto to_seconds = [] (quantity<ms, double> t) {
      return seconds (float (t.numerical_value_in (ms)) * .001f);
    };
    dynamic.observe (to_seconds (elapsed),
                     isfinite (refresh) ? std::max (period, refresh) : period,
                     minimum_share,
                     to_seconds (scaler),
                     adaptive && refresh <= period * 1.01f);
  }

  inline TemporalSize scene_capacity (const render::FrameParams& params,
                                      render::Viewport view,
                                      DisplayScale display,
                                      scale_factor_t native_ratio) {
    // Lowering the drawable budget should not lower the ceiling on the
    // 3D scene a second time. Spend any headroom up to the new output.
    const auto scale = std::min (1.f * scale_factor[one],
                                 scene_scale (params, view, display) *
                                   native_ratio.numerical_value_in (one));
    const auto capacity = [scale] (std::uint32_t output) {
      const pixels_t extent =
        float (output) * u::px * scale.numerical_value_in (one);
      return std::max (1u, std::uint32_t (std::lround (pixels_value (extent))));
    };
    const auto cap_width = capacity (view.width);
    const auto cap_height = capacity (view.height);
    return { cap_width, cap_height, view.width, view.height };
  }

  inline SceneSize scene_size (render::DynamicResolution& dynamic,
                               Device& device,
                               const render::FrameParams& params,
                               render::Viewport view,
                               DisplayScale display,
                               ResolveMode resolve,
                               bool denoise,
                               scale_factor_t native_ratio) {
    const auto size = scene_capacity (params, view, display, native_ratio);
    const auto cap_width = size.input_width;
    const auto cap_height = size.input_height;
    // A denoising scaler needs the full input allocation. Changing
    // dimensions per step would rebuild it and discard its history.
    // Stay adaptive when the actual scale exceeds the effect's limits.
    if (denoise && device.supports_temporal_denoise (size))
      return { cap_width, cap_height, cap_width, cap_height, true };
    std::uint32_t min_width = 1, min_height = 1;
    proportion_t minimum_share = float (render::DynamicResolution::fewest) /
                                 float (render::DynamicResolution::steps) *
                                 proportion[one];
    minimum_share = std::max (minimum_share, params.minimum_scene_share);
    const bool adaptive = automatic_play (params, resolve);
    if (adaptive) {
      // Preserve enough input detail for the portable resolve when
      // the drawable shrinks. One step on a 1080p scene gives 472p.
      const pixels_t floor = 450.f * u::px;
      const auto share = pixels_value (floor) / float (cap_height);
      minimum_share =
        std::max (minimum_share, std::min (1.f, share) * proportion[one]);
    }
    if (device_resolve (resolve, native_ratio)) {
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
    hold_frame_rate (dynamic,
                     device,
                     params.frame_rate_target,
                     minimum_share,
                     resolve,
                     adaptive);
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
