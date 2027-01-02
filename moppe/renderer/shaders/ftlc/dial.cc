#include "hud_quad.hh"

struct Dial {
  float4x4 projection;
  float4 placement;
  float4 relief;
  float4 bearing;
  float4 lighting;
  float4 finish;
};

struct DialVertex {
  float4 position;
  float2 local;
};

DialVertex dial_vertex (unsigned index, Uniform<Dial, 0> dial) {
  float4 relief = dial.value.relief;
  float4 placement = dial.value.placement;
  float half_height = relief.z < 0.001f ? relief.x + 0.23f : 1.23f;
  float2 p = (quad_corner (index) - float2 { 0.5f, 0.49f }) *
             float2 { 2.46f, 2.0f * half_height };
  float2 at = swizzle (placement, 0, 1) + placement.z * p;
  return { hud_clip (dial.value.projection, at), p };
}

// Fold the angle to the active sector before evaluating the minimax
// polynomial, keeping the divisions continuous through the negative axis.
float dial_angle (const float2& v, const float2& axis) {
  float x = dot (v, axis);
  float y = gpu_abs (dot (v, float2 { -axis.y, axis.x }));
  float z =
    gpu_min (gpu_abs (x), y) / gpu_max (0.00001f, gpu_max (gpu_abs (x), y));
  float q = z * z;
  float a =
    z * (0.999866f + q * (-0.3302995f +
                          q * (0.180141f + q * (-0.085133f + q * 0.0208351f))));
  float b = y > gpu_abs (x) ? 1.57079633f - a : a;
  return x < 0.0f ? 3.14159265f - b : b;
}

float dial_ink (float dist, float half_width, float aa) {
  return 1.0f -
         gpu_smoothstep (half_width - aa, half_width + aa, gpu_abs (dist));
}

// For paired choices separate the end caps. A zero span gives a circle.
float dial_distance (const float2& p, float span) {
  float2 d = { gpu_max (0.0f, gpu_abs (p.x) - span), p.y };
  return span + gpu_sqrt (dot (d, d));
}

float4 dial_fragment (float2 local, Uniform<Dial, 0> dial) {
  float4 relief = dial.value.relief;
  float4 bearing = dial.value.bearing;
  float4 lighting = dial.value.lighting;
  float4 finish = dial.value.finish;
  float boss = relief.z;
  bool paired = boss < 0.001f;
  float ratio = relief.x;
  float span = paired ? 1.0f - ratio : 0.0f;
  float2 p = paired ? local
                    : float2 { local.x * ratio, local.y } /
                        gpu_max (0.3f, ratio + local.y * relief.y);
  float r = dial_distance (p, span);
  float px = dial.value.placement.w;
  float aa = 0.7f * px;
  float lift = relief.w;
  float2 axis = swizzle (bearing, 0, 1);
  float a = paired ? 0.0f : dial_angle (p, axis);
  float step_angle = 6.28318531f / gpu_max (1.0f, bearing.z);
  float seam = paired
                 ? gpu_abs (p.x)
                 : r * step_angle * gpu_abs (gpu_fract (a / step_angle) - 0.5f);
  float edge = paired ? dot (p, axis) : r * (step_angle * 0.5f - a);
  float active = gpu_smoothstep (-aa, aa, edge);
  float ring = gpu_smoothstep (boss - aa, boss + aa, r);
  float chosen = active * ring;

  float key = dot (p, swizzle (lighting, 0, 1));
  float3 sky = mix (float3 { 1.0f, 1.0f, 1.0f }, rgb (finish), 0.44f);
  float3 ink = sky * mix (float3 { 0.045f, 0.059f, 0.112f },
                          float3 { 0.167f, 0.194f, 0.255f },
                          0.32f + 0.31f * key);
  float3 ground = mix (ink * 0.7f, ink, ring);
  float3 light = mix (
    ground, float3 { 0.426f, 0.306f, 0.17f }, chosen * (0.68f + 0.19f * lift));
  float rule = dial_ink (seam, 0.52f * px, aa) *
               gpu_smoothstep (boss, boss + 0.065f, r) *
               (1.0f - gpu_smoothstep (0.925f, 0.98f, r));
  float rim = gpu_max (dial_ink (r - 0.994f, 0.46f * px, aa),
                       dial_ink (r - boss, 0.44f * px, aa));
  float3 brass = mix (float3 { 0.72f, 0.47f, 0.23f },
                      float3 { 1.0f, 0.885f, 0.592f },
                      0.5f + 0.48f * key);
  float inlay = dial_ink (r - 0.96f, 0.54f * px, aa);
  float ticks =
    dial_ink (r - 0.954f, 0.021f, aa) * dial_ink (seam, 1.4f * px, aa);
  float3 face =
    mix (light,
         brass,
         gpu_max (gpu_max (0.85f * rim, ticks), 0.18f * rule + 0.56f * inlay));
  float width = 0.006f + 0.005f * lift;
  float stroke = paired ? dial_ink (edge - 0.47f, 0.157f, aa) *
                            dial_ink (p.y - (ratio - 0.023f), width, aa)
                        : gpu_smoothstep (0.015f, 0.052f, edge) *
                            dial_ink (r - 0.979f, width, aa);
  float3 paper = mix (face, float3 { 0.997f, 0.848f, 0.562f }, stroke);
  float cover =
    dial_ink (r, 1.0f, aa) *
    (0.84f + 0.046f * lighting.z + 0.07f * (1.0f - ring) + 0.09f * chosen);
  float shadow_r = dial_distance (p - float2 { 0.0f, 0.044f }, span);
  float shadow = 0.35f * (1.0f - gpu_smoothstep (0.858f, 1.16f, shadow_r));
  float alpha = cover + shadow * (1.0f - cover);
  return hud_color (
    paper * (cover / gpu_max (0.0001f, alpha)), alpha, finish.w);
}
