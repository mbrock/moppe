#pragma once

#include "bounce_lighting.hh"
#include "water_surface_foam.hh"
#include "water_surface_ice.hh"
#include "water_surface_mirror.hh"

WaterVertex WATER_VERTEX (unsigned index,
                          unsigned instance,
                          Uniform<Frame, 0> frame,
                          Uniform<Terrain, 1> terrain,
                          Uniform<Chunk, 2> chunk,
                          Uniform<Sea, 3> sea,
                          Storage<float4, 4> patches,
                          Texture2D<16> heights,
                          Texture2D<18> fine_heights,
                          Texture2D<27> water_levels) {
  return water_vertex_at (index,
                          instance,
                          frame,
                          terrain,
                          chunk,
                          sea,
                          patches,
                          heights,
                          fine_heights,
                          water_levels);
}

// Display the same ten-centimetre contours as the other contact receivers.
inline float3
water_contact_view (const float4& hit, const float3& lit, float footprint) {
  float3 color = lit;
  if (hit.z > 1.5f && hit.x < 0.55f) {
    float width = gpu_max (0.04f, 7.0f * footprint);
    float period = gpu_abs (gpu_fract (10.0f * hit.x + 0.5f) - 0.5f);
    float line = (1.0f - gpu_smoothstep (0.0f, width, period)) *
                 (1.0f - gpu_smoothstep (0.02f, 0.06f, footprint));
    float3 tint = hit.y > 3.5f   ? float3 { 0.13f, 0.32f, 1.0f }
                  : hit.y < 1.5f ? float3 { 0.025f, 0.56f, 0.47f }
                                 : float3 { 0.99f, 0.27f, 0.039f };
    float3 fill = mix (
      tint * (hit.x < 0.0f ? 0.23f : 1.0f), float3 { 1.0f, 1.0f, 0.82f }, line);
    color = mix (
      lit, fill, 0.87f * hit.w * (1.0f - gpu_smoothstep (0.4f, 0.55f, hit.x)));
  }
  return color;
}

inline float water_fresnel (float facing) {
  return 0.02f + 0.98f * gpu_pow (gpu_max (1.0f - facing, 0.0f), 5.0f);
}

#ifdef WATER_OVERLAY
using WaterOut = GuidedOut;
#else
using WaterOut = SceneOut;
#endif

WaterOut WATER_FRAGMENT (float3 world_rel,
                         float still_y,
                         float swell,
                         float4 here,
                         float2 rest,
                         float waves,
                         float3 lag,
                         FragCoord pixel,
                         FrontFacing facing,
                         Uniform<Frame, 0> frame,
                         Uniform<Terrain, 1> terrain,
                         Uniform<Sea, 3> sea,
                         Storage<float4, 7> river_rocks,
                         Storage<float, 10> cloud_shade,
                         Storage<float4, 12> contacts,
                         Texture2D<16> heights,
                         Texture2D<18> fine_heights,
                         Texture2D<21> horizon_a,
                         Texture2D<22> horizon_b,
                         Depth2D<24> shadow_map,
                         Texture2D<25> closure,
                         Texture2D<26> sky_gi,
                         Texture2D<27> water_levels,
                         Texture2D<28> flow,
                         Texture2D<29> beneath,
                         Texture2D<30> beneath_depth,
                         Texture2D<31> shore_surf,
                         Sampler<48> linear_clamp,
                         Sampler<49> linear_repeat,
                         Sampler<50> nearest_clamp,
                         Sampler<51> shadow_compare) {
  bool front = facing.value;
  float3 eye = rgb (frame.value.camera_position);
  float time = frame.value.camera_position.w;
  float3 world = eye + world_rel;
  float2 xz = swizzle (world, 0, 2);
  float distance = length (-world_rel);
  float3 view = -world_rel / gpu_max (distance, 0.001f);
  float3 light = rgb (frame.value.sun_direction);
  float4 relief = frame.value.relief;
  float2 resolution = swizzle (frame.value.temporal, 0, 1);
  float pitch = 2.0f * length (rgb (frame.value.view_up)) / resolution.y;
  float footprint =
    distance * pitch / gpu_sqrt (gpu_max (gpu_abs (view.y), 0.02f));

  // Use the full-resolution sheet and bed, not the coarse shore triangle.
  float4 scale = terrain.value.scale;
  float2 cell = swizzle (scale, 0, 2);
  float2 extent = swizzle (terrain.value.size, 0, 1);
  float2 period = cell * extent;
  float2 rest_grid = rest / cell;
  float true_ground = ground_height_between (heights,
                                             fine_heights,
                                             rest_grid,
                                             extent,
                                             terrain.value.fine_window,
                                             terrain.value.fine_mask);
  float true_water_y =
    sheet_between (water_levels, rest_grid, extent).x * scale.y;
  float depth = true_water_y - true_ground * scale.y;
  float above_sheet = still_y - true_water_y;
  float2 grid = xz / cell;
  float2 uv = (grid + 0.5f) / extent;
  float4 moving = water_current (flow, linear_repeat, uv, extent, scale.w);
  float2 stream = swizzle (moving, 0, 1);
  float speed = length (stream);
  float descent = gpu_max (-moving.z, 0.0f);
  float2 downstream = stream / gpu_max (speed, 0.001f);
  float2 drift = downstream / period;
  float upstream_near =
    -water_current (flow, linear_repeat, uv - drift * 5.0f, extent, scale.w).z;
  float upstream_far =
    -water_current (flow, linear_repeat, uv - drift * 13.0f, extent, scale.w).z;
  float running = gpu_smoothstep (0.02f, 0.12f, speed);
  float lively = gpu_smoothstep (0.15f, 0.9f, speed);

  // Camera-relative derivatives preserve the slope of distant flat lakes.
  float3 dx = gpu_ddx (world_rel);
  float3 dy = gpu_ddy (world_rel);
  float2 hx = swizzle (dx, 0, 2);
  float2 hy = swizzle (dy, 0, 2);
  float sheet_slope = gpu_max (gpu_abs (dx.y) / gpu_max (length (hx), 0.001f),
                               gpu_abs (dy.y) / gpu_max (length (hy), 0.001f));
  float rise = (world.y - relief.x) / gpu_max (1.0f, relief.y);
  float flat = 1.0f - gpu_smoothstep (0.018f, 0.055f, sheet_slope);
  float cold = gpu_max (gpu_smoothstep (0.598f, 0.62f, rise),
                        frame.value.ambient.w *
                          (true_water_y - relief.x >= 0.001f ? 1.0f : 0.0f));
  // Only a continuous inlet opens the ice. Ease the same footprint that
  // holds the skater, breaking it into plates at the transition.
  float stir = 0.0f;
  if (cold > 0.0f && moving.w > 0.02f) {
    float2 part = gpu_fract (grid);
    float2 blend = part * part * (3.0f - 2.0f * part);
    float2 ice_uv = (gpu_floor (grid) + blend + 0.5f) / extent;
    stir = water_current (flow, linear_repeat, ice_uv, extent, scale.w).w;
  }
  float splits = 0.0f;
  if (stir > 0.08f && stir < 0.22f) {
    float3 mass = wave_noise (xz * 0.72f, 109u);
    float3 chips = wave_noise (xz * 3.8f + 0.6f * swizzle (mass, 1, 2), 110u);
    splits = 0.066f * (mass.x - 0.5f) + 0.032f * (chips.x - 0.5f);
  }
  float margin = stir + splits;
  float frozen = cold * (1.0f - gpu_smoothstep (0.136f, 0.164f, margin)) *
                 flat * gpu_smoothstep (0.018f, 0.15f, depth);

  // Incoming fronts follow the signed travel-time field. Pull the wash
  // back more slowly than it arrived, before the next breaker catches it.
  float4 coast = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (swell > 0.8f && depth < 8.0f && terrain.value.size.z > 0.0f)
    coast =
      shore_field (shore_surf, xz, swizzle (terrain.value.size, 2, 3), period);
  float2 coast_dir = swizzle (coast, 2, 3);
  float mask = length (coast_dir);
  float marine = gpu_smoothstep (0.8f, 0.97f, swell);
  float coast_gate = mask * marine * (1.0f - running);
  float arrival = coast.x;
  if (mask > 0.001f)
    arrival = coast.x + gpu_smoothstep (0.0f, 0.27f, mask) *
                          (1.37f * shoal_delay (xz, period, 18.0f, 109u) +
                           0.38f * shoal_delay (xz, period, 5.2f, 110u));
  float phase = 1.208305f * (time + arrival);
  float crest_wave = gpu_cos (phase);
  float film = gpu_smoothstep (-0.65f, 0.35f, gpu_cos (phase - 0.65f));
  float2 runup = coast_dir * (1.0f - running) * marine *
                 (1.0f - gpu_smoothstep (0.8f, 3.2f, depth));
  float4 foot = contact_at (contacts, world_rel);
  float3 obstacle =
    contact_edge (foot, dx, dy, gpu_ddx (foot.x), gpu_ddy (foot.x), footprint);
  float2 away = swizzle (obstacle, 0, 1);
  float incident = dot (downstream, away);
  float4 deflection = river_obstruction (
    river_rocks, world_rel, downstream, dx, dy, time, footprint, lively);
  float pace = gpu_max (speed, 0.3f) *
               mix (0.6f, 1.0f, gpu_smoothstep (0.02f, 0.25f, depth));
  float2 velocity = (downstream + swizzle (deflection, 0, 1)) * pace;
  float hold = obstacle.z * running * gpu_exp (-8.0f * gpu_max (0.0f, foot.x));
  float2 diversion =
    hold * (0.18f * velocity - 1.18f * dot (velocity, away) * away);
  float2 background = downstream * pace + runup * (0.22f + 0.61f * crest_wave);
  float2 turned = pace * swizzle (deflection, 0, 1) + diversion;
  float2 current = background + turned;
  float rapids =
    gpu_max (gpu_smoothstep (0.06f, 0.5f, descent),
             running * gpu_smoothstep (0.035f, 0.16f, sheet_slope));

  // Flow-map two copies half a cycle apart. Each snaps to fresh noise
  // only at zero weight; the contrast correction keeps variance steady.
  float cycle = 1.15f;
  float stagger = wave_noise (xz * 0.06f, 31u).x;
  float age = time / cycle + stagger;
  float phase_a = gpu_fract (age);
  float phase_b = gpu_fract (age + 0.5f);
  float weight_a = 1.0f - gpu_abs (2.0f * phase_a - 1.0f);
  float weight_b = 1.0f - weight_a;
  float contrast = 1.0f / gpu_sqrt (weight_a * weight_a + weight_b * weight_b);
  float2 at_a =
    xz - past_rock (background, turned, speed, cycle * (phase_a - 0.5f)) +
    float2 { 7.31f, 3.17f } * gpu_floor (age);
  float2 at_b =
    xz - past_rock (background, turned, speed, cycle * (phase_b - 0.5f)) +
    float2 { 4.13f, 8.29f } * gpu_floor (age + 0.5f);
  float3 zero = { 0.0f, 0.0f, 0.0f };
  float3 flowing = zero;
  if (running > 0.0f)
    flowing = ripple_weight (
      ripple_weight (river_ripples (at_a, rapids, footprint), weight_a) +
        ripple_weight (river_ripples (at_b, rapids, footprint), weight_b),
      contrast);
  float2 wind = { 0.43f, 0.21f };
  float gusts = sea_gusts (xz, wind, time);
  float3 breeze = zero;
  if (running < 1.0f)
    breeze = wind_ripples (xz, wind, time, swell, footprint);

  // The six trains are evaluated at rest, before vertex displacement.
  float4 shape = { 0.0f, 0.0f, 0.0f, 0.0f };
  if (swell > 0.0f)
    shape = sea_shape (sea, rest, footprint);
  float height = sea.value.sea_train_0.z + sea.value.sea_train_1.z +
                 sea.value.sea_train_2.z + sea.value.sea_train_3.z +
                 sea.value.sea_train_4.z + sea.value.sea_train_5.z;
  float crest = shape.w / height;
  float2 broad = { 0.0f, 0.0f };
  if (swell > 0.25f && footprint > 0.20f)
    broad = macro_swell (xz, wind, time, swell, footprint);
  float2 heave =
    swizzle (shape, 0, 1) * waves / gpu_max (1.0f - shape.z * waves, 0.3f) +
    broad;
  float2 tilt = { 0.0f, 0.0f };
  if (descent > 0.15f)
    tilt = cascade_tilt (water_levels, grid, extent, cell, scale.y);
  float inland =
    (1.0f - gpu_smoothstep (0.16f, 0.70f, swell)) * (1.0f - running);
  float calm = inland * mix (1.0f, 0.48f, gpu_smoothstep (0.65f, 4.5f, depth)) *
               mix (1.0f, 0.83f, gpu_smoothstep (0.65f, 0.92f, gusts));
  float3 lee = zero;
  if (calm > 0.001f)
    lee = sheltered_ripples (xz, time, footprint);
  float3 still = ripple_weight (breeze, 1.0f - 0.76f * inland) +
                 ripple_weight (lee, 0.75f * inland);
  float wind_strength =
    (0.015f + 0.038f * gusts + 0.079f * swell) * (1.0f - 0.87f * calm);
  float flow_strength = mix (0.072f, 0.165f, lively) + 0.30f * rapids;
  float3 ripples =
    ripple_weight (still, wind_strength * (1.0f - 0.65f * running)) +
    ripple_weight (flowing, flow_strength * running);
  float lift = gpu_smoothstep (-0.10f, 0.44f, crest + 0.41f * (stagger - 0.5f));
  float roll = 1.0f + 0.74f * crest_wave;
  float2 coast_slope =
    coast_dir *
    (0.135f * roll * (0.27f + 0.73f * lift) * marine * (1.0f - running) *
     (1.0f - gpu_smoothstep (1.5f, 8.0f, depth)) * gpu_sin (phase));
  float2 ice_tilt = { 0.0f, 0.0f };
  if (frozen > 0.005f)
    ice_tilt = swizzle (wave_noise (xz * 0.55f, 59u), 1, 2) * 0.005f *
               (1.0f - gpu_smoothstep (0.15f, 0.75f, footprint));
  float3 lip = water_lip (obstacle,
                          foot.x,
                          incident,
                          running,
                          lively,
                          coast_gate,
                          xz,
                          time,
                          footprint);
  float2 chop = swizzle (ripples, 0, 1) + coast_slope;
  float2 across = 0.74f * hold * dot (away, chop) * away;
  float2 slope = mix (chop - across + swizzle (lip, 0, 1), ice_tilt, frozen);
  float2 total = slope + tilt + heave;
  float3 n = normalize (float3 { -total.x, 1.0f, -total.y });

  // All lanes must reach both normal derivatives before any discard.
  float3 nx = gpu_ddx (n);
  float3 ny = gpu_ddy (n);
  float support = wet_support (heights, water_levels, rest_grid, extent);
  gpu_discard_if (depth < 0.004f || above_sheet > mix (0.28f, 1.6f, running) ||
                  support <= 0.0f ||
                  (!front && (eye.y - world.y > 2.0f || distance > 120.0f)));
  float normal_variance = 0.0833333f * (dot (nx, nx) + dot (ny, ny));
  float up2 = n.y * n.y;
  float ripple_variance = ripples.z * 0.5f * up2 * (1.0f + up2);

  // One sun comparison, cloud shadow, terrain horizon and canopy openness.
  float4 gi = frame.value.world_gi;
  float2 gi_uv = xz * swizzle (gi, 0, 1);
  float4 sample = read_sky_gi (frame, sky_gi, linear_repeat, gi_uv);
  float4 ha = gpu_sample_level (horizon_a, linear_repeat, gi_uv, 0.0f);
  float4 hb = gpu_sample_level (horizon_b, linear_repeat, gi_uv, 0.0f);
  float h = gpu_max (horizon_at (ha, hb, light), 0.0f);
  float h_lit =
    mix (1.0f, gpu_smoothstep (h - 0.022f, h + 0.036f, light.y), gi.z);
  float density =
    gpu_sample_level (closure, linear_repeat, gi_uv, 0.0f).z * gi.w;
  float overcast = gpu_smoothstep (0.6f, 0.95f, frame.value.sun_direction.w);
  float sky_open = sky_visibility (mix (1.0f, sample.z, gi.z), overcast) *
                   (1.0f - 0.25f * density * gi.w);
  float lit =
    sun_lit_once (frame, shadow_map, shadow_compare, cloud_shade, world, 1.0f) *
    h_lit;
  float3 sun_light = rgb (frame.value.sun_diffuse) * mix (0.08f, 1.0f, lit);
  float3 sky_light = rgb (frame.value.ambient) * mix (0.35f, 1.0f, sky_open);
  float roughness = mix (wind_strength, flow_strength, running);
  float unresolved = gpu_smoothstep (0.1f, 0.9f, footprint) *
                     gpu_clamp (roughness * 7.0f, 0.0f, 1.0f);
  float2 px = swizzle (pixel.value, 0, 1);
  float2 screen = px / resolution;
  float surface_z = here.z / here.w;
  float nv = dot (n, view);
  float cosine = mix (gpu_max (nv, 0.0f), gpu_max (nv, 0.28f), unresolved);
  float fresnel = water_fresnel (cosine);
  float3 reflected = 2.0f * (front ? cosine : nv) * n - view;
  float3 mirrored = normalize (
    front ? float3 { reflected.x, gpu_max (reflected.y, 0.002f), reflected.z }
          : reflected);
  float3 beyond = water_landscape (frame,
                                   closure,
                                   linear_repeat,
                                   gi_uv,
                                   ha,
                                   hb,
                                   density,
                                   mirrored,
                                   sky_light,
                                   sun_light,
                                   running,
                                   frozen,
                                   calm,
                                   swell,
                                   footprint);
  float worth = gpu_max (gpu_smoothstep (0.035f, 0.06f, fresnel),
                         gpu_smoothstep (0.1f, 0.9f, frozen) *
                           (1.0f - gpu_smoothstep (0.67f, 0.92f, cosine)));
  float2 uv_scale = swizzle (frame.value.scene_extent, 0, 1);
  float2 uv_max = 1.0f - 0.5f / resolution;
  WaterMirror mirror = screen_mirror (frame,
                                      beneath,
                                      beneath_depth,
                                      linear_clamp,
                                      nearest_clamp,
                                      world_rel,
                                      mirrored,
                                      px,
                                      uv_max,
                                      foot,
                                      worth,
                                      frozen,
                                      distance,
                                      inland);
  float4 bank_ray = rgba (beyond, 2.32f);
  if (front && foot.z > 0.0f && distance < 14.0f && mirror.trust < 0.999f &&
      worth > 0.0f)
    bank_ray = mirror_bank (contacts,
                            world_rel,
                            mirrored,
                            sky_light,
                            sun_light,
                            light,
                            frozen,
                            beyond);
  float smooth_edge = worth * (1.0f - gpu_smoothstep (10.0f, 14.0f, distance)) *
                      (1.0f - gpu_smoothstep (1.62f, 2.32f, bank_ray.w));
  float3 face = rgb (bank_ray);
  if (smooth_edge > 0.0f)
    face = mirror_face (frame,
                        beneath,
                        beneath_depth,
                        linear_clamp,
                        nearest_clamp,
                        uv_max,
                        world_rel + mirrored * bank_ray.w,
                        rgb (bank_ray));
  float3 reflection =
    mix (mix (beyond, face, smooth_edge), mirror.seen, mirror.trust);

  // Reject a refracted sample if it would pull a foreground object under
  // the surface. The ratio of reversed depths gives the submerged path.
  float2 bend =
    slope * (0.05f * gpu_min (depth, 1.5f)) * (8.0f / (distance + 8.0f));
  float2 bent = screen + bend;
  float2 origin = { 0.0f, 0.0f };
  float bent_z = gpu_sample_level (beneath_depth,
                                   nearest_clamp,
                                   gpu_clamp (bent, origin, uv_max) * uv_scale,
                                   0.0f)
                   .x;
  float2 under = bent_z < surface_z ? bent : screen;
  float2 under_tex = gpu_clamp (under, origin, uv_max) * uv_scale;
  float bed_z =
    gpu_sample_level (beneath_depth, nearest_clamp, under_tex, 0.0f).x;
  float3 ground =
    rgb (gpu_sample_level (beneath, linear_clamp, under_tex, 0.0f));
  float below = gpu_clamp (
    distance * (surface_z / gpu_max (bed_z, 1e-7f) - 1.0f), 0.0f, 80.0f);
  float grey = dot (ground, float3 { 0.2126f, 0.7152f, 0.0722f });
  float3 bed = mix (float3 { grey, grey, grey }, ground, 0.42f) *
               srgb (0.84f, 0.75f, 0.59f);
  float sunk = below * gpu_abs (view.y);
  float path = below + sunk / gpu_max (light.y, 0.3f);
  float3 extinction = float3 { 0.42f, 0.17f, 0.24f } *
                      (mix (1.0f, 1.7f, running) + 3.0f * rapids);
  float3 through = gpu_exp (extinction * -below);
  float3 lit_through = gpu_exp (extinction * -path);
  float3 tint = mix (srgb (0.05f, 0.10f, 0.075f),
                     srgb (0.13f, 0.135f, 0.086f),
                     gpu_max (running, inland));
  float3 body = mix (tint, srgb (0.30f, 0.36f, 0.34f), 0.6f * rapids) *
                (sky_light + sun_light * gpu_max (light.y, 0.0f));
  float3 scattered = body * (1.0f - through);
  float3 half_way = normalize (light + view);
  float far_calm = gpu_smoothstep (0.6f, 6.0f, footprint);
  float base_shine = mix (
    mix (560.0f, 130.0f, far_calm), 150.0f, gpu_max (rapids, 0.5f * swell));
  float facet_floor = 0.008f * far_calm * (1.0f - swell);
  float shine =
    2.0f / (2.0f / base_shine +
            gpu_min (normal_variance + ripple_variance + facet_floor, 0.14f));
  float glint_fresnel = water_fresnel (gpu_max (dot (half_way, view), 0.0f));
  float3 glint = sun_light * glint_fresnel *
                 ((shine + 8.0f) / 25.0f *
                  gpu_pow (gpu_max (dot (n, half_way), 0.0f), shine)) *
                 gpu_smoothstep (0.0f, 0.1f, light.y);
  float3 surface_light =
    fresnel * reflection + (1.0f - fresnel) * scattered + glint;

  // Rapids and upstream churn, the moving wet fringe, breaking crests,
  // whitecaps and the standing wave upstream of a rock all feed one map.
  float trail = running * gpu_max (0.75f * churn (upstream_near),
                                   0.45f * churn (upstream_far));
  float fringe = (1.0f - gpu_smoothstep (0.01f, 0.07f, depth)) *
                 gpu_smoothstep (0.25f, 0.7f, speed) * 0.3f;
  float open_sea = swell * swell;
  float shore_crest = mix (crest, crest_wave, coast_gate);
  float reach =
    0.07f +
    0.06f *
      mix (gpu_sin (time * 1.1f + 9.0f * stagger), shore_crest, open_sea) +
    0.12f * open_sea * gpu_max (shore_crest, 0.0f);
  float wash_depth = gpu_min (depth, below * gpu_max (0.08f, gpu_abs (view.y)));
  float rim = 1.0f - gpu_smoothstep (0.0f, 0.16f, wash_depth);
  float shore_grain = 0.5f;
  if ((rim > 0.0f || support < 0.15f) && footprint < 0.2f)
    shore_grain = wave_noise (xz * 2.1f, 73u).x;
  float lacy_edge = 0.025f * rim * (1.0f - frozen) * (1.0f - shore_grain);
  float lap =
    (1.0f -
     gpu_smoothstep (0.008f, gpu_max (0.02f, reach), wash_depth + lacy_edge)) *
    (1.0f - running) * (0.23f + 0.48f * swell);
  float breaker = mix (1.0f, 0.19f + 0.81f * lift, coast_gate);
  float surf = open_sea * (1.0f - running) * breaker *
               (1.0f - gpu_smoothstep (0.4f, 3.0f, depth)) *
               (0.63f * gpu_smoothstep (0.51f, 0.98f, shore_crest) +
                0.16f * coast_gate * film);
  float whitecap = open_sea * gpu_smoothstep (0.6f, 0.95f, crest) * 0.35f;
  float aerated =
    gpu_clamp (gpu_max (gpu_max (gpu_max (churn (descent), trail),
                                 gpu_max (fringe, gpu_max (lip.z, lap))),
                        gpu_max (surf, whitecap)),
               0.0f,
               0.82f);
  float source =
    (1.0f - frozen) *
    gpu_min (0.96f,
             aerated * (1.0f - 0.84f * deflection.w) + 0.5f * deflection.z);
  float drawn = gpu_smoothstep (0.8f, 2.4f, speed) * mix (0.95f, 0.53f, rapids);
  float crisp = 1.0f - gpu_smoothstep (0.3f, 1.2f, footprint);
  float4 detail = { 0.0f, 0.5f, 0.0f, 0.0f };
  if (source > 0.002f && crisp > 0.0f)
    detail = foam_detail (at_a,
                          at_b,
                          phase_a,
                          phase_b,
                          weight_a,
                          source,
                          heading_of (current),
                          drawn,
                          footprint);
  float specks = 0.0f;
  if (running > 0.0f && crisp > 0.0f)
    specks = foam_specks (swizzle (eye, 0, 2),
                          swizzle (world_rel, 0, 2),
                          background,
                          turned,
                          speed,
                          time / 3.7f + stagger,
                          footprint) *
             0.78f * running * crisp;
  float coverage = gpu_max (mix (0.51f * source, detail.x, crisp), specks);
  float amount = gpu_max (0.85f * source, 0.5f * specks);
  float dense = gpu_smoothstep (0.18f, 0.60f, amount);
  float billow = mix (0.5f, detail.y, crisp);
  float thickness =
    (0.35f + 7.0f * amount * amount) * mix (0.85f, 1.15f, billow);
  float foam = coverage * (1.0f - gpu_exp (-thickness));
  float2 foam_slope = swizzle (detail, 2, 3) * 0.10f * dense * crisp;
  float3 foam_normal =
    normalize (n - float3 { foam_slope.x, 0.0f, foam_slope.y });
  float crease = 1.0f - 0.14f * dense * crisp *
                          (1.0f - gpu_smoothstep (0.2f, 0.65f, billow));
  float3 white = { 1.0f, 1.0f, 1.0f };
  float3 foam_albedo =
    srgb (0.86f, 0.89f, 0.88f) * mix (mix (float3 { 0.62f, 0.82f, 0.75f },
                                           float3 { 0.72f, 0.80f, 0.60f },
                                           running),
                                      white,
                                      dense);
  float3 foam_color =
    foam_albedo * crease *
    (sky_light * 1.1f +
     sun_light *
       gpu_max (0.6f * light.y + 0.4f * dot (foam_normal, light), 0.0f));
  float3 whole = foam * foam_color + (1.0f - foam) * surface_light;

  // The copied bed is already hazed for its own distance.
  float3 sun = rgb (frame.value.sky_sun);
  float3 haze = hazed (zero, world, eye, frame.value.fog_color, sun, relief);
  float3 clear =
    hazed (white, world, eye, frame.value.fog_color, sun, relief) - haze;
  float3 hazy = haze + whole * clear +
                bed * lit_through * clear * ((1.0f - foam) * (1.0f - fresnel));
  float3 ice_hazy = hazy;
  if (frozen > 0.005f) {
    float3 ice = lake_ice (contacts,
                           swizzle (eye, 0, 2),
                           world_rel,
                           xz,
                           hx,
                           hy,
                           view,
                           light,
                           sky_light,
                           sun_light,
                           reflection,
                           ground,
                           obstacle,
                           ice_tilt,
                           foot.x,
                           margin,
                           footprint,
                           depth,
                           path);
    ice_hazy = haze + ice * clear;
  }
  float3 top = mix (hazy, ice_hazy, frozen);
  float3 underside = zero;
  if (!front) {
    // Snell's window admits the sky up to the critical angle. Outside it
    // reflect nearby submerged objects, falling back to the water body.
    float incidence = gpu_clamp (-nv, 0.0f, 1.0f);
    float sine2 = 1.777778f * (1.0f - incidence * incidence);
    float window = 1.0f - gpu_smoothstep (0.97f, 1.03f, sine2);
    float3 outward = normalize (1.333333f * (-view - n * incidence) +
                                n * gpu_sqrt (gpu_max (1.0f - sine2, 0.0f)));
    float3 sky = water_sky (outward,
                            sun,
                            rgb (frame.value.fog_color),
                            frame.value.sun_direction.w,
                            relief.w);
    float3 above = bed_z >= 0.000001f ? ground : sky;
    float3 transmitted =
      above * (1.0f - 0.7f * gpu_pow (1.0f - incidence, 5.0f));
    float3 water_body = mix (float3 { 0.025f, 0.07f, 0.05f },
                             float3 { 0.04f, 0.065f, 0.035f },
                             running) *
                        (sky_light + sun_light * 0.4f);
    float3 return_through =
      gpu_exp (extinction * -gpu_min (mirror.reach, 80.0f));
    float3 returned =
      mirror.seen * return_through + water_body * (1.0f - return_through);
    float3 inside = mix (water_body, returned, mirror.trust);
    underside = mix (inside, transmitted, window) * (1.0f - 0.65f * foam);
  }
  float3 surface = front ? top : underside;
  float3 color = water_contact_view (foot, surface, footprint);

  // Feather both the analytic shoreline and the triangulated scene bed.
  float depth_alpha = mix (gpu_smoothstep (0.004f, 0.06f, depth),
                           gpu_smoothstep (0.008f, 0.12f, depth),
                           frozen);
  float scene_soft =
    front
      ? gpu_smoothstep (
          0.004f, mix (0.09f, mix (0.20f, 0.045f, obstacle.z), frozen), below)
      : 1.0f;
  float shallow_smear = 1.0f - gpu_smoothstep (0.14f, 0.48f, depth);
  float perched = swell < 0.15f && running < 0.35f
                    ? mix (1.0f,
                           1.0f - gpu_smoothstep (0.10f, 0.24f, sheet_slope),
                           shallow_smear)
                    : 1.0f;
  float damp_rim =
    mix (1.0f,
         gpu_smoothstep (0.0f, 0.035f + 2.5f * lacy_edge, wash_depth),
         open_sea * (1.0f - running));
  float bank = gpu_smoothstep (
    0.023f * shore_grain, 0.047f + 0.048f * shore_grain, support);
  float alpha = depth_alpha * scene_soft * damp_rim * perched * bank;
  gpu_discard_if (alpha < 0.008f);
  float interval = gpu_clamp (time - relief.z, 0.0f, 0.1f);
  float3 before =
    world +
    (1.0f - frozen) * (lag - float3 { current.x, 0.0f, current.y } * interval);
  float4 then =
    frame.value.previous_view_proj *
    rgba (before - rgb (frame.value.previous_camera_position), 1.0f);
  float2 motion = clip_uv (then) - clip_uv (here);
#ifdef WATER_OVERLAY
  float4 empty = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { rgba (color * alpha, alpha), motion, empty, empty };
#else
  return { rgba (color * alpha, alpha), motion };
#endif
}
