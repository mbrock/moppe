#pragma once

#include "grass_medium.hh"
#include "plant_cull.hh"
#include "plant_light.hh"

struct SwardVertex {
  float4 position;
  float3 to_fragment, ground_position, ground_normal, sway_axis, tint;
  float2 grain_xz;
  float4 medium, cover, here, then;
};

inline float blade_budget (float horizontal, float reach) {
  return 1.0f - gpu_smoothstep (0.84f * reach, 0.99f * reach, horizontal);
}

inline float canopy_fraction (float focal, float distance, float budget) {
  float resolved =
    gpu_smoothstep (0.225f, 1.16f, feature_pixels (0.018f, focal, distance));
  return (1.0f - resolved * budget) *
         gpu_smoothstep (0.28f, 1.15f, feature_pixels (0.42f, focal, distance));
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
  float surge = wind_gust (xz, time).x;
  float3 up = mix (normalize (normal), float3 { 0.0f, 1.0f, 0.0f }, 0.72f);
  return normalize (up + float3 { 0.83f, 0.0f, 0.56f } * (0.24f * surge));
}

SwardVertex SWARD_VERTEX (unsigned index,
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
  float budget = blade_budget (horizontal, habitat.z);
  float dry = dry_shoots (heights,
                          water_levels,
                          xz * swizzle (lattice, 0, 1),
                          extent,
                          terrain.value.scale.y,
                          height);
  float weight = dry * canopy_fraction (focal, distance, budget);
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

inline float sward_path (const float3& axis, const float3& ray, float clump) {
  float mu = gpu_abs (dot (normalize (axis), normalize (ray)));
  float area =
    mix (0.22f, 0.68f, gpu_sqrt (gpu_clamp (1.0f - mu * mu, 0.0f, 1.0f)));
  float limited = area / mix (2.55f, 3.15f, gpu_clamp (clump, 0.0f, 1.0f));
  return area / gpu_sqrt (mu * mu + limited * limited);
}

// The four lobes share a tilt about the axis; weight each by how
// squarely it faces the viewer. Leaves catch light from either side.
inline float4 sward_lobes (const float3& up,
                           const float3& tangent,
                           const float3& bitangent,
                           const float3& dir) {
  float a = 0.872506f * dot (up, dir);
  float t = 0.488603f * dot (tangent, dir);
  float b = 0.488603f * dot (bitangent, dir);
  return gpu_abs (float4 { a + t, a + b, a - t, a - b });
}

inline float3 sward_radiance (const Uniform<Frame, 0>& frame,
                              const float3& tint,
                              const float3& axis,
                              const float3& view,
                              const float3& sky,
                              float visibility,
                              float sun_mean,
                              const float3& lamp_fill) {
  float3 sun = rgb (frame.value.sun_direction);
  float3 diffuse = rgb (frame.value.sun_diffuse);
  float3 base = gpu_pow (tint * (0.58f + 0.66f * 0.72f), 2.2f);
  float3 up = normalize (axis);
  float3 helper = gpu_abs (up.y) < 0.92f ? float3 { 0.0f, 1.0f, 0.0f }
                                         : float3 { 1.0f, 0.0f, 0.0f };
  float3 tangent = normalize (cross (helper, up));
  float3 bitangent = normalize (cross (up, tangent));
  float4 weight = 0.12f + sward_lobes (up, tangent, bitangent, view);
  float4 facing = sward_lobes (up, tangent, bitangent, sun);
  float mean =
    dot (weight, facing) /
    gpu_max (dot (weight, float4 { 1.0f, 1.0f, 1.0f, 1.0f }), 0.001f);
  float toward = gpu_clamp (dot (view, sun), 0.0f, 1.0f);
  float3 reflected = base * diffuse * (mean * sun_mean);
  float3 transmitted =
    gpu_sqrt (base) * diffuse * float3 { 0.92f, 1.0f, 0.24f } *
    (0.14f * sun_mean * (0.20f + 0.80f * toward * toward * toward));
  float along = dot (up, normalize (sun - view));
  float axial = gpu_sqrt (gpu_clamp (1.0f - along * along, 0.0f, 1.0f));
  float sheen = gpu_pow (axial, 10.0f) * (0.12f + 0.88f * toward * toward);
  float3 shine = rgb (frame.value.sun_specular) * (0.055f * sheen * sun_mean);
  return base * (sky + lamp_fill) +
         (reflected + transmitted + shine) * visibility;
}

// The two octaves of a ling cushion have different axes. Rotate the
// gradient back to the same world space as the individual shoots.
inline float3 ling_profile (const float2& xz) {
  float3 a = value_noise_gradient (xz * 1.24f);
  float2 u = { 0.8f, -0.6f };
  float2 v = { 0.6f, 0.8f };
  float3 b = value_noise_gradient (float2 { dot (xz, u), dot (xz, v) } * 3.18f);
  float2 slope = u * b.y + v * b.z;
  float2 gradient = swizzle (a, 1, 2) * 1.0168f + slope * 1.0812f;
  return { 0.82f * a.x + 0.34f * b.x - 0.08f, gradient.x, gradient.y };
}

struct SwardRay {
  float3 start, view, ground, normal, axis;
  float column, lift, clump, ling, age;
};

// Density, lateral gradient and height in the column at one ray step.
inline float4 sward_sample (const SwardRay& ray, float along) {
  float3 point = ray.start + ray.view * along;
  float h =
    gpu_clamp (dot (point - ray.ground, ray.normal) / ray.column, 0.0f, 1.0f);
  float2 rest =
    swizzle (point, 0, 2) - swizzle (ray.axis, 0, 2) * (ray.lift * h * 0.24f);
  float basal = 0.62f + 0.88f * (1.0f - h);
  float upper = 0.34f * gpu_smoothstep (0.48f, 0.82f, h);
  // Warp the grass by height but keep the gaps between woody stems.
  float2 warp = { 3.7f * h, -2.9f * h };
  float woody = gpu_smoothstep (0.02f, 0.70f, ray.ling);
  float3 lawn = { 0.5f, 0.0f, 0.0f };
  float3 tips = { 0.5f, 0.0f, 0.0f };
  float broad = 0.5f;
  if (woody < 1.0f) {
    lawn = value_noise_gradient (rest * 1.35f + warp);
    broad = value_noise (rest * 0.31f + float2 { 11.3f, 7.1f } - warp * 0.42f);
  }
  if (woody > 0.0f)
    tips = ling_profile (rest);
  float3 fine = mix (lawn, tips, woody);
  float crown = gpu_smoothstep (0.30f, 0.75f, fine.x) *
                (1.0f - 0.85f * gpu_smoothstep (0.70f, 0.85f, ray.age) *
                          gpu_smoothstep (0.80f, 0.93f, fine.x));
  float leaf = gpu_smoothstep (0.0f, 0.27f, crown) *
               gpu_smoothstep (h - 0.44f, h + 0.06f, crown);
  float density = (basal + upper) * mix (0.72f, 1.28f, fine.x) *
                  mix (0.86f, 1.14f, mix (broad, 0.5f, woody)) *
                  mix (0.94f, 1.06f, ray.clump);
  float2 gradient = swizzle (fine, 1, 2) *
                    (1.35f * (basal + upper) * mix (0.56f, 0.62f, ray.ling));
  return { density * mix (1.0f, leaf, ray.ling), gradient.x, gradient.y, h };
}

inline float3 sward_source (const float3& radiance,
                            const float4& sample,
                            const float3& axis,
                            const float3& sun,
                            float ling) {
  float3 normal =
    normalize (axis - float3 { sample.y, 0.0f, sample.z } * 0.38f);
  float reference =
    0.28f + 0.72f * gpu_clamp ((dot (axis, sun) + 0.12f) / 1.12f, 0.0f, 1.0f);
  float local =
    0.28f + 0.72f * gpu_clamp ((dot (normal, sun) + 0.12f) / 1.12f, 0.0f, 1.0f);
  float3 tint = mix (float3 { 1.0f, 1.0f, 1.0f },
                     float3 { 0.54f, 0.80f, 0.28f },
                     ling * (1.0f - gpu_smoothstep (0.27f, 0.67f, sample.w)));
  return radiance * mix (0.46f, 1.0f, sample.w) * tint *
         mix (1.08f, 0.86f, gpu_clamp (sample.x / 2.2f, 0.0f, 1.0f)) *
         gpu_clamp (local / reference, 0.68f, 1.32f);
}

inline float2 sward_tile (const float2& uv) {
  return gpu_fract (uv) * float2 { 0.2222222222f, 0.4444444444f } +
         float2 { 0.0138888889f, 0.0277777778f } + float2 { 0.25f, 0.0f };
}

// Reduce both stroke layers to their baked mean at the last mip.
inline float3 sward_grain (const Texture2D<19>& detail,
                           const Sampler<49>& repeat,
                           const float2& phase,
                           float footprint) {
  float2 p = phase * 0.025f;
  float2 ridge = { dot (p, float2 { 3.0f, 2.0f }),
                   dot (p, float2 { -5.0f, 8.0f }) };
  float2 reach = turn_uv (p, 1.0f, -1.0f);
  float level = 1.442695f * gpu_log (gpu_max (1.0f, footprint * 18.1f));
  float fine_level = level + 2.08f;
  float4 fine =
    gpu_sample_level (detail, repeat, sward_tile (ridge), fine_level);
  float4 mid = gpu_sample_level (detail, repeat, sward_tile (reach), level);
  float fine_w = 1.0f - gpu_smoothstep (4.0f, 6.0f, fine_level);
  float mid_w = 1.0f - gpu_smoothstep (4.0f, 6.0f, level);
  float leaves = (fine.w - 0.191f) * fine_w;
  float tufts = (mid.w - 0.191f) * mid_w;
  float crease = (mid.x - 0.388f) * mid_w;
  float strokes = leaves * 0.94f + tufts * 0.55f;
  float light = gpu_clamp (1.0f + strokes + 0.51f * crease, 0.62f, 1.72f);
  return float3 { 1.0f + strokes * 0.16f, 1.0f, 1.0f - strokes * 0.25f } *
         light;
}

struct SwardOut {
  float4 color, motion;
#ifdef SWARD_OVERLAY
  float4 base_metal, normal_rough;
#endif
};

SwardOut SWARD_FRAGMENT (float3 to_fragment,
                         float3 ground_position,
                         float3 ground_normal,
                         float3 sway_axis,
                         float3 tint,
                         float2 grain_xz,
                         float4 medium,
                         float4 cover,
                         float4 here,
                         float4 then,
                         Uniform<Frame, 0> frame,
                         Uniform<Grass, 1> grass,
                         Uniform<Terrain, 4> terrain,
                         Storage<float4, 5> road_segments,
                         Storage<unsigned, 6> road_index,
                         Uniform<Weather, 8> weather,
                         Storage<float, 10> cloud_shade,
                         Storage<float4, 11> light_data,
                         Storage<float4, 12> contacts,
                         Texture2D<16> heights,
                         Texture2D<18> water_levels,
                         Texture2D<19> detail,
                         Texture2D<23> ground,
                         Depth2D<24> shadow_map,
                         Texture2D<25> closure,
                         Texture2D<29> sky_gi,
                         Texture2D<30> horizon_a,
                         Texture2D<31> horizon_b,
                         Sampler<49> linear_repeat,
                         Sampler<51> shadow_compare) {
  // Read the rebased derivatives before any fragment can leave the quad.
  float2 dx = gpu_ddx (grain_xz);
  float2 dy = gpu_ddy (grain_xz);
  float3 face = cross (float3 { dx.x, gpu_ddx (ground_position.y), dx.y },
                       float3 { dy.x, gpu_ddy (ground_position.y), dy.y });
  float up = gpu_abs (face.y) / gpu_sqrt (gpu_max (1e-20f, dot (face, face)));
  float2 xz = swizzle (ground_position, 0, 2);
  float turf = medium.x;
  float clump = medium.y;
  float fern = medium.z;
  float lift = medium.w;
  float ling = cover.y;
  float age = cover.z;
  float bank = cover.w;
  float3 eye = rgb (frame.value.camera_position);
  float2 across = xz - swizzle (eye, 0, 2);
  float horizontal = gpu_sqrt (dot (across, across));
  float4 habitat = grass.value.habitat;
  float budget = blade_budget (horizontal, habitat.z);
  float distance = gpu_sqrt (dot (to_fragment, to_fragment));
  float reach = habitat.x;
  float focal = habitat.w;

  // Decide the share left by stems at the pixel, not across a diagonal
  // between a dry and a submerged corner of a patch.
  float4 lattice = grass.value.lattice;
  float2 field = field_uv (xz, lattice);
  float2 soil_uv = field + 0.5f / lattice.w;
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float lane = gpu_sample_level (ground, linear_repeat, soil_uv, 0.0f).x;
  float rim = local_shore (heights,
                           water_levels,
                           lane,
                           field * extent,
                           ground_position.y,
                           ground_normal,
                           extent,
                           terrain.value.scale);
  float shore = (rim * 2.0f - 1.0f) * 8.0f;
  float margin = gpu_smoothstep (0.52f, 3.1f, shore + 1.6f * (clump - 0.5f));
  float density_fraction =
    margin * cover.x * canopy_fraction (focal, distance, budget) *
    (1.0f - gpu_smoothstep (0.90f * reach, 0.995f * reach, horizontal));
  gpu_discard_if (lift < 0.006f ||
                  gpu_max (turf, gpu_max (bank, fern)) < 0.001f ||
                  density_fraction < 0.001f);

  float3 world = eye + to_fragment;
  float3 view = to_fragment / gpu_max (distance, 0.0001f);
  float3 axis = normalize (sway_axis);
  // A tread can be narrower than one triangle of the canopy.
  float4 road = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (distance < 400.0f)
    road =
      planting_road (xz, ground_position.y, terrain, road_segments, road_index);
  float3 offset = ground_position - eye;
  float flag = 1.0f;
  if (weather.value.rain.y > 0.5f) {
    float gap = flag_margin (swizzle (offset, 0, 2), weather);
    flag =
      gpu_max (gpu_smoothstep (16.0f, 22.0f, gpu_sqrt (dot (offset, offset))),
               1.0f - gpu_smoothstep (-0.22f, 0.02f, gap));
  }
  float slope = mix (up + 0.16f * (clump - 0.5f),
                     ground_normal.y,
                     gpu_smoothstep (32.0f, 75.0f, distance));
  float room = gpu_smoothstep (0.63f, 0.78f, slope) *
               contact_cover (contacts, offset) * flag;
  float open = room * yard_cover (xz, grass) *
               (1.0f - gpu_max (road.x, road.y)) * (1.0f - road.z);

  float site = 0.0f;
  if (bank > 0.01f) {
    float swale = value_noise (xz * 0.82f + float2 { 3.8f, 7.1f });
    float2 crest = { dot (xz, float2 { 0.60f, 0.80f }),
                     dot (xz, float2 { -0.8f, 0.60f }) };
    site = 0.64f * swale + 0.36f * value_noise (crest * 2.45f);
  }
  float mound = bank * gpu_smoothstep (0.25f, 0.735f, site);
  float patch = 0.0f;
  if (fern > 0.01f) {
    float local = value_noise (xz * 0.46f + float2 { 9.2f, -4.7f });
    float glade = value_noise (xz * 0.075f + float2 { -3.1f, 21.7f });
    patch = gpu_max (gpu_smoothstep (0.45f, 0.77f, local),
                     0.92f * gpu_smoothstep (0.50f, 0.66f, glade));
  }
  float resolved =
    gpu_smoothstep (0.35f, 1.55f, feature_pixels (0.048f, focal, distance));
  float fronds =
    fern * (1.0f - budget * resolved) * patch * (1.0f - 0.79f * mound);
  float leaf = gpu_max (turf, 0.44f * gpu_max (mound, fronds));
  float extinction = 3.65f * gpu_clamp (leaf, 0.0f, 1.0f) *
                     mix (0.88f, 1.12f, gpu_clamp (clump, 0.0f, 1.0f));
  // Missing shoots remove projected area, not optical depth. Scaling
  // depth instead leaves nearly opaque patches at grazing angles.
  float area =
    gpu_smoothstep (0.0f, 0.85f, leaf + bank * (site - 0.5f) * 0.37f);
  float fraction =
    gpu_clamp (density_fraction, 0.0f, 1.0f) * open * mix (0.32f, 1.0f, area);
  float depth = extinction * sward_path (axis, view, clump);
  float limit = fraction * (1.0f - gpu_exp (-depth));
  gpu_discard_if (fraction < 0.001f || limit < 0.002f);

  float3 sun = rgb (frame.value.sun_direction);
  float height = terrain_rise (world.y, frame.value.relief);
  float fog =
    gpu_clamp (1.0f -
                 gpu_exp (-gpu_pow (distance * frame.value.fog_color.w, 1.5f)),
               0.0f,
               1.0f) *
    mix (1.0f, 0.58f, gpu_smoothstep (0.36f, 0.82f, height));
  PlantLight light = plant_light (
    frame, world, closure, sky_gi, horizon_a, horizon_b, linear_repeat);
  float bias =
    1.86f * mix (0.065f, 1.0f, gpu_smoothstep (18.0f, 85.0f, distance));
  float2 shadow = plant_shadow (
    frame, shadow_map, shadow_compare, cloud_shade, to_fragment, world, bias);
  float canopy_far = mix (1.0f,
                          1.0f - 0.62f * light.closure,
                          (1.0f - shadow.y) * frame.value.world_gi.w);
  float cast =
    mix (1.0f, shadow.x, gpu_clamp (2.5f * (1.0f - fog), 0.0f, 1.0f)) *
    light.horizon * canopy_far;
  float3 sky = 0.5f * (plant_sky (frame, light, axis, cast) +
                       plant_sky (frame, light, -axis, cast));
  float sun_depth = extinction * sward_path (axis, sun, clump);
  float transmission =
    sun_depth < 0.001f ? 1.0f : (1.0f - gpu_exp (-sun_depth)) / sun_depth;
  float sun_mean = mix (0.92f, 1.0f, transmission);
  float3 tips = mix (tint, float3 { 0.583f, 0.529f, 0.281f }, 0.63f * mound);
  float3 tops = mix (tips, float3 { 0.362f, 0.425f, 0.169f }, 0.82f * fronds);
  float3 lamps =
    lamp_light (frame, light_data, world, float3 { 0.0f, 1.0f, 0.0f });
  float3 radiance =
    sward_radiance (frame, tops, axis, view, sky, cast, sun_mean, lamps);

  // Stop at the ground plane or the lateral correlation length, whichever
  // comes first. As the canopy shrinks, each sample pair draws together.
  float3 n = normalize (ground_normal);
  float column = gpu_max (dot (world - ground_position, n), 0.02f);
  float path = gpu_min (column / gpu_max (-dot (view, n), 0.025f),
                        mix (2.2f, 3.1f, gpu_clamp (clump, 0.0f, 1.0f)));
  float total = depth * mix (0.82f, 1.18f, mix (0.5f, site, bank));
  float pixel = distance / gpu_max (1.0f, focal);
  float spread =
    0.125f * gpu_smoothstep (2.5f, 5.0f, lift / gpu_max (0.0001f, pixel));
  SwardRay ray = { world,  view, ground_position, n,    axis,
                   column, lift, clump,           ling, age };
  float4 s0 = sward_sample (ray, path * (0.25f - spread));
  float4 s1 = s0;
  if (spread > 0.0f)
    s1 = sward_sample (ray, path * (0.25f + spread));
  float4 s2 = sward_sample (ray, path * (0.75f - spread));
  float4 s3 = s2;
  if (spread > 0.0f)
    s3 = sward_sample (ray, path * (0.75f + spread));

  // Keep all four optical depths, even when two positions coincide.
  // Normalising a heath gap to a full column would fill it with leaves.
  float sum = mix (s0.x + s1.x + s2.x + s3.x, 4.0f, ling);
  float c0 = 1.0f - gpu_exp (-(total * s0.x / sum));
  float c1 = 1.0f - gpu_exp (-(total * s1.x / sum));
  float c2 = 1.0f - gpu_exp (-(total * s2.x / sum));
  float c3 = 1.0f - gpu_exp (-(total * s3.x / sum));
  float r1 = 1.0f - c0;
  float r2 = r1 * (1.0f - c1);
  float r3 = r2 * (1.0f - c2);
  float3 accumulated =
    sward_source (radiance, s0, axis, sun, ling) * c0 +
    sward_source (radiance, s1, axis, sun, ling) * (r1 * c1) +
    sward_source (radiance, s2, axis, sun, ling) * (r2 * c2) +
    sward_source (radiance, s3, axis, sun, ling) * (r3 * c3);
  float occupied = 1.0f - r3 * (1.0f - c3);
  float coverage = occupied * fraction;
  float foot = gpu_clamp (gpu_sqrt (gpu_sqrt (dot (dx, dx) * dot (dy, dy))),
                          0.8f * pixel,
                          3.5f * pixel);
  float3 grain = sward_grain (detail, linear_repeat, grain_xz, foot);
  float brush =
    value_noise (float2 { dot (xz, float2 { 0.83f, 0.56f }) * 0.22f,
                          dot (xz, float2 { -0.56f, 0.83f }) * 0.72f });
  float stain = value_noise (xz * 0.16f + float2 { 31.7f, 8.3f }) - 0.5f;
  float sheaf = (brush - 0.5f) * (1.0f - gpu_smoothstep (0.38f, 1.0f, foot));
  float3 paint = { 1.0f + 0.14f * sheaf,
                   1.0f + 0.06f * sheaf,
                   1.0f - 0.14f * sheaf };
  float3 shaded = accumulated / gpu_max (occupied, 0.001f) * grain * paint *
                  (1.0f + 0.46f * stain + 0.24f * sheaf);
  float4 color = rgba (hazed (shaded,
                              world,
                              eye,
                              frame.value.fog_color,
                              rgb (frame.value.sky_sun),
                              frame.value.relief),
                       coverage);
  // Let the motion of the ground show through the translucent tips.
  float2 velocity = clip_uv (then) - clip_uv (here);
  float4 motion = { velocity.x, velocity.y, 0.0f, coverage };
#ifdef SWARD_OVERLAY
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { color, motion, zero, zero };
#else
  return { color, motion };
#endif
}
