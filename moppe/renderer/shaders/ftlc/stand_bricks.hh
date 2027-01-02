#pragma once

#define FOREST_REDUCED
#include "far_canopy.hh"
#include "forest_surface.hh"

struct StandDraw {
  float4 ring_info;
};

struct StandVertex {
  float4 position;
  float3 local_pos;
  Flat<float3> local_eye;
  float3 world_pos;
  Flat<float4> brick_id;
  Flat<float4> radii;
  float2 profile;
};

// Unlike the noise hashes, the anchor needs all four bytes.
unsigned tree_mix (unsigned value) {
  unsigned a = (value ^ (value >> 16u)) * 0x7feb352du;
  unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
  return b ^ (b >> 16u);
}

// Follow the cull pass's path down to a 4 m cell. Parent and child
// crowns share the same centre, radius seed and profile variant.
float4 stand_anchor (const float2& corner, float size) {
  float2 block = gpu_floor (corner * 0.0625f);
  unsigned key = tree_mix ((lattice_index (block.x) * 0x9e3779b9u) ^
                           (lattice_index (block.y) * 0x85ebca6bu));
  float2 path = { float (key & 3u), float ((key >> 2u) & 3u) };
  float2 origin = corner + gpu_fract ((path * 4.0f) / size) * size;
  unsigned seed = tree_mix ((lattice_index (origin.x) * 0x7feb352du) ^
                            (lattice_index (origin.y) * 0x846ca68bu));
  float2 jitter = { float (seed & 255u) / 255.0f,
                    float ((seed >> 8u) & 255u) / 255.0f };
  float2 centre = origin + (0.1f + jitter * 3.8f);
  return { centre.x,
           centre.y,
           float ((seed >> 16u) & 255u) / 255.0f,
           float (seed >> 24u) / 255.0f };
}

StandVertex FOREST_VERTEX (unsigned index,
                           unsigned instance,
                           Uniform<Frame, 0> frame,
                           Uniform<StandDraw, 2> draw,
                           Storage<float4, 4> bricks) {
  unsigned idx = unsigned (draw.value.ring_info.x) + instance;
  unsigned base = idx * 4u;
  float4 b0 = gpu_load (bricks, base);
  float4 b1 = gpu_load (bricks, base + 1u);
  float4 b2 = gpu_load (bricks, base + 2u);
  unsigned occ_lo = gpu_as_uint (b2.x);
  unsigned occ_hi = gpu_as_uint (b2.y);
  unsigned column = index / 4u;
  unsigned lo = occ_lo >> column;
  unsigned hi = occ_hi >> column;
  float top = (hi & 65536u) != 0u   ? 3.0f
              : (hi & 1u) != 0u     ? 2.0f
              : (lo & 65536u) != 0u ? 1.0f
              : (lo & 1u) != 0u     ? 0.0f
                                    : -1.0f;
  unsigned species = (gpu_as_uint (b2.z) >> (column * 2u)) & 3u;
  bool spruce = species == 0u;
  bool pine = species == 2u;
  float cell = b0.z * 0.25f;
  float2 origin = swizzle (b0, 0, 1);
  float2 corner =
    origin + float2 { float (column % 4u), float (column / 4u) } * cell;
  float4 anchor = stand_anchor (corner, cell);
  float2 local = (swizzle (anchor, 0, 1) - origin) / b0.z;
  float ground_y = b1.x + dot (swizzle (b1, 1, 2), local);
  unsigned low = (gpu_as_uint (b2.w) >> (column * 2u)) & 3u;
  float rise = top * 4.0f + float (low) + 0.5f;
  float h = gpu_max (1.2f, b0.w * 0.0625f * rise);
  float rx = cell * (0.39f + 0.34f * anchor.z) *
             (spruce ? 1.05f : (pine ? 1.28f : 1.16f));
  float ry =
    gpu_max (h * (spruce ? 0.46f : (pine ? 0.23f : 0.30f)), rx * 0.62f);
  float3 axis = { rx, ry, rx };
  float3 centre = { anchor.x, ground_y + (h - ry), anchor.y };
  float3 eye = rgb (frame.value.camera_position);
  float3 look = normalize ((eye - centre) / axis);
  float3 tangent = cross (float3 { 0.0f, 1.0f, 0.0f }, look);
  float3 right = dot (tangent, tangent) > 0.000001f
                   ? normalize (tangent)
                   : float3 { 1.0f, 0.0f, 0.0f };
  float3 up = cross (look, right);

  // Extend isolated crowns down to the bank. Exclude the last column
  // and row from the respective adjacency tests on the 4x4 footprint.
  unsigned stack = occ_lo | occ_hi;
  unsigned columns = stack | (stack >> 16u);
  unsigned nearby = columns & (columns >> 1u);
  unsigned across = columns & (columns >> 4u);
  bool alone = ((nearby & 0x7777u) | (across & 0x0fffu)) == 0u;
  float tag = top + (alone ? 0.5f : 0.0f);
  float foot =
    b1.w >= 0.0f || alone ? gpu_max (1.0f, up.y * ((h - ry) / ry)) : 1.0f;
  float x = index % 2u == 0u ? -1.0f : 1.0f;
  float y = index % 4u < 2u ? -foot : 1.0f;
  float3 p = x * right + y * up;
  float3 world = centre + axis * p;
  float4 here = frame.value.view_proj * rgba (world - eye, 1.0f);
  float4 position = top < -0.5f ? float4 { 0.0f, 0.0f, 2.0f, 1.0f }
                                : forest_clip (here, frame.value.temporal);
  float4 brick_id = { float (idx), b1.w, float (column), tag };
  float4 radii = { rx, ry, anchor.z, anchor.w };
  return { position, p, { look }, world, { brick_id }, { radii }, { x, y } };
}

// Sample one neighbour in the 4x4x4 occupancy mask. Negative steps wrap
// in unsigned arithmetic, so the upper bounds also reject negative cells.
inline bool
stand_occupied (unsigned lo, unsigned hi, unsigned x, unsigned y, unsigned z) {
  unsigned bit = x + 4u * z + 16u * y;
  unsigned word = bit < 32u ? lo : hi;
  return x < 4u && y < 4u && z < 4u && ((word >> (bit & 31u)) & 1u) != 0u;
}

ForestOut FOREST_FRAGMENT (float3 local_pos,
                           Flat<float3> local_eye,
                           float3 world_pos,
                           Flat<float4> brick_id,
                           Flat<float4> radii,
                           float2 profile,
                           FragCoord pixel,
                           Uniform<Frame, 0> frame,
                           Uniform<Terrain, 1> terrain,
                           Storage<float4, 4> bricks,
                           Storage<float, 10> cloud_shade,
                           Texture2D<22> profiles,
                           Depth2D<24> shadow_map,
                           Texture2D<25> closure,
                           Texture2D<26> sky_gi,
                           Texture2D<27> horizon_a,
                           Texture2D<28> horizon_b,
                           Sampler<49> linear_repeat,
                           Sampler<51> shadow_compare) {
  float3 eye = rgb (frame.value.camera_position);
  float3 relative = world_pos - eye;
  float distance = gpu_max (length (relative), 1.0f);
  unsigned base = unsigned (brick_id.value.x + 0.5f) * 4u;
  float4 b3 = gpu_load (bricks, base + 3u);
  float fade = b3.w;
  float mode = brick_id.value.y;
  float focal = frame.value.view_right.w;
  float dither =
    plant_ign (gpu_floor (swizzle (pixel.value, 0, 1)), frame.value.temporal);

  // The first ring complements streamed trees and the last complements
  // the macro canopy. Drop gaps between trunks before reading the atlas.
  float handoff = far_forest_handoff (distance, focal);
  float outer = gpu_clamp (5.3f * focal, 1870.0f, 7600.0f);
  float out = gpu_smoothstep (0.84f * outer, outer, distance);
  gpu_discard_if ((mode >= 0.0f && dither < gpu_min (mode, 1.0f - handoff)) ||
                  (mode < -1.5f && dither >= 1.0f - out) ||
                  (profile.y < -1.0f && gpu_abs (profile.x) > 0.138f) ||
                  (fade > 0.001f && dither >= fade) ||
                  (fade < -0.001f && dither < -fade));

  float4 b2 = gpu_load (bricks, base + 2u);
  unsigned column = unsigned (brick_id.value.z);
  unsigned species = (gpu_as_uint (b2.z) >> (column * 2u)) & 3u;
  bool spruce = species == 0u;
  bool pine = species == 2u;
  bool gold = species == 3u;
  bool birch = species == 1u || gold;
  float diameter = focal * radii.value.x / distance;
  float detail = gpu_smoothstep (1.8f, 6.8f, diameter);
  float h0 = radii.value.z;
  float h1 = radii.value.w;
  float h2 = gpu_fract ((h1 + 0.31f * h0) * 13.713f);

  // Side and overhead are projections of the same branches. Clamp both
  // footprints inside the selected tile even on the coarsest mip.
  float2 tile = { gpu_floor (4.0f * h2), float (species) };
  float turn = gpu_smoothstep (0.23f, 0.88f, gpu_abs (local_eye.value.y));
  float lod = gpu_clamp (
    1.442695f * gpu_log (19.0f / gpu_max (diameter, 1.0f)), 0.0f, 3.0f);
  float margin = 0.49f - 0.018f * lod;
  float2 uv = tile + 0.5f;
  float2 side = 0.25f * (uv + gpu_clamp (profile * 0.47f, -margin, margin));
  float2 upright =
    swizzle (gpu_sample_level (profiles, linear_repeat, side, lod), 0, 1);
  float2 overhead = upright;
  if (turn > 0.0f) {
    float2 xz = swizzle (local_pos, 0, 2) * 0.47f;
    float2 top = 0.25f * (uv + gpu_clamp (xz, -margin, margin));
    overhead =
      swizzle (gpu_sample_level (profiles, linear_repeat, top, lod), 2, 3);
  }
  float2 mask = mix (upright, overhead, turn);
  float coverage = mask.x;
  float cut = spruce ? 0.36f : (pine ? 0.27f : 0.24f);
  bool wood = coverage < cut || profile.y < -1.0f;
  bool alone = gpu_fract (brick_id.value.w) > 0.25f;
  float stem = alone ? mix (0.138f, 0.073f, detail)
                     : (mode >= 0.0f ? 0.073f * detail : 0.0f);
  bool bole = profile.y < 0.16f && gpu_abs (profile.x) < stem;
  gpu_discard_if (wood && !bole);

  // Reconstruct the front of the ellipsoid for shading and motion.
  float3 axis = swizzle (radii.value, 0, 1, 0);
  float r2 = dot (local_pos, local_pos);
  float3 front = local_eye.value * gpu_sqrt (gpu_max (1.0f - r2, 0.0f));
  float3 shell = local_pos + front;
  float3 hit = wood ? world_pos : world_pos + front * axis;
  float crown = gpu_clamp (0.54f + 0.42f * shell.y, 0.1f, 0.98f);
  float exposure = mask.y / gpu_max (coverage, 0.01f);
  float lobe = ((spruce ? 0.44f : 0.55f) - exposure) * (0.40f + 0.60f * detail);
  float3 n =
    normalize (normalize (shell / axis) + float3 { 0.0f, 0.59f, 0.0f });

  // Two taps towards the sun in the brick's upper layers.
  float3 light = rgb (frame.value.sun_direction);
  unsigned dx = light.x > 0.22f ? 1u : (light.x < -0.22f ? 0xffffffffu : 0u);
  unsigned dz = light.z > 0.22f ? 1u : (light.z < -0.22f ? 0xffffffffu : 0u);
  unsigned x = column % 4u;
  unsigned y = unsigned (brick_id.value.w);
  unsigned z = column / 4u;
  unsigned lo = gpu_as_uint (b2.x);
  unsigned hi = gpu_as_uint (b2.y);
  float first = stand_occupied (lo, hi, x + dx, y + 1u, z + dz) ? 0.38f : 0.0f;
  float second =
    stand_occupied (lo, hi, x + 2u * dx, y + 2u, z + 2u * dz) ? 0.28f : 0.0f;
  float self_lit = gpu_clamp (1.0f - (first + second), 0.34f, 1.0f);

  // Keep the autumn colour and moisture variation tied to the column.
  float autumn = b3.y;
  float moisture = b3.z;
  float ruska = foliage_ruska_shift (hit, frame.value.relief);
  float hue = h0 - 0.5f;
  float shade_base = 0.92f - 0.06f * h1;
  float reach = 0.62f + 0.60f * gpu_pow (h2, 1.7f) + (gold ? 0.035f : -0.045f);
  float turn_base =
    1.15f * autumn + ruska + 0.45f * (h1 - 0.5f) + (gold ? -0.09f : -0.18f);
  float turning =
    gpu_clamp (turn_base + 0.32f * (crown - 0.42f) - 0.38f * lobe, 0.0f, 1.0f);
  float ripe = turning * reach;
  float3 green = { 0.40f + 0.08f * hue, 0.58f + 0.05f * moisture, 0.21f };
  float3 leaf =
    mix (green, autumn_leaf (ripe), gpu_clamp (ripe / 0.25f, 0.0f, 1.0f));
  float3 color = birch  ? leaf
                 : pine ? float3 { 0.262f + 0.105f * hue,
                                   0.347f + 0.042f * moisture + 0.070f * hue,
                                   0.186f + 0.032f * hue }
                        : float3 { 0.282f + 0.104f * hue,
                                   0.359f + 0.046f * moisture + 0.072f * hue,
                                   0.212f + 0.032f * hue };
  float shade = gpu_clamp (shade_base + 0.11f * crown - 0.68f * lobe +
                             0.12f * (coverage - 0.72f),
                           0.58f,
                           1.18f);
  float tip = birch ? 0.0f : gpu_smoothstep (0.55f, 0.95f, crown) * 0.16f;
  float3 surface_color = gpu_pow (color * shade, 2.2f) *
                         (1.0f + float3 { 0.15f, 0.34f, 0.03f } * tip);

  // Blend into the macro canopy by projected size, not by ring.
  float px_m = 2.0f * distance / gpu_max (focal, 1.0f);
  float coarse = gpu_smoothstep (2.3f, 9.5f, px_m) * 0.84f;
  float3 macro = surface_color;
  if (coarse > 0.01f) {
    float pine_mean = gpu_max (1.0f - b3.x, 0.0f) * 0.26f;
    float4 shares = { b3.x, pine_mean, autumn, 0.0f };
    macro = canopy_macro_albedo (swizzle (hit, 0, 2),
                                 moisture,
                                 shares,
                                 mix (0.44f, 0.96f, gpu_pow (crown, 0.65f)),
                                 ruska,
                                 px_m);
  }
  float3 bark =
    birch ? float3 { 0.17f, 0.16f, 0.14f } : float3 { 0.072f, 0.049f, 0.032f };
  float3 surface = wood ? bark : mix (surface_color, macro, coarse);

  float3 view = -relative / distance;
  float hotspot =
    mix (0.66f, 0.96f, gpu_smoothstep (-0.35f, 0.90f, dot (view, light)));
  float ao = gpu_clamp (mix (0.30f, 1.0f, gpu_pow (crown, 0.72f)), 0.28f, 1.0f);
  float cascade = 1.0f;
  if (distance < 2400.0f)
    cascade =
      sun_lit_once (frame, shadow_map, shadow_compare, cloud_shade, hit, 2.0f);
  SurfaceLight gi = surface_light (frame,
                                   hit,
                                   n,
                                   cascade * self_lit * hotspot,
                                   0.045f,
                                   ao * 0.85f,
                                   closure,
                                   sky_gi,
                                   horizon_a,
                                   horizon_b,
                                   linear_repeat);
  float visibility = mix (0.05f, 1.0f, gi.direct);
  float wrap = birch ? 0.34f : 0.46f;
  float sun = gpu_clamp ((dot (n, light) + wrap) / (1.0f + wrap), 0.0f, 1.0f) *
              mix (0.50f, 1.0f, ao);
  float occlusion = mix (0.34f * frame.value.near_canopy.w, 1.0f, ao);
  float3 sunlight = rgb (frame.value.sun_diffuse);
  float winter = frame.value.ambient.w;
  float frost = crown_frost (
    winter, frame.value.sun_diffuse.w, hit, n, ao, frame.value.relief, n.y);
  float3 base_color = winter_crown (surface, frost, winter);
  float3 shaded =
    base_color * (sunlight * (sun * visibility * (0.98f + 0.32f * frost)) +
                  occlusion * snow_skylight (gi.indirect, frost));
  float3 accent = foliage_accent (base_color,
                                  sunlight,
                                  rgb (frame.value.ambient),
                                  light,
                                  view,
                                  n,
                                  visibility,
                                  ao,
                                  wood ? 0.0f : 1.0f,
                                  frost,
                                  0.0f);
  float4 here = frame.value.view_proj * rgba (hit - eye, 1.0f);
  float4 then = frame.value.previous_view_proj *
                rgba (hit - rgb (frame.value.previous_camera_position), 1.0f);
  return forest_output (
    frame, hit, here, then, shaded + accent, base_color, n, 0.8f);
}
