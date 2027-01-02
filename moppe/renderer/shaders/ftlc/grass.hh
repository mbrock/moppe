#pragma once

#include "grass_blades.hh"
#include "plant_light.hh"

#ifdef GRASS_CUTOUT
#include "grass_fronds.hh"
#endif

// Grass blends both targets. Motion carries the same coverage as colour.
struct GrassOut {
  float4 color, motion;
#ifdef GRASS_GUIDES
  float4 base_metal, normal_rough;
#endif
};

GrassOut GRASS_FRAGMENT (float3 to_fragment,
                         float3 blade_normal,
                         float3 albedo,
                         float exposure,
                         Flat<float> stem,
                         float4 here,
                         float4 then,
                         float petals,
                         Flat<float> kind,
                         float2 frond_uv,
                         Uniform<Frame, 0> frame,
                         Uniform<Grass, 1> grass,
                         Storage<float, 10> cloud_shade,
                         Storage<float4, 11> light_data,
                         Depth2D<24> shadow_map,
                         Texture2D<25> closure,
                         Texture2D<29> sky_gi,
                         Texture2D<30> horizon_a,
                         Texture2D<31> horizon_b,
                         Sampler<49> linear_repeat,
                         Sampler<51> shadow_compare) {
  // Measure the tapered strip's projected width before any discard.
  float dry_stem = stem.value;
  float blade = kind.value;
  float2 du = gpu_ddx (frond_uv);
  float2 dv = gpu_ddy (frond_uv);
  float2 foot = du * du + dv * dv;
  float span = 2.0f / gpu_sqrt (gpu_max (0.0001f, foot.x));
  float steady = gpu_smoothstep (0.25f, 1.25f, span);
  float inset = frond_uv.x;
  if (dry_stem > 0.0f) {
    // On dry blades the spare petal lane carries the bow of the chord.
    float q = gpu_fract (-4.0f * frond_uv.y);
    inset = frond_uv.x - (petals + 2.0f) * 4.0f * q * (1.0f - q);
  }
  float edge = 0.5f * span * (1.0f - gpu_abs (inset));
  float coverage = gpu_min (gpu_min (1.0f, span), gpu_max (0.0f, 0.5f + edge));
  float distance = gpu_sqrt (dot (to_fragment, to_fragment));
  float pixels = blade_pixels (grass.value.habitat.w, distance);
#ifdef GRASS_CUTOUT
  float v = frond_uv.y;
  float rows = v >= 2.0f ? 20.0f : 15.0f;
  float cycles = rows * gpu_sqrt (foot.y);
  float fine = steady * (1.0f - gpu_smoothstep (0.16f, 0.51f, cycles));
  float2 shape = blade < 0.5f ? fern_leaflet (frond_uv, pixels, fine)
                 : v >= 2.0f  ? grain_head (frond_uv, pixels, fine)
                 : v >= 0.0f  ? ling_sprig (frond_uv, pixels, fine)
                              : float2 { 1.0f, 1.0f };
  gpu_discard_if (shape.x < 0.0f || coverage < 0.01f);
#endif

  float3 eye = rgb (frame.value.camera_position);
  float3 world = eye + to_fragment;
  float3 view = to_fragment / gpu_max (distance, 0.0001f);
  float3 n0 = normalize (blade_normal);
  float3 n = dot (n0, view) > 0.0f ? -n0 : n0;
  float3 sun = rgb (frame.value.sun_direction);
  // Only blades settle to the ensemble. Return to that response at the
  // grazing angle where the front and back of the leaf exchange places.
  float resolved = mix (1.0f, blade_resolved (pixels), blade);
  float resolvable = steady * gpu_smoothstep (1.5f, 4.0f, pixels);
  float petal = gpu_smoothstep (0.25f, 0.75f, petals);
  float facing = gpu_smoothstep (0.0f, 0.16f, gpu_abs (dot (n0, view)));
  float direct = resolved * facing * mix (0.38f, 1.0f, steady);
  float exp_t = gpu_clamp (exposure, 0.0f, 1.0f);
  float root_ao = mix (
    dry_stem > 0.0f ? 0.77f : 0.50f, 1.20f, gpu_smoothstep (0.0f, 1.0f, exp_t));
  float3 tip_warm = mix (float3 { 0.90f, 0.97f, 0.94f },
                         float3 { 1.08f, 1.04f, 0.86f },
                         gpu_smoothstep (0.35f, 1.0f, exp_t) * blade);
  float brush = 0.0f;
  if (blade > 0.5f) {
    float2 stroke = { (0.83f * world.x + 0.56f * world.z) * 0.22f,
                      (-0.56f * world.x + 0.83f * world.z) * 0.72f };
    brush = value_noise (stroke) - 0.5f;
  }
  float3 painterly = float3 {
    1.0f + 0.14f * brush, 1.0f + 0.06f * brush, 1.0f - 0.14f * brush
  } * (1.0f + 0.10f * brush);
  float3 surface = albedo * root_ao * tip_warm *
                   mix (float3 { 1.0f, 1.0f, 1.0f }, painterly, blade);
#ifdef GRASS_CUTOUT
  surface = surface * shape.y;
#endif

  // Within 12 m resolve the shadow's penumbra. Outside the cascades,
  // hand off to canopy closure without dropping the cloud shadow.
  PlantLight light = plant_light (
    frame, world, closure, sky_gi, horizon_a, horizon_b, linear_repeat);
  float bias =
    1.86f * mix (0.065f, 1.0f, gpu_smoothstep (18.0f, 85.0f, distance));
  float2 shadow = { 1.0f, 0.0f };
  if (distance < 12.0f) {
    shadow = plant_shadow (
      frame, shadow_map, shadow_compare, cloud_shade, to_fragment, world, bias);
  } else {
    SunPlace place = sun_place (frame, to_fragment, world, bias);
    float tap = shadow_tap (
      shadow_map, shadow_compare, place.at, frame.value.shadow.y, 0.0f, 0.0f);
    float cloud = cloud_lit (cloud_shade, frame.value.cloud_shadow, world, sun);
    shadow = float2 { cloud * mix (1.0f, tap, place.trust), place.trust };
  }
  float canopy_far = mix (1.0f,
                          1.0f - 0.62f * light.closure,
                          (1.0f - shadow.y) * frame.value.world_gi.w);
  float4 relief = frame.value.relief;
  float altitude = (world.y - relief.x) / gpu_max (relief.y, 1.0f);
  float extinction = gpu_pow (distance * frame.value.fog_color.w, 1.5f);
  float fog = gpu_clamp (1.0f - gpu_exp (-extinction), 0.0f, 1.0f) *
              mix (1.0f, 0.58f, gpu_smoothstep (0.36f, 0.82f, altitude));
  float cast =
    mix (1.0f, shadow.x, gpu_clamp (2.5f * (1.0f - fog), 0.0f, 1.0f)) *
    light.horizon * canopy_far;
  float lambert = mix (0.30f + 0.46f * gpu_abs (sun.y),
                       gpu_clamp ((dot (n, sun) + 0.10f) / 1.10f, 0.0f, 1.0f),
                       direct);
  float back =
    mix (0.30f, gpu_pow (gpu_max (dot (-n, sun), 0.0f), 1.8f), resolvable);
  float transmitted = mix ((0.14f / 3.2f) * cast,
                           back * gpu_exp (-2.0f * (1.0f - exposure)) * cast,
                           direct);
  float toward = gpu_clamp (dot (view, sun), 0.0f, 1.0f);
  float3 sky = plant_sky (frame, light, n, cast);
  float3 back_sky = sky;
  if (resolved < 0.99f)
    back_sky = plant_sky (frame, light, -n, cast);
  float3 ensemble_sky = 0.5f * (sky + back_sky);
  float3 sun_light = rgb (frame.value.sun_diffuse);
  float3 lit =
    surface *
    (mix (ensemble_sky, sky, resolved) +
     sun_light * (lambert * cast * (1.0f - 0.45f * transmitted)) +
     lamp_light (frame, light_data, world, float3 { 0.0f, 1.0f, 0.0f }));
  float3 glow = gpu_sqrt (surface) * sun_light *
                mix (float3 { 0.92f, 1.0f, 0.24f },
                     float3 { 1.0f, 0.90f, 0.74f },
                     gpu_max (petal, dry_stem)) *
                (transmitted * (0.20f + 0.80f * toward * toward * toward) *
                 mix (3.2f, 2.1f, petal));
  float wobble = 0.25f * resolvable;
  float3 axis = normalize (float3 { wobble * n.x, 1.0f, wobble * n.z });
  float3 half = normalize (sun - view);
  float axial = dot (axis, half);
  float glint =
    gpu_pow (gpu_sqrt (gpu_clamp (1.0f - axial * axial, 0.0f, 1.0f)),
             mix (10.0f, 64.0f, resolvable)) *
    (0.10f + 0.90f * toward * toward);
  float3 sheen = rgb (frame.value.sun_specular) *
                 (glint * cast * gpu_smoothstep (0.40f, 2.0f, pixels) *
                  (mix (0.16f, 1.0f, steady) * mix (0.40f, 1.0f, resolvable)) *
                  (0.30f + 0.70f * exposure) * 2.4f * (1.0f - 0.78f * petal));
  // Thin straw edges transmit sunlight. Below a pixel keep their mean
  // response as the glint on the rolled face stops resolving.
  if (dry_stem > 0.0f) {
    float rim =
      mix (0.39f, gpu_smoothstep (0.26f, 0.92f, gpu_abs (inset)), steady);
    float flash = gpu_pow (gpu_abs (dot (n, half)), 12.0f);
    float translucent = rim * (0.034f + 0.156f * toward);
    float shine = dry_stem * cast * resolved * exp_t *
                  (translucent + 0.19f * resolvable * flash);
    sheen = sheen + sun_light * float3 { 1.0f, 0.817f, 0.51f } * shine;
  }
  float3 fogged = hazed (lit + glow + sheen,
                         world,
                         eye,
                         frame.value.fog_color,
                         rgb (frame.value.sky_sun),
                         relief);
  float4 color = rgba (fogged, coverage);
  float2 delta = clip_uv (then) - clip_uv (here);
  float4 motion = { delta.x, delta.y, 0.0f, coverage };
#ifdef GRASS_GUIDES
  return { color, motion, rgba (surface, 0.0f), rgba (n, 0.82f) };
#else
  return { color, motion };
#endif
}
