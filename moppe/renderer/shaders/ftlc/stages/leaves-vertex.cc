#include "forest_vertex.hh"
#include "ground_height.hh"
#include "shadow_noise.hh"

struct Leaves {
  float4 window, lattice, stand_field, fine_window, fine_mask;
};

struct VertexOut {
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

VertexOut shader_entry (unsigned index,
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
