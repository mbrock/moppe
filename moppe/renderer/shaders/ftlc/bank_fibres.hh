#pragma once

#include "enclosed.hh"
#include "forest_vertex.hh"
#include "ground_height.hh"
#include "wind.hh"

struct BankFibresVertex {
  float4 position;
  float3 relative;
  float3 reflectance;
  float3 radial;
  float transmission;
  float4 here, then;
  float4 leaf;
};

struct LitterPiece {
  float3 offset;
  float3 normal;
  float3 colour;
};

// Keep all four bytes when seeding the next set of tree_hash lanes.
unsigned tree_mix (unsigned value) {
  unsigned a = (value ^ (value >> 16u)) * 0x7feb352du;
  unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
  return b ^ (b >> 16u);
}

// Keep Luv's two products and sum, as for placement_mix.
float3 colour_mix (const float3& a, const float3& b, float t) {
  return b * t + a * (1.0f - t);
}

// A fallen leaf has a folded midrib, two curled sides and a petiole.
// The remaining stems scatter broken twigs and needles over the same bed.
LitterPiece fallen_piece (unsigned ball,
                          unsigned stem,
                          float wing,
                          float t,
                          const float2& along,
                          const float2& out,
                          const float2& tilt,
                          bool has_leaf) {
  bool vein = has_leaf && stem == 2u;
  unsigned piece = vein ? 0u : stem;
  unsigned seed = tree_mix (ball + 1367131u * piece);
  float u = tree_hash (seed, 1u);
  float w = tree_hash (seed, 3u);
  float v = tree_hash (seed, 7u);
  float hue = tree_hash (ball, 17u);
  bool blade = has_leaf && piece == 0u;
  bool stalk = has_leaf && stem == 1u;
  bool twig = !has_leaf && stem == 0u;
  bool leaf = blade || stalk;
  float base = 6.283185f * tree_hash (ball, 6u);
  float angle = base + (leaf ? 0.0f : 5.2f * (v - 0.5f));
  float2 axis = along * gpu_cos (angle) + out * gpu_sin (angle);
  float2 right = { -axis.y, axis.x };
  float2 origin = leaf
                    ? float2 { 0.0f, 0.0f }
                    : along * 0.225f * (u - 0.5f) + out * 0.105f * (w - 0.5f);
  float span = leaf ? 0.060f + 0.048f * hue
                    : (twig ? 0.17f : 0.091f) * (0.46f + 0.74f * w);
  float travel = span * (stalk ? -0.37f * t : t);
  float bow = 4.0f * t * (1.0f - t);
  float arch = 0.035f + 0.103f * tree_hash (ball, 34u);
  float curl = span * bow * (blade ? arch : (twig ? 0.043f : 0.036f));
  float sway = span * (stalk ? 0.0f : (v - 0.5f) * 0.19f * bow);
  float rise = (leaf ? 0.0026f : 0.001f) + curl;
  float2 plan = origin + axis * travel + right * sway;
  float3 up = normalize (float3 { -tilt.x, 1.0f, -tilt.y });
  bool mid = wing == 0.0f;
  float fold = t * (0.31f + 1.08f * hue);
  float blade_width =
    span * bow * (0.86f + 0.39f * w) * (0.36f - 0.216f * t) *
    (0.96f + (wing < 0.0f ? -0.10f : 0.10f) * gpu_sin (t * 17.0f));
  float r =
    (twig ? 0.0039f : (stalk ? 0.0011f : 0.00087f)) * (1.0f - 0.81f * t);
  float dx = wing * (vein ? r * 1.24f : (blade ? blade_width : r));
  float rib_height = 0.0034f * bow;
  float dz = mid ? r : -0.65f * r;
  if (blade) {
    float edge = dx * (0.145f * gpu_sin (fold) + 0.14f * (u - 0.5f));
    dz = vein ? rib_height + (mid ? r : -0.34f * r) : (mid ? rib_height : edge);
  }
  float2 xz = plan + right * dx;
  float3 p = { xz.x, dot (xz, tilt) + rise + dz, xz.y };
  float across = blade ? 0.27f * wing + -0.15f * gpu_sin (fold) : 1.7f * wing;
  float down = blade ? 1.12f * (t - 0.5f) : 0.0f;
  float3 n = normalize (up + float3 { right.x, 0.0f, right.y } * across +
                        float3 { axis.x, 0.0f, axis.y } * down);

  float3 gold = colour_mix (
    float3 { 0.189f, 0.057f, 0.013f }, float3 { 0.615f, 0.328f, 0.042f }, hue);
  float3 umber = colour_mix (
    float3 { 0.110f, 0.058f, 0.022f }, float3 { 0.413f, 0.222f, 0.098f }, w);
  float3 lamina = gold * (mid ? 1.03f : 0.76f) *
                  (1.0f - 0.38f * gpu_smoothstep (0.70f, 1.0f, t));
  float3 tint = vein ? colour_mix (gold, float3 { 0.87f, 0.62f, 0.18f }, 0.47f)
                     : (blade ? lamina : umber);
  return { p, n, tint };
}

// The outer plantain leaves spread along the ground, the younger ones
// stand higher. A passing wheel flattens them without shortening them.
LitterPiece plantain (const float2& axis,
                      const float2& right,
                      const float2& tilt,
                      float age,
                      float t,
                      float wing,
                      float bent,
                      float u,
                      float v,
                      float w,
                      float size) {
  float spread = 1.0f - age;
  float span = size * (0.044f + 0.046f * spread) * (0.77f + 0.47f * v);
  float angle =
    (0.17f + 0.92f * age * age + 0.27f * (u - 0.5f)) * (1.0f - 0.95f * bent);
  float bow = 4.0f * t * (1.0f - t);
  float curl = (0.065f + 0.19f * w) * (1.0f - 0.87f * bent);
  float reach = span * gpu_cos (angle);
  float rise = span * gpu_sin (angle);
  float lobes = gpu_smoothstep (0.09f, 0.46f, t) * gpu_sqrt (bow);
  float wave = gpu_sin (21.0f * t + w * 6.28f + 2.4f * wing);
  float width = 0.0011f * (1.0f - t) +
                span * (0.11f + 0.10f * u) * lobes * (1.0f + 0.092f * wave);
  float fold = (0.16f + 0.19f * w) * (1.0f - 0.81f * bent);
  float twist = (0.84f * (w - 0.5f) + wave * 0.12f) * t;
  float sway = 0.29f * (v - 0.5f);
  float2 xz = axis * reach * t + right * (sway * span * bow + width * wing);
  float y = dot (tilt, xz) - 0.0045f + t * (rise + 0.006f) + span * curl * bow +
            width * (-fold * gpu_abs (wing) + twist * wing);
  float ds = 4.0f * (1.0f - 2.0f * t);
  float2 dxz = axis * reach + right * span * sway * ds;
  float dy = dot (dxz, tilt) + rise + 0.006f + span * curl * ds;
  float dz = dot (right, tilt) + twist - fold * wing;
  float3 across = { right.x, dz, right.y };
  float3 down = { dxz.x, dy, dxz.y };
  float3 n = normalize (cross (across, down));

  float3 green = colour_mix (float3 { 0.059f, 0.086f, 0.024f },
                             float3 { 0.193f, 0.223f, 0.069f },
                             0.67f * age + 0.33f * v);
  float spent = spread * gpu_smoothstep (0.42f, 0.97f, t + 0.18f * wave);
  green = colour_mix (green, float3 { 0.36f, 0.222f, 0.076f }, spent * w);
  float rib = wing == 0.0f ? 1.0f : 0.0f;
  float stalk = rib * (1.0f - gpu_smoothstep (0.18f, 0.85f, t));
  float3 face = colour_mix (
    green, float3 { 0.34f, 0.32f, 0.097f }, 0.51f * stalk + 0.07f * rib);
  float3 tint =
    colour_mix (face, float3 { 0.153f, 0.112f, 0.043f }, 0.77f * bent);
  return { { xz.x, y, xz.y }, n, tint };
}

BankFibresVertex BANK_VERTEX (unsigned index,
                              unsigned instance,
                              Uniform<Frame, 0> frame,
                              Storage<float4, 3> roots) {
  unsigned row = instance * 3u;
  float4 centre = gpu_load (roots, row);
  float4 bank = gpu_load (roots, row + 1u);
  float4 soil = gpu_load (roots, row + 2u);
  float2 out = swizzle (bank, 0, 1);
  float2 tilt = swizzle (bank, 2, 3);
  float2 along = { -out.y, out.x };
  unsigned ball = gpu_as_uint (centre.w);
  unsigned stem = index / 24u;
  unsigned seed = tree_mix (ball + 1118281u * stem);
  unsigned tip = index % 24u;
  float t = float (tip / 3u) / 7.0f;
  unsigned side = tip % 3u;
  float wing = side == 0u ? 0.0f : (side == 1u ? -1.0f : 1.0f);
  float clump = soil.z;
  // The last lane selects litter (<0), bank (0..1) or regrowth on the
  // crown (2..3, including tyre pressure).
  float form = soil.w;
  bool middle = form > 1.5f;
  float bent = gpu_max (0.0f, form - 2.0f);
  bool torn = !middle && stem < 3u && soil.y < 0.14f;
  float u = tree_hash (seed, 6u);
  float v = tree_hash (seed, 8u);
  float w = tree_hash (seed, 11u);
  float a = torn ? 3.141593f + 2.45f * (w - 0.5f)
                 : 2.399963f * float (stem) + 1.15f * v +
                     6.283185f * tree_hash (ball, 31u);
  a = middle ? placement_mix (a, 0.69f * (w - 0.5f), bent) : a;
  float2 dir = out * gpu_cos (a) + along * gpu_sin (a);
  float2 crossway = { -dir.y, dir.x };
  float2 offset = dir * (0.005f + v * (middle ? 0.017f : 0.031f));
  float spread =
    (torn ? 0.095f : 0.146f) * (0.44f + 0.68f * u) * (0.72f + 0.47f * clump);
  spread = middle ? spread * 0.69f : spread;
  float reach_scale = middle ? 0.68f + 0.46f * v + 0.49f * bent : 1.0f;
  float reach = spread * t * (0.32f + 0.68f * t) * reach_scale;
  float crook = spread * (v - 0.5f) * 0.37f;
  float root_hold = middle ? 0.0065f : 0.005f + 0.005f * form;
  float arch = spread * (torn ? 0.105f + 0.18f * w : 0.09f + 0.47f * w);
  float rise = spread * (torn ? -0.31f : 0.10f + 0.14f * v);
  if (middle) {
    rise = spread * (0.04f + 0.43f * v) * (1.0f - 0.89f * bent);
    arch = spread * (0.13f + 0.32f * w) * (1.0f - 0.76f * bent);
  }

  // Rotate a triangular section with the tangent at each of eight stations.
  float hump = 4.0f * t * (1.0f - t);
  float hump_d = 4.0f * (1.0f - 2.0f * t);
  float2 plan = offset + dir * reach + crossway * crook * hump;
  float path = spread * (0.32f + 1.36f * t) * reach_scale;
  float2 dxz = dir * path + crossway * crook * hump_d;
  float dy = dot (dxz, tilt) + rise + arch * hump_d;
  float y = dot (plan, tilt) - root_hold + t * rise + arch * hump;
  float3 tangent = normalize (float3 { dxz.x, dy, dxz.y });
  float3 az = { crossway.x, 0.0f, crossway.y };
  float3 bend = normalize (cross (az, tangent));
  float3 horizontal = cross (tangent, bend);
  float angle = 2.0943951f * float (side) + 1.24f * u + t * (w - 0.5f);
  float r = (0.00140f + 0.00210f * v) * (1.0f - t * t) * (torn ? 1.12f : 1.0f);
  r = r * (middle ? 0.58f : 1.0f);
  float slender = torn ? 1.0f : (middle ? 0.24f : 0.47f);
  float3 normal = horizontal * gpu_cos (angle) + bend * gpu_sin (angle);
  float3 rad =
    r * (horizontal * gpu_cos (angle) + bend * slender * gpu_sin (angle));
  float3 local = float3 { plan.x, y, plan.y } + rad;

  float3 green = { 0.109f, 0.127f, 0.028f };
  float3 straw = colour_mix (
    float3 { 0.285f, 0.175f, 0.065f }, float3 { 0.614f, 0.456f, 0.211f }, w);
  float dry = gpu_smoothstep (0.17f, 0.70f, clump * 0.35f + 0.75f * v);
  float3 husk = colour_mix (green, straw, dry);
  float3 root = colour_mix (
    float3 { 0.177f, 0.092f, 0.041f }, float3 { 0.469f, 0.277f, 0.128f }, u);
  float3 fresh = colour_mix (
    float3 { 0.080f, 0.113f, 0.025f }, float3 { 0.306f, 0.279f, 0.091f }, v);
  float dried = gpu_smoothstep (
    0.38f, 0.91f, 0.63f * tree_hash (ball, 60u) + 0.58f * u + 0.24f * t);
  float3 tips = colour_mix (fresh, 1.15f * straw, dried);
  float3 tint =
    middle ? colour_mix (tips, root, 0.57f * bent) : (torn ? root : husk);

  bool fallen = form < 0.0f;
  bool rosette = middle && tree_hash (ball, 65u) < 0.22f;
  bool has_leaf = tree_hash (ball, 19u) >= 0.51f;
  if (fallen) {
    LitterPiece part =
      fallen_piece (ball, stem, wing, t, along, out, tilt, has_leaf);
    local = part.offset;
    normal = part.normal;
    tint = part.colour;
  } else if (rosette) {
    float size = 0.56f + 0.51f * tree_hash (ball, 73u);
    LitterPiece part = plantain (
      dir, crossway, tilt, float (stem) / 7.0f, t, wing, bent, u, v, w, size);
    local = part.offset;
    normal = part.normal;
    tint = part.colour;
  }

  // Work relative to the eye so a 2 mm stem stays round across the map.
  float3 rel = rgb (centre) + soil.x * local;
  float4 here = frame.value.view_proj * rgba (rel, 1.0f);
  float3 previous = rel + (rgb (frame.value.camera_position) -
                           rgb (frame.value.previous_camera_position));
  float kind =
    rosette ? 1.0f : (fallen && has_leaf && stem == 0u ? 0.5f : 0.0f);
  float3 colour =
    tint * placement_mix (0.51f, 1.1f, gpu_smoothstep (0.0f, 0.60f, t));
  float transmission = torn || fallen || rosette ? 0.11f : 0.06f + 0.46f * t;
  return { forest_clip (here, frame.value.temporal),
           rel,
           colour,
           normal,
           transmission,
           here,
           frame.value.previous_view_proj * rgba (previous, 1.0f),
           { wing, t, kind, w } };
}

// Plantain ribs run along the blade. The litter has branching veins.
inline float3 leaf_face (const float3& base, const float4& leaf, float px) {
  float x = gpu_abs (leaf.x);
  float y = leaf.y;
  float fleck =
    value_noise (float2 { 5.0f * leaf.x, 11.0f * y + 52.0f * leaf.w });
  float dry = gpu_smoothstep (0.98f, 1.34f, x * x + 0.52f * fleck);
  float bow = 4.0f * y * (1.0f - y);
  float arch = 0.71f + 0.33f * bow + 0.08f * (fleck - 0.5f);
  float ribs = gpu_min (gpu_abs (x - arch * 0.37f), gpu_abs (x - arch * 0.70f));
  float fork = 5.0f * (y - 0.19f * x - 0.042f * x * x);
  float side = leaf.z > 0.75f ? ribs : gpu_abs (fork - gpu_floor (fork + 0.5f));
  float rib = 1.0f - gpu_smoothstep (0.012f, 0.065f + px, x);
  float minor = 1.0f - gpu_smoothstep (0.0f, 0.046f + px, side);
  float visible = 1.0f - gpu_smoothstep (0.025f, 0.18f, px);
  float vein = visible * gpu_max (rib, 0.50f * minor) *
               (1.0f - gpu_smoothstep (0.60f, 1.0f, y));
  float3 dust = base * (0.83f + 0.34f * fleck);
  float3 edge = mix (dust, base * float3 { 1.34f, 0.84f, 0.64f }, dry);
  return mix (edge, edge * 1.19f + float3 { 0.049f, 0.037f, 0.009f }, vein);
}

#ifdef BANK_GUIDES
using BankOut = GuidedOut;
#else
using BankOut = SceneOut;
#endif

BankOut BANK_FRAGMENT (float3 relative,
                       float3 reflectance,
                       float3 radial,
                       float transmission,
                       float4 here,
                       float4 then,
                       float4 leaf,
                       Uniform<Frame, 0> frame,
                       Storage<float, 10> cloud_shade,
                       Depth2D<24> shadow_map,
                       Sampler<51> shadow_compare) {
  float3 eye = rgb (frame.value.camera_position);
  float3 world = relative + eye;
  float3 sun = rgb (frame.value.sun_direction);
  float3 n = radial / gpu_sqrt (gpu_max (1.0e-8f, dot (radial, radial)));
  float lambert = dot (n, sun);
  // A narrower disk than the half-texel one used on solid surfaces.
  SunPlace place = sun_place (frame, relative + n * 0.001f, world, 0.07f);
  float taps = 1.0f;
  if (place.trust > 0.0f) {
    taps = place.fine > 0.5f ? inset_filter (shadow_map,
                                             shadow_compare,
                                             place.at,
                                             frame.value.shadow,
                                             frame.value.sun_detail.w)
                             : shadow_disk (shadow_map,
                                            shadow_compare,
                                            place.at,
                                            frame.value.shadow.y,
                                            float2 { 0.44f, 0.44f });
  }
  float lit = cloud_lit (cloud_shade, frame.value.cloud_shadow, world, sun) *
              mix (1.0f, taps, place.trust);
  float back = gpu_max (0.0f, dot (sun, normalize (relative)));
  float beam = 0.74f * gpu_max (0.0f, lambert) +
               transmission * (0.38f + 1.04f * back - 0.24f * lambert);
  float3 direct = rgb (frame.value.sun_diffuse) * lit * beam;
  float3 bounce = rgb (frame.value.ambient) * float3 { 1.05f, 0.94f, 0.73f } *
                  (0.86f + 0.34f * n.y);
  float px = gpu_abs (gpu_ddx (leaf.x)) + gpu_abs (gpu_ddy (leaf.x));
  float3 face = reflectance;
  if (leaf.z > 0.0f)
    face = leaf_face (reflectance, leaf, px);
  float3 fogged = hazed (face * (direct + bounce),
                         world,
                         eye,
                         frame.value.fog_color,
                         rgb (frame.value.sky_sun),
                         frame.value.relief);
  float2 motion = clip_uv (then) - clip_uv (here);
#ifdef BANK_GUIDES
  return { rgba (fogged, 1.0f), motion, rgba (face, 0.0f), rgba (n, 0.89f) };
#else
  return { rgba (fogged, 1.0f), motion };
#endif
}
