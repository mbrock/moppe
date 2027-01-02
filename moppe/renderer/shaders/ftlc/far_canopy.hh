#pragma once

#include "foliage.hh"
#include "plant_light.hh"
#include "terrain_vertex.hh"

struct FarCanopyVertex {
  float4 position;
  float3 entry_pos;
  float entry_lift;
};

// Match the diagonal of the coarser terrain strip, not a bilinear patch.
inline float on_lattice (float a, float b, float c, float d, const float2& f) {
  return f.x + f.y <= 1.0f
           ? a + f.x * (b - a) + f.y * (c - a)
           : d + (1.0f - f.y) * (b - d) + (1.0f - f.x) * (c - d);
}

inline FarCanopyVertex far_canopy_vertex (unsigned index,
                                          unsigned instance,
                                          const Uniform<Frame, 0>& frame,
                                          const Uniform<Terrain, 1>& terrain,
                                          const Uniform<Chunk, 2>& chunk,
                                          Storage<float4, 6> chunk_origins,
                                          const Texture2D<16>& heights,
                                          const Texture2D<20>& fine_heights,
                                          const Texture2D<23>& canopy_species,
                                          const Texture2D<25>& closure,
                                          const Sampler<49>& linear_repeat) {
  unsigned row = unsigned (chunk.value.placement.w);
  float stride = chunk.value.placement.z;
  float4 origin = gpu_load (chunk_origins, instance);
  float2 grid = swizzle (origin, 0, 1) +
                float2 { float (index % row), float (index / row) } * stride;
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float own = stride < 1.0f ? ground_height_between (heights,
                                                     fine_heights,
                                                     grid,
                                                     extent,
                                                     terrain.value.fine_window,
                                                     terrain.value.fine_mask)
                            : height_at (heights, grid, extent);
  float4 scale = terrain.value.scale;
  float2 xz = grid * swizzle (scale, 0, 2) + swizzle (origin, 2, 3);
  float3 eye = rgb (frame.value.camera_position);
  float2 offset = xz - swizzle (eye, 0, 2);
  float4 morph = chunk.value.morph;
  float parent = morph.z;
  float morphing =
    (parent - 0.001f >= stride && morph.y - 0.001f >= morph.x) ? 1.0f : 0.0f;
  float blend = morphing * gpu_smoothstep (
                             morph.x, morph.y, gpu_sqrt (dot (offset, offset)));
  float coarse = own;
  if (blend > 0.0f) {
    float2 cell = gpu_floor (grid / parent) * parent;
    float2 f = gpu_clamp ((grid - cell) / parent, 0.0f, 1.0f);
    coarse =
      on_lattice (height_at (heights, cell, extent),
                  height_at (heights, cell + float2 { parent, 0.0f }, extent),
                  height_at (heights, cell + float2 { 0.0f, parent }, extent),
                  height_at (heights, cell + parent, extent),
                  f);
  }
  float ground_y = placement_mix (own, coarse, blend) * scale.y;

  // Keep peaks on the inner shell. Farther away, lift by mean crown
  // height and taper out where the stand thins.
  float4 fields = terrain.value.fields;
  float2 uv = xz * swizzle (fields, 2, 3);
  float step_m = stride * gpu_max (scale.x, scale.z);
  float texels = step_m * gpu_max (fields.z, fields.w) * 1024.0f;
  float lod = gpu_clamp (
    1.442695f * gpu_log (gpu_max (texels, 1.0f)) + 0.65f, 0.0f, 6.0f);
  float wide = gpu_sample_level (canopy_species, linear_repeat, uv, lod).w;
  float fine = gpu_sample_level (canopy_species, linear_repeat, uv, 0.0f).w;
  float peak = gpu_max (wide, fine) * 48.0f * fields.y;
  float4 stand = gpu_sample_level (closure, linear_repeat, uv, lod);
  float mean = stand.y * 48.0f * fields.y;
  float3 delta = float3 { xz.x, ground_y, xz.y } - eye;
  float distance = gpu_max (gpu_sqrt (dot (delta, delta)), 1.0f);
  float px_m = 2.0f * distance / gpu_max (frame.value.view_right.w, 1.0f);
  float shell = peak + 0.6f * gpu_smoothstep (0.0f, 2.0f, peak);
  float macro = mean * 0.98f * gpu_smoothstep (0.03f, 0.22f, stand.z);
  float lift = placement_mix (shell, macro, gpu_smoothstep (2.1f, 3.0f, px_m));
  float3 world = { xz.x, ground_y + lift, xz.y };
  float4 here = frame.value.view_proj * rgba (world - eye, 1.0f);
  return { forest_clip (here, frame.value.temporal), world, lift };
}

// Suppress each octave as the grove becomes smaller than a pixel.
inline float grove_noise (const float2& xz,
                          float frequency,
                          const float2& offset,
                          float amplitude,
                          float footprint) {
  float resolved = 1.0f - gpu_smoothstep (0.25f, 0.6f, frequency * footprint);
  return (value_noise (xz * frequency + offset) - 0.5f) * amplitude * resolved;
}

inline float3 birch_linear_sample (const float3& green,
                                   float turn,
                                   float reach,
                                   float shade) {
  float ripe = gpu_clamp (turn, 0.0f, 1.0f) * reach;
  float3 leaf =
    mix (green, autumn_leaf (ripe), gpu_clamp (ripe / 0.25f, 0.0f, 1.0f));
  return gpu_pow (leaf * shade, 2.2f);
}

inline float3 needle_color (const float3& base, float shade, float tip) {
  return mix (gpu_pow (base * shade, 2.2f),
              gpu_pow (base * (shade + 0.08f), 2.2f) *
                float3 { 0.96f, 1.12f, 0.86f },
              tip);
}

inline float3 canopy_macro_albedo (const float2& xz,
                                   float moisture,
                                   const float4& species,
                                   float crown,
                                   float ruska,
                                   float px_m) {
  float birch = species.x;
  float pine = species.y;
  float spruce = gpu_clamp (1.0f - (birch + pine), 0.0f, 1.0f);
  float grove = grove_noise (xz, 0.022f, float2 { 7.3f, 19.1f }, 0.68f, px_m) +
                grove_noise (xz, 0.0085f, float2 { 31.4f, 5.7f }, 0.60f, px_m) +
                grove_noise (xz, 0.0038f, float2 { 53.1f, 11.9f }, 0.46f, px_m);
  float swing = grove * 0.78f * birch * (1.0f - birch);
  float b = gpu_clamp (birch + swing, 0.0f, 1.0f);
  float remaining = gpu_max (1.0f - b, 0.0f);
  float evergreen = gpu_max (spruce + pine, 0.001f);
  float p = remaining * (pine / evergreen);
  float s = remaining * (spruce / evergreen);

  // Average autumn colours in linear light to preserve the gold leaves.
  float shade = 0.89f + 0.12f * crown;
  float3 green = { 0.40f, 0.58f + 0.05f * moisture, 0.21f };
  float turn =
    1.15f * species.z + ruska + 0.30f * (crown - 0.42f) + 0.30f * grove - 0.04f;
  float3 leaves = (birch_linear_sample (green, turn - 0.20f, 0.68f, shade) +
                   birch_linear_sample (green, turn, 0.86f, shade) +
                   birch_linear_sample (green, turn + 0.22f, 1.10f, shade)) *
                  0.3333333f;
  float tip = gpu_smoothstep (0.55f, 0.95f, crown) * 0.16f;
  float3 spruce_base = { 0.282f, 0.359f + 0.046f * moisture, 0.212f };
  float3 pine_base = { 0.262f, 0.347f + 0.042f * moisture, 0.186f };
  float3 needles = needle_color (spruce_base, shade, tip) * s +
                   needle_color (pine_base, shade, tip) * p;
  return (needles + leaves * b) * (1.0f + 0.28f * grove);
}

inline GuidedOut far_canopy_surface (const float3& entry_pos,
                                     float entry_lift,
                                     const float2& pixel,
                                     const Uniform<Frame, 0>& frame,
                                     const Uniform<Terrain, 1>& terrain,
                                     const Texture2D<17>& normals,
                                     const Texture2D<18>& ground,
                                     const Texture2D<19>& landscape,
                                     const Texture2D<22>& crown_relief,
                                     const Texture2D<23>& canopy_species,
                                     const Texture2D<25>& closure,
                                     const Texture2D<26>& sky_gi,
                                     const Texture2D<27>& horizon_a,
                                     const Texture2D<28>& horizon_b,
                                     const Sampler<49>& linear_repeat) {
  float3 eye = rgb (frame.value.camera_position);
  float3 relative = entry_pos - eye;
  float distance = gpu_max (gpu_sqrt (dot (relative, relative)), 1.0f);
  float3 view = relative / distance;
  float focal = frame.value.view_right.w;
  float2 px = gpu_floor (pixel);

  // Complement the outer stand ring before sampling any textures.
  float outer = gpu_clamp (5.3f * focal, 1870.0f, 7600.0f);
  float fade = gpu_smoothstep (0.84f * outer, outer, distance);
  float dither = plant_ign (px, frame.value.temporal);
  gpu_discard_if (fade < 0.004f || (fade < 0.996f && dither < 1.0f - fade));

  float px_m = 2.0f * distance / gpu_max (focal, 1.0f);
  float2 xz = swizzle (entry_pos, 0, 2);
  float2 grid = xz * (1.0f / swizzle (terrain.value.scale, 0, 2));
  float2 ground_uv = (grid + 0.5f) / swizzle (terrain.value.size, 0, 1);
  float2 inv_period = swizzle (terrain.value.fields, 2, 3);
  float2 stand_uv = xz * inv_period;
  float texels = px_m * gpu_max (inv_period.x, inv_period.y) * 1024.0f;
  float stand_mip =
    gpu_clamp (1.442695f * gpu_log (gpu_max (texels, 1.0f)), 0.0f, 6.0f);
  float4 stand = gpu_sample_level (closure, linear_repeat, stand_uv, stand_mip);
  float4 land = gpu_sample_level (ground, linear_repeat, ground_uv, 0.0f);
  float3 slope = normal_at (normals, linear_repeat, ground_uv);
  float shore = gpu_smoothstep (0.35f, 2.5f, (land.x * 2.0f - 1.0f) * 8.0f);
  float road = 1.0f - gpu_smoothstep (7.0f, 18.0f, px_m);
  float clear = (1.0f - road * gpu_smoothstep (0.28f, 0.62f, land.z)) *
                (1.0f - gpu_smoothstep (0.22f, 0.55f, land.w));
  float density =
    stand.z * shore * clear * gpu_smoothstep (0.72f, 0.82f, slope.y);
  // A grazing ray travels farther through the crowns than a vertical one.
  float cosine = gpu_max (gpu_abs (dot (view, slope)), 0.18f);
  float coverage =
    1.0f - gpu_pow (gpu_max (1.0f - density, 0.0f), 1.8f / gpu_sqrt (cosine));
  float threshold =
    plant_ign (px + float2 { 71.0f, 113.0f }, frame.value.temporal);
  gpu_discard_if (entry_lift < 0.25f || density <= 0.035f ||
                  coverage < threshold);

  // Rotate the second atlas by 37 degrees, then rotate its normal back.
  // The two periods break up the rectangular repeat on distant slopes.
  float mip =
    gpu_clamp (1.442695f * gpu_log (gpu_max (px_m * 0.90f, 1.0f)), 0.0f, 6.5f);
  float4 species =
    gpu_sample_level (canopy_species, linear_repeat, stand_uv, stand_mip);
  float2 rotated = { 0.7986355f * xz.x - 0.6018150f * xz.y,
                     0.6018150f * xz.x + 0.7986355f * xz.y };
  float2 alt = rotated * (1.0f / 175.36f) + float2 { 0.37f, 0.61f };
  float4 a =
    gpu_sample_level (crown_relief, linear_repeat, xz * (1.0f / 128.0f), mip);
  float4 b = gpu_sample_level (crown_relief, linear_repeat, alt, mip);
  float blend = gpu_smoothstep (2.8f, 7.0f, px_m);
  float boost = 1.0f + 0.38f * gpu_min (mip, 2.2f) *
                         (1.0f - gpu_smoothstep (3.0f, 6.0f, mip));
  float2 na = (swizzle (a, 0, 1) - 0.5f) * 2.0f * boost;
  float2 nr = (swizzle (b, 0, 1) - 0.5f) * 2.0f * boost;
  float2 nb = { 0.7986355f * nr.x + 0.6018150f * nr.y,
                0.7986355f * nr.y - 0.6018150f * nr.x };
  float2 tilt = gpu_clamp (mix (na, 0.72f * (na + nb), blend), -0.85f, 0.85f);
  float ny = gpu_sqrt (gpu_max (1.0f - dot (tilt, tilt), 0.16f));
  float relief_weight = mix (0.50f, 0.08f, gpu_smoothstep (3.5f, 28.0f, px_m));
  float3 n =
    normalize (mix (slope, float3 { tilt.x, ny, tilt.y }, relief_weight));
  float height = mix (a.w, 0.5f * (a.w + b.w), blend);
  float openness = mix (a.z, 0.5f * (a.z + b.z), blend);
  float crown = gpu_clamp (0.56f + 0.42f * height, 0.44f, 0.96f);
  float crown_color = mix (0.44f, 0.96f, gpu_pow (crown, 0.65f));
  float ruska = foliage_ruska_shift (entry_pos, frame.value.relief);
  float moisture =
    gpu_sample_level (landscape, linear_repeat, ground_uv, 0.0f).x;
  float3 surface =
    canopy_macro_albedo (xz, moisture, species, crown_color, ruska, px_m);

  float3 light = rgb (frame.value.sun_direction);
  float3 to_eye = -view;
  float hotspot =
    mix (0.84f, 1.12f, gpu_smoothstep (-0.35f, 0.90f, dot (to_eye, light)));
  float baked_ao = mix (0.46f, 1.0f, openness);
  float ao = gpu_clamp (mix (0.28f, 1.0f, gpu_pow (crown, 0.78f)) *
                          mix (1.0f, baked_ao, 0.62f),
                        0.24f,
                        1.0f);
  SurfaceLight gi = surface_light (frame,
                                   entry_pos,
                                   n,
                                   hotspot,
                                   0.045f,
                                   ao * 0.85f,
                                   closure,
                                   sky_gi,
                                   horizon_a,
                                   horizon_b,
                                   linear_repeat);
  float visibility = mix (0.05f, 1.0f, gi.direct);
  float sun = gpu_clamp ((dot (n, light) + 0.24f) / 1.24f, 0.0f, 1.0f) *
              mix (0.48f, 1.0f, ao);
  float occlusion = mix (0.32f * frame.value.near_canopy.w, 1.0f, ao);
  float3 sun_light = rgb (frame.value.sun_diffuse);
  float winter = frame.value.ambient.w;
  float frost = crown_frost (winter,
                             frame.value.sun_diffuse.w,
                             entry_pos,
                             n,
                             ao,
                             frame.value.relief,
                             n.y);
  float3 base = winter_crown (surface, frost, winter);
  float3 shaded =
    base * (sun_light * (sun * visibility * (0.98f + 0.32f * frost)) +
            occlusion * snow_skylight (gi.indirect, frost));
  float3 accent = foliage_accent (base,
                                  sun_light,
                                  rgb (frame.value.ambient),
                                  light,
                                  to_eye,
                                  n,
                                  visibility,
                                  ao,
                                  1.0f,
                                  frost,
                                  0.0f);
  float3 fogged = hazed (shaded + accent,
                         entry_pos,
                         eye,
                         frame.value.fog_color,
                         rgb (frame.value.sky_sun),
                         frame.value.relief);
  float4 here = frame.value.view_proj * rgba (relative, 1.0f);
  float3 before = entry_pos - rgb (frame.value.previous_camera_position);
  float4 then = frame.value.previous_view_proj * rgba (before, 1.0f);
  return { rgba (fogged, 1.0f),
           clip_uv (then) - clip_uv (here),
           rgba (base, 0.0f),
           rgba (n, 0.8f) };
}
