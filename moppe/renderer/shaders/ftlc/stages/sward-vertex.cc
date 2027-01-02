#include "grass_medium.hh"

struct SwardVertex {
  float4 position;
  float3 to_fragment, ground_position, ground_normal, sway_axis, tint;
  float2 grain_xz;
  float4 medium, cover, here, then;
};

float feature_pixels (float metres, float focal, float distance) {
  return metres * focal / gpu_max (distance, 0.5f);
}

// Each warped 11 m cell carries one species. Only the share of heads
// too small to resolve contributes to the colour of the volume.
float3 flower_tint (const float2& xz,
                    const GrassMedium& g,
                    float focal,
                    float distance) {
  float wander = value_noise (xz * 0.117f);
  float2 warped = xz + float2 { 7.9f, -6.1f } * (wander - 0.5f);
  float2 cell = gpu_floor (warped / 11.0f);
  unsigned x = lattice_index (cell.x);
  unsigned z = lattice_index (cell.y);
  float choice = plant_hash (x, z, 29u);
  float rich = plant_hash (x, z, 31u);
  float field = value_noise (warped * 0.22f);
  float colony = gpu_smoothstep (placement_mix (0.62f, 0.28f, rich),
                                 placement_mix (0.81f, 0.49f, rich),
                                 field);
  float open = 1.0f - gpu_smoothstep (0.20f, 0.68f, g.forest_cover);
  float damp = gpu_smoothstep (0.06f, 0.20f, g.moisture) *
               (1.0f - gpu_smoothstep (0.82f, 0.99f, g.moisture));
  float sward = gpu_smoothstep (0.12f, 0.40f, g.leaf_area * (1.0f - g.heather));
  float presence = colony * open * damp * sward;
  float3 tint = choice < 0.30f   ? float3 { 0.93f, 0.93f, 0.86f }
                : choice < 0.56f ? float3 { 0.97f, 0.78f, 0.14f }
                : choice < 0.80f ? float3 { 0.44f, 0.46f, 0.88f }
                                 : float3 { 0.88f, 0.46f, 0.62f };
  float diameter =
    choice < 0.30f
      ? 0.105f
      : (choice < 0.56f ? 0.058f : (choice < 0.80f ? 0.044f : 0.066f));
  float luma = dot (tint, float3 { 0.299f, 0.587f, 0.114f });
  float3 wash = mix (float3 { luma, luma, luma }, tint, 0.55f);
  float pixels = feature_pixels (diameter, focal, distance);
  return mix (g.blade_tint,
              wash * 0.81f,
              0.21f * presence *
                (1.0f - gpu_smoothstep (0.43f, 1.19f, pixels)));
}

float3 ensemble_axis (const float2& xz, const float3& normal, float time) {
  float down = dot (xz, float2 { 0.83f, 0.56f });
  float across = dot (xz, float2 { -0.56f, 0.83f });
  float broad = wind_pressure (xz, time);
  float2 p = { down * 0.212f - time * 0.69f, across * 0.102f + 0.65f * broad };
  float front = gpu_smoothstep (0.34f, 0.84f, value_noise (p));
  float2 q = { down * 0.56f - time * 1.17f,
               across * 0.53f + 0.38f * front + time * 0.19f };
  float pulse = value_noise (q);
  float surge = 0.09f + 0.42f * broad + 0.34f * front + 0.066f * pulse;
  float3 up = mix (normalize (normal), float3 { 0.0f, 1.0f, 0.0f }, 0.72f);
  return normalize (up + float3 { 0.83f, 0.0f, 0.56f } * (0.24f * surge));
}

SwardVertex shader_entry (unsigned index,
                          unsigned instance,
                          Uniform<Frame, 0> frame,
                          Uniform<Grass, 1> grass,
                          Storage<unsigned, 2> tiles,
                          Uniform<Terrain, 4> terrain,
                          Texture2D<16> heights,
                          Texture2D<17> normals,
                          Texture2D<18> water_levels,
                          Texture2D<19> detail,
                          Texture2D<20> more_plants,
                          Texture2D<21> plants,
                          Texture2D<22> landscape,
                          Texture2D<23> ground,
                          Texture2D<25> closure,
                          Texture2D<26> litter,
                          Texture2D<27> scars,
                          Texture2D<28> bedrock,
                          Sampler<49> linear_repeat) {
  // Each patch stores its cell and the 5x5 heights surveyed on the bank.
  unsigned at = instance * 27u;
  float2 cell = { gpu_as_float (gpu_load (tiles, at)),
                  gpu_as_float (gpu_load (tiles, at + 1u)) };
  float2 corner = { float (index % 5u), float (index / 5u) };
  float2 xz = (cell + corner / 4.0f) * grass.value.window.w;
  float height = gpu_as_float (gpu_load (tiles, at + 2u + index));
  float4 lattice = grass.value.lattice;
  float2 field = field_uv (xz, lattice);
  float2 uv = field + 0.5f / lattice.w;
  float3 normal = normalize (normal_at (normals, linear_repeat, uv));
  float4 soil = gpu_sample_level (ground, linear_repeat, uv, 0.0f);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float rim = local_shore (heights,
                           water_levels,
                           soil.x,
                           field * extent,
                           height,
                           normal,
                           extent,
                           terrain.value.scale);
  float4 land = gpu_sample_level (landscape, linear_repeat, uv, 0.0f);
  float4 stand = grass.value.stand_field;
  float2 forest = xz * swizzle (stand, 1, 2);
  float cover = gpu_sample_level (closure, linear_repeat, forest, 0.0f).x;
  float leaves = gpu_sample_level (litter, linear_repeat, forest, 0.0f).x;
  float4 habitat = grass.value.habitat;
  GrassMedium g = read_grass_medium (
    xz,
    land,
    float4 { rim, soil.y, soil.z, soil.w },
    normal.y,
    terrain_rise (height, frame.value.relief),
    habitat.y,
    float2 { placement_mix (land.w, cover, stand.x), leaves * stand.x },
    read_heath (detail, linear_repeat, field, lattice),
    gpu_sample_level (plants, linear_repeat, uv, 0.0f),
    gpu_sample_level (more_plants, linear_repeat, uv, 0.0f),
    gpu_sample_level (scars, linear_repeat, uv, 0.0f),
    gpu_sample_level (bedrock, linear_repeat, uv, 0.0f));

  float3 eye = rgb (frame.value.camera_position);
  float3 point = { xz.x, height, xz.y };
  float3 offset = point - eye;
  float distance = gpu_sqrt (dot (offset, offset));
  float focal = habitat.w;
  float2 across = xz - swizzle (eye, 0, 2);
  float horizontal = gpu_sqrt (dot (across, across));
  float budget =
    1.0f - gpu_smoothstep (0.84f * habitat.z, 0.99f * habitat.z, horizontal);
  float dry = dry_shoots (heights,
                          water_levels,
                          xz * swizzle (lattice, 0, 1),
                          extent,
                          terrain.value.scale.y,
                          height);
  float resolved =
    gpu_smoothstep (0.225f, 1.16f, feature_pixels (0.018f, focal, distance));
  float fraction =
    (1.0f - resolved * budget) *
    gpu_smoothstep (0.28f, 1.15f, feature_pixels (0.42f, focal, distance));
  float weight = dry * fraction;
  float age = 0.5f;
  if (g.heather > 0.001f)
    age = value_noise (xz * 0.065f + float2 { 31.7f, 5.3f });
  float cushion =
    placement_mix (0.19f, 0.29f, gpu_smoothstep (0.25f, 0.40f, age));
  float lift = placement_mix (g.canopy_height, cushion, g.heather);
  float3 axis = ensemble_axis (xz, normal, frame.value.camera_position.w);
  float3 before = ensemble_axis (xz, normal, frame.value.relief.z);

  // Move the optical centroid with the wind, keeping roots on the soil.
  float centre = lift * weight * placement_mix (0.23f, 0.48f, g.leaf_area);
  float3 current = { axis.x * centre * 0.24f, centre, axis.z * centre * 0.24f };
  float3 previous = { before.x * centre * 0.24f,
                      centre,
                      before.z * centre * 0.24f };
  float4 here = frame.value.view_proj * rgba (offset + current, 1.0f);
  float3 past = (point - rgb (frame.value.previous_camera_position)) + previous;
  // Both grain transforms repeat at 40 m. Rebase before interpolation.
  float2 grain = xz - gpu_floor (swizzle (eye, 0, 2) * 0.025f) * 40.0f;
  return { forest_clip (here, frame.value.temporal),
           offset + current,
           point,
           normal,
           axis,
           flower_tint (xz, g, focal, distance),
           grain,
           { g.leaf_area, g.clump, g.fern, lift },
           { dry, g.heather, age, g.bank },
           here,
           frame.value.previous_view_proj * rgba (past, 1.0f) };
}
