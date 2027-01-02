#pragma once

#include "temporal.hh"

// FTLC parses this prefix once for live edits to present_fragment.
struct PresentVertex {
  float4 position;
  float2 uv;
};

PresentVertex present_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  return { { corner.x, -corner.y, 0.0f, 1.0f },
           { corner.x * 0.5f + 0.5f, 0.5f - corner.y * 0.5f } };
}

float view_depth (float z, const float4& planes) {
  return planes.x * planes.y / (z * (planes.y - planes.x) + planes.x);
}

float3 neighbours (const Texture2D<16>& image,
                   const Sampler<48>& linear,
                   const float2& uv,
                   const float2& a,
                   const float2& b) {
  return 0.25f * (rgb (gpu_sample_level (image, linear, uv + a, 0.0f)) +
                  rgb (gpu_sample_level (image, linear, uv - a, 0.0f)) +
                  rgb (gpu_sample_level (image, linear, uv + b, 0.0f)) +
                  rgb (gpu_sample_level (image, linear, uv - b, 0.0f)));
}

float luminance (const float3& c) {
  return dot (c, float3 { 0.2126f, 0.7152f, 0.0722f });
}

float least_channel (const float3& c) {
  return gpu_min (c.x, gpu_min (c.y, c.z));
}

float peak_channel (const float3& c) {
  return gpu_max (c.x, gpu_max (c.y, c.z));
}

// Ease all channels towards grey together when the weakest one approaches
// zero. Clipping just that channel would lose shading in saturated colours.
float3 hold_gamut (const float3& c) {
  float luma = gpu_max (luminance (c), 1e-5f);
  float reach = (luma - least_channel (c)) / luma;
  float over = gpu_max ((reach - 0.45f) / 0.43f, 0.0f);
  float held = 0.45f + 0.43f * (over / (1.0f + over));
  float share = over > 0.0f ? held / reach : 1.0f;
  return mix (float3 { luma, luma, luma }, c, share);
}

float3 agx_curve (const float3& x) {
  float3 x2 = x * x;
  float3 x4 = x2 * x2;
  return 15.5f * (x4 * x2) - 40.14f * (x4 * x) + 31.96f * x4 -
         6.868f * (x2 * x) + 0.4298f * x2 + 0.1191f * x - 0.00232f;
}

// AgX inset and outset around a 14.5-stop log exposure range. The Punchy
// look returns display-encoded colour, including its contrast and saturation.
float3 tonemap (const float3& hdr) {
  float3 c = gpu_max (hdr * 1.45f, 1e-6f);
  float3 inset = { 0.84247906f * c.r + 0.07843360f * c.g + 0.07922375f * c.b,
                   0.04232824f * c.r + 0.87846864f * c.g + 0.07916613f * c.b,
                   0.04237565f * c.r + 0.07843360f * c.g + 0.87914297f * c.b };
  float3 safe = gpu_max (inset, 1e-6f);
  float3 ln = { gpu_log (safe.r), gpu_log (safe.g), gpu_log (safe.b) };
  float3 ev = ln * 1.44269504f;
  float3 logged = gpu_clamp ((ev + 11.25f) / 14.5f, 0.0f, 1.0f);
  float3 v = gpu_clamp (agx_curve (logged), 0.0f, 1.0f);
  float3 outset = { 1.19687900f * v.r - 0.09802088f * v.g - 0.09902974f * v.b,
                    -0.05289685f * v.r + 1.15190313f * v.g - 0.09896118f * v.b,
                    -0.05297163f * v.r - 0.09804345f * v.g +
                      1.15107367f * v.b };
  float3 punchy = gpu_pow (gpu_clamp (hold_gamut (outset), 0.0f, 1.0f), 1.34f);
  float y = luminance (punchy);
  float3 saturated = mix (float3 { y, y, y }, punchy, 1.16f);
  return gpu_clamp (hold_gamut (saturated), 0.0f, 1.0f);
}
