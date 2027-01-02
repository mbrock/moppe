#include "bilateral.hh"
#include "diffuse.hh"

Screen diffuse_apply_vertex (unsigned index) {
  return fullscreen (index);
}

float4 diffuse_apply_fragment (float2 uv,
                               FragCoord pixel,
                               Uniform<Bounce, 1> bounce,
                               Texture2D<16> incident,
                               Texture2D<17> geometry,
                               Depth2D<18> scene_depth,
                               Texture2D<19> base_metal,
                               Texture2D<20> normal_rough) {
  float4 planes = bounce.value.planes;
  float4 gather = bounce.value.gather;
  float2 centre = gpu_floor (swizzle (pixel.value, 0, 1));
  float depth = view_depth (gpu_texel (scene_depth, centre),
                            float4 { 0.0f, 0.0f, planes.x, planes.y });
  float4 surface = gpu_texel (normal_rough, centre);
  float3 normal = rgb (surface);
  float4 material = gpu_texel (base_metal, centre);
  float3 diffuse = rgb (material) * (1.0f - material.w);

  // Upsample incident light, keeping the receiver's full-resolution albedo.
  float4 light = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (depth < 80.0f) {
    float2 position = 0.5f * centre;
    float2 cell = gpu_floor (position + 0.5f);
    float2 edge = swizzle (gather, 0, 1) - 1.0f;
    float scale = 1.0f / gpu_max (0.18f, depth);
    float weight = 0.0f;
    for (unsigned k = 0u; k < 9u; ++k) {
      float2 offset = { float (k % 3u) - 1.0f, float (k / 3u) - 1.0f };
      float2 p = cell + offset;
      float2 at = gpu_clamp (p, float2 { 0.0f, 0.0f }, edge);
      float2 d = p - position;
      float4 tap = gpu_texel (geometry, at);
      float face = dot (normal, rgb (tap));
      float rel = gpu_abs (tap.w - depth) * scale;
      float same = (1.0f - gpu_smoothstep (0.006f, 0.049f, rel)) *
                   gpu_smoothstep (0.48f, 0.94f, face);
      float w = same / (1.0f + 1.45f * dot (d, d));
      light = light + w * untag_light (gpu_texel (incident, at));
      weight = weight + w;
    }
    light = light / gpu_max (0.25f, weight);
  }

  float fade = 1.0f - gpu_smoothstep (40.0f, 80.0f, depth);
  float3 bounce_light = diffuse * rgb (light) * fade * planes.w;
  float loss = fade * light.w;
  float view = gather.z;
  float gap = 1.0f - loss;
  float visibility = view > 5.5f ? gap * gap * gap : gap;
  float3 white = { 1.0f, 1.0f, 1.0f };
  float3 debug = view < 1.5f   ? rgb (material)
                 : view < 2.5f ? 0.5f + normal * 0.5f
                 : view < 3.5f ? white * surface.w
                 : view < 4.5f ? 6.0f * bounce_light
                               : white * visibility;
  return view < 0.5f ? rgba (bounce_light, loss) : rgba (debug, 1.0f);
}
