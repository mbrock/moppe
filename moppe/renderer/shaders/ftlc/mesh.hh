#pragma once

#include "lamps.hh"
#include "mesh_detail.hh"
#include "uber_vertex.hh"
#include "world_gi.hh"

// Keep the retained opaque shaders free of discard instructions. The overlay
// has four attachments like a guided surface but preserves the guides below.
MeshVertex MESH_VERTEX (unsigned index,
                        Uniform<Frame, 0> frame,
                        Storage<unsigned, 1> vertices,
                        Uniform<Draw, 2> draw,
                        Storage<unsigned, 3> history) {
  return mesh_vertex (index, frame, vertices, draw, history);
}

#ifdef MESH_CUTOUT
inline float2 room_local (const float2& p, const float2& forward) {
  return { dot (p, float2 { forward.y, -forward.x }), dot (p, forward) };
}
#endif

#if defined(MESH_GUIDES) || defined(MESH_OVERLAY)
using MeshOut = GuidedOut;
#else
using MeshOut = SceneOut;
#endif

MeshOut MESH_FRAGMENT (float3 relative,
                       float3 surface_normal,
                       float2 uv,
                       float4 tint,
                       float4 shading,
                       float4 here,
                       float4 then,
                       float4 made,
                       float3 finish_extra,
                       Uniform<Frame, 0> frame,
                       Storage<float, 10> cloud_shade,
                       Storage<float4, 11> light_data,
                       Texture2D<16> picture,
                       Depth2D<24> shadow_map,
                       Texture2D<25> closure,
                       Texture2D<26> sky_gi,
                       Texture2D<27> horizon_a,
                       Texture2D<28> horizon_b,
                       Sampler<49> linear_repeat,
                       Sampler<51> shadow_compare) {
  float3 camera = rgb (frame.value.camera_position);
  float3 world = relative + camera;
  float3 eye = normalize (-relative);
  float3 face = normalize (surface_normal + float3 { 0.0f, 0.00001f, 0.0f });
  // Take derivatives in camera space, before rounding to map coordinates.
  float3 px = gpu_ddx (relative);
  float3 py = gpu_ddy (relative);
  float2 tx = gpu_ddx (uv);
  float2 ty = gpu_ddy (uv);
  float3 nx = gpu_ddx (face);
  float3 ny = gpu_ddy (face);
  float code = gpu_floor (0.5f - 255.0f * shading.z);
  bool relief_tile = code > 254.5f;
  bool mapped = code >= 16.0f && code < 26.0f;
  bool solid = code > 0.5f && code < 1.5f;
  bool skin = mapped && code < 16.5f;
  bool hair = mapped && code > 16.5f && code < 17.5f;
  bool cloth = mapped && ((code > 17.5f && code < 19.5f) ||
                          (code > 20.5f && code < 21.5f));
  float tile = code - 16.0f;
  float lod = mapped ? swatch_lod (tx, ty) : 0.0f;
  float water = mapped ? gpu_clamp (shading.w - 1.0f, 0.0f, 1.0f) : 0.0f;
  float2 wet_uv = uv;
  if (hair && water > 0.01f) {
    wet_uv =
      uv + float2 { 0.0039f * water * gpu_sin (106.81415f * uv.x), 0.0f };
  }
  float2 below = { 0.0f, 0.5f };
  float2 offset = { 0.0f, 0.0f };
  if (mapped && lod < 1.8f) {
    float2 at = below + swatch_uv (wet_uv, tile);
    float z = gpu_sample_level (picture, linear_repeat, at, lod).z;
    float depth = code == 24.0f ? 0.006f : 0.0008333333f;
    float height =
      depth * (z - 0.5f) * (1.0f - gpu_smoothstep (0.5f, 1.8f, lod));
    offset = relief_offset (face, eye, px, py, tx, ty, height);
  }
  float2 coord = swatch_uv (wet_uv + offset, tile);
  float3 beads = { 0.0f, 0.0f, 0.0f };
  if (water > 0.01f && lod < 2.45f) {
    beads = water_beads (uv, skin ? 39.0f : (hair ? 16.0f : 26.0f), water, lod);
  }
  float glaze = mix (water * (skin ? 0.38f : 0.19f), 0.93f, beads.z);
  float4 field = { 0.5f, 0.5f, 0.5f, 1.0f };
  float4 paint = { 1.0f, 1.0f, 1.0f, 0.5f };
  if (mapped) {
    field = gpu_sample_level (picture, linear_repeat, coord + below, lod);
    paint = gpu_sample_level (picture, linear_repeat, coord, lod);
  }
  float4 texel = gpu_sample (picture, linear_repeat, uv);
  float4 legacy =
    relief_tile ? float4 { texel.x, texel.x, texel.x, 1.0f } : texel;
  float4 pattern = mapped
                     ? rgba (1.5f * rgb (paint), 1.0f)
                     : (solid ? float4 { 1.0f, 1.0f, 1.0f, 1.0f } : legacy);
  float4 base = tint * pattern;
  float foliage = gpu_max (shading.z, 0.0f);
  float stippled = foliage >= 0.001f ? 1.0f : 0.0f;
  float2 slopes = mapped ? 2.0f * (swizzle (field, 0, 1) - 0.5019608f)
                         : 3.0f * (swizzle (texel, 1, 2) - 0.5f);
  float det = tx.x * ty.y - tx.y * ty.x;
  float chart =
    mapped ? gpu_smoothstep (0.003f,
                             0.04f,
                             gpu_abs (det) /
                               gpu_max (1e-11f, dot (tx, tx) + dot (ty, ty)))
           : 1.0f;
  float2 detail =
    chart * (slopes * (1.0f - 0.68f * glaze) + swizzle (beads, 0, 1));
  float3 n =
    mapped || relief_tile ? relief_normal (face, detail, px, py, tx, ty) : face;
  float3 sun = rgb (frame.value.sun_direction);
  float lambert = gpu_clamp (dot (n, sun), 0.0f, 1.0f);
  float3 halfway = normalize (sun + eye);
  float shine = gpu_smoothstep (0.82f, 0.98f, base.w) * (1.0f - foliage);
  float rim =
    gpu_pow (gpu_max (1.0f - gpu_max (dot (n, eye), 0.0f), 0.0f), 3.0f) *
    (0.35f + 0.65f * gpu_max (n.y, 0.0f));
  float2 worn = !mapped && shading.w > 0.5f ? worn_film (uv, shading.w - 1.0f)
                                            : float2 { 0.0f, 0.0f };
  float3 albedo = (1.0f - 0.13f * glaze) *
                  mix (rgb (base), float3 { 0.27f, 0.235f, 0.20f }, worn.x);
  float3 dx = gpu_ddx (n);
  float3 dy = gpu_ddy (n);
  float variance = gpu_min (0.18f, 0.25f * (dot (dx, dx) + dot (dy, dy)));
  float rough =
    mix (gpu_clamp (made.y + worn.y + 0.8f * (paint.w - 0.5f), 0.0f, 1.0f),
         0.85f,
         worn.x);
  float4 finish = { skin ? 0.0f : made.x,
                    gpu_min (1.0f, gpu_sqrt (rough * rough + variance)),
                    mix (mix (made.z, 0.05f, worn.x), 1.0f, glaze),
                    made.w };

  // Project the geometric surface, not each pore, onto the shadow map.
  float incidence = gpu_clamp (dot (face, sun), 0.0f, 1.0f);
  float lift = gpu_min (0.020f,
                        0.152f * (1.0f - incidence * incidence) /
                          gpu_max (1.0f, frame.value.sun_detail.w));
  float lit_sun = sun_lit_relative (frame,
                                    shadow_map,
                                    shadow_compare,
                                    cloud_shade,
                                    relative + face * lift,
                                    world,
                                    mix (0.18f, 0.045f, incidence));
  SurfaceLight sky = surface_light (frame,
                                    world,
                                    n,
                                    lit_sun,
                                    0.015f,
                                    0.0f,
                                    closure,
                                    sky_gi,
                                    horizon_a,
                                    horizon_b,
                                    linear_repeat);
  float3 sunlight = rgb (frame.value.sun_diffuse) * sky.direct;
  // The metallic channel carries transmission for skin. A hat or finger
  // can still shadow the far side of this thin layer.
  float thin = skin ? made.x : 0.0f;
  float back = gpu_max (0.0f, -dot (face, sun));
  float3 scatter = { 0.0f, 0.0f, 0.0f };
  if (thin > 0.025f && back > 0.015f) {
    float path = -0.0053f * gpu_log (gpu_max (0.004f, thin));
    float ray = gpu_min (0.030f, path / gpu_max (0.48f, back));
    float3 exit_point = relative + sun * (0.002f + ray);
    SunPlace place = sun_place (frame, exit_point, world, 0.032f);
    float taps = 1.0f;
    if (place.trust > 0.0f) {
      taps = shadow_disk (shadow_map,
                          shadow_compare,
                          place.at,
                          frame.value.shadow.y,
                          float2 { 0.5f, 0.1f });
    }
    float lit_back =
      cloud_lit (cloud_shade, frame.value.cloud_shadow, world, sun) *
      mix (1.0f, taps, place.trust);
    scatter = rgb (frame.value.sun_diffuse) * float3 { 1.05f, 0.38f, 0.16f } *
              (back * thin * sky.horizon * lit_back);
  }
  float coat = mix (finish_extra.x,
                    mix (0.21f, 0.105f, beads.z),
                    gpu_max (glaze, 0.61f * water));
  float ao = finish_extra.y * field.w;
  float width = gpu_min (1.0f, gpu_sqrt (coat * coat + variance));
  float material = made.w >= 0.5f ? 1.0f : 0.0f;
  float varnish = finish.z * material;
  float film =
    gpu_max (frame.value.light_grid.w,
             varnish * (1.0f - gpu_smoothstep (0.16f, 0.54f, width)));
  float3 cosine = skin ? skin_cosine (face, sun, lambert, nx, ny, px, py)
                       : float3 { lambert, lambert, lambert };
  float3 white = { 1.0f, 1.0f, 1.0f };
  float3 flesh = skin ? mix (float3 { 1.20f, 1.015f, 0.925f } +
                               thin * float3 { 0.20f, 0.035f, 0.006f },
                             white,
                             sky.direct * lambert)
                      : white;
  float3 diffuse = sky.indirect * mix (0.18f, 1.0f, ao) * flesh +
                   sunlight * cosine + scatter +
                   lamp_light_on (frame, light_data, world, n, film);
  float3 sky_rim = albedo * (float3 { 0.025f, 0.04f, 0.065f } * sky.open *
                             (rim * (1.0f - 0.75f * foliage)));
  float3 plain =
    albedo * diffuse +
    mix (albedo, white, 0.2f) *
      (rgb (frame.value.sun_specular) * sky.direct *
       (0.10f * (gpu_pow (gpu_max (dot (n, halfway), 0.0f), 48.0f) * shine))) +
    sky_rim;

  float mask =
    mapped
      ? mix (0.17f, 1.0f, gpu_smoothstep (-0.46f, 0.33f, face.y)) *
          mix (0.16f, 1.0f, gpu_smoothstep (0.0f, 0.29f, dot (face, eye))) *
          (hair ? 0.65f : 1.0f)
      : 1.0f;
  float seen = mask * mix (0.55f, 1.0f, sky.direct) *
               mix (0.30f, 1.0f, sky.open) * mix (0.15f, 1.0f, ao);
  float4 glossy = material_light (
    frame, albedo, finish, n, eye, diffuse, sky.direct, seen, base.w, width);
  float clear = material * shading.x * (base.w <= 0.99f ? 1.0f : 0.0f);
  float opacity = mix (base.w, base.w + glossy.w * (1.0f - base.w), clear);
  float3 fibres = { 0.0f, 0.0f, 0.0f };
  if (hair) {
    fibres = mix (albedo, float3 { 1.0f, 0.88f, 0.72f }, 0.48f) *
             (0.21f * lock_glint (face, eye, sun, px, py, tx, ty, finish.y));
  }
  float3 fuzz = { 0.0f, 0.0f, 0.0f };
  if (cloth) {
    fuzz =
      mix (albedo, white, 0.22f) * (0.52f * gpu_max (0.0f, made.w - 0.502f) *
                                    fabric_fuzz (n, eye, sun, finish.y));
  }
  float3 lit =
    rgb (glossy) + sunlight * (fibres + fuzz) +
    lamp_glint (
      frame.value.lamp, frame.value.lamp_color, world, n, eye, varnish, width);
  float3 through = lit / gpu_max (opacity, 0.05f);
  float3 shaded = mix (albedo, mix (plain, through, material), shading.x);
  float3 fogged = mix (shaded,
                       hazed (shaded,
                              world,
                              camera,
                              frame.value.fog_color,
                              rgb (frame.value.sky_sun),
                              frame.value.relief),
                       shading.y);
#ifdef MESH_CUTOUT
  if (frame.value.view_up.w > 0.0f) {
    float4 centre = frame.value.room_centre;
    float4 basis = frame.value.room_plan;
    float2 forward = swizzle (basis, 0, 1);
    float2 bounds = swizzle (basis, 2, 3);
    float3 at = relative - rgb (centre);
    float2 p = room_local (swizzle (at, 0, 2), forward);
    float2 eye_at = room_local (-swizzle (centre, 0, 2), forward);
    float2 edge = gpu_abs (p) - bounds;
    float outside = gpu_max (edge.x, edge.y);
    float2 side = gpu_max (gpu_min (eye_at, p), -gpu_max (eye_at, p)) - bounds;
    gpu_discard_if (outside < 1.8f && at.y > 0.48f &&
                    (at.y > centre.w ||
                     (outside < 0.28f && gpu_max (side.x, side.y) > -0.24f)));
  }
  gpu_discard_if (stippled > 0.5f &&
                  (texel.w < 0.42f || tint.w < dither (world * 24.0f)));
#endif
  float4 color =
    rgba (fogged,
          finish_extra.z * gpu_max (mix (base.w, opacity, material), stippled));
  float2 motion = clip_uv (then) - clip_uv (here);
#ifdef MESH_GUIDES
  return { color,
           motion,
           rgba (albedo, material * finish.x),
           rgba (n, mix (0.71f, finish.y, material)) };
#elif defined(MESH_OVERLAY)
  float4 zero = { 0.0f, 0.0f, 0.0f, 0.0f };
  return { color, motion, zero, zero };
#else
  return { color, motion };
#endif
}
