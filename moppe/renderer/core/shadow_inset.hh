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
                                   position_t camera) {
    // Crop the very same light rays, keeping depth unchanged. Six
    // texels per near texel on both axes makes a 26.7 x 53.3 m window
    // at 26 mm/texel. Moving by whole texels keeps both grids locked.
    const Vec3 eye = near.focus_light_view_proj.transform_point (
      displacement_value (camera - near.focus));
    const auto snap = [] (magnitude_t x) {
      constexpr pixels_t grid = (shadow_size * 0.5f) * u::px;
      const pixels_t at = std::round (pixels_value (x * grid)) * u::px;
      return at / grid;
    };
    const magnitude_t x = snap (eye[0] * one);
    const magnitude_t y = snap (eye[1] * one);
    constexpr scale_factor_t zoom = 6.0f * scale_factor[one];
    constexpr scale_factor_t width =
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
}

#endif
