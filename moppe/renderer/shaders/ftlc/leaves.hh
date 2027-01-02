#pragma once

#define FOREST_REDUCED
#include "forest_surface.hh"
#include "ground_height.hh"
#include "shadow_noise.hh"

struct Leaves {
  float4 window, lattice, stand_field, fine_window, fine_mask;
};

struct LeafVertex {
  float4 position;
  float3 world_position;
  float3 leaf_normal;
  Flat<float3> albedo;
  float4 here, then;
  float2 leaf_uv;
};

struct FallingLeaf {
  float3 centre, across, along;
  float radius;
};

// The integral cell is the signed position. Its unsigned bit pattern
// selects the same random lanes on either side of the world seam.
FallingLeaf leaf_flight (const float2& cell, float time, float metres) {
  unsigned x = lattice_index (cell.x);
  unsigned z = lattice_index (cell.y);
  float drop = 6.0f + 9.0f * plant_hash (x, z, 1u);
  float speed = 0.8f + 0.5f * plant_hash (x, z, 2u);
  float fall = gpu_fract (time * speed / drop + plant_hash (x, z, 3u));
  float phase = 6.2831853f * plant_hash (x, z, 4u);
  float2 home =
    (cell + float2 { plant_hash (x, z, 5u), plant_hash (x, z, 6u) }) * metres;
  float2 swing = 0.55f * float2 { gpu_sin (time * 1.3f + phase),
                                  gpu_cos (time * 1.1f + 1.7f * phase) };
  float2 xz = home + float2 { 0.79f, 0.53f } * (2.2f * (fall - 0.5f)) + swing;
  float spin = time * (2.0f + 3.0f * plant_hash (x, z, 7u)) + phase;
  float tumble = time * (1.1f + 1.5f * plant_hash (x, z, 8u));
  float3 axis = normalize (float3 {
    gpu_cos (tumble), 0.6f + 0.4f * gpu_sin (tumble), gpu_sin (tumble) });
  float3 across =
    normalize (cross (axis, float3 { gpu_cos (spin), 0.0f, gpu_sin (spin) }));
  float height = drop * (1.0f - fall);
  float half_length = placement_mix (0.046f, 0.082f, plant_hash (x, z, 10u));
  float radius = half_length * gpu_smoothstep (0.0f, 0.35f, height) *
                 gpu_smoothstep (0.0f, 0.32f, fall * drop);
  return { { xz.x, height, xz.y }, across, cross (axis, across), radius };
}

// Add the centimetre-scale corner only after subtracting the eye.
float3 leaf_corner (const FallingLeaf& leaf,
                    const float2& uv,
                    float scale,
                    const float3& eye,
                    const Texture2D<16>& heights,
                    const Texture2D<18>& fine_heights,
                    const float4& lattice,
                    const float4& window,
                    const float4& mask) {
  float2 grid = swizzle (leaf.centre, 0, 2) * swizzle (lattice, 0, 1);
  float2 extent = { lattice.w, lattice.w };
  float ground =
    ground_height_between (heights, fine_heights, grid, extent, window, mask) *
    lattice.z;
  float3 centre = leaf.centre + float3 { 0.0f, ground, 0.0f };
  return (centre - eye) +
         leaf.radius * scale * (uv.x * 0.67f * leaf.across + uv.y * leaf.along);
}

LeafVertex FOREST_VERTEX (unsigned index,
                          unsigned instance,
                          Uniform<Frame, 0> frame,
                          Uniform<Leaves, 1> leaves,
                          Texture2D<16> heights,
                          Texture2D<18> fine_heights,
                          Texture2D<26> litter,
                          Sampler<49> linear_repeat) {
  float4 window = leaves.value.window;
  unsigned side = unsigned (window.z);
  float2 cell = swizzle (window, 0, 1) +
                float2 { float (instance % side), float (instance / side) };
  unsigned x = lattice_index (cell.x);
  unsigned z = lattice_index (cell.y);
  float2 centre = (cell + 0.5f) * window.w;
  float4 stand = leaves.value.stand_field;
  float2 at = centre * swizzle (stand, 1, 2);
  float density =
    stand.x * gpu_sample_level (litter, linear_repeat, at, 0.0f).x;
  float3 eye = rgb (frame.value.camera_position);
  float3 last_eye = rgb (frame.value.previous_camera_position);
  float2 away = centre - swizzle (eye, 0, 2);
  float reach =
    1.0f - gpu_smoothstep (0.70f, 1.0f, gpu_sqrt (dot (away, away)) / stand.w);
  float scale = plant_hash (x, z, 0u) < 0.85f * density * reach ? 1.0f : 0.0f;
  FallingLeaf now = leaf_flight (cell, frame.value.camera_position.w, window.w);
  FallingLeaf before = leaf_flight (cell, frame.value.relief.z, window.w);

  // Two triangles: corners 0 1 2 and 1 3 2.
  unsigned k = index % 6u;
  unsigned corner = k == 3u ? 1u : (k == 4u ? 3u : (k == 5u ? 2u : k));
  float2 uv = { (corner & 1u) != 0u ? 1.0f : -1.0f,
                (corner & 2u) != 0u ? 1.0f : -1.0f };
  float4 lattice = leaves.value.lattice;
  float4 fine_window = leaves.value.fine_window;
  float4 fine_mask = leaves.value.fine_mask;
  float3 point = leaf_corner (now,
                              uv,
                              scale,
                              eye,
                              heights,
                              fine_heights,
                              lattice,
                              fine_window,
                              fine_mask);
  // Test height above ground, not absolute elevation, to detect recycling.
  bool reset = now.centre.y > before.centre.y + 1.0f;
  float3 previous = reset ? point + (eye - last_eye)
                          : leaf_corner (before,
                                         uv,
                                         scale,
                                         last_eye,
                                         heights,
                                         fine_heights,
                                         lattice,
                                         fine_window,
                                         fine_mask);
  float3 cup = cross (now.across, now.along) + now.across * (0.48f * uv.x) +
               now.along * (0.30f * uv.y);
  float ripe = mix (0.51f, 0.97f, plant_hash (x, z, 9u));
  float3 albedo = gpu_pow (autumn_leaf (ripe), 2.2f);
  float4 here = frame.value.view_proj * rgba (point, 1.0f);
  float4 then = frame.value.previous_view_proj * rgba (previous, 1.0f);
  return { forest_clip (here, frame.value.temporal),
           point + eye,
           cup,
           { albedo },
           here,
           then,
           uv };
}

ForestOut FOREST_FRAGMENT (float3 world,
                           float3 leaf_normal,
                           Flat<float3> albedo,
                           float4 here,
                           float4 then,
                           float2 leaf_uv,
                           Uniform<Frame, 0> frame,
                           Storage<float, 10> cloud_shade,
                           Storage<float4, 11> light_data,
                           Depth2D<24> shadow_map,
                           Texture2D<25> closure,
                           Texture2D<27> sky_gi,
                           Texture2D<28> horizon_a,
                           Texture2D<29> horizon_b,
                           Sampler<49> linear_repeat,
                           Sampler<51> shadow_compare) {
  // Keep the stalk, but only resolve the teeth and veins close to the eye.
  float x = leaf_uv.x;
  float y = leaf_uv.y;
  float h = gpu_clamp ((y + 0.66f) * 0.6024f, 0.0f, 1.0f);
  float across = gpu_abs (x + 0.11f * h * h * (1.0f - h));
  float foot = gpu_abs (gpu_ddx (y)) + gpu_abs (gpu_ddy (y)) +
               gpu_abs (gpu_ddx (x)) + gpu_abs (gpu_ddy (x));
  float crisp = 1.0f - gpu_smoothstep (0.04f, 0.24f, foot);
  float teeth = gpu_fract (h * 14.0f + x * 0.9f) - 0.5f;
  float rim = gpu_sqrt (gpu_max (0.0f, h * (1.0f - h))) * (2.92f - 2.2f * h) *
              (1.0f + crisp * 0.10f * teeth);
  gpu_discard_if (across > gpu_max (rim, 0.034f * (1.0f - h)));

  float3 to_eye = rgb (frame.value.camera_position) - world;
  float3 view = to_eye / gpu_max (length (to_eye), 0.001f);
  float3 light = rgb (frame.value.sun_direction);
  float3 n =
    normalize (dot (leaf_normal, view) < 0.0f ? -leaf_normal : leaf_normal);
  float rachis = 1.0f - gpu_smoothstep (0.014f, 0.05f, across);
  float curl = 0.35f * across * (0.72f + across);
  float ribs = gpu_abs (gpu_fract (7.0f * (h - curl) + 0.5f) - 0.5f);
  float vein =
    crisp * gpu_max (rachis, 1.0f - gpu_smoothstep (0.0f, 0.07f, ribs));
  float3 base = albedo.value *
                mix (0.73f, 1.08f, gpu_smoothstep (0.0f, 0.46f, h)) *
                (1.0f + vein * 0.42f + 0.13f * x);

  float4 world_gi = frame.value.world_gi;
  float2 inv = swizzle (world_gi, 0, 1);
  float2 uv = swizzle (world, 0, 2) * inv;
  float4 gi = read_sky_gi (frame, sky_gi, linear_repeat, uv);
  float4 ha = gpu_sample_level (horizon_a, linear_repeat, uv, 0.0f);
  float4 hb = gpu_sample_level (horizon_b, linear_repeat, uv, 0.0f);
  float horizon = gpu_max (horizon_at (ha, hb, light) - 0.02f, 0.0f);
  float h_lit =
    mix (1.0f,
         gpu_smoothstep (horizon - 0.022f, horizon + 0.036f, light.y),
         world_gi.z);
  float2 bend = ((255.0f * swizzle (gi, 0, 1) - 128.0f) / 127.0f) * world_gi.z;
  float4 canopy = gpu_sample_level (closure, linear_repeat, uv, 0.0f);
  float4 wall =
    gpu_sample_level (closure, linear_repeat, uv - bend * 20.0f * inv, 0.0f);
  float lit =
    sun_lit_once (frame, shadow_map, shadow_compare, cloud_shade, world, 2.0f) *
    h_lit;
  float visibility = mix (0.08f, 1.0f, lit);
  float3 indirect = world_sky_indirect (frame,
                                        n,
                                        gi,
                                        bend,
                                        canopy.z,
                                        gpu_max (canopy.w, wall.w),
                                        h_lit,
                                        horizon_at (ha, hb, -light),
                                        default_bounce_albedo (world, frame),
                                        lit,
                                        0.35f);

  // Light both sides of the leaf and let the sun shine through it.
  float3 sunlight = rgb (frame.value.sun_diffuse);
  float sun = gpu_abs (dot (n, light));
  float glow = gpu_pow (gpu_clamp (dot (-view, light), 0.0f, 1.0f), 3.0f);
  float3 shaded =
    base * (sunlight * (sun * visibility * 0.95f) + 0.9f * indirect) +
    base * sunlight * visibility * 0.5f * glow;
  return forest_output (frame, world, here, then, shaded, base, n, 0.71f);
}
