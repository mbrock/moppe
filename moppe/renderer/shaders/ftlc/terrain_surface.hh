#pragma once

#include "plant_light.hh"
#include "scene.hh"
#include "terrain_cache.hh"
#include "terrain_contact.hh"
#include "terrain_finish.hh"
#include "terrain_light.hh"
#include "terrain_stone.hh"
#include "terrain_trail.hh"
#include "terrain_weather.hh"

// Two independent showers of short-lived rings in the eye's 8 m window.
float2 pool_ring (const float2& uv, float clock, float cells, float pace) {
  float2 site = gpu_fract (uv * 0.125f) * cells;
  float2 at = gpu_floor (site);
  float step = clock * pace + wind_hash (at);
  float2 key = at + gpu_floor (step) * float2 { 83.0f, 113.0f };
  float2 random = { wind_hash (key),
                    wind_hash (key + float2 { 71.0f, 13.0f }) };
  float2 delta = gpu_fract (site) - 0.5f - 0.44f * (random - 0.5f);
  float radius = gpu_sqrt (gpu_max (0.000001f, dot (delta, delta)));
  float age = gpu_fract (step);
  float gap = radius - 0.29f * age;
  float window = gpu_smoothstep (0.0f, 0.075f, age) *
                 (1.0f - gpu_smoothstep (0.11f, 0.94f, age)) *
                 (1.0f - gpu_smoothstep (0.0f, 0.086f, gpu_abs (gap))) *
                 (1.0f - gpu_smoothstep (0.215f, 0.279f, radius));
  return delta / radius * window * gpu_cos (gap * 93.0f);
}

#ifdef GROUND_GUIDES
GuidedOut
#else
SceneOut
#endif
GROUND_FRAGMENT (float3 world,
                 float3 local,
                 float2 uv,
                 float4 here,
                 float4 then,
#ifdef GROUND_RIBBON
                 float clip,
                 float4 lane,
                 float4 measure,
                 float4 way,
#endif
                 FragCoord pixel,
                 Uniform<Frame, 0> frame,
                 Uniform<Terrain, 1> terrain,
                 Storage<float4, 3> segments,
                 Storage<unsigned, 4> index,
#ifndef GROUND_LIVE
                 Uniform<Cache, 5> cache,
#endif
                 Uniform<Weather, 7> weather,
#ifdef GROUND_RIBBON
                 Storage<float4, 8> nodes,
#endif
                 Storage<float, 10> shade,
                 Storage<float4, 11> lights,
                 Storage<float4, 12> contacts,
                 Storage<unsigned, 13> counts,
                 Storage<float4, 14> shapes,
                 Texture2D<19> detail,
                 Depth2D<24> shadow_map,
                 Texture2D<26> sky_gi,
#ifdef GROUND_LIVE
                 Texture2D<16> heights,
                 Texture2D<17> normals,
                 Texture2D<18> fine,
                 Texture2D<20> more,
                 Texture2D<21> plants,
                 Texture2D<22> landscape,
                 Texture2D<23> ground,
                 Texture2D<25> closure,
                 Texture2D<27> scars,
                 Texture2D<28> bedrock,
#else
                 Texture2D<20> atlas,
                 Texture2D<21> slopes,
                 Texture2D<22> normals,
                 Texture2D<25> grain,
                 Texture2D<27> horizon_a,
                 Texture2D<28> horizon_b,
                 Sampler<48> linear_clamp,
#endif
                 Texture2D<29> snow_pack,
                 Texture2D<30> water_levels,
                 Texture2D<31> surf,
                 Sampler<49> repeat,
                 Sampler<51> compare) {
  float3 dx = gpu_ddx (local);
  float3 dy = gpu_ddy (local);
  float footprint = ground_width (dx, dy);
  float2 xz = swizzle (world, 0, 2);
  float3 eye = rgb (frame.value.camera_position);
  float3 sun = rgb (frame.value.sun_direction);
  float distance = length (world - eye);
  float3 dir = normalize (-local);
  float above = world.y - frame.value.relief.x;
  float rise = above / gpu_max (frame.value.relief.y, 1.0f);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float2 period = extent * swizzle (terrain.value.scale, 0, 2);
  float metres = period.x;
#ifdef GROUND_LIVE
  float missing = 0.0f;
  DryGround dry =
    eval_dry_ground (xz,
                     world.y,
                     uv,
                     footprint,
                     1.0f - gpu_smoothstep (450.0f, 650.0f, distance),
                     terrain.value.fine_window.w > 0.0f,
                     frame,
                     terrain,
                     segments,
                     index,
                     heights,
                     normals,
                     fine,
                     detail,
                     more,
                     plants,
                     landscape,
                     ground,
                     closure,
                     scars,
                     bedrock,
                     water_levels,
                     repeat);
#else
  CachedGround tile = read_ground_cache (local,
                                         xz,
                                         period,
                                         footprint,
                                         cache,
                                         atlas,
                                         slopes,
                                         normals,
                                         grain,
                                         linear_clamp);
  float missing = tile.missing;
#if defined(GROUND_FIELD) || defined(GROUND_LOOSE)
  bool painted = true;
#else
  bool painted = false;
#endif
  DryGround dry = cached_ground (tile,
                                 world,
                                 uv,
                                 dx,
                                 dy,
                                 footprint,
                                 period,
                                 painted,
                                 terrain,
                                 segments,
                                 index,
                                 detail,
                                 repeat);
#endif
#ifdef GROUND_PORTAL
  gpu_discard_if (
    tunnel_portal_cut (local, xz, world.y, terrain, segments, index));
#endif

  // Form the phase separately from the local offset. A world-space
  // coordinate would round away millimetres of gravel on a large map.
  float2 dxz = swizzle (dx, 0, 2);
  float2 dyz = swizzle (dy, 0, 2);
  GroundPrint patch = project_ground (dxz, dyz);
  float scale = detail_world_scale (metres);
  float density = 1851.0f * scale / gpu_max (metres, 1.0f);
  float span = metres / scale;
  float2 camera = swizzle (eye, 0, 2);
  float2 key = camera - span * gpu_floor (camera / span);
  float2 micro_uv = swizzle (local, 0, 2) * density + gpu_fract (key * density);
  float lod =
    1.442695f * gpu_log (gpu_max (1.0f, patch.width * 512.0f * density));
  float4 micro = grain_mean (sample_bed (detail,
                                         repeat,
                                         micro_uv,
                                         float2 { 0.0f, 0.0f },
                                         lod,
                                         density * patch.offset),
                             lod);
  float2 phase = grain_phase (local, eye);
#ifdef GROUND_RIBBON
  gpu_discard_if (clip < 0.004f);
#if defined(GROUND_FIELD) || defined(GROUND_LOOSE)
  float lift = 0.01f;
#else
  float lift = clip;
#endif
#ifdef GROUND_FIELD
  float4 paving = rgba (rgb (lane), 0.0f);
  float4 run = { measure.x, measure.y, -1.0f, measure.w };
#else
  float4 paving = lane;
  float4 run = measure;
#endif
#ifdef GROUND_LOOSE
  bool loose = true;
#else
  bool loose = false;
#endif
  RibbonSurface road = ribbon_surface (dry,
                                       xz,
                                       local,
                                       uv,
                                       lift,
                                       paving,
                                       run,
                                       way,
                                       footprint,
                                       distance,
                                       metres,
                                       micro,
                                       sun,
                                       terrain.value.roads.x,
                                       loose,
                                       detail,
                                       repeat);
  dry = ribbon_dry (road);
  Asphalt tar = ribbon_asphalt (road);
  float3 normal = road.normal;
  float2 lip = road.lip;
  GroundFinish course = read_pavement (road.field_albedo,
                                       phase,
                                       footprint,
                                       patch,
                                       road.share,
                                       tar,
                                       micro,
                                       uv,
                                       metres,
                                       paving,
                                       run,
                                       road.pixel,
                                       road.retained,
                                       road.edge,
                                       detail,
                                       repeat);
  float3 raw = ribbon_albedo (road, course.tint);
  float finish_rough = mix (dry.base_rough, tar.rough, road.share);
#else
  float3 normal = dry.normal;
  float2 lip = { 1.0f, 1.0f };
  float3 raw = gpu_max (dry.path_ground, 0.0f);
  float finish_rough = dry.base_rough;
#endif
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  GroundWeather w = ground_weather (dry,
                                    world,
                                    local,
                                    uv + 0.5f / extent,
                                    phase,
                                    micro,
                                    normal,
                                    raw,
                                    footprint,
#ifdef GROUND_RIBBON
                                    road.share,
                                    lift,
                                    paving,
                                    way,
                                    tar.work,
#else
                                    0.0f,
                                    0.0f,
                                    zero,
                                    zero,
                                    zero,
#endif
                                    frame,
                                    terrain,
                                    weather,
                                    detail,
                                    snow_pack,
                                    water_levels,
                                    surf,
                                    repeat);
  float3 to_eye = w.to_eye;
  float snow = w.snow_share;
  float puddle = w.puddle;
  float slab = gpu_max (0.0f, dry.substrate);
  float ash = gpu_max (0.0f, -dry.substrate);
  float strength = dry.grain_strength;
  float compact = dry.compaction;
  float natural = 1.0f - compact;
  float recover = slab * missing;
  float fade = gpu_smoothstep (
    0.036f + 0.045f * recover, 0.125f + 0.044f * recover, footprint);
  float close = natural * (1.0f - snow) *
                (1.0f - gpu_smoothstep (0.62f, 0.94f, compact)) *
                (1.0f - 0.92f * puddle) * (1.0f - w.steep) * (1.0f - fade);
  float soil = gpu_smoothstep (0.33f, 0.61f, dry.base_rough);
  bool possible = compact > 0.001f && footprint < 0.068f;
#ifdef GROUND_RIBBON
  float gravel =
    gpu_max (
      gpu_max (0.0f, -paving.w) *
        (1.0f -
         gpu_smoothstep (0.73f * road.apron, road.apron + 0.11f, road.edge)),
      road.sealed * (1.0f - tar.look.x) *
        (1.0f - gpu_smoothstep (0.67f * road.apron, road.apron, road.edge))) *
    (1.0f - gpu_smoothstep (0.015f, 0.054f, footprint)) * (1.0f - snow) *
    (1.0f - puddle) * gpu_smoothstep (0.29f, 0.61f, compact);
  TreadFrame tread = carried_tread (local,
                                    paving,
                                    run,
                                    way,
                                    lift < 0.5f && possible && distance < 20.0f,
                                    terrain,
                                    nodes);
  float2 stamp = road.pixel;
  float tar_w = road.share * (1.0f - snow) * (1.0f - puddle) *
                (1.0f - gpu_smoothstep (0.009f, 0.037f, footprint));
  tar_w = tar_w > gravel ? tar_w : 0.0f;
  gravel = gpu_max (gravel, tar_w);
#else
  float gravel = 0.0f;
  TreadFrame tread =
    worn_way (xz, possible && distance < 32.0f, terrain, segments, index);
  float2 stamp = { footprint, footprint };
#endif
  float4 at = tread.location;
  float rim = gpu_abs (at.y) - at.z;
  float trail = (at.z >= 0.01f ? 1.0f : 0.0f) * tread.support *
                (1.0f - gpu_smoothstep (0.024f, 0.068f, footprint)) *
                (1.0f - gpu_smoothstep (0.33f, 0.88f, rim)) * (1.0f - snow) *
                (1.0f - puddle);
  gravel = gpu_max (gravel, trail);
  float earth = close * soil * (1.0f - gravel);
  float wash_w = close * (1.0f - soil) *
                 gpu_smoothstep (0.04f, 0.113f, strength) *
                 gpu_smoothstep (0.32f, 1.72f, above) *
                 (1.0f - gpu_smoothstep (0.015f, 0.059f, footprint));
  float mode = frame.value.sky_pole.w;
  FlagBed bed = { -1.0f, zero };
  if (weather.value.rain.y > 0.5f && distance < 22.0f)
    bed = flag_street (local, weather);
  float flag =
    w.shelter * (1.0f - snow) * gpu_smoothstep (0.19f, 0.49f, normal.y) *
    gpu_smoothstep (-0.07f, 0.10f, bed.margin + 0.19f * (micro.w - 0.5f));
  float splash = 1.0f - gpu_smoothstep (0.0f, 1.62f, -w.eave);
  float wet = gpu_max (w.wet,
                       flag * w.storm *
                         (0.09f + 0.50f * splash +
                          0.39f * gpu_smoothstep (0.34f, 0.75f, micro.w)));
  puddle = puddle * (1.0f - 0.84f * flag);
  earth = earth * (1.0f - flag);
  wash_w = wash_w * (1.0f - flag);
  gravel = gravel * (1.0f - flag);
  float shoal = mode > 1.5f
                  ? wash_w * gpu_smoothstep (0.025f, 0.18f, dot (normal, dir)) *
                      (1.0f - gpu_smoothstep (0.006f, 0.023f, footprint))
                  : 0.0f;
  wash_w = wash_w * (1.0f - shoal);

  // Only evaluate relief for finishes that reach the pixel.
  float3 base = w.albedo_rock;
  GroundFinish finish = { base, { 0.0f, 0.0f }, 0.0f, 1.0f, 1.0f };
  GroundFinish grit = finish;
  GroundFinish wash = finish;
  if (earth > 0.002f)
    finish = close_ground (base,
                           phase,
                           footprint,
                           dir,
                           micro,
                           slab,
                           ash,
                           dry.canopy_density,
                           patch,
                           uv,
                           metres,
                           xz,
                           detail,
                           repeat);
  if (gravel > 0.002f && trail > 0.0f)
    grit = close_trail (base,
                        phase,
                        footprint,
                        micro,
                        swizzle (at, 0, 1),
                        swizzle (tread.history, 0, 1),
                        float3 { at.w, stamp.x, stamp.y },
                        xz,
                        at.z,
                        tread.code,
                        swizzle (tread.history, 2, 3),
                        patch,
                        sun,
                        normal,
                        detail,
                        repeat);
  float held = (1.0f - snow) * (1.0f - flag) * (1.0f - puddle);
#ifdef GROUND_RIBBON
  Roadbed worn =
    worn_roadbed (lift, paving, run, terrain.value.roads, segments, index);
  if (gravel > 0.002f && trail <= 0.0f && tar_w <= 0.0f)
    grit = close_gravel (
      base, phase, footprint, patch, worn, sun, normal, paving, detail, repeat);
  if (tar_w > 0.0f)
    grit = GroundFinish {
      base, course.slope, course.rough_change, course.sunlight, course.occlusion
    };
  if (lift > 0.5f || paving.w > 0.0f)
    held = 0.0f;
#endif
  if (wash_w > 0.002f)
    wash = close_shingle (base, phase, footprint, dir, micro, detail, repeat);
  float4 trace =
    tyre_contact (local, footprint, micro.x - 0.5f, held, terrain, contacts);
  float micro_ao =
    mix (mix (mix (1.0f, finish.occlusion, earth), wash.occlusion, wash_w),
         grit.occlusion,
         gravel) *
    gpu_clamp (1.0f + 28.0f * trace.w, 0.5f, 1.0f);
  float aggregate = 1.0f + compact * 0.13f * (stone_tone (micro.w) - 0.5f) *
                             (1.0f - gpu_smoothstep (0.12f, 0.65f, footprint));
  float3 albedo =
    mix (mix (mix (base, finish.tint, earth), wash.tint, wash_w) * aggregate,
         grit.tint,
         gravel);
  if (gpu_abs (trace.w) > 0.00012f)
    albedo = broken_turf (albedo, trace, micro);
#ifdef GROUND_RIBBON
  albedo = ribbon_leaves (
    albedo, road, worn, lift, paving.w, snow, puddle, flag, footprint, wet);
#endif
  albedo = albedo * (1.0f - trace.z) *
           ground_colour_variation (metres,
                                    footprint,
                                    dry.base_rough,
                                    compact,
                                    dry.canopy_density,
                                    snow,
                                    puddle,
                                    w.steep,
                                    uv,
                                    world,
                                    distance,
                                    detail,
                                    repeat);
  StoneHit flags = {
    rgb (zero), rgb (zero), rgb (zero), 0.0f, 0.0f, 1.0f, 0.0f
  };
  if (flag > 0.002f)
    flags = lay_flags (
      bed, normal, dir, sun, footprint, micro, wet, flag, mode, detail, repeat);
  albedo = mix (albedo, flags.mineral, flag);
  float4 solid = contact_near (contacts, local, false, rgb (zero));
  float4 foot = stool_contact (local, eye, solid, counts);
  float gap = foot.x;
  float3 edge =
    contact_edge (foot, dx, dy, gpu_ddx (gap), gpu_ddy (gap), footprint);
  float2 outward = swizzle (edge, 0, 1);
  BankHit bank = snow_bank (xz,
                            outward,
                            gap,
                            0.0f,
                            edge.z * snow * (1.0f - w.packed) *
                              gpu_smoothstep (0.57f, 0.84f, normal.y),
                            normal,
                            dir,
                            footprint);
  float4 collar = contact_soil (albedo, foot, xz, micro, footprint, snow);
  float2 access =
    contact_light (float4 { bank.gap, foot.y, foot.z, foot.w }, edge, sun);
  float3 white = { 1.0f, 1.0f, 1.0f };
  float3 tint = mix (float3 { 0.62f, 0.78f, 0.91f },
                     white,
                     gpu_smoothstep (-0.024f, 0.091f, bank.gap));
  albedo = rgb (collar) * mix (white, tint, edge.z * snow);
  float bare = gpu_max (w.rock_env, slab) * natural * (1.0f - flag) *
               (1.0f - collar.w) * (1.0f - snow) * (1.0f - puddle);
  StoneHit skin = read_stone (stone_phase (local, eye),
                              normal,
                              dir,
                              sun,
                              footprint,
                              distance,
                              bare * (1.0f - shoal),
                              mode,
                              dry.limestone);
  if (shoal > 0.002f)
    skin = join_stone (skin,
                       washed_stones (phase,
                                      normal,
                                      dir,
                                      sun,
                                      footprint,
                                      micro,
                                      shoal,
                                      mode,
                                      base,
                                      wet,
                                      detail,
                                      repeat));
  albedo = albedo * skin.mineral;
  skin = join_stone (skin, flags);
  float fissure = skin.recess;
  albedo = albedo * (1.0f - 0.53f * fissure);
  float rock_ao = w.rock_ao * (1.0f - 0.51f * fissure);

  // Planar grain fades into triplanar rock. Standing water has a level
  // surface, but between individual stones the film follows the bed.
  float planar = 1.0f - 0.88f * gpu_smoothstep (0.76f, 0.46f, normal.y);
  float2 grit_slope = swizzle (trace, 0, 1) + finish.slope * earth +
                      wash.slope * wash_w + grit.slope * gravel;
  float2 slope = (dry.dry_slope * (1.0f - 0.88f * shoal) +
                  (strength + 0.024f * earth) * mix (1.04f, 1.35f, compact) *
                    detail_slope (micro, float2 { 1851.0f, 0.0f }) +
                  grit_slope) *
                 planar * (1.0f - flag) * (1.0f - puddle);
  float film = puddle * w.rainfall * (1.0f - snow);
  float standing =
    puddle * (1.0f - snow) *
    gpu_max (w.damp, gpu_smoothstep (0.965f, 0.985f, dry.puddle_pot));
  float2 rings = { 0.0f, 0.0f };
  if (film > 0.015f && footprint < 0.012f) {
    float clock = frame.value.camera_position.w;
    rings =
      film *
      (0.104f * resolved (50.0f, footprint) *
         pool_ring (phase, clock, 32.0f, 2.67f) +
       0.084f * resolved (75.0f, footprint) *
         pool_ring (phase + float2 { 0.073f, 0.89f }, clock, 49.0f, 3.47f));
  }
  float2 duff = -0.15f * outward * edge.z * collar.w *
                gpu_smoothstep (-0.01f, 0.05f, gap) * (1.0f - puddle);
  float2 near_slope = swizzle (w.snow_data, 0, 1) + bank.slope + duff + rings;
  float3 rock_dn =
    w.rock_dn * (w.rock_env * (1.0f - 0.70f * snow)) * (1.0f - puddle);
  float3 tilt =
    -skin.tilt +
    float3 { slope.x + near_slope.x, 0.0f, slope.y + near_slope.y } - rock_dn;
  float3 level = mix (normal, float3 { 0.0f, 1.0f, 0.0f }, standing * standing);
  float3 shaded = normalize (level - (tilt - level * dot (tilt, level)));
  float facing = gpu_clamp ((dot (normal, sun) + 0.08f) / 1.08f, 0.0f, 1.0f);
  float lambert =
    facing * (1.0f + gpu_clamp ((dot (shaded, sun) - dot (normal, sun)) /
                                  (facing + 0.35f),
                                -0.75f,
                                0.90f));
  lambert = mix (
    lambert, gpu_max (0.0f, dot (shaded, sun)), gpu_max (skin.weight, gravel));

  // A single tap along the sun estimates the shadow of nearby grain.
  float micro_lit = 1.0f;
  if (footprint < 0.22f && snow < 0.85f && sun.y > 0.05f && strength > 0.04f) {
    float2 sxz = swizzle (sun, 0, 2);
    float len = gpu_max (length (sxz), 0.001f);
    float2 off = (sxz / len) * 0.11f * density;
    float h = read_grain (detail, repeat, micro_uv + off, lod).x;
    float occ =
      gpu_clamp ((h - micro.x - 0.06f * (sun.y / len)) * 2.8f, 0.0f, 1.0f);
    micro_lit = 1.0f - 0.34f * occ *
                         (1.0f - gpu_smoothstep (0.05f, 0.22f, footprint)) *
                         gpu_clamp (strength * 5.5f, 0.0f, 1.0f) *
                         (1.0f - snow) * (1.0f - puddle);
  }
  float grazing = 1.0f - gpu_max (dot (normal, sun), 0.0f);
  float bias = mix (0.065f, 1.0f, gpu_smoothstep (18.0f, 85.0f, distance));
  float3 receiver = local + normal * ((0.12f + 0.45f * grazing) * bias);
  float2 shadow = surface_shadow (frame,
                                  shadow_map,
                                  compare,
                                  shade,
                                  receiver,
                                  world,
                                  (0.75f + 3.1f * grazing) * bias,
                                  swizzle (pixel.value, 0, 1),
                                  1.0f);
  float canopy = mix (1.0f,
                      1.0f - 0.62f * dry.closure,
                      (1.0f - shadow.y) * frame.value.world_gi.w);
  float extinction = gpu_pow (distance * frame.value.fog_color.w, 1.5f);
  float fog = gpu_clamp (1.0f - gpu_exp (-extinction), 0.0f, 1.0f) *
              mix (1.0f, 0.58f, gpu_smoothstep (0.36f, 0.82f, rise));
#ifdef GROUND_LIVE
  GroundLighting lighting =
    read_ground_lighting (frame, world, sky_gi, repeat, closure);
#else
  GroundLighting lighting = read_ground_lighting (frame,
                                                  world,
                                                  sky_gi,
                                                  repeat,
                                                  period,
                                                  atlas,
                                                  grain,
                                                  horizon_a,
                                                  horizon_b,
                                                  linear_clamp);
#endif
  float2 chips = scree_occlusion (local + skin.shift, sun, counts, shapes);
  float direct = lip.y * access.y * (1.0f - 0.86f * chips.y) *
                 mix (1.0f,
                      gpu_pow (shadow.x, 1.3f),
                      gpu_clamp (2.5f * (1.0f - fog), 0.0f, 1.0f)) *
                 lighting.sun * canopy * w.snow_data.z *
                 mix (micro_lit, grit.sunlight, gravel) * skin.light *
                 mix (0.64f, 1.0f, rock_ao);
  float overcast = gpu_smoothstep (0.6f, 0.95f, frame.value.sun_direction.w);
  float3 flash = snow_flash (phase,
                             footprint,
                             dxz,
                             dyz,
                             snow,
                             w.packed,
                             direct,
                             overcast,
                             normal,
                             sun,
                             to_eye);
  float spark =
    rock_glint (xz, footprint, shaded, sun, to_eye, direct, overcast) *
    (1.0f - snow) * gpu_smoothstep (0.84f, 0.56f, dry.base_rough);

  // Filter roughness by the normal variance within the pixel before
  // computing sunlight, lamps and the fraction sent to the mirror pass.
  float dry_base =
    mix (finish_rough, 0.60f, gpu_clamp (w.snow_added * 1.6f, 0.0f, 1.0f));
  float cliff =
    mix (dry_base,
         mix (0.93f, 0.68f, w.rock_ao_detail * mix (0.85f, 1.15f, w.rock_tone)),
         w.rock_expose * 0.65f);
  float shear = gpu_smoothstep (0.04f, 0.34f, dot (skin.tilt, skin.tilt));
  float stone =
    mix (mix (0.74f, 0.42f, gpu_max (shear, skin.polish)), 0.95f, fissure);
  cliff = mix (cliff, mix (stone, 0.24f, wet * fissure), skin.weight);
  float dry_grit =
    gpu_clamp (mix (cliff, mix (0.61f, 0.32f, wet), shoal * (1.0f - fissure)) +
                 8.0f * trace.w + earth * finish.rough_change +
                 wash_w * wash.rough_change + gravel * grit.rough_change,
               0.18f,
               0.98f);
  float dry_rough =
    mix (mix (mix (dry_grit, 0.91f, collar.w), 0.94f, snow), 0.36f, w.packed);
  float rough = mix (
    mix (dry_rough *
           (1.0f - 0.38f * wet * gpu_smoothstep (0.95f, 0.62f, dry_rough)),
         0.50f,
         0.85f * wet * gpu_smoothstep (0.36f, 0.60f, compact) * (1.0f - snow)),
    0.03f + 0.156f * film,
    puddle);
  float3 nx = gpu_ddx (shaded);
  float3 ny = gpu_ddy (shaded);
  float bend = dot (nx, nx) + dot (ny, ny);
  float alpha = rough * rough;
  float seen =
    gpu_sqrt (gpu_sqrt (alpha * alpha + gpu_min (0.5f * bend, 0.18f)));
  float mirror_rise =
    2.0f * gpu_max (dot (shaded, to_eye), 0.0f) * shaded.y - to_eye.y;
  SnowResponse response = ground_snow_light (snow,
                                             w.packed,
                                             w.press,
                                             shaded,
                                             sun,
                                             to_eye,
                                             lambert,
                                             direct,
                                             overcast,
                                             w.snow_data.w);
  float4 soffit = reflect_soffit (
    local, shaded, dir, seen, w.shelter, frame, weather, lights);
  GroundLight light = light_ground (frame,
                                    lights,
                                    weather.value.rain.w,
                                    lighting,
                                    dry,
                                    world,
                                    local,
                                    to_eye,
                                    distance,
                                    footprint,
                                    rise,
                                    normal,
                                    shaded,
                                    albedo,
                                    chips.x,
                                    rock_ao,
                                    micro_ao,
                                    lip,
                                    w.snow_data,
                                    access,
                                    direct,
                                    snow,
                                    wet,
                                    rough,
                                    seen,
                                    mirror_rise,
                                    puddle,
                                    response.sun,
                                    response.sky,
                                    soffit);
  float3 lit = light.lit;
  if (light.blown > 0.0f) {
    float toward = gpu_max (0.0f, -dot (to_eye, sun));
    lit = mix (lit,
               0.95f * snow_skylight (light.fill, 1.0f) +
                 rgb (frame.value.sun_diffuse) * direct *
                   (0.30f + 1.1f * gpu_pow (toward, 5.0f)),
               light.blown);
  }
  float3 glints = flash * 3.2f * (1.0f - light.blown) +
                  spark * float3 { 0.92f, 0.97f, 1.06f };
  float3 color = hazed (lit + light.lamps + light.wood +
                          rgb (frame.value.sun_specular) * glints,
                        world,
                        eye,
                        frame.value.fog_color,
                        rgb (frame.value.sky_sun),
                        frame.value.relief);
  color = contact_view (foot, stone_view (color, skin, mode), footprint);
  float4 result =
    rgba (scree_view (color, foot.z, chips.x), 1.0f + light.mirrored);
  float4 past =
    then + frame.value.previous_view_proj * rgba (dir * bank.travel, 0.0f);
  float2 motion =
    stone_motion (here, past, skin, frame.value.previous_view_proj);
#ifdef GROUND_GUIDES
  return { result,
           motion,
           rgba (albedo * (1.0f - 0.21f * chips.x), 0.0f),
           rgba (shaded, seen) };
#else
  return { result, motion };
#endif
}
