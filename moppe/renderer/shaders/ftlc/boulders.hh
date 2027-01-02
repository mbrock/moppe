#pragma once

#include "boulder_contact.hh"
#include "boulder_material.hh"
#include "boulder_snow.hh"
#include "lamps.hh"
#include "scree.hh"
#include "world_gi.hh"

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

BouldersVertex BOULDERS_VERTEX (unsigned index,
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

#ifdef BOULDERS_GUIDES
using BouldersOut = GuidedOut;
#else
using BouldersOut = SceneOut;
#endif

BouldersOut BOULDERS_FRAGMENT (float3 relative,
                               Flat<float3> albedo,
                               Flat<float> moisture,
                               float4 support,
                               float4 here,
                               float4 then,
                               float4 crown,
                               float3 smooth_normal,
                               float4 slab,
                               Flat<float4> joint,
                               float4 bed_gaps,
                               Flat<float4> centre_rel,
                               Uniform<Frame, 0> frame,
                               Storage<float, 10> cloud_shade,
                               Storage<float4, 11> light_data,
                               Storage<float4, 12> contacts,
                               Storage<unsigned, 13> scree_counts,
                               Storage<float4, 14> scree_shapes,
                               Depth2D<24> shadow_map,
                               Texture2D<25> closure,
                               Texture2D<26> sky_gi,
                               Texture2D<27> horizon_a,
                               Texture2D<28> horizon_b,
                               Sampler<49> linear_repeat,
                               Sampler<51> shadow_compare) {
  float3 eye = rgb (frame.value.camera_position);
  float3 world = eye + relative;
  float dist = gpu_max (gpu_sqrt (dot (relative, relative)), 0.001f);
  float3 view = -relative / dist;
  float3 light = rgb (frame.value.sun_direction);
  bool wayside = moisture.value < 0.0f;
  float3 dx = gpu_ddx (relative);
  float3 dy = gpu_ddy (relative);
  float3 raw = boulder_normal (cross (dx, dy), smooth_normal);
  float3 facet = dot (raw, view) < 0.0f ? -raw : raw;
  float3 sn0 = boulder_normal (smooth_normal, facet);
  // Retain sharp cleavage, but follow the worn faces across triangles.
  float3 sn = boulder_normal (
    mix (facet, sn0, gpu_smoothstep (-0.02f, 0.23f, dot (sn0, view))), facet);
  float edge = 1.0f - gpu_smoothstep (0.72f, 0.97f, dot (sn, facet));
  float3 base = boulder_normal (
    mix (sn, facet, mix (wayside ? 0.48f : 0.20f, 0.79f, edge)), sn);
  float3 local = rgb (slab);
  float radius = slab.w;
  float rise = support.w;
  float3 wp = local + rgb (joint.value);
  float seed = joint.value.w;
  float area = gpu_sqrt (gpu_max (dot (dx, dx), dot (dy, dy)));
  float detail = 1.0f - gpu_smoothstep (0.004f, 0.021f, area);
  float mode = frame.value.sky_pole.w;

  // The hash plane is XZ, as in the vertex lift. The warped section
  // guides the mica, stretched grains and the principal joint together.
  float4 a = stone_grain (swizzle (wp, 0, 2, 1) * 2.7f, 0xffffffffu);
  float4 b = stone_grain (swizzle (wp, 0, 2, 1) * 8.2f, 0xffffffffu);
  float patches = a.w;
  float tuft = b.w;
  float bearing = 6.2831853f * gpu_fract (seed * 4.81f);
  float slope = mix (-1.32f, 1.45f, gpu_fract (seed * 12.79f));
  float3 plane =
    normalize (float3 { gpu_cos (bearing), slope, gpu_sin (bearing) });
  float3 strike = { -gpu_sin (bearing), 0.0f, gpu_cos (bearing) };
  float3 dip = cross (plane, strike);
  float run = dot (local, strike);
  float down = dot (local, dip);
  float bed =
    dot (local, plane) + 0.083f * (patches - 0.5f) + 0.021f * (tuft - 0.5f);
  float3 fold = float3 { run, bed, down } + rgb (joint.value);
  float grain = stone_noise (fold * float3 { 15.0f, 56.0f, 26.0f });
  float sheet = bed + 0.009f * (grain - 0.5f);
  float mid = 1.0f - gpu_smoothstep (0.002f, 0.009f, area);
  float fine = 1.0f - gpu_smoothstep (0.0007f, 0.0039f, area);
  float3 flint = fold + (grain - 0.5f) * float3 { 0.011f, 0.004f, 0.0035f };
  float speck = 0.5f;
  if (mid > 0.001f)
    speck =
      mix (0.5f, stone_noise (flint * float3 { 69.0f, 168.0f, 93.0f }), mid);
  float chips = 0.5f;
  if (fine > 0.001f)
    chips =
      mix (0.5f, stone_noise (flint * float3 { 264.0f, 426.0f, 351.0f }), fine);
  float vein = dot (local, plane) +
               radius * 0.81f * (gpu_fract (seed * 3.11f) - 0.51f) +
               0.041f * (patches - 0.5f) + 0.023f * (tuft - 0.5f) +
               0.006f * (grain - 0.5f);
  float gap = gpu_abs (vein);
  float exposed = gpu_smoothstep (0.13f, 0.44f, radius) *
                  gpu_smoothstep (0.09f, 0.46f, gpu_fract (5.29f * seed)) *
                  gpu_smoothstep (0.14f, 0.42f, tuft);
  float crack = exposed * (1.0f - gpu_smoothstep (0.001f, 0.011f, gap));
  float incision = exposed * (1.0f - gpu_smoothstep (0.0f, 0.028f, gap));

  // Let dampness wick up along joints above the polished waterline.
  float near_bed = bed_gaps.w;
  float soil_height = bed_gaps.x;
  float water_height = bed_gaps.y;
  float shore = near_bed * bed_gaps.z;
  float wick = 0.035f + 0.082f * patches + 0.055f * tuft + 0.066f * incision +
               0.041f * (grain - 0.5f) + 0.015f * (speck - 0.5f);
  float wash =
    shore *
    (1.0f - gpu_smoothstep (wick - 0.033f, wick + 0.037f, water_height));
  float film = shore * (1.0f - gpu_smoothstep (0.005f, 0.047f, water_height));
  float damp =
    gpu_max (wash * 0.87f, gpu_smoothstep (0.16f, 0.82f, moisture.value));
  float upward = mix (sn0, facet, 0.17f).y;
  MossHit moss = boulder_moss (wp,
                               base,
                               view,
                               radius,
                               seed,
                               area,
                               detail,
                               fine,
                               mode,
                               a,
                               b,
                               grain,
                               speck,
                               incision,
                               damp,
                               upward,
                               film);
  float bedded = centre_rel.value.w;
  Gneiss gneiss = boulder_gneiss (albedo.value,
                                  radius,
                                  seed,
                                  bedded,
                                  area,
                                  detail,
                                  run,
                                  down,
                                  sheet,
                                  patches,
                                  tuft,
                                  grain,
                                  speck,
                                  chips,
                                  crack);
  float4 weather = { 1.0f, 1.0f, 1.0f, 0.0f };
  if (bedded > 0.5f)
    weather = bed_weather (
      eye + rgb (centre_rel.value), local, patches, tuft, grain, area);
  float3 stone = gneiss.tint * rgb (weather);
  if (wayside) {
    float grains = 0.98f + 0.22f * (grain - 0.5f) + 0.39f * (speck - 0.5f) +
                   0.25f * (chips - 0.5f) + 0.22f * gneiss.quartz -
                   0.24f * gneiss.mica;
    float3 fresh = mix (stone, grains * albedo.value, 0.78f);
    float dust =
      0.62f - 0.52f * gpu_smoothstep (0.0f, 0.29f, soil_height / radius);
    stone = mix (fresh, grains * float3 { 0.195f, 0.127f, 0.076f }, dust);
  }

  // Pale growing tips surround a darker, pitted centre.
  float scab = stone_noise (wp * 11.6f + float3 { 2.3f, 13.2f, 49.0f });
  float lichen = 0.60f * scab + 0.24f * (1.0f - tuft) + 0.15f * grain +
                 0.21f * (speck - 0.5f) + 0.19f * (chips - 0.5f);
  float margin = 0.023f + 0.085f * gpu_smoothstep (0.002f, 0.021f, area);
  float outside = gpu_smoothstep (0.681f - margin, 0.681f + margin, lichen);
  float mature = gpu_smoothstep (0.69f, 0.79f, lichen);
  float pits = gpu_smoothstep (0.12f, 0.33f, chips + 0.42f * (speck - 0.5f));
  float colony = (wayside ? 0.0f : outside) * mix (1.0f, pits, mature) *
                 gpu_smoothstep (-0.48f, 0.30f, upward) *
                 mix (gpu_smoothstep (0.0f, 0.42f, rise),
                      gpu_smoothstep (0.003f, 0.15f, soil_height),
                      near_bed) *
                 (1.0f - 0.92f * wash) * (1.0f - 0.83f * crack);
  float ochre = gpu_smoothstep (0.66f, 0.83f, patches);
  float3 lichen_color =
    mix (srgb (0.58f, 0.604f, 0.499f), srgb (0.76f, 0.513f, 0.193f), ochre);
  float3 rock_lichen =
    mix (stone,
         lichen_color * (1.11f - 0.47f * mature + 0.48f * (speck - 0.5f) +
                         0.74f * (chips - 0.5f)),
         0.91f * colony);
  float old_wet = gpu_smoothstep (0.34f, 0.82f, moisture.value) *
                  (1.0f - gpu_smoothstep (0.06f, 0.49f, rise));
  float4 neighbour =
    contact_near (contacts, relative, true, rgb (centre_rel.value));
  float pinch = 1.0f - gpu_smoothstep (-0.01f, 0.067f, neighbour.x);
  float pool = gpu_clamp (1.0f - 3.65f * neighbour.x, 0.0f, 1.0f);
  float side_shadow = neighbour.w * (0.31f * pinch + 0.69f * pool * pool);
  float chips_ao = scree_occlusion (
    scree_counts, scree_shapes, relative, rgb (centre_rel.value));
  float depth = gpu_clamp (radius * 0.27f, 0.015f, 0.39f);
  float seat = gpu_smoothstep (-0.014f, depth, soil_height);
  float contact =
    wayside ? gpu_smoothstep (-0.08f * radius, 0.26f * radius, soil_height)
            : mix (gpu_smoothstep (-0.03f, 0.41f, rise), seat, near_bed);
  float wicked = damp * 0.74f * (1.0f - contact);
  float wet = gpu_max (wash, mix (old_wet, wicked, near_bed));
  float3 surface = mix (rock_lichen, moss.tint, moss.mask) *
                   mix (1.0f, mix (0.44f, 0.28f, wash), wet) *
                   mix (mix (0.36f, 0.51f, near_bed), 1.0f, contact) *
                   (1.0f - 0.33f * side_shadow) * (1.0f - 0.26f * chips_ao) *
                   (1.0f - 0.31f * moss.rim * detail);

  // Recover the tangent gradient of relief in metres, even near a silhouette.
  float h = 0.010f * (patches - 0.5f) - 0.011f * incision +
            0.0026f * (grain - 0.5f) + 0.00068f * (speck - 0.5f) +
            0.00036f * (chips - 0.5f) + 0.0015f * colony + 0.67f * moss.height +
            0.0016f * gneiss.quartz - 0.0014f * gneiss.mica + weather.w;
  float3 tangent_x = cross (dy, base);
  float3 tangent_y = cross (base, dx);
  float d = dot (dx, tangent_x);
  float3 slope_n = (gpu_ddx (h) * tangent_x + gpu_ddy (h) * tangent_y) *
                   (d / gpu_max (1.0e-18f, d * d));
  float bump_fade = 1.0f - gpu_smoothstep (0.03f, 0.12f, area);
  float scale = wayside
                  ? mix (0.26f, 0.65f, gpu_smoothstep (0.009f, 0.092f, radius))
                  : 1.0f;
  float3 bump = scale * slope_n *
                (bump_fade / gpu_sqrt (1.0f + 1.4f * dot (slope_n, slope_n)));
  float3 n = boulder_normal (base - bump, sn);

  // Settle the cap on the broad supporting face, not the mineral normal.
  float3 round = boulder_normal (rgb (crown), sn);
  float settled = crown.w;
  float edge_width = 0.006f + 1.3f * area;
  float level = gpu_min (radius, 1.36f) *
                  (0.74f * round.y + 0.26f * sn0.y + 0.094f * (patches - 0.5f) +
                   0.051f * (tuft - 0.5f) + (0.22f * settled - 0.47f)) +
                bump_fade * (0.028f * (scab - 0.5f) + 0.012f * (grain - 0.5f)) +
                detail * (0.019f * (speck - 0.5f) + 0.008f * (chips - 0.5f));
  float top = settled * gpu_smoothstep (-edge_width, edge_width, level);
  float lip = settled * gpu_smoothstep (-0.063f, 0.0f, level) *
              (1.0f - gpu_smoothstep (0.0f, 0.088f, level));
  float cold = gpu_smoothstep (0.0f, 0.116f, level);
  float3 drift = mix (float3 { 0.42f, 0.62f, 0.79f },
                      float3 { 0.884f, 0.937f, 0.98f },
                      cold) *
                 (1.0f + 0.11f * (patches - 0.5f) + 0.07f * (scab - 0.5f) +
                  0.14f * detail * (chips - 0.5f));
  surface = mix (surface * (1.0f - 0.48f * lip), drift, top);
  float3 powder = boulder_normal (
    mix (round, sn0, 0.25f) + float3 { 0.0f, 0.51f - 1.03f * lip, 0.0f } -
      0.128f * bump - 0.047f * swizzle (b, 0, 2, 1),
    round);
  float3 side = gpu_abs (round);
  bool over = side.y > 0.62f;
  float3 cap_u = over || side.z > side.x ? float3 { 1.0f, 0.0f, 0.0f }
                                         : float3 { 0.0f, 0.0f, 1.0f };
  float3 cap_v =
    over ? float3 { 0.0f, 0.0f, 1.0f } : float3 { 0.0f, 1.0f, 0.0f };
  float3 cap_phase = relative + 16.0f * gpu_fract (eye * 0.0625f);
  float2 phase = { dot (cap_phase, cap_u), dot (cap_phase, cap_v) };
  if (top > 0.01f) {
    float2 crystals = cap_crystals (phase, area);
    powder = powder - 0.8f * (1.0f - gpu_smoothstep (0.007f, 0.026f, area)) *
                        (cap_u * crystals.x + cap_v * crystals.y);
  }
  n = boulder_normal (mix (n, powder, top), sn);

  // At the foot the drift turns up the face except under the waterline.
  float3 bed_n = rgb (support);
  float2 wall = swizzle (sn0, 0, 2);
  float2 outward = wall / gpu_max (0.22f, gpu_sqrt (dot (wall, wall)));
  float at_foot = settled * near_bed * (1.0f - shore) *
                  gpu_smoothstep (0.57f, 0.84f, bed_n.y) *
                  (1.0f - gpu_smoothstep (0.018f, 0.085f, area));
  float2 xz = swizzle (world, 0, 2);
  BankHit bank = snow_bank (xz,
                            outward,
                            0.0f,
                            soil_height + 0.011f * (speck - 0.5f),
                            at_foot,
                            bed_n,
                            view,
                            area);
  float skirt = bank.cover;
  float cap = gpu_max (skirt, top);
  float2 drifts = { 0.0f, 0.0f };
  if (skirt > 0.002f)
    drifts = drift_slope (xz);
  float2 bank_slope = drifts + bank.slope;
  float3 bank_n = boulder_normal (
    bed_n - float3 { bank_slope.x, 0.0f, bank_slope.y } - 0.106f * bump, round);
  float3 white = { 1.0f, 1.0f, 1.0f };
  float3 bank_tint = mix (float3 { 0.62f, 0.78f, 0.91f },
                          white,
                          gpu_smoothstep (-0.024f, 0.091f, bank.gap));
  float3 bank_color =
    float3 { 0.94f, 0.977f, 1.0f } * bank_tint *
    (1.0f + 0.08f * (tuft - 0.5f) + 0.14f * detail * (chips - 0.5f));
  surface = mix (surface, bank_color, skirt);
  n = boulder_normal (mix (n, bank_n, skirt), sn);
  float bare =
    (1.0f - cap) * (1.0f - moss.mask) * gpu_smoothstep (0.11f, 0.40f, radius);
  StoneHit skin = read_stone (wp, base, view, light, area, dist, bare, mode);
  surface =
    surface * mix (white, skin.mineral, 0.46f) * (1.0f - 0.53f * skin.recess);
  if (mode > 1.5f)
    n = boulder_normal (n + skin.tilt, sn);

  // Keep the receiver in eye space. Move it along the supporting face
  // for small stones and towards the convex envelope for rounded caps.
  float graze = 1.0f - gpu_max (0.0f, dot (facet, light));
  float close = 1.0f - gpu_smoothstep (9.0f, 21.0f, dist);
  float facing = dot (round, light);
  float cap_graze = 1.0f - gpu_max (0.0f, facing);
  float3 rim_offset = round * cap_graze * gpu_min (0.15f, 0.132f * radius);
  float rim_light = mix (1.0f, gpu_smoothstep (-0.29f, 0.18f, facing), top);
  float3 receiver = relative +
                    close * mix (facet * (0.021f * graze), rim_offset, top) +
                    view * bank.travel;
  float bias = mix (0.5f, 0.081f + 0.12f * graze, close);
  float sun_lit = sun_lit_relative (
    frame, shadow_map, shadow_compare, cloud_shade, receiver, world, bias);
  SurfaceLight sky = surface_light (frame,
                                    world,
                                    n,
                                    sun_lit,
                                    0.0f,
                                    0.0f,
                                    closure,
                                    sky_gi,
                                    horizon_a,
                                    horizon_b,
                                    linear_repeat);
  float lit = sky.direct;
  float visibility = mix (0.05f, 1.0f, lit) * rim_light * skin.light;
  float overcast = gpu_smoothstep (0.6f, 0.95f, frame.value.sun_direction.w);
  float3 sun = rgb (frame.value.sun_diffuse);
  float3 specular = rgb (frame.value.sun_specular);
  float3 moss_sheen =
    sun * moss.tint *
    gpu_pow (gpu_clamp (1.0f - gpu_max (dot (n, view), 0.0f), 0.0f, 1.0f),
             2.2f) *
    moss.mask * (1.0f - cap) * visibility * 0.60f;
  float crevice_ao = 1.0f - 0.48f * crack * (1.0f - moss.mask) * (1.0f - cap);
  SnowResponse response =
    snow_light (cap, n, light, view, visibility, overcast);
  float foot_ao = wayside ? mix (0.67f, 1.0f, contact)
                          : mix (mix (0.58f, 0.22f, near_bed), 0.96f, contact);
  float ao = mix (foot_ao,
                  mix (0.34f, 1.0f, gpu_smoothstep (-0.012f, 0.065f, bank.gap)),
                  skirt) *
             crevice_ao * (1.0f - 0.67f * side_shadow) *
             (1.0f - 0.51f * skin.recess) * (1.0f - 0.78f * chips_ao) *
             (1.0f - 0.45f * moss.rim * detail);
  float3 fill = sky.indirect;
  if (wayside) {
    // The trail's ground-fill at roughness 0.90 with no compaction.
    float up = gpu_max (0.0f, dot (n, bed_n));
    float3 tint =
      mix (float3 { 1.17f, 1.0f, 0.76f }, float3 { 1.04f, 1.0f, 0.92f }, up);
    float open = gpu_smoothstep (-0.02f, 0.30f, frame.value.sky_sun.y) *
                 sky.horizon * gpu_smoothstep (0.34f, 0.86f, bed_n.y) *
                 (1.0f - cap);
    float3 scattered =
      sky.indirect * tint * float3 { 1.025f, 0.97f, 0.84f } +
      sun * float3 { 0.111f, 0.103f, 0.080f } * (1.0f - 0.72f * (up * lit));
    fill = mix (sky.indirect * tint, scattered, open);
  }
  float3 diffuse = sun * response.sun * crevice_ao +
                   snow_skylight (fill, cap) * ao * response.sky +
                   lamp_light (frame, light_data, world, n);
  float polish = gpu_max (
    gpu_max (gneiss.quartz, skin.polish),
    gpu_max (gpu_max (0.77f * gneiss.feldspar, 0.86f * gneiss.mica),
             gpu_smoothstep (0.04f, 0.34f, dot (skin.tilt, skin.tilt))));
  float dry =
    wayside
      ? mix (0.87f, 0.68f, polish)
      : mix (mix (0.74f, 0.42f, polish), 0.95f, gpu_max (colony, skin.recess));
  float rough = mix (
    mix (dry, mix (0.21f, 0.10f, film), wet), 0.92f, gpu_max (moss.mask, cap));
  float3 nx = gpu_ddx (n);
  float3 ny = gpu_ddy (n);
  float variance = gpu_min (0.5f * (dot (nx, nx) + dot (ny, ny)), 0.18f);
  float seen = gpu_sqrt (gpu_sqrt (rough * rough * rough * rough + variance));
  float3 flash = snow_flash (phase,
                             area,
                             float2 { dot (dx, cap_u), dot (dx, cap_v) },
                             float2 { dot (dy, cap_u), dot (dy, cap_v) },
                             top,
                             visibility,
                             overcast,
                             mix (sn0, round, 0.75f),
                             light,
                             view);
  float3 shaded = moss_sheen + specular * 3.2f * flash;
  if (mode > 0.5f) {
    float open = sky.open * ao * (1.0f - 0.75f * rough) *
                 (wayside ? mix (0.34f, 0.8f, lit) : 1.0f);
    shaded = shaded + rgb (material_light (frame,
                                           surface,
                                           float4 { 0.0f, seen, 0.0f, 0.0f },
                                           n,
                                           view,
                                           diffuse,
                                           visibility,
                                           open,
                                           1.0f,
                                           0.0f));
  } else {
    float3 half_v = boulder_normal (light + view, light);
    float ndoth = gpu_max (dot (n, half_v), 0.0f);
    float3 wet_spec = specular * gpu_pow (ndoth, 54.0f) * wet *
                      (1.0f - moss.mask) * (1.0f - cap) * visibility * 0.52f;
    float3 mica_glint = specular * gpu_pow (ndoth, 96.0f) *
                        gpu_smoothstep (0.72f, 0.94f, speck) *
                        (1.0f - moss.mask) * (1.0f - cap) * (1.0f - overcast) *
                        visibility * 0.24f;
    shaded = shaded + (surface * diffuse + wet_spec + mica_glint);
  }
  float3 fogged = hazed (shaded,
                         world,
                         eye,
                         frame.value.fog_color,
                         rgb (frame.value.sky_sun),
                         frame.value.relief);
  if (mode > 2.5f && mode < 3.5f)
    fogged = float3 { skin.recess, 0.42f * skin.weight, 1.0f - skin.light };
  float bed_gap = mix (soil_height, water_height, shore);
  if (near_bed > 0.0f && bed_gap < neighbour.x)
    neighbour =
      float4 { bed_gap, shore > 0.5f ? 1.0f : 2.0f, neighbour.z, near_bed };
  float4 color = rgba (contact_view (neighbour, fogged, area, chips_ao), 1.0f);

  // These hits lie on the current ray. Only the previous UV changes.
  float3 shift = moss.shift * (1.0f - cap) + view * bank.travel;
  float4 past = then + frame.value.previous_view_proj * rgba (shift, 0.0f);
  if (skin.weight > 0.0f)
    past = past + frame.value.previous_view_proj * rgba (skin.shift, 0.0f);
  float2 motion = clip_uv (past) - clip_uv (here);
#ifdef BOULDERS_GUIDES
  float guide = mode > 0.5f ? seen : mix (0.81f, 0.39f, wet);
  return { color, motion, rgba (surface, 0.0f), rgba (n, guide) };
#else
  return { color, motion };
#endif
}
