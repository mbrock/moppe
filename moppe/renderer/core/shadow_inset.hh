// Orthographic crop for the fine, camera-local part of the near shadow.
#ifndef MOPPE_RENDERER_CORE_SHADOW_INSET_HH
#define MOPPE_RENDERER_CORE_SHADOW_INSET_HH

#include <moppe/render/renderer.hh>

#include <array>
#include <cmath>
#include <cstdint>

namespace moppe::nhal::core {

  constexpr std::uint32_t shadow_size = 2048;
  constexpr std::uint32_t shadow_inset_width = shadow_size / 2;

  struct ShadowInset {
    Mat4 clip;
    std::array<float, 4> window; // centre and magnification in near UVs
  };

  // Ground-plane bounds of the orthographic light volume relative to
  // its focus. The three rows are perpendicular, so each inverse axis
  // is the row divided by its squared length. The depth range is [0,1].
  struct ShadowSpan {
    meters_t from;
    meters_t to;
  };

  inline ShadowSpan shadow_span (const Mat4& clip, int axis) {
    meters_t centre = 0.0f * u::m;
    meters_t radius = 0.0f * u::m;
    for (int i = 0; i < 3; ++i) {
      const Vec3 row (clip.at (0, i), clip.at (1, i), clip.at (2, i));
      const meters_t along = row[axis] / length2 (row) * u::m;
      centre += ((i == 2 ? 0.5f : 0.0f) - clip.at (3, i)) * along;
      radius += (i == 2 ? 0.5f : 1.0f) * abs (along);
    }
    return { centre - radius, centre + radius };
  }

  // Only cull a caster whose entire light-space silhouette is inside
  // the solid region of the inset (0.82 in sun-cascade-at). Reserve
  // at least two coarse texels for the comparison kernel before the
  // transition starts. Depth is shared by the two projections.
  inline bool inside_shadow_inset (const Mat4& clip,
                                   const position_t& centre,
                                   const displacement_t& half_extent) {
    const Vec3 at = clip.transform_point (position_value (centre));
    const Vec3 extent = displacement_value (half_extent);
    for (int axis : { 0, 1 }) {
      magnitude_t limit = std::abs (at[axis]) * one;
      for (int i = 0; i < 3; ++i)
        limit += std::abs (clip.at (i, axis)) * extent[i] * one;
      if (limit > 0.79f * one)
        return false;
    }
    return true;
  }

  inline ShadowInset shadow_inset (const render::ShadowCascade& near,
                                   position_t camera,
                                   scale_factor_t zoom = 6.f *
                                                         scale_factor[one],
                                   displacement_t offset = {}) {
    // Crop the very same light rays, keeping depth unchanged. Six
    // texels per near texel on both axes makes a 26.7 x 53.3 m window
    // at 26 mm/texel. Moving by whole texels keeps both grids locked.
    const Vec3 eye = near.focus_light_view_proj.transform_point (
      displacement_value (camera - near.focus + offset));
    // At higher magnification step by six fine texels, not a whole
    // coarse texel. Otherwise the transition band can jump past an
    // object in one frame as the camera dollies in.
    const auto snap = [zoom] (magnitude_t x) {
      const pixels_t grid =
        (shadow_size * .5f * zoom.numerical_value_in (one) / 6.f) * u::px;
      const pixels_t at = std::round (pixels_value (x * grid)) * u::px;
      return at / grid;
    };
    const magnitude_t x = snap (eye[0] * one);
    const magnitude_t y = snap (eye[1] * one);
    const scale_factor_t width =
      zoom * float (shadow_size) / float (shadow_inset_width);
    const Vec3 scale (
      width.numerical_value_in (one), zoom.numerical_value_in (one), 1.0f);
    return {
      .clip =
        Mat4::scaling (scale) *
        Mat4::translation (Vec3 (-scalar_value (x), -scalar_value (y), 0)),
      .window = { 0.5f + 0.5f * scalar_value (x),
                  0.5f - 0.5f * scalar_value (y),
                  scale[0],
                  scale[1] },
    };
  }

  // Concentrate the same texel budget on a portrait. Centre the
  // smaller window on the subject in front of the lens so looking
  // across the light still covers both shoulders. Quantize zoom as
  // well as translation to keep the crop registered to the near map.
  inline int shadow_detail_level (const render::FrameParams& frame) {
    const auto focal = std::abs (frame.proj.at (1, 1));
    // With a measured range we can keep a 1.48 m wide window on
    // a face even while the eye moves metres. Choose the grid by
    // lens alone, so pulling back never resamples the silhouette.
    if (frame.subject_distance > meters_t {} && focal >= 4.f)
      return static_cast<int> (
        std::clamp (std::floor (focal * 1.45f), 1.f, 18.f));
    // At 34 degrees a hand can still cover many pixels, and a 26 mm
    // proxy texel stepping across the shirt is conspicuous. Use the
    // posed silhouette from 39 degrees down, keeping wide views cheap.
    return static_cast<int> (std::clamp (std::floor (focal * .72f), 1.f, 6.f));
  }

  // At small scene sizes distant crowns cover a few pixels. Give
  // those receivers to the existing far cascade. Crop the near map to
  // half its width, centred halfway between the eye and the usual lead.
  // Align to whole shadow texels to keep the grid stationary in motion.
  // The depth projection (and its radius) stay shared with the inset.
  inline render::ShadowCascade crop_near_shadow (render::ShadowCascade near,
                                                 position_t camera) {
    const auto eye = near.focus_light_view_proj.transform_point (
      displacement_value (camera - near.focus));
    const auto shift = [] (float v) {
      constexpr float grid = .5f * shadow_size;
      return -std::round (v * grid) / grid;
    };
    const auto crop =
      Mat4::translation (Vec3 (shift (eye[0]), shift (eye[1]), 0)) *
      Mat4::scaling (Vec3 (2, 2, 1));
    near.focus_light_view_proj = crop * near.focus_light_view_proj;
    near.light_view_proj = crop * near.light_view_proj;
    return near;
  }

  // The lens can follow a face past the normal six-metre limit.
  // Keep the posed caster centred on that subject during a dolly,
  // without admitting distant actors elsewhere in the frame.
  inline bool fine_shadow_caster (const render::FrameParams& frame,
                                  position_t centre) {
    if (shadow_detail_level (frame) == 1)
      return false;
    const displacement_t delta = centre - frame.camera_pos - frame.eye_residual;
    if (frame.subject_distance > meters_t {})
      return (delta - along (frame.cam_forward, frame.subject_distance))
               .magnitude () <= 2.5f * u::m;
    return delta.magnitude () <= 6.f * u::m;
  }

  inline ShadowInset portrait_inset (const render::ShadowCascade& near,
                                     const render::FrameParams& frame) {
    const auto level = shadow_detail_level (frame);
    // Keep the aim in eye-relative metres. Rounding the sum back to
    // an absolute position can move the crop by several fine texels.
    auto offset = frame.eye_residual;
    if (level > 1) {
      const auto range = frame.subject_distance > meters_t {}
                           ? frame.subject_distance
                           : 2.5f * u::m;
      offset += along (frame.cam_forward, range);
    }
    return shadow_inset (
      near, frame.camera_pos, 6.f * level * scale_factor[one], offset);
  }
}

#endif
