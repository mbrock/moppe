#include "gi_bake.hh"
#include "ground_height.hh"

struct GiBake {
  float4 dims, params, canopy;
};

struct Horizons {
  float4 sky, first, second;
};

float4 terrain_gi_bake_vertex (unsigned index) {
  return bake_vertex (index);
}

float horizon_sine (float rise, float distance) {
  float slope = rise / gpu_sqrt (rise * rise + distance * distance);
  return gpu_clamp (slope, 0.0f, 1.0f);
}

// Keep the solid horizon for direct sunlight and a second, porous one
// for the sky. A tree should obscure only part of the sky behind it.
float2 sweep (const float2& dir,
              const float2& uv,
              float h0,
              const Uniform<GiBake, 0>& bake,
              const Texture2D<16>& heights,
              const Texture2D<17>& canopy,
              const Sampler<49>& repeat) {
  float2 extent = swizzle (bake.value.dims, 0, 1);
  float2 scale = swizzle (bake.value.dims, 2, 3);
  float2 grid = uv * extent;
  float2 inv_scale = 1.0f / scale;
  float2 inv_period = 1.0f / (extent * scale);
  float dist = bake.value.params.y;
  float ratio = bake.value.params.z;
  float earth = 0.0f;
  float sky = 0.0f;
  for (unsigned i = 0u; i < 48u; ++i) {
    float2 at = gpu_floor (grid + dir * (dist * inv_scale) + 0.5f);
    float ground = height_at (heights, at, extent) * bake.value.params.x;
    earth = gpu_max (earth, horizon_sine (ground - h0, dist));
    float2 tap = uv + dir * (dist * inv_period);
    float4 tree = gpu_sample_level (canopy, repeat, tap, 0.0f);
    float height = tree.y * bake.value.canopy.x * bake.value.canopy.y;
    float density = tree.z * bake.value.canopy.y;
    float top = horizon_sine (ground + height - h0, dist);
    float step = gpu_min (dist * (ratio - 1.0f), 24.0f);
    float alpha = 1.0f - gpu_exp (-density * (step / 14.0f));
    float base = gpu_max (sky, earth);
    sky = top > base ? placement_mix (base, top, alpha) : base;
    dist *= ratio;
  }
  return { earth, sky };
}

float bent_weight (float s) {
  float c = gpu_sqrt (gpu_max (1.0f - s * s, 0.0f));
  float angle =
    gpu_sqrt (gpu_max (1.0f - s, 0.0f)) *
    (1.5707963f + s * (-0.2145988f + s * (0.0889789f - s * 0.0501743f)));
  return 0.5f * (angle - s * c);
}

Horizons terrain_gi_bake_fragment (FragCoord pixel,
                                   Uniform<GiBake, 0> bake,
                                   Texture2D<16> heights,
                                   Texture2D<17> canopy,
                                   Sampler<49> repeat) {
  float2 extent = swizzle (bake.value.dims, 0, 1);
  float2 uv = swizzle (pixel.value, 0, 1) / bake.value.params.w;
  float2 grid = uv * extent;
  float2 cell = gpu_floor (grid);
  float h0 = bilinear_height (heights,
                              wrap_grid (cell, extent),
                              wrap_grid (cell + 1.0f, extent),
                              gpu_fract (grid)) *
             bake.value.params.x;
  float c = 0.70710678f;
  float2 a = sweep ({ 1.0f, 0.0f }, uv, h0, bake, heights, canopy, repeat);
  float2 b = sweep ({ c, c }, uv, h0, bake, heights, canopy, repeat);
  float2 d = sweep ({ 0.0f, 1.0f }, uv, h0, bake, heights, canopy, repeat);
  float2 e = sweep ({ -c, c }, uv, h0, bake, heights, canopy, repeat);
  float2 f = sweep ({ -1.0f, 0.0f }, uv, h0, bake, heights, canopy, repeat);
  float2 g = sweep ({ -c, -c }, uv, h0, bake, heights, canopy, repeat);
  float2 h = sweep ({ 0.0f, -1.0f }, uv, h0, bake, heights, canopy, repeat);
  float2 j = sweep ({ c, -c }, uv, h0, bake, heights, canopy, repeat);
  float2 visibility =
    0.125f *
    ((1.0f - a * a) + (1.0f - b * b) + (1.0f - d * d) + (1.0f - e * e) +
     (1.0f - f * f) + (1.0f - g * g) + (1.0f - h * h) + (1.0f - j * j));
  float ne = bent_weight (b.y), nw = bent_weight (e.y);
  float sw = bent_weight (g.y), se = bent_weight (j.y);
  float x = bent_weight (a.y) - bent_weight (f.y) + c * ((ne - nw) + (se - sw));
  float z = bent_weight (d.y) - bent_weight (h.y) + c * ((ne + nw) - (sw + se));
  float3 bent =
    normalize (float3 { x, gpu_max (4.0f * visibility.y, 0.001f), z });
  return { { encode_signed_byte (bent.x),
             encode_signed_byte (bent.z),
             visibility.y,
             visibility.x },
           { a.x, b.x, d.x, e.x },
           { f.x, g.x, h.x, j.x } };
}
