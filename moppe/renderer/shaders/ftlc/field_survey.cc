#include "survey.hh"

// Survey to the rim of the mosaic, even beyond the displaced tread.
// Subtract the camera before adding the small offsets for the mesh, but
// use the world position for the road bucket and its curved alignment.
inline RibbonNode floor_control (const float4& window,
                                 const float2& coords,
                                 float level,
                                 const float3& eye,
                                 const Uniform<Terrain, 1>& terrain,
                                 Storage<float4, 3> segments,
                                 Storage<unsigned, 4> index) {
  float2 origin = swizzle (window, 0, 1);
  float2 offset = coords * window.z;
  float2 xz = origin - swizzle (eye, 0, 2) + offset;
  float4 roads = terrain.value.roads;
  float4 shape = terrain.value.road_shape;
  float2 period =
    swizzle (terrain.value.size, 0, 1) * swizzle (terrain.value.scale, 0, 2);
  float2 p = wrap_grid (origin + offset, period);
  RoadBucket bucket = survey_bucket (index, p, period, roads, true);
  float4 found = search_ribbon (segments,
                                index,
                                p,
                                period,
                                roads,
                                shape.w,
                                bucket.start,
                                bucket.count,
                                true);

  float4 lane = { 0.0f, 0.0f, 0.0f, 0.0f };
  float4 history = { 1.0f, 0.0f, 0.0f, 0.0f };
  float tag = 0.0f;
  if (found.w >= 0.0f) {
    unsigned s = unsigned (found.w);
    unsigned data = road_data (roads, s);
    RoadPoint road = road_point (segments, p, period, shape, s);
    float run = road_run (index, data);
    float end = run > 0.0f ? gpu_min (road.along, run - road.along) : 1.0f;
    unsigned record = gpu_load (index, data + 3u);
    float4 past = bed_word (record);
    float use = past.x * gpu_smoothstep (0.01f, 0.64f, end);
    bool path = gpu_abs (road.kind - 1.0f) < 0.5f;
    float half = path && gpu_load (index, data + 2u) == 0u ? road.half : 0.0f;
    lane = float4 { road.along, road.across, half, 0.0f };
    history = float4 { road.dir.x, road.dir.y, use, past.y };
    if (half > 0.0f)
      tag = -1.0f - float ((record >> 16u) & 255u);
  }
  // Negative shoulder marks an ungraded patch. X records the share of
  // the parent triangle that belongs to a worn path.
  float4 measure = { lane.z >= 0.01f ? 1.0f : 0.0f, lane.x, -1.0f, tag };
  return {
    float4 { xz.x, level - eye.y, xz.y, 0.01f }, lane, measure, history
  };
}

void field_survey_compute (Invocation<8, 8> lane,
                           Uniform<Frame, 0> frame,
                           Uniform<Terrain, 1> terrain,
                           Storage<float4, 3> road_segments,
                           Storage<unsigned, 4> road_index,
                           Storage<float4, 6> ribbon_instances,
                           Uniform<Weather, 7> weather,
                           RWStorage<float4, 8> nodes,
                           Texture2D<16> heights,
                           Texture2D<17> normals,
                           Texture2D<18> fine_heights,
                           Texture2D<23> ground,
                           Texture2D<29> snow_pack,
                           Sampler<49> linear_repeat,
                           Shared<float, 64> levels) {
  float4 window = gpu_load (ribbon_instances, 0u);
  float4 grid = gpu_load (ribbon_instances, 1u);
  float division = window.w;
  bool single = division == 1.0f;
  float2 coords = { float (lane.x), float (lane.y) };
  float2 group = 8.0f * gpu_floor (0.125f * coords);
  float2 first = gpu_floor (group / division);
  unsigned span =
    single ? 8u : unsigned (1.0f + gpu_max (1.0f, gpu_floor (8.0f / division)));
  float3 eye = rgb (frame.value.camera_position);

  // A refined 8 by 8 group needs at most 5 by 5 parent heights. Apply
  // snow and pressed tracks once per parent, not once per child.
  unsigned local = lane.local;
  if (local < span * span) {
    float pitch = 0.25f * terrain.value.scale.x;
    float2 base = gpu_floor (swizzle (window, 0, 1) / pitch + 0.5f);
    float2 p = { float (local % span), float (local / span) };
    float2 at = 0.25f * (base + first + p);
    float2 xz = at * swizzle (terrain.value.scale, 0, 2);
    float2 top = survey_height (at,
                                swizzle (eye, 0, 2),
                                terrain,
                                road_segments,
                                road_index,
                                heights,
                                fine_heights);
    float rise = terrain_rise (top.x, frame.value.relief);
    float winter = frame.value.ambient.w;
    float mantle = 0.0f;
    if (gpu_max (rise, winter) > 0.50f) {
      float2 uv = (at + 0.5f) / swizzle (terrain.value.size, 0, 1);
      float3 coarse = normal_at (normals, linear_repeat, uv);
      float3 n = ground_normal_at (heights, fine_heights, at, terrain, coarse);
      float4 sheet = gpu_sample_level (ground, linear_repeat, uv, 0.0f);
      mantle = settled_powder (winter, rise, n, sheet) * drift_height (xz);
    }
    float press = 0.0f;
    if (pitch < 0.26f)
      press = powder_height (
                snow_pack, linear_repeat, xz, terrain.value.snow_window) *
              (1.0f - gpu_smoothstep (0.06f, 0.26f, pitch));
    float h =
      top.x + (mantle + press) * (1.0f - top.y) * snow_remaining (xz, terrain);
    gpu_store (levels, local, h);
  }
  gpu_barrier ();
  if (lane.x < unsigned (grid.x) && lane.y < unsigned (grid.y)) {
    float2 q = coords / division - first;
    unsigned a = unsigned (q.x) + unsigned (q.y) * span;
    float level = gpu_load (levels, a);
    if (!single) {
      // Match the parent strip's diagonal and interpolation order.
      unsigned b = a + span;
      float2 f = gpu_fract (q);
      float right = gpu_load (levels, a + 1u);
      float bottom = gpu_load (levels, b);
      float last = gpu_load (levels, b + 1u);
      level = f.x + f.y <= 1.0f
                ? level + f.x * (right - level) + f.y * (bottom - level)
                : last + (1.0f - f.y) * (right - last) +
                    (1.0f - f.x) * (bottom - last);
    }
    RibbonNode node = floor_control (
      window, coords, level, eye, terrain, road_segments, road_index);
    unsigned vertex = lane.x + unsigned (grid.x) * lane.y;
    unsigned out = 4u * (vertex + unsigned (grid.z));
    gpu_store (nodes, out, node.location);
    gpu_store (nodes, out + 1u, node.lane);
    gpu_store (nodes, out + 2u, node.measure);
    gpu_store (nodes, out + 3u, node.history);
  }
}
