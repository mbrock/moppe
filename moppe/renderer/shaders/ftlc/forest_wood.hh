#pragma once

#include "forest_surface.hh"
#include "shadow_noise.hh"

// Blend horizontal slices of grain up the stem, including the vertical
// derivative. The continuous volume crosses forks without stretching.
inline float4 grain_slice (const float2& xz, float y) {
  float2 gap = { 43.0f, 73.0f };
  float2 q = xz + gap * gpu_floor (y);
  float f = gpu_fract (y);
  float3 a = value_noise_gradient (q);
  float3 b = value_noise_gradient (q + gap);
  float3 sample = mix (a, b, gpu_smoothstep (0.0f, 1.0f, f));
  float dy = (b.x - a.x) * 6.0f * f * (1.0f - f);
  return { sample.y, dy, sample.z, sample.x };
}

// Thin horizontal slits in birch paper, long vertical ridges on spruce,
// smaller scales on the upper pine. Return local slope and shade.
inline float4 bark_relief (
  const float3& p, float furrowed, float pine, float foot, float young) {
  float2 xz = swizzle (p, 0, 2);
  float4 curl = grain_slice (xz * 9.0f, p.y * 2.8f);
  float grain = curl.w - 0.5f;
  float rough =
    gpu_max (furrowed, gpu_smoothstep (0.08f, 0.74f, young + 0.60f * grain));
  float peeled = 1.0f - rough;
  float fine = 1.0f - gpu_smoothstep (0.004f, 0.026f, foot);
  float near = 1.0f - gpu_smoothstep (0.002f, 0.011f, foot);
  float2 warp = xz + float2 { 0.025f, 0.016f } * grain;
  float height = p.y + 0.029f * grain;
  float4 knots = grain_slice (warp * 13.0f, height * 7.6f);
  float4 flat = { 0.0f, 0.0f, 0.0f, 0.5f };
  float4 split = flat;
  if (rough > 0.001f) {
    split = grain_slice (warp * 38.0f, height * (3.2f + 7.6f * pine));
  }
  float fissure = 1.0f - gpu_smoothstep (0.17f, 0.36f, split.w + 0.23f * grain);
  float4 paper = flat;
  if (peeled > 0.001f) {
    paper = grain_slice (warp * 10.2f, height * 42.0f);
  }
  float4 fleck = flat;
  if (fine > 0.001f) {
    fleck = grain_slice (xz * 58.0f, p.y * 54.0f);
  }
  float speck = (fleck.w - 0.5f) * fine;
  float4 line = flat;
  if (near > 0.001f) {
    line = grain_slice (xz * mix (21.0f, 106.0f, rough),
                        height * mix (123.0f, 24.0f, rough));
  }
  float torn = near * gpu_smoothstep (0.68f, 0.83f, line.w + 0.28f * speck);
  float nick = gpu_smoothstep (0.676f, 0.816f, paper.w + 0.18f * speck);
  float spot = gpu_smoothstep (0.761f, 0.884f, knots.w + 0.43f * speck);
  float scar = gpu_max (gpu_max (nick, spot), 0.92f * torn);
  float white = (1.0f - 0.806f * scar) * (0.97f + 0.23f * grain);
  float dark = (0.94f + 0.64f * grain) * (1.0f - 0.62f * fissure) *
               (0.78f + 0.41f * knots.w);
  float shade =
    mix (white, dark, rough) *
    gpu_clamp (
      1.0f + 0.85f * speck + near * 0.50f * (line.w - 0.5f), 0.46f, 1.53f);
  float3 slope = rgb (curl) * float3 { 0.24f, 0.060f, 0.24f } +
                 rgb (knots) * float3 { 0.12f, 0.08f, 0.12f } +
                 rgb (split) * float3 { 0.57f, 0.09f, 0.57f } * rough +
                 rgb (paper) * float3 { 0.08f, 0.29f, 0.08f } * peeled +
                 rgb (fleck) * (0.16f * fine) + rgb (line) * (0.18f * near);
  return rgba (slope, shade);
}

struct BirchSkin {
  float3 slope;
  float shade, cleft, plate, fresh;
};

// The old base splits into plates along the zero of a stretched noise.
// Higher up, ragged strips curl off and shade the fresh bark beneath.
inline BirchSkin
birch_skin_at (const float3& p, float up, float hue, float foot) {
  float2 xz = swizzle (p, 0, 2);
  float4 broad = grain_slice (xz * 4.1f, p.y * 1.15f);
  float age = 0.62f + 2.7f * hue * hue;
  float old = 1.0f - gpu_smoothstep (
                       0.35f * age, 1.25f * age, up + 1.7f * (broad.w - 0.5f));
  float near = 1.0f - gpu_smoothstep (0.004f, 0.017f, foot);
  float4 flat = { 0.0f, 0.0f, 0.0f, 0.5f };
  float4 net = flat;
  if (old > 0.004f) {
    net = grain_slice (xz * 12.5f + 0.8f * swizzle (broad, 0, 2), p.y * 3.1f);
  }
  float4 small = flat;
  if (old * near > 0.004f) {
    small = grain_slice (xz * 33.0f, p.y * 11.0f);
  }
  float offset = (net.w - 0.5f) + 0.30f * (small.w - 0.5f);
  float width = 0.17f * old *
                gpu_smoothstep (0.30f,
                                0.62f,
                                0.72f * broad.w + 0.42f * small.w +
                                  0.55f * gpu_abs (net.y) - 0.04f);
  float cleft =
    gpu_smoothstep (0.02f, 0.30f, old) *
    (1.0f - gpu_smoothstep (0.35f * width, 0.03f + width, gpu_abs (offset)));
  float wall = cleft * (1.0f - cleft) * 4.0f * (offset < 0.0f ? -1.0f : 1.0f);
  float4 sheet = flat;
  float rag = 0.5f;
  if (old < 0.98f) {
    sheet = grain_slice (xz * 5.3f + float2 { 9.0f, 3.0f } +
                           0.5f * swizzle (broad, 0, 2),
                         p.y * 19.0f + 1.6f * broad.w);
    rag = grain_slice (xz * 27.0f, p.y * 61.0f).w;
  }
  float torn = sheet.w + 0.22f * (broad.w - 0.5f) + 0.13f * (rag - 0.5f);
  float fresh = (1.0f - old) * gpu_smoothstep (0.690f, 0.735f, torn);
  float lip = (1.0f - old) * near * gpu_smoothstep (0.655f, 0.690f, torn) *
              (1.0f - gpu_smoothstep (0.690f, 0.722f, torn));
  float under = sheet.y < 0.0f ? 1.0f : 0.35f;
  float3 slope = rgb (net) * float3 { 1.5f, 0.5f, 1.5f } * wall +
                 rgb (small) * float3 { 0.30f, 0.16f, 0.30f } * old * near +
                 rgb (sheet) * float3 { 0.35f, 1.1f, 0.35f } * lip;
  float shade = (1.0f - 0.72f * lip * under) *
                (1.0f + 0.42f * old * near * (small.w - 0.5f));
  return { slope, shade, cleft, old * (1.0f - cleft), fresh };
}

ForestOut FOREST_FRAGMENT (float3 world,
                           float3 surface_normal,
                           float3 albedo,
                           float2 bark,
                           float crown_height,
                           Flat<float3> kind,
                           float4 here,
                           float4 then,
                           float3 local_pos,
                           FragCoord pixel,
                           Uniform<Frame, 0> frame,
                           Storage<float, 10> cloud_shade,
                           Storage<float4, 11> light_data,
                           Depth2D<24> shadow_map,
                           Texture2D<25> closure,
                           Texture2D<26> sky_gi,
                           Texture2D<27> horizon_a,
                           Texture2D<28> horizon_b,
                           Sampler<49> linear_repeat,
                           Sampler<51> shadow_compare) {
  // Measure the footprint before discarding either LOD partner.
  float3 dx = gpu_ddx (local_pos);
  float3 dy = gpu_ddy (local_pos);
  float foot = gpu_sqrt (gpu_max (dot (dx, dx), dot (dy, dy)));
  float fade = kind.value.z;
  if (fade > 0.001f || here.w < frame.value.view_forward.w) {
    float dither =
      plant_ign (gpu_floor (swizzle (pixel.value, 0, 1)), frame.value.temporal);
    gpu_discard_if ((fade > 0.001f && dither >= fade) ||
                    dither < branch_cutaway (here, frame));
  }

  float species = kind.value.y;
  float furrowed = gpu_min (species, 1.0f);
  float pine = species > 1.5f && species < 2.5f ? 1.0f : 0.0f;
  float3 to_eye = rgb (frame.value.camera_position) - world;
  float distance = gpu_max (gpu_sqrt (dot (to_eye, to_eye)), 0.001f);
  float3 macro = normalize (surface_normal);
  float base = 1.0f - gpu_smoothstep (-0.1f, 1.75f, bark.y);
  float bark_fade = (kind.value.x > 2.5f ? 0.0f : 1.0f) *
                    (1.0f - gpu_smoothstep (0.019f, 0.085f, foot)) *
                    (1.0f - gpu_smoothstep (9.0f, 45.0f, distance));
  float3 offset = float3 { 6.4f, 3.8f, 8.6f } * bark.x;
  float4 relief = { 0.0f, 0.0f, 0.0f, 1.0f };
  if (bark_fade > 0.001f) {
    // Broad, long fissures on the old oak bole.
    float3 grain =
      species > 2.5f ? local_pos * float3 { 0.61f, 0.48f, 0.61f } : local_pos;
    float scales = pine * gpu_smoothstep (2.8f, 7.0f, bark.y);
    relief = bark_relief (grain + offset, furrowed, scales, foot, base);
  }
  float white_bark = kind.value.x <= 0.5f ? 1.0f - furrowed : 0.0f;
  BirchSkin skin = { { 0.0f, 0.0f, 0.0f }, 1.0f, 0.0f, 0.0f, 0.0f };
  if (white_bark * bark_fade > 0.001f) {
    skin = birch_skin_at (local_pos + offset, bark.y, bark.x, foot);
  }
  float3 roughness = rgb (relief) * (1.0f - 0.6f * skin.plate) + skin.slope;
  float shade =
    mix (relief.w, 0.92f, 0.7f * gpu_max (skin.plate, skin.cleft)) * skin.shade;
  float plates = (shade - 0.84f) * bark_fade;
  float3 bump = roughness - macro * dot (roughness, macro);
  float3 n = normalize (macro - bump * bark_fade);

  // The moss colony stays on the sheltered side as the sun turns. On a
  // fallen log the moss can run along the whole back.
  float moss_side = gpu_clamp (
    0.55f - 0.45f * dot (macro, float3 { 0.27f, 0.31f, 0.91f }), 0.0f, 1.0f);
  float root_zone = 1.0f - gpu_smoothstep (-0.05f, 0.90f, bark.y);
  float root_top = gpu_smoothstep (0.05f, 0.62f, macro.y);
  float log_moss = species >= 1.1f && species <= 1.5f
                     ? gpu_smoothstep (-0.15f, 0.75f, macro.y)
                     : 0.0f;
  float2 radial = swizzle (local_pos, 0, 2);
  float4 pillow = { 0.0f, 0.0f, 0.0f, 0.5f };
  float moss_patch = 0.5f;
  if (bark_fade > 0.01f &&
      (root_zone > 0.01f || log_moss > 0.01f || furrowed * base > 0.01f)) {
    pillow = grain_slice (radial * 7.7f + float2 { 14.0f, 8.0f } * bark.x,
                          local_pos.y * 9.1f);
    moss_patch = grain_slice (radial * 3.8f + float2 { 1.0f, 11.0f } * bark.x,
                              local_pos.y * 4.7f)
                   .w;
  }
  float4 pore = { 0.0f, 0.0f, 0.0f, 0.5f };
  float crust = 0.5f;
  if (bark_fade > 0.001f && foot < 0.024f) {
    pore = grain_slice (radial * 72.0f, local_pos.y * 62.0f);
    crust = grain_slice (radial * 23.0f + 0.75f * swizzle (pore, 0, 2),
                         local_pos.y * 21.0f + 0.5f * pore.x)
              .w;
  }
  float freckle = pore.w;
  float fine = 1.0f - gpu_smoothstep (0.004f, 0.024f, foot);
  float tuft = pillow.w;
  float moss_grain =
    gpu_clamp (0.90f + 1.2f * fine * (freckle - 0.50f) + 0.89f * (tuft - 0.5f),
               0.28f,
               1.52f);
  float trunk_moss = furrowed * base * (0.45f + 0.55f * moss_side);
  float root_moss = root_zone * gpu_max (root_top * 0.96f, 0.48f * moss_side);
  float supply =
    gpu_max (log_moss, gpu_max (0.74f * trunk_moss, 0.95f * root_moss));
  float gap = 0.53f * supply + 0.61f * moss_patch + 0.46f * tuft +
              0.19f * plates + 0.27f * fine * (freckle - 0.5f);
  float aa = 0.057f + 0.21f * gpu_smoothstep (0.006f, 0.056f, foot);
  float moss = gpu_smoothstep (0.05f, 0.49f, supply) * bark_fade *
               gpu_smoothstep (0.914f - aa, 0.914f + aa, gap);
  float3 moss_dn = 0.34f * rgb (pillow) + 0.26f * fine * rgb (pore);
  float3 soft_n = normalize (macro - (moss_dn - macro * dot (macro, moss_dn)));
  n = normalize (mix (n, soft_n, moss));
  float birch_base =
    (1.0f - furrowed) *
    gpu_smoothstep (0.16f,
                    0.93f,
                    gpu_max (base, root_zone) -
                      0.56f * plates * gpu_smoothstep (0.0f, 0.43f, base) -
                      0.34f * (freckle - 0.5f));
  float soil_contact = 1.0f - gpu_smoothstep (-0.05f, 0.22f, bark.y);
  float root_skirt = 1.0f - gpu_smoothstep (-0.04f, 0.72f, bark.y);
  float3 moss_color =
    mix (srgb (0.229f, 0.264f, 0.146f),
         srgb (0.46f, 0.505f, 0.291f),
         gpu_smoothstep (0.28f,
                         1.04f,
                         0.58f * moss_patch + 0.31f * root_top +
                           0.49f * (tuft - 0.5f))) *
    moss_grain;
  float lichen =
    gpu_max (birch_base, furrowed) * bark_fade *
    (1.0f - gpu_smoothstep (0.009f, 0.024f, foot)) *
    gpu_smoothstep (0.60f,
                    0.84f,
                    0.62f * crust + 0.26f * freckle +
                      0.24f * (moss_patch - 0.5f) + 0.31f * plates + 0.03f);
  float3 peeled =
    mix (albedo, srgb (0.318f, 0.277f, 0.236f), 0.89f * birch_base);
  peeled = mix (peeled,
                albedo * float3 { 0.60f, 0.56f, 0.51f },
                0.80f * bark_fade * skin.plate);
  peeled = mix (peeled,
                albedo * float3 { 1.02f, 0.82f, 0.64f },
                0.62f * bark_fade * skin.fresh);
  peeled =
    mix (peeled, srgb (0.115f, 0.10f, 0.09f), 0.95f * bark_fade * skin.cleft);
  float3 weathered = mix (peeled, srgb (0.61f, 0.62f, 0.47f), 0.42f * lichen);
  float3 rooted = mix (weathered, moss_color, moss);
  float3 earth = mix (rooted, srgb (0.12f, 0.10f, 0.07f), 0.42f * soil_contact);

  // Keep broad dark bands and scars on birch beyond the bark detail.
  float stain =
    value_noise (float2 { 31.0f * bark.x + 1.3f * macro.x, 1.55f * bark.y });
  float scars =
    value_noise (float2 { 53.0f * bark.x + 1.9f * macro.z, 6.3f * bark.y });
  float weather = (1.0f - furrowed) * (1.0f - bark_fade) *
                  (kind.value.x <= 2.5f ? 1.0f : 0.0f);
  float3 bands = mix (float3 { 0.44f, 0.42f, 0.40f },
                      float3 { 0.93f, 0.91f, 0.88f },
                      gpu_smoothstep (0.16f, 0.60f, stain)) *
                 mix (0.58f, 1.0f, gpu_smoothstep (0.20f, 0.44f, scars));
  float3 aged = earth * mix (float3 { 1.0f, 1.0f, 1.0f }, bands, weather);
  aged = mix (
    aged, srgb (0.35f, 0.39f, 0.21f), 0.72f * log_moss * (1.0f - bark_fade));
  float3 surface =
    aged * mix (1.0f, shade, bark_fade * (1.0f - 0.67f * moss)) *
    mix (1.0f,
         0.67f,
         gpu_max (base * base * 0.75f,
                  gpu_max (soil_contact * 0.92f,
                           root_skirt * (1.0f - root_top) * 0.65f)));

  // Exposed ridges see more sky than hollows between roots.
  float cascade = forest_sun (
    frame, shadow_map, shadow_compare, cloud_shade, world, distance, 0.35f);
  SurfaceLight gi = surface_light (frame,
                                   world,
                                   n,
                                   cascade,
                                   0.015f,
                                   0.0f,
                                   closure,
                                   sky_gi,
                                   horizon_a,
                                   horizon_b,
                                   linear_repeat);
  float outward = dot (radial, swizzle (macro, 0, 2)) /
                  gpu_sqrt (gpu_max (0.0001f, dot (radial, radial)));
  float crease = 1.0f - gpu_smoothstep (0.1f, 0.83f, outward);
  float crevice = root_skirt * (0.16f + 0.69f * crease + 0.15f * soil_contact) *
                  (1.0f - 0.72f * root_top);
  float3 light = rgb (frame.value.sun_direction);
  float sun = gpu_clamp (dot (n, light), 0.0f, 1.0f) * (1.0f - 0.46f * crevice);
  float occlusion = mix (0.66f, 0.96f, crown_height) * (1.0f - 0.62f * crevice);
  float warmth =
    (1.0f - furrowed) * gi.density * gpu_smoothstep (0.04f, 0.35f, light.y);
  float3 indirect = gi.indirect * mix (float3 { 1.08f, 1.04f, 1.0f },
                                       float3 { 1.28f, 1.13f, 0.91f },
                                       warmth * 0.55f);
  float visibility = mix (0.05f, 1.0f, gi.direct);
  float3 shaded =
    surface * (rgb (frame.value.sun_diffuse) * (sun * visibility * 0.98f) +
               indirect * occlusion + lamp_light (frame, light_data, world, n));
  return forest_output (frame, world, here, then, shaded, surface, n, 0.85f);
}
