#pragma once

#include "gpu.hh"

// Signed inset and light along a strip. Keeping the cuts in strip space
// makes every leaflet, bell and awn follow its stem through the wind.
inline float2
fern_leaflet (const float2& uv, float pixels, float repeat_detail) {
  float u = gpu_abs (uv.x);
  float v = uv.y;
  float side = uv.x >= 0.0f ? 1.0f : 0.0f;
  float row = v * (12.5f + v * 3.4f) + side * 0.36f;
  float sweep = u * (0.42f + u * 0.72f + v * 0.54f);
  float phase = row - sweep;
  float rib = gpu_fract (phase) - 0.5f;
  // Fade the secondary lobes first, then merge subpixel rows into a
  // single strip with the mean width of the paired leaflets.
  float fine = repeat_detail * gpu_smoothstep (1.8f, 5.0f, pixels);
  float fold = gpu_fract (u * 6.8f + gpu_abs (rib) * -1.32f +
                          gpu_floor (phase) * 0.31f + side * 0.28f);
  float lobe = gpu_smoothstep (0.0f, 0.26f, gpu_min (fold, 1.0f - fold));
  float lip = 1.0f + fine * (0.53f * lobe - 0.367f);
  float spread = gpu_smoothstep (0.065f, 0.20f, v);
  float w = mix (0.405f, 0.092f, u * u) * lip * spread *
            (1.0f - gpu_smoothstep (0.77f, 1.0f, u));
  float leaf = w - gpu_abs (rib);
  float stem = mix (0.066f, 0.031f, v) - u;
  float midrib = 1.0f - gpu_smoothstep (0.0f, 0.065f, gpu_abs (rib));
  float light = 0.83f + 0.34f * u + 0.45f * rib + 0.33f * midrib +
                fine * (0.19f * lobe - 0.137f);
  return {
    mix (mix (0.06f, 0.56f, spread) - u, gpu_max (stem, leaf), repeat_detail),
    mix (1.0f, stem > 0.0f ? 1.21f : light, repeat_detail)
  };
}

inline float2 ling_sprig (const float2& uv, float pixels, float repeat_detail) {
  float u = gpu_abs (uv.x);
  float v = uv.y;
  float detail = repeat_detail * gpu_smoothstep (1.12f, 3.20f, pixels);
  float bloom = gpu_smoothstep (0.38f, 0.74f, v);
  float side = uv.x >= 0.0f ? 1.0f : 0.0f;
  // Alternate short leaves, then bells with a dark throat and a bright lip.
  float phase = v * 14.5f + side * 0.47f + u * mix (-1.26f, -0.26f, bloom);
  float y = gpu_fract (phase) - 0.5f;
  float x = (u - 0.56f) * 2.12f;
  float ring = x * x + 5.2f * y * y;
  float bell = 0.40f * (1.0f - ring);
  float leaf = mix (0.43f, 0.09f, u * u) - gpu_abs (y);
  float stem = mix (0.24f, 0.12f, v) - u;
  float inset = gpu_max (stem, mix (leaf, bell, bloom));
  float lip = gpu_smoothstep (0.08f, 0.32f, y) * bloom;
  float light = mix (0.55f,
                     0.95f + 0.25f * u + lip * 0.62f,
                     gpu_smoothstep (-0.08f, 0.08f, inset));
  return { mix (0.28f, gpu_clamp (inset, -0.26f, 0.40f), detail),
           mix (1.0f, light, detail) };
}

inline float2 grain_head (const float2& uv, float pixels, float repeat_detail) {
  float u = gpu_abs (uv.x);
  float v = uv.y - 2.0f;
  float side = uv.x >= 0.0f ? 1.0f : 0.0f;
  float grain = v * 20.0f + side * 0.47f + -0.75f * u + -0.68f * u * u;
  float rib = gpu_fract (grain) - 0.5f;
  float edge =
    mix (0.41f, 0.048f, gpu_smoothstep (0.10f, 0.89f, u)) - gpu_abs (rib);
  float inset = gpu_max (0.16f - u, edge);
  float detail = repeat_detail * gpu_smoothstep (1.62f, 3.14f, pixels) *
                 gpu_smoothstep (0.63f, 0.73f, v);
  float light =
    0.71f + u * 0.64f + rib * 0.55f + 0.28f * gpu_smoothstep (0.72f, 0.96f, v);
  return { mix (0.055f, inset, detail), mix (1.0f, light, detail) };
}
