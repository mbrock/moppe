#include "forest.hh"

// Preserve the bits of negative lattice coordinates without converting a
// negative float directly to unsigned. Each coordinate is already integral.
unsigned lattice_index (float cell) {
  unsigned magnitude = unsigned (gpu_abs (cell));
  return cell < 0.0f ? 0u - magnitude : magnitude;
}

float wind_hash (const float2& cell) {
  unsigned x = lattice_index (cell.x);
  unsigned y = lattice_index (cell.y);
  unsigned seed = (x * 0x9e3779b9u) ^ (y * 0x85ebca6bu);
  unsigned a = (seed ^ (seed >> 16u)) * 0x7feb352du;
  unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
  unsigned h = b ^ (b >> 16u);
  return float (h & 0x00ffffffu) / 16777216.0f;
}

// Sample the moving pressure field at the root so the crown moves as a unit.
float wind_pressure (const float2& xz, float time) {
  float2 air = xz * 0.083f - float2 { 0.83f, 0.56f } * (time * 0.249f);
  float2 cell = gpu_floor (air);
  float2 f = gpu_fract (air);
  float2 u = f * (f * (3.0f - f * 2.0f));
  float a = wind_hash (cell);
  float b = wind_hash (cell + float2 { 1.0f, 0.0f });
  float c = wind_hash (cell + float2 { 0.0f, 1.0f });
  float d = wind_hash (cell + float2 { 1.0f, 1.0f });
  float noise = mix (mix (a, b, u.x), mix (c, d, u.x), u.y);
  return gpu_smoothstep (0.13f, 0.89f, noise);
}

float3 wind_offset (const float3& root,
                    const float3& point,
                    float bend,
                    float flutter,
                    float time) {
  float pressure = wind_pressure (swizzle (root, 0, 2), time);
  float phase = dot (swizzle (point, 0, 2), float2 { 0.24f, 0.37f });
  float bough = gpu_sin (time * 3.9f + phase + 2.6f * pressure);
  float flick = gpu_sin (time * 8.4f + phase * 4.1f + point.y * 1.9f + bough);
  float lean = 0.26f * bend * (0.06f + pressure * (0.87f + 0.18f * bough));
  float shake = 0.11f * flutter * (0.13f + 0.87f * pressure);
  return { 0.83f * lean + (0.62f * bough + 0.44f * flick) * shake,
           -(0.15f * lean + 0.10f * gpu_abs (bough) * shake),
           0.56f * lean + (0.47f * bough - 0.38f * flick) * shake };
}

float4 forest_shadow_vertex (unsigned index,
                             unsigned instance,
                             Uniform<Caster, 0> caster,
                             Uniform<Forest, 1> forest,
                             Uniform<Draw, 2> draw,
                             Storage<float4, 3> visible,
                             Storage<unsigned, 4> candidates,
                             Storage<float4, 5> archetypes) {
  unsigned first = tree_start (candidates, draw.value.class_.x, instance);
  float4 root_height = gpu_load (visible, first);
  float4 right_radius = gpu_load (visible, first + 1u);
  float4 up_trunk = gpu_load (visible, first + 2u);
  float4 shear_lift = gpu_load (visible, first + 3u);
  float4 wind_kind = gpu_load (visible, first + 4u);
  float3 root = swizzle (root_height, 0, 1, 2);
  float3 right = swizzle (right_radius, 0, 1, 2);
  float3 up = swizzle (up_trunk, 0, 1, 2);
  float3 forward = cross (right, up);

  // The fractional part of the packed LOD fade raises the crown in a
  // closed stand. The trunk and the crown have different radial scales.
  unsigned base = index * 3u;
  float4 vertex = gpu_load (archetypes, base);
  float4 detail = gpu_load (archetypes, base + 2u);
  bool trunk = vertex.w < 0.5f;
  float lift = gpu_fract (gpu_abs (shear_lift.w));
  float y = gpu_max (vertex.y, 0.0f);
  float fraction = vertex.y + (detail.w > 0.5f ? (1.0f - y) * y * lift : 0.0f);
  float height = fraction * root_height.w;
  float radius = trunk ? up_trunk.w : right_radius.w;
  float3 offset =
    right * (vertex.x * radius) + up * height + forward * (vertex.z * radius);

  // Follow the bank at the foot of the trunk, fading out below the boughs.
  float weight = trunk ? 1.0f - gpu_smoothstep (0.18f, 1.45f, height) : 0.0f;
  float3 shear = swizzle (shear_lift, 0, 1, 2) * weight;
  float3 local = offset + float3 { 0.0f, dot (offset, shear), 0.0f };

  float3 point = root + local;
  float rise = gpu_clamp (fraction, 0.0f, 1.0f);
  float bend = 0.28f * (rise * rise);
  float flutter = detail.z * 0.28f;
  float fade = wind_kind.x;
  float4 focus = caster.value.focus;
  float3 sway = fade > 0.001f
                  ? wind_offset (root, point, bend, flutter, focus.w) * fade
                  : float3 { 0.0f, 0.0f, 0.0f };
  float3 relative = (root - swizzle (focus, 0, 1, 2)) + local + sway;
  return clip (caster.value.light_view * rgba (relative, 1.0f));
}
