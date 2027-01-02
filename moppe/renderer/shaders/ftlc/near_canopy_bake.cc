#include "gi_bake.hh"
#include "world_gi.hh"

struct NearBake {
  float4 region;
};

float4 near_canopy_bake_vertex (unsigned index) {
  return bake_vertex (index);
}

float4 near_canopy_bake_fragment (FragCoord pixel,
                                  Uniform<NearBake, 0> near_bake,
                                  Texture2D<16> sky_gi,
                                  Texture2D<17> horizon_a,
                                  Texture2D<18> horizon_b,
                                  Texture2D<19> foliage,
                                  Sampler<48> linear_clamp,
                                  Sampler<49> linear_repeat) {
  float2 px = swizzle (pixel.value, 0, 1);
  float2 cell = px - float2 { 0.0f, 1024.0f };
  float4 sky = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (cell.y < 0.0f) {
    sky = gpu_sample_level (sky_gi, linear_repeat, px / 1024.0f, 0.0f);
  } else if (cell.x < 256.0f) {
    float4 region = near_bake.value.region;
    float2 uv = (swizzle (region, 0, 1) + 2.0f * cell) * swizzle (region, 2, 3);
    float4 far = gpu_sample_level (sky_gi, linear_repeat, uv, 0.0f);
    float4 ha = gpu_sample_level (horizon_a, linear_repeat, uv, 0.0f);
    float4 hb = gpu_sample_level (horizon_b, linear_repeat, uv, 0.0f);
    float4 seen = { 0.0f, 0.0f, 0.0f, 0.0f };
    // Four elevation bands, each with eight staggered azimuths.
    for (unsigned ray = 0u; ray < 32u; ++ray) {
      float tier = gpu_floor (float (ray) / 8.0f);
      float turn = 0.7853982f * (float (ray) + 0.25f * tier);
      float rise2 = 0.25f * (tier + 0.5f);
      float rise = gpu_sqrt (rise2);
      float run = gpu_sqrt (1.0f - rise2);
      float3 dir = { run * gpu_cos (turn), rise, run * gpu_sin (turn) };
      float hill = horizon_at (ha, hb, dir);
      float clear = gpu_clamp (tier + 1.0f - 4.0f * hill * hill, 0.0f, 1.0f);
      float2 stride = (1.0f / rise) * swizzle (dir, 0, 2);
      float leaves = 0.0f;
      for (unsigned step = 0u; step < 14u; ++step) {
        float h = 2.0f * (float (step) + 0.5f);
        float2 at = (cell + 0.5f * h * stride) / 256.0f;
        float4 tap = gpu_sample_level (foliage, linear_clamp, at, 0.0f);
        leaves += h < 7.0f    ? tap.x
                  : h < 14.0f ? tap.y
                  : h < 21.0f ? tap.z
                              : tap.w;
      }
      float through = clear * gpu_exp (-leaves / rise);
      seen = seen + rgba (dir * through, through);
    }
    float3 bent = normalize (rgb (seen) + float3 { 0.0f, 0.001f, 0.0f });
    sky = { encode_signed_byte (bent.x),
            encode_signed_byte (bent.z),
            seen.w / 32.0f,
            far.w };
  }
  return sky;
}
