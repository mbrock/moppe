#include "forest.hh"

// The seven visible crown slices reserve more room than the flowers
// and the five shadow slices that follow them (grass.lisp).
unsigned botanical_base (unsigned slice) {
  unsigned crowns = slice < 32u ? 0u : (slice < 39u ? slice - 32u : 7u);
  return (slice - crowns) * 8192u + crowns * 32768u;
}

float3 shrub_stretch (unsigned slice, float hue) {
  unsigned crown = slice >= 39u ? slice - 5u : slice;
  unsigned form = slice >= 32u
                    ? crown - 32u + 16u
                    : (slice >= 23u && slice < 30u ? slice - 7u : slice);
  float3 juniper =
    mix (float3 { 1.28f, 0.52f, 1.14f }, float3 { 0.68f, 1.61f, 0.63f }, hue);
  float3 thorn = { 0.83f + 0.36f * hue,
                   1.0f,
                   0.79f + 0.42f * gpu_fract (5.7f * hue) };
  return form == 20u ? juniper
                     : (form == 19u ? thorn : float3 { 1.0f, 1.0f, 1.0f });
}

float shoot_tilt (float packed) {
  return gpu_floor (packed / 32768.0f) / 255.0f - 1.0f;
}

// Below the slope bits, nine bits of surge and six of eddy.
float3 shoot_sway (const float3& root, float flex, float packed) {
  float wind = 512.0f * gpu_fract (packed / 32768.0f);
  float surge = gpu_floor (wind) * 0.002f;
  float eddy = (64.0f * gpu_fract (wind) - 31.0f) * 0.004f;
  float phase = dot (swizzle (root, 0, 2), float2 { 8.21f, 13.41f });
  float lean = 0.24f * (0.33f * flex) * (0.91f + 0.13f * gpu_sin (phase));
  float turn = eddy * (lean + 0.22f * (0.11f * flex));
  return { 0.83f * surge * lean - 0.56f * turn,
           -0.26f * surge * surge * lean,
           0.56f * surge * lean + 0.83f * turn };
}

float4 shrub_shadow_vertex (unsigned index,
                            unsigned instance,
                            Uniform<Caster, 0> caster,
                            Storage<float4, 2> instances,
                            Uniform<Draw, 3> draw,
                            Storage<float4, 5> meshes) {
  unsigned slice = unsigned (draw.value.class_.x + 0.5f);
  unsigned first = (botanical_base (slice) + instance) * 2u;
  float4 pose = gpu_load (instances, first);
  float4 motion = gpu_load (instances, first + 1u);
  float3 root = rgb (pose);
  float hue = motion.w;
  float4 vertex = gpu_load (meshes, index * 3u);
  float lane = gpu_load (meshes, index * 3u + 2u).w;
  float flex = vertex.w == 7.0f ? gpu_floor (lane / 16384.0f) / 1023.0f : lane;
  float3 p = rgb (vertex) * pose.w * shrub_stretch (slice, hue);
  float cy = gpu_cos (motion.x);
  float sy = gpu_sin (motion.x);
  float3 offset = { p.x * cy - p.z * sy, p.y, p.x * sy + p.z * cy };
  float gx = shoot_tilt (motion.y);
  float gz = shoot_tilt (motion.z);
  float3 lean = { (gx * 0.28f + (hue - 0.5f) * 0.16f) * p.y,
                  0.0f,
                  (gz * 0.28f + (gpu_fract (hue * 7.13f) - 0.5f) * 0.16f) *
                    p.y };
  float3 wind = shoot_sway (root, flex, motion.y);
  float3 rel = (root - rgb (caster.value.focus)) + offset + lean + wind;
  return clip (caster.value.light_view * rgba (rel, 1.0f));
}
