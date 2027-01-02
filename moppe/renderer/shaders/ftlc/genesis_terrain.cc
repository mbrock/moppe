#include "genesis.hh"

struct TerrainVertex {
  float4 position;
  float3 world;
  float3 surface_normal;
  float2 ground;
};

float genesis_wrap (float value, float side) {
  return value - side * gpu_floor (value / side);
}

// Interpolate the two steps on the periodic lattice, including neighbours
// across the edges of the tile when taking the central differences.
float lattice_height (Storage<float4, 1> samples,
                      float column,
                      float row,
                      float side,
                      const float4& water) {
  unsigned index =
    unsigned (genesis_wrap (row, side) * side + genesis_wrap (column, side));
  float4 sample = gpu_load (samples, index);
  return genesis_mix (sample.x, sample.y, water.z) * water.w;
}

TerrainVertex genesis_terrain_vertex (unsigned index,
                                      unsigned instance,
                                      Uniform<GenesisFrame, 0> frame,
                                      Storage<float4, 1> samples) {
  float cell = frame.value.grid.x;
  float side = frame.value.grid.y;
  float period = frame.value.grid.z;
  float tiles = frame.value.grid.w;
  float across = side + 1.0f;
  float row = gpu_floor (float (index) / across);
  float column = float (index) - row * across;
  float tile_row = gpu_floor (float (instance) / tiles);
  float tile_column = float (instance) - tile_row * tiles;
  float half = gpu_floor (tiles / 2.0f);

  float4 water = frame.value.water;
  float height = lattice_height (samples, column, row, side, water);
  float east = lattice_height (samples, column + 1.0f, row, side, water);
  float west = lattice_height (samples, column - 1.0f, row, side, water);
  float south = lattice_height (samples, column, row + 1.0f, side, water);
  float north = lattice_height (samples, column, row - 1.0f, side, water);
  float3 normal =
    normalize (float3 { west - east, 2.0f * cell, north - south });
  float sea = water.x * water.w;
  float3 world = { column * cell + (tile_column - half) * period,
                   gpu_max (height, sea),
                   row * cell + (tile_row - half) * period };

  // Reversed-Z with an infinite far plane. Pass the unexaggerated height
  // and sea depth even where the mesh has been raised to sea level.
  float3 rel = world - rgb (frame.value.eye);
  float4 clip = { dot (rel, rgb (frame.value.right)),
                  -dot (rel, rgb (frame.value.up)),
                  frame.value.forward.w,
                  dot (rel, rgb (frame.value.forward)) };
  return {
    clip, world, normal, { height / water.w, (sea - height) / water.w }
  };
}

// Measure line width in pixels. Fade crowded contours on steep ground.
float line (float value, float width) {
  float rate =
    gpu_max (gpu_abs (gpu_ddx (value)) + gpu_abs (gpu_ddy (value)), 0.0001f);
  float off = gpu_abs (gpu_fract (value + 0.5f) - 0.5f) / rate;
  float half = width * 0.5f;
  return (1.0f - gpu_smoothstep (half, half + 1.0f, off)) *
         (1.0f - gpu_smoothstep (0.18f, 0.4f, rate));
}

// The paper map uses a fixed north-west light rather than the moving sun.
float3
map_look (float above, float depth, const float3& normal, float contour) {
  float3 land = genesis_mix (float3 { 0.955f, 0.930f, 0.800f },
                             float3 { 0.925f, 0.870f, 0.730f },
                             gpu_smoothstep (0.0f, 90.0f, above));
  land = genesis_mix (land,
                      float3 { 0.900f, 0.860f, 0.790f },
                      gpu_smoothstep (90.0f, 200.0f, above));
  land = genesis_mix (land,
                      float3 { 0.965f, 0.960f, 0.945f },
                      gpu_smoothstep (200.0f, 320.0f, above));
  float lit = dot (normal, normalize (float3 { -0.55f, 0.75f, -0.55f }));
  float shade = 0.75f - lit;
  float3 shaded =
    shade > 0.0f
      ? genesis_mix (land, float3 { 0.360f, 0.340f, 0.430f }, shade * 0.7f)
      : genesis_mix (land, float3 { 1.0f, 0.985f, 0.94f }, shade * -1.2f);
  float minor = line (above / contour, 1.0f);
  float major = line (above / (contour * 5.0f), 1.6f);
  float3 inked = genesis_mix (shaded,
                              float3 { 0.560f, 0.360f, 0.200f },
                              gpu_max (minor * 0.45f, major * 0.75f));
  float3 sea = genesis_mix (float3 { 0.730f, 0.865f, 0.940f },
                            float3 { 0.520f, 0.720f, 0.880f },
                            gpu_smoothstep (0.0f, 120.0f, depth));
  float shore = line (depth / 1000.0f, 1.4f);
  return depth > 0.0f
           ? genesis_mix (sea, float3 { 0.180f, 0.400f, 0.660f }, shore * 0.8f)
           : inked;
}

float3 relief_look (float depth, const float3& normal, const float3& sun) {
  float lit = gpu_max (dot (normal, sun), 0.0f);
  float sky = 0.45f + 0.25f * normal.y;
  float3 clay = float3 { 0.93f, 0.91f, 0.87f } * (lit * 0.62f + sky);
  return depth > 0.0f ? float3 { 0.80f, 0.86f, 0.90f } * (0.75f + 0.25f * lit)
                      : clay;
}

float3 land_look (const float3& world,
                  float above,
                  float depth,
                  const float3& normal,
                  const float3& sun,
                  const float3& zenith,
                  const float3& horizon,
                  const float3& eye,
                  float seconds) {
  float2 place = swizzle (world, 0, 2);
  float patch = fbm (place * 0.004f);
  float grain = genesis_value_noise (place * 0.05f);
  float flat = normal.y;
  float3 turf = genesis_mix (
    float3 { 0.33f, 0.42f, 0.15f }, float3 { 0.50f, 0.50f, 0.22f }, grain);
  float3 birch = genesis_mix (
    float3 { 0.66f, 0.50f, 0.12f }, float3 { 0.82f, 0.62f, 0.20f }, grain);
  float3 spruce = { 0.12f, 0.21f, 0.10f };
  float3 wood =
    genesis_mix (spruce, birch, gpu_smoothstep (0.45f, 0.7f, patch));
  float3 cover = genesis_mix (
    turf,
    wood,
    gpu_smoothstep (0.38f, 0.55f, patch) * gpu_smoothstep (0.80f, 0.90f, flat) *
      (1.0f - gpu_smoothstep (150.0f, 230.0f, above)));
  float3 rock = float3 { 0.42f, 0.40f, 0.37f } * (0.8f + 0.4f * grain);
  float3 ground =
    genesis_mix (cover, rock, gpu_smoothstep (0.82f, 0.66f, flat));
  float snowy = gpu_smoothstep (230.0f, 290.0f, above + grain * 30.0f) *
                gpu_smoothstep (0.7f, 0.85f, flat);
  float3 albedo = genesis_mix (ground, float3 { 0.92f, 0.93f, 0.95f }, snowy);

  float2 drift = { seconds * 0.012f, seconds * 0.004f };
  float shadow = gpu_smoothstep (0.45f, 0.7f, fbm (place * 0.0012f + drift));
  float lit = gpu_max (dot (normal, sun), 0.0f) * (1.0f - shadow * 0.55f);
  float3 ambient = genesis_mix (horizon, zenith, 0.5f + 0.5f * flat) * 0.42f;
  float3 earth = albedo * (float3 { 1.45f, 1.32f, 1.08f } * lit + ambient);

  float3 view = normalize (world - eye);
  float fresnel = 0.04f + 0.6f * gpu_pow (1.0f - gpu_abs (view.y), 5.0f);
  float3 deep = genesis_mix (float3 { 0.16f, 0.30f, 0.34f },
                             float3 { 0.05f, 0.12f, 0.20f },
                             gpu_smoothstep (0.0f, 60.0f, depth));
  float3 sea = genesis_mix (
    deep * (0.6f + 0.4f * lit), genesis_mix (horizon, zenith, 0.3f), fresnel);
  return depth > 0.0f ? sea : earth;
}

// The coast sketch has half-metre lines. As the mountains rise, switch to
// the survey interval. Evaluate all derivatives on both sides of the shore.
float3
survey_ink (float above, const float3& normal, float gain, float interval) {
  float relief = above * gain;
  float level = above / interval;
  float sketch = gpu_smoothstep (1.0f, 6.0f, gain);
  float fine =
    genesis_mix (line (level, 0.45f), line (above * 2.0f, 0.47f), sketch);
  float index =
    genesis_mix (line (level * 0.2f, 0.90f), line (above * 0.4f, 0.8f), sketch);
  float width =
    gpu_max (0.00001f, gpu_abs (gpu_ddx (above)) + gpu_abs (gpu_ddy (above)));
  float beach = 1.0f - gpu_smoothstep (0.35f, 1.15f, gpu_abs (above) / width);
  float deep = line (above / 8.0f, 0.42f);
  float shelf = gpu_smoothstep (-44.0f, -0.5f, above);
  float3 sound = genesis_mix (
    float3 { 0.052f, 0.140f, 0.207f }, float3 { 0.10f, 0.32f, 0.38f }, shelf);
  float3 surf = genesis_mix (sound,
                             float3 { 0.39f, 0.67f, 0.64f },
                             0.45f * shelf * shelf * shelf + 0.21f * deep);
  float3 valley = genesis_mix (float3 { 0.26f, 0.42f, 0.35f },
                               float3 { 0.53f, 0.61f, 0.43f },
                               gpu_smoothstep (0.0f, 85.0f, relief));
  float3 moor = genesis_mix (valley,
                             float3 { 0.84f, 0.72f, 0.49f },
                             gpu_smoothstep (84.0f, 215.0f, relief));
  float3 summit = genesis_mix (moor,
                               float3 { 0.99f, 0.96f, 0.88f },
                               gpu_smoothstep (180.0f, 305.0f, relief));
  float light = dot (normal, normalize (float3 { -0.63f, 0.58f, -0.51f }));
  float3 shade = genesis_mix (float3 { 0.34f, 0.46f, 0.53f },
                              float3 { 1.23f, 1.16f, 1.01f },
                              gpu_smoothstep (-0.28f, 1.0f, light));
  float3 ink = summit * shade * (1.0f - fine * 0.21f);
  float3 ridge =
    genesis_mix (ink, float3 { 0.99f, 0.87f, 0.60f }, 0.41f * index);
  float3 color = above < 0.0f ? surf : ridge;
  return genesis_mix (color, float3 { 0.99f, 0.88f, 0.62f }, 0.86f * beach);
}

float4 genesis_terrain_fragment (float3 world,
                                 float3 surface_normal,
                                 float2 ground,
                                 Uniform<GenesisFrame, 0> frame) {
  float3 normal = normalize (surface_normal);
  float depth = ground.y;
  float4 water = frame.value.water;
  float above = ground.x - water.x;
  float3 color = { 0.0f, 0.0f, 0.0f };
  if (frame.value.sun.w > 0.5f) {
    color = survey_ink (above, normal, water.w, water.y);
  } else {
    float3 sun = rgb (frame.value.sun);
    float3 camera = rgb (frame.value.eye);
    float seconds = frame.value.eye.w;
    float3 zenith = rgb (frame.value.zenith);
    float3 horizon = rgb (frame.value.horizon);
    float4 look = frame.value.look;
    float3 blend =
      map_look (above, depth, normal, water.y) * look.x +
      relief_look (depth, normal, sun) * look.y +
      land_look (
        world, above, depth, normal, sun, zenith, horizon, camera, seconds) *
        look.w;

    // Draw the lattice at every eighth sample over the blended looks.
    float2 grid_at = swizzle (world, 0, 2) / (frame.value.grid.x * 8.0f);
    float wire = gpu_max (line (grid_at.x, 0.7f), line (grid_at.y, 0.7f));
    float3 drawn = genesis_mix (
      blend, float3 { 0.29f, 0.25f, 0.20f }, wire * look.z * 0.55f);
    float3 rel = world - camera;
    float distance = gpu_sqrt (dot (rel, rel));
    float fog = 1.0f - gpu_exp (-(distance * frame.value.horizon.w));
    float3 sky = sky_color (rel / distance, zenith, horizon, sun, seconds);
    float3 far = genesis_mix (rgb (frame.value.paper), sky, look.w);
    color = genesis_mix (drawn, far, fog);
  }
  return genesis_color (color, frame.value.zenith.w);
}
