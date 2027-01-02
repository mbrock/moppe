#pragma once

#include "forest.hh"
#include "temporal.hh"

inline float4 forest_clip (const float4& here, const float4& temporal) {
  float4 jittered = {
    here.x + temporal.z * here.w, here.y + temporal.w * here.w, here.z, here.w
  };
  return clip (jittered);
}

// The integer part of the lift word encodes the dither threshold. The sign
// selects opposite sides of that threshold for the two detail levels.
inline float lod_fade (float packed) {
  float code = gpu_floor (gpu_abs (packed));
  float threshold = (code - 0.5f) / 250.0f;
  return code < 0.5f ? 0.0f : (packed < 0.0f ? -threshold : threshold);
}

inline float tree_fraction (float py, float part, float packed) {
  float lift = gpu_fract (gpu_abs (packed));
  float y = gpu_max (py, 0.0f);
  return py + (part > 0.5f ? (1.0f - y) * y * lift : 0.0f);
}

// Follow the bank at the foot of the trunk, fading out below the boughs.
inline float3 root_shear (const float4& shear_lift, bool trunk, float height) {
  float weight = trunk ? 1.0f - gpu_smoothstep (0.18f, 1.45f, height) : 0.0f;
  return rgb (shear_lift) * weight;
}

inline float3 tree_local (const float4& right_radius,
                          const float4& up_trunk,
                          const float4& vertex,
                          float height,
                          const float3& shear) {
  float3 right = rgb (right_radius);
  float3 up = rgb (up_trunk);
  float3 forward = cross (right, up);
  float radius = vertex.w < 0.5f ? up_trunk.w : right_radius.w;
  float3 offset =
    right * (vertex.x * radius) + up * height + forward * (vertex.z * radius);
  return offset + float3 { 0.0f, dot (offset, shear), 0.0f };
}

// The bark normal takes the inverse transpose of the same shear.
inline float3 tree_normal (const float3& right,
                           const float3& up,
                           const float4& normal,
                           const float3& shear) {
  float3 n = right * normal.x + up * normal.y + cross (right, up) * normal.z;
  return normalize (n - shear * n.y);
}

inline float3 autumn_leaf (float ripe) {
  float3 olive = mix (float3 { 0.42f, 0.60f, 0.22f },
                      float3 { 0.53f, 0.60f, 0.20f },
                      gpu_clamp (ripe / 0.22f, 0.0f, 1.0f));
  float3 lime = mix (olive,
                     float3 { 0.72f, 0.73f, 0.22f },
                     gpu_clamp ((ripe - 0.22f) / 0.20f, 0.0f, 1.0f));
  float3 lemon = mix (lime,
                      float3 { 0.96f, 0.84f, 0.27f },
                      gpu_clamp ((ripe - 0.42f) / 0.20f, 0.0f, 1.0f));
  float3 gold = mix (lemon,
                     float3 { 0.96f, 0.67f, 0.16f },
                     gpu_clamp ((ripe - 0.62f) / 0.20f, 0.0f, 1.0f));
  float3 amber = mix (gold,
                      float3 { 0.89f, 0.45f, 0.12f },
                      gpu_clamp ((ripe - 0.82f) / 0.20f, 0.0f, 1.0f));
  return mix (amber,
              float3 { 0.64f, 0.30f, 0.13f },
              gpu_clamp ((ripe - 1.02f) / 0.22f, 0.0f, 1.0f));
}

// The cull pass supplies the seasonal base for each tree. Clumps high on
// the mountain turn sooner, using the vertex height before wind.
inline float3 tree_albedo (unsigned kind,
                           float seed,
                           float crown,
                           float rise,
                           bool foliage,
                           bool branch,
                           const float4& season,
                           const float4& palette,
                           float world_y,
                           const float4& relief) {
  float altitude = (world_y - relief.x) / gpu_max (relief.y, 1.0f);
  float turn = season.x + 0.18f * gpu_smoothstep (0.44f, 0.68f, altitude);
  float clump = seed - 0.5f;
  float reach = season.y + 0.24f * clump;
  float turning =
    gpu_clamp (turn + 0.34f * clump + 0.30f * (crown - 0.45f), 0.0f, 1.0f);
  float ripe = turning * reach;
  bool spruce = kind == 1u;
  bool pine = kind == 2u;
  bool fell = kind == 3u;
  bool oak = kind == 5u;
  float shade = season.z + 0.145f * crown + (spruce ? 0.39f : 0.255f) * clump;
  float3 base = rgb (palette);
  float hue = palette.w;

  float3 bronze = mix (float3 { 0.71f, 0.53f, 0.16f },
                       float3 { 0.55f, 0.23f, 0.09f },
                       gpu_smoothstep (0.52f, 1.03f, ripe));
  float3 leaf =
    spruce || pine ? base
    : oak
      ? mix (base, bronze, gpu_smoothstep (0.21f, 0.63f, ripe))
      : mix (base, autumn_leaf (ripe), gpu_clamp (ripe / 0.25f, 0.0f, 1.0f));
  float3 pine_bark = mix (float3 { 0.38f, 0.32f, 0.26f },
                          float3 { 0.63f, 0.43f, 0.29f },
                          gpu_smoothstep (0.25f, 0.55f, rise));
  float3 fell_bark = { 0.80f + 0.04f * hue, 0.77f + 0.03f * hue, 0.71f };
  float3 snag = mix (
    float3 { 0.14f, 0.13f, 0.12f },
    float3 { 0.44f + 0.04f * hue, 0.42f + 0.03f * hue, 0.39f + 0.02f * hue },
    gpu_smoothstep (0.04f, 0.30f, rise + 0.06f * clump));
  float3 oak_bark = mix (float3 { 0.28f, 0.24f, 0.18f },
                         float3 { 0.43f, 0.39f, 0.32f },
                         gpu_smoothstep (0.02f, 0.48f, rise));
  float3 limb = pine     ? float3 { 0.62f, 0.38f, 0.24f }
                : fell   ? fell_bark
                : spruce ? float3 { 0.39f, 0.30f, 0.22f }
                         : float3 { 0.34f, 0.31f, 0.29f };
  float3 wood = oak          ? oak_bark
                : kind == 4u ? snag
                : branch     ? limb
                : spruce     ? float3 { 0.38f, 0.30f, 0.24f }
                : pine       ? pine_bark
                : fell       ? fell_bark
                             : float3 { 0.80f, 0.78f, 0.72f };
  float3 color = foliage ? leaf * shade : wood;
  float3 fruit_leaf = turn < -0.6f ? float3 { 0.66f, 0.71f, 0.47f }
                                   : mix (float3 { 0.28f, 0.49f, 0.17f },
                                          float3 { 0.91f, 0.69f, 0.17f },
                                          gpu_smoothstep (0.24f, 0.89f, ripe));
  float3 fruit_wood = mix (float3 { 0.29f, 0.24f, 0.20f },
                           float3 { 0.46f, 0.37f, 0.28f },
                           0.34f + 0.47f * rise + 0.26f * hue);
  return kind == 6u ? (foliage ? shade * fruit_leaf : fruit_wood) : color;
}
