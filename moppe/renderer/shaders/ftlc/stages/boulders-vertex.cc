#include "boulder_shape.hh"
#include "scree.hh"

struct BouldersVertex {
  float4 position;
  float3 relative;
  Flat<float3> albedo;
  Flat<float> moisture;
  float4 support, here, then, crown;
  float3 smooth_normal;
  float4 slab;
  Flat<float4> joint;
  float4 bed_gaps;
  Flat<float4> centre_rel;
};

float3 wayside_mineral (unsigned seed, float source) {
  float silica = mix (source, tree_hash (seed, 61u), 0.78f);
  float iron = gpu_smoothstep (0.19f, 0.87f, source) * tree_hash (seed, 62u);
  float3 gneiss = { 0.466f, 0.433f, 0.392f };
  float3 spar = mix (
    float3 { 0.631f, 0.588f, 0.515f }, float3 { 0.668f, 0.498f, 0.369f }, iron);
  return mix (mix (gneiss, spar, gpu_smoothstep (0.09f, 0.55f, silica)),
              float3 { 0.807f, 0.767f, 0.693f },
              gpu_smoothstep (0.62f, 0.94f, silica));
}

// Interpolate the snow on the same triangle that carries the rock.
float boulder_mantle (const float2& xz, const float2& spacing) {
  float2 span = spacing * 0.25f;
  float2 grid = xz / span;
  float2 base = gpu_floor (grid) * span;
  float2 f = gpu_fract (grid);
  float a = drift_height (base);
  float b = drift_height (base + float2 { span.x, 0.0f });
  float c = drift_height (base + float2 { 0.0f, span.y });
  float d = drift_height (base + span);
  return f.x + f.y <= 1.0f
           ? a + f.x * (b - a) + f.y * (c - a)
           : d + (1.0f - f.y) * (b - d) + (1.0f - f.x) * (c - d);
}

BouldersVertex shader_entry (unsigned index,
                             unsigned instance,
                             Uniform<Frame, 0> frame,
                             Uniform<Forest, 1> forest,
                             Uniform<Draw, 2> draw,
                             Storage<float4, 3> rocks,
                             Storage<unsigned, 4> candidates,
                             Storage<float4, 5> corners,
                             Uniform<Terrain, 6> terrain,
                             Storage<float4, 7> road_segments,
                             Storage<unsigned, 8> road_index,
                             Texture2D<16> heights,
                             Texture2D<18> fine_heights,
                             Texture2D<23> floor_sheet,
                             Texture2D<29> water_levels,
                             Sampler<49> linear_repeat) {
  float4 kind = draw.value.class_;
  float tier = kind.y;
  unsigned item = instance;
  if (tier < 1.5f)
    item = gpu_load (candidates, unsigned (kind.x) + instance);
  float4 rock = gpu_load (rocks, item * 3u);
  float4 ground = gpu_load (rocks, item * 3u + 1u);
  float4 identity = gpu_load (rocks, item * 3u + 2u);
  float radius = rock.w;
  float2 period = swizzle (forest.value.world, 0, 1);
  float3 eye = rgb (frame.value.camera_position);
  float3 centre = scree::tree_root (rock, period, eye);
  float3 origin = centre - eye;
  float4 cull = forest.value.cull;
  float pixels = radius * 0.5f * cull.z * cull.w /
                 gpu_max (gpu_sqrt (dot (origin, origin)), 0.6f);
  float2 levels = { gpu_smoothstep (3.75f, 7.5f, pixels),
                    gpu_smoothstep (11.0f, 21.0f, pixels) };
  bool chip = tier > 1.5f;
  BoulderShape shape = shape_boulder (rock, ground, identity, chip);
  float snow = boulder_snow (rock,
                             ground,
                             period,
                             frame.value.relief,
                             frame.value.ambient.w,
                             floor_sheet,
                             linear_repeat);
  float moist = ground.w;
  RockCorner split =
    rock_morph (shape, index, corners, tier, levels, moist, snow, true);
  float3 offset = boulder_offset (split.point, shape);
  float keep = chip ? 1.0f
                    : rock_presence (origin, radius, forest.value.mode.w) *
                        gpu_smoothstep (0.65f, 1.28f, pixels);
  float3 raised = settle_rock (split.raised, radius, keep);
  float3 rel = origin + raised;
  unsigned seed = shape.seed;
  bool fixed = shape.fixed;
  float hue = (fixed ? 0.32f : 1.0f) * (tree_hash (seed, 30u) - 0.5f);
  float value =
    0.97f + (fixed ? 0.08f : 0.26f) * (tree_hash (seed, 31u) - 0.5f);
  float3 stone = fixed ? float3 { 0.51f, 0.49f, 0.47f } +
                           float3 { 0.14f, 0.14f, 0.10f } * identity.w
                       : float3 { 0.54f, 0.52f, 0.49f };
  float3 tint = shape.wayside
                  ? wayside_mineral (seed, -1.0f - moist)
                  : (stone + hue * float3 { 0.08f, 0.0f, -0.08f }) * value;
  float4 gaps = { 0.0f, 0.0f, 0.0f, 0.0f };
  float2 d = swizzle (rel, 0, 2);
  float d2 = dot (d, d);
  if (chip) {
    gaps =
      float4 { identity.y + dot (raised, rgb (ground)),
               identity.z + raised.y,
               identity.w,
               kind.z *
                 (1.0f - gpu_smoothstep (20.25f, 42.25f, dot (rel, rel))) };
  } else if (kind.z > 0.5f && d2 < 576.0f && tier < 1.5f && radius >= 0.12f) {
    float3 point = eye + rel;
    float2 xz = swizzle (point, 0, 2);
    float3 fit = survey_plane (xz,
                               swizzle (eye, 0, 2),
                               terrain,
                               road_segments,
                               road_index,
                               heights,
                               fine_heights);
    float2 slope = swizzle (fit, 1, 2);
    float mantle = 0.0f;
    if (snow > 0.001f)
      mantle = snow * boulder_mantle (xz, swizzle (terrain.value.scale, 0, 2));
    float water = 0.0f;
    if (kind.w > 0.5f)
      water =
        scree::stone_water_depth (xz, fit.x, terrain, heights, water_levels);
    float gap =
      (point.y - fit.x - mantle) / gpu_sqrt (1.0f + dot (slope, slope));
    gaps = float4 { gap,
                    point.y - fit.x - water,
                    gpu_smoothstep (0.0f, 0.055f, water),
                    1.0f - gpu_smoothstep (324.0f, 576.0f, d2) };
  }
  float rise =
    split.point.y * shape.stretch.y +
    (fixed ? -0.09f - 0.34f * tree_hash (seed, 46u) : (chip ? 0.22f : 0.4f));
  float4 here = frame.value.view_proj * rgba (rel, 1.0f);
  float3 previous =
    (centre - rgb (frame.value.previous_camera_position)) + raised;
  return { forest_clip (here, frame.value.temporal),
           rel,
           { gpu_pow (tint, 2.2f) },
           { moist },
           rgba (rgb (ground), rise),
           here,
           frame.value.previous_view_proj * rgba (previous, 1.0f),
           rgba (split.radial, snow),
           split.normal,
           rgba (offset, radius),
           { rgba (shape.salt, tree_hash (seed, 35u)) },
           gaps,
           { rgba (origin, fixed ? 1.0f : 0.0f) } };
}
