#include "plant_cull.hh"

// A pad rests on the four corners of this cell. A centred difference
// would also measure the bank a cell inland, cutting holes in the bed.
struct PlantSheet {
  float water, swell, grade;
  bool wet;
};

PlantSheet plant_sheet (Texture2D<16> heights,
                        Texture2D<27> water_levels,
                        const float2& grid,
                        const float2& extent,
                        const float4& scale) {
  float2 cell = gpu_floor (grid);
  float2 lo = wrap_grid (cell, extent);
  float2 hi = wrap_grid (cell + 1.0f, extent);
  float2 right = { hi.x, lo.y };
  float2 bottom = { lo.x, hi.y };
  float2 a = swizzle (gpu_texel (water_levels, lo), 0, 1);
  float2 b = swizzle (gpu_texel (water_levels, right), 0, 1);
  float2 c = swizzle (gpu_texel (water_levels, bottom), 0, 1);
  float2 d = swizzle (gpu_texel (water_levels, hi), 0, 1);
  // Dry sites store the coarse bed height. A hollow in the finer ground
  // cannot hold water unless at least one of these corners is wet.
  bool wet =
    a.x > gpu_texel (heights, lo).x || b.x > gpu_texel (heights, right).x ||
    c.x > gpu_texel (heights, bottom).x || d.x > gpu_texel (heights, hi).x;
  float2 f = gpu_fract (grid);
  float2 top = b * f.x + a * (1.0f - f.x);
  float2 base = d * f.x + c * (1.0f - f.x);
  float2 sheet = base * f.y + top * (1.0f - f.y);
  float du = gpu_max (gpu_abs (b.x - a.x), gpu_abs (d.x - c.x));
  float dv = gpu_max (gpu_abs (c.x - a.x), gpu_abs (d.x - b.x));
  float grade = scale.y * gpu_max (du / scale.x, dv / scale.z);
  return { sheet.x * scale.y, sheet.y, grade, wet };
}

// Invert compact_flow: each directory texel describes eight 3x3 pages.
// The rank among occupied pages selects a 4x4 tile with its seam taps.
float2 water_current (Texture2D<28> flow,
                      Sampler<49> linear_repeat,
                      const float2& uv,
                      const float2& extent,
                      float dy) {
  float2 current = { 0.0f, 0.0f };
  if (dy <= 0.0f) {
    current = swizzle (gpu_sample_level (flow, linear_repeat, uv, 0.0f), 0, 1);
  } else {
    float2 grid = uv * extent - 0.5f;
    float2 cell = wrap_grid (gpu_floor (grid), extent);
    unsigned bx = unsigned (cell.x) / 3u;
    unsigned by = unsigned (cell.y) / 3u;
    unsigned cols = (unsigned (extent.x) + 2u) / 3u;
    unsigned page = bx + by * cols;
    unsigned group = page >> 3u;
    float2 directory = { float (group & 2047u), float (group >> 11u) };
    float4 info = gpu_texel (flow, directory);
    unsigned mask = unsigned (info.z);
    unsigned bit = 1u << (page & 7u);
    if ((mask & bit) > 0u) {
      unsigned bits = mask & (bit - 1u);
      unsigned pairs = bits - ((bits >> 1u) & 85u);
      unsigned fours = (pairs & 51u) + ((pairs >> 2u) & 51u);
      unsigned rank = (fours + (fours >> 4u)) & 15u;
      unsigned slot = unsigned (info.x) + rank;
      float2 tile = { float (slot & 511u), info.y + float (slot >> 9u) };
      float2 local = cell - 3.0f * float2 { float (bx), float (by) };
      float2 at = 4.0f * tile + local + gpu_fract (grid) + 0.5f;
      float2 coord = at * float2 { 1.0f / 2048.0f, dy };
      current =
        swizzle (gpu_sample_level (flow, linear_repeat, coord, 0.0f), 0, 1);
    }
  }
  return current;
}

struct WaterPlant {
  bool alive, reed, fine;
  float rush;
};

WaterPlant water_plant (unsigned x,
                        unsigned z,
                        const float2& xz,
                        const float4& habitat,
                        float speed,
                        float depth,
                        float grade,
                        float rise,
                        float distance,
                        float dy) {
  // Reeds and pads share sheltered channels, but only the pads need
  // level water. A steep sheet is a rapid or the edge of a land cell.
  float shelter = value_noise (xz * 0.039f);
  float rush = 0.40f * shelter + 0.60f * value_noise (xz * 0.31f);
  float raft =
    0.27f * shelter + 0.73f * value_noise (xz * 0.36f + float2 { 35.1f, 8.2f });
  float shallow = 1.0f - gpu_smoothstep (0.018f, 0.195f, depth);
  float stems =
    shallow * placement_mix (0.18f, 1.0f, gpu_smoothstep (0.30f, 0.60f, rush)) *
    (1.0f - gpu_smoothstep (0.13f, 0.85f, speed));
  float leaves = gpu_smoothstep (0.065f, 0.17f, depth) *
                 (1.0f - gpu_smoothstep (0.78f, 1.55f, depth)) *
                 (1.0f - gpu_smoothstep (0.04f, 0.12f, speed)) *
                 gpu_smoothstep (0.38f, 0.68f, raft) *
                 (1.0f - gpu_smoothstep (0.0005f, 0.006f, grade));
  bool reed = plant_hash (x, z, 33u) < stems;

  // A flat leaf disappears sooner from the bank than from the air.
  float down = gpu_clamp (gpu_abs (dy) / gpu_max (distance, 0.10f), 0.0f, 1.0f);
  float flat = 0.44f + 0.56f * down;
  float end = habitat.x * (reed ? 1.0f : flat);
  float fade = 1.0f - gpu_smoothstep (end * 0.60f, end, distance);
  float survive = gpu_smoothstep (0.40f, 0.56f, 1.0f - rise) *
                  (habitat.y >= 0.001f ? 1.0f : 0.0f);
  bool alive = (reed || plant_hash (x, z, 40u) < leaves) &&
               plant_hash (x, z, 35u) < fade * survive;
  float pixel = habitat.w * (reed ? 1.0f : gpu_max (0.68f, flat));
  float lod = plant_hash (x, z, 34u);
  bool fine = distance < pixel * (0.005f + 0.010f * lod);
  return { alive, reed, fine, rush };
}

// Use the formation search, not the painted tread. The bed predates
// construction, so even the shoulder of a nearby road clears the plants.
bool off_road (const float2& xz,
               float distance,
               const Uniform<Terrain, 4>& terrain,
               Storage<float4, 5> segments,
               Storage<unsigned, 6> index) {
  float4 roads = terrain.value.roads;
  float4 shape = terrain.value.road_shape;
  float2 period =
    swizzle (terrain.value.size, 0, 1) * swizzle (terrain.value.scale, 0, 2);
  float2 p = wrap_grid (xz, period);
  RoadBucket bucket =
    survey_bucket (index, p, period, roads, distance < 300.0f);
  float4 nearest = search_ribbon (segments,
                                  index,
                                  p,
                                  period,
                                  roads,
                                  shape.w,
                                  bucket.start,
                                  bucket.count,
                                  false);
  bool clear = true;
  if (nearest.w >= 0.0f) {
    RoadPoint road =
      road_point (segments, p, period, shape, unsigned (nearest.w));
    clear = gpu_abs (road.across) > road.half + road.shoulder + 0.26f;
  }
  return clear;
}

// Both LODs share the bloom, leaf pattern and pair of wind samples.
void grow_water_plant (unsigned x,
                       unsigned z,
                       const float3& pos,
                       const WaterPlant& plant,
                       const Uniform<Frame, 0>& frame,
                       RWStorage<float4, 2> instances,
                       RWStorage<unsigned, 3> arguments) {
  bool bloom = plant_hash (x, z, 36u) < 0.34f;
  unsigned kind = plant.reed ? 0u : (bloom ? 2u : 1u);
  unsigned slice = kind + (plant.fine ? 10u : 13u);
  float yaw = 6.2831853f * plant_hash (x, z, 37u);
  float vigor = plant_hash (x, z, 38u);
  float hue = plant_hash (x, z, 39u);
  float growth = plant.reed ? 0.48f + 0.52f * vigor + 0.37f * plant.rush
                            : 0.69f + 0.59f * vigor;
  float2 point = swizzle (pos, 0, 2);
  float sway = shoot_wind (point, frame.value.camera_position.w, 0.0f);
  float last = shoot_wind (point, frame.value.relief.z, 0.0f);
  // Slices 10 through 15 all have the flower reservation, before crowns.
  unsigned slot = gpu_atomic_add (arguments, 220u + slice, 1u);
  if (slot < 8192u) {
    unsigned dst = 2u * (botanical_base (slice) + slot);
    gpu_atomic_add (arguments, 5u * slice + 1u, 1u);
    gpu_store (instances, dst, rgba (pos, growth));
    gpu_store (instances, dst + 1u, float4 { yaw, sway, last, hue });
  }
}

void water_plants_compute (Invocation<64> lane,
                           Uniform<Frame, 0> frame,
                           Uniform<Grass, 1> grass,
                           RWStorage<float4, 2> instances,
                           RWStorage<unsigned, 3> arguments,
                           Uniform<Terrain, 4> terrain,
                           Storage<float4, 5> road_segments,
                           Storage<unsigned, 6> road_index,
                           Storage<float4, 12> contacts,
                           Texture2D<16> heights,
                           Texture2D<18> fine_heights,
                           Texture2D<27> water_levels,
                           Texture2D<28> flow,
                           Sampler<49> linear_repeat) {
  unsigned index = lane.x;
  float4 window = grass.value.window;
  unsigned side = unsigned (window.z);
  float2 cell = swizzle (window, 0, 1) +
                float2 { float (index % side), float (index / side) };
  float2 centre = (cell + 0.5f) * window.w;
  float3 eye = rgb (frame.value.camera_position);
  float2 across = centre - swizzle (eye, 0, 2);
  float4 habitat = grass.value.habitat;
  float reach = habitat.x;
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float4 scale = terrain.value.scale;
  float2 lattice = swizzle (grass.value.lattice, 0, 1);
  if (index < side * side && dot (across, across) < reach * reach) {
    float h =
      height_at (heights, gpu_floor (centre * lattice), extent) * scale.y;
    float3 world = { centre.x, h, centre.y };
    float4 clip = frame.value.view_proj * rgba (world - eye, 1.0f);
    float radius = 3.0f + 0.5f * scale.x;
    if (plant_in_view (clip, radius, grass.value.interaction)) {
      unsigned x = lattice_index (cell.x);
      unsigned z = lattice_index (cell.y);
      float2 jitter = { plant_hash (x, z, 31u), plant_hash (x, z, 32u) };
      float2 xz = centre + (jitter - 0.5f) * (window.w * 0.82f);
      float2 grid = xz * lattice;
      PlantSheet sheet =
        plant_sheet (heights, water_levels, grid, extent, scale);
      if (sheet.wet) {
        float bed = ground_height_between (heights,
                                           fine_heights,
                                           grid,
                                           extent,
                                           terrain.value.fine_window,
                                           terrain.value.fine_mask) *
                    scale.y;
        float depth = sheet.water - bed;
        float rise = terrain_rise (sheet.water, frame.value.relief);
        float3 pos = { xz.x, sheet.water, xz.y };
        float3 delta = pos - eye;
        float distance = gpu_sqrt (dot (delta, delta));
        if (distance < reach && rise < 0.596f && rise > 0.0005f &&
            sheet.swell < 0.16f && depth > -0.07f && depth < 1.55f) {
          float2 uv = (grid + 0.5f) / extent;
          float2 current =
            water_current (flow, linear_repeat, uv, extent, scale.w);
          float speed = gpu_sqrt (dot (current, current));
          WaterPlant plant = water_plant (x,
                                          z,
                                          xz,
                                          habitat,
                                          speed,
                                          depth,
                                          sheet.grade,
                                          rise,
                                          distance,
                                          delta.y);
          if (plant.alive &&
              off_road (xz, distance, terrain, road_segments, road_index) &&
              contact_cover (contacts, delta) > 0.5f &&
              yard_cover (xz, grass) > 0.0f) {
            grow_water_plant (x, z, pos, plant, frame, instances, arguments);
          }
        }
      }
    }
  }
}
