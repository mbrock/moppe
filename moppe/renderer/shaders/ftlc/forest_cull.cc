#include "forest.hh"
#include "hzb_cull.hh"
#include "noise.hh"

float3 tree_root (const float4& root, const float4& world, const float3& eye) {
  float2 period = swizzle (world, 0, 1);
  float2 delta = swizzle (eye, 0, 2) - swizzle (root, 0, 2);
  float2 shift = period * gpu_floor (delta / gpu_max (period, 0.001f) + 0.5f);
  return rgb (root) + float3 { shift.x, 0.0f, shift.y };
}

// ForestGrid masks the unwrapped tiles, including across the world seam.
unsigned forest_tile_slot (const float3& root, const float4& world) {
  float2 tile = gpu_floor (swizzle (root, 0, 2) * swizzle (world, 2, 3));
  return (lattice_index (tile.x) & 31u) + (lattice_index (tile.y) & 31u) * 32u;
}

float stand_start (float focal) {
  return gpu_clamp ((4.2f / 10.2f) * focal, 338.0f, 660.0f);
}

// Both classification and scatter stagger the exchanges by stable tree ID.
float2
tree_transitions (float distance, float focal, float height, unsigned id) {
  float stagger = 0.88f + 0.24f * tree_hash (id, 63u);
  float adjust = gpu_clamp (22.5f / gpu_max (height, 1.0f), 1.0f, 3.5f);
  float px = 0.5f * height * (focal / distance) * stagger * adjust;
  float band = distance / stand_start (focal);
  float span = gpu_clamp (focal / 1750.0f, 0.26f, 1.0f);
  float w32 = gpu_smoothstep (82.0f, 104.0f, distance / span) *
              gpu_max (1.0f - gpu_smoothstep (108.0f, 135.0f, px),
                       gpu_smoothstep (0.48f, 0.65f, band));
  float w21 = gpu_smoothstep (104.0f, 148.0f, distance / span) *
              gpu_max (1.0f - gpu_smoothstep (39.0f, 56.0f, px),
                       gpu_smoothstep (0.72f, 1.0f, band));
  return { w32, w21 };
}

// A spruce's lowest branches can brush the lens with its centre overhead.
float close_transition (float distance,
                        const float3& offset,
                        float focal,
                        unsigned id) {
  float stagger = 0.90f + 0.20f * tree_hash (id, 64u);
  float2 across = swizzle (offset, 0, 2);
  float span = cull_mix (
    13.0f, 8.0f, gpu_smoothstep (4.5f, 9.0f, gpu_sqrt (dot (across, across))));
  float start = stagger * gpu_clamp (0.0125f * focal, span, 30.0f);
  return gpu_smoothstep (start, 1.32f * start, distance);
}

// Put inset casters first in each near class. Allow two metres of sway.
unsigned shadow_tree_slot (unsigned slot,
                           float mode,
                           const float4& clip,
                           float radius,
                           const float4& cull,
                           const float4& window) {
  float2 centre = (swizzle (window, 0, 1) - 0.5f) * float2 { 2.0f, -2.0f };
  float2 margin = (radius + 2.0f) * swizzle (cull, 0, 1);
  float2 gap = gpu_abs (swizzle (clip, 0, 1) - centre) - margin;
  float2 edge = gap * swizzle (window, 2, 3);
  bool inside = gpu_max (edge.x, edge.y) < 1.0f;
  return mode < 1.5f ? 2u * slot + (inside ? 0u : 1u) : slot;
}

float pack_lod_fade (float lift, float weight) {
  float threshold = gpu_clamp (1.0f - weight, 0.002f, 0.998f);
  float code = gpu_clamp (gpu_floor (threshold * 250.0f) + 1.0f, 1.0f, 250.0f);
  return code + gpu_clamp (lift, 0.0f, 0.45f);
}

float4 tree_palette (unsigned kind, float hue, float moisture) {
  float3 spruce = { 0.282f + 0.104f * hue,
                    0.359f + 0.046f * moisture + 0.072f * hue,
                    0.212f + 0.032f * hue };
  float3 pine = { 0.262f + 0.105f * hue,
                  0.347f + 0.042f * moisture + 0.070f * hue,
                  0.186f + 0.032f * hue };
  float3 green = { 0.40f + 0.08f * hue, 0.58f + 0.05f * moisture, 0.21f };
  float3 oak = { 0.385f + 0.11f * hue, 0.455f + 0.05f * moisture, 0.155f };
  return kind == 1u   ? rgba (spruce, hue)
         : kind == 2u ? rgba (pine, hue)
         : kind == 5u ? rgba (oak, hue)
                      : rgba (green, hue);
}

void forest_cull_compute (Invocation<64> lane,
                          Uniform<Forest, 1> forest,
                          Storage<float4, 2> trees,
                          RWStorage<unsigned, 3> candidates,
                          RWStorage<unsigned, 4> arguments,
                          Storage<unsigned, 5> blocks,
                          RWStorage<unsigned, 6> classified,
                          RWStorage<float4, 7> visible,
                          Uniform<HzbInfo, 8> hzb_info,
                          Storage<float, 9> hzb,
                          Storage<float, 10> loaded) {
  // Match tree_steps: the camera adds the close spruce and stand handoff.
  unsigned species_count = 7u;
  unsigned variants = 3u;
  unsigned tiers = 3u + 2u;
  unsigned shadow_classes = species_count * variants;
  unsigned classes = shadow_classes * tiers;
  unsigned partners = 5u * (2u * classes + 2u * shadow_classes);
  unsigned block = (lane.x / 64u) * 2u;
  unsigned item = lane.x % 64u;
  unsigned mark = lane.x * 2u;
  float4 mode = forest.value.mode;
  float4 world = forest.value.world;
  float4 cull = forest.value.cull;
  float3 eye = rgb (forest.value.eye);
  float focal = cull.z * cull.w;
  bool shadow = mode.x > 0.5f;
  bool near_shadow = shadow && mode.x < 1.5f;

  // Pass 0: clear even the padding lanes, then rank survivors in each draw.
  if (mode.y < 0.5f) {
    gpu_store (classified, mark, 0u);
    gpu_store (classified, mark + 1u, 0u);
    if (item < gpu_load (blocks, block + 1u)) {
      unsigned row = (gpu_load (blocks, block) + item) * 4u;
      float4 root_height = gpu_load (trees, row);
      float crown = gpu_load (trees, row + 1u).w;
      float4 id_row = gpu_load (trees, row + 3u);
      unsigned seed = gpu_as_uint (id_row.x);
      unsigned kind = gpu_as_uint (id_row.y);
      float height = root_height.w;
      float3 root = tree_root (root_height, world, eye);
      // A log can lie on any side of its root.
      bool snag = kind == 4u;
      float3 centre =
        root + float3 { 0.0f, snag ? 0.0f : 0.52f * height, 0.0f };
      float radius = (snag ? 1.05f : 0.55f) * height + 1.4f * crown;
      float4 clip = forest.value.view * rgba (centre, 1.0f);
      float3 offset = centre - eye;
      float distance = gpu_max (gpu_sqrt (dot (offset, offset)), 0.6f);
      float pixels = crown * (focal / distance);
      float end = gpu_clamp ((4.2f / 6.15f) * focal, 550.0f, 1020.0f);
      float w_far = gpu_smoothstep (stand_start (focal), end, distance);
      float4 p = rgba (offset, 1.0f);
      float side =
        gpu_min (dot (forest.value.edge_a, p), dot (forest.value.edge_b, p));
      float across =
        gpu_min (dot (forest.value.face_a, p), dot (forest.value.face_b, p));
      float along =
        gpu_min (dot (forest.value.face_c, p), dot (forest.value.face_d, p));
      bool reaches =
        gpu_min (side, gpu_min (across, along)) + radius + 3.0f > 0.0f;
      float bound = gpu_max ((snag ? 1.05f : 0.58f) * height, 1.35f * crown);
      if (in_frustum (clip, radius, cull) &&
          ((shadow && (near_shadow ? reaches : crown > 1.2f)) ||
           (!shadow && w_far < 0.996f && pixels > 1.35f &&
            !hzb_occluded (centre,
                           bound,
                           hzb_info.value.hzb_view,
                           hzb_info.value.hzb_eye,
                           hzb_info.value.hzb_cull,
                           hzb)))) {
        unsigned id = gpu_as_uint (id_row.w);
        unsigned species = kind < species_count ? kind : species_count - 1u;
        unsigned base = species * variants + seed % variants;
        float2 weights = tree_transitions (distance, focal, height, id);
        float w32 = weights.x;
        float w21 = weights.y;
        float w43 =
          species == 1u ? close_transition (distance, offset, focal, id) : 1.0f;
        bool far = w_far > 0.004f;
        bool fade43 = !shadow && w43 > 0.004f && w43 < 0.996f;
        bool fade32 = !shadow && !far && w32 > 0.004f && w32 < 0.996f;
        bool fade21 =
          !shadow && !far && w32 >= 0.996f && w21 > 0.004f && w21 < 0.996f;
        // Only a second instance spends the spare pool. If it fills, keep
        // the closer match rather than punching a hole in the forest.
        bool paired = false;
        if ((fade43 || fade32 || fade21) &&
            gpu_load (loaded, forest_tile_slot (root, world)) > 0.996f) {
          unsigned ticket = gpu_atomic_add (arguments, partners, 1u);
          paired = ticket < unsigned (mode.w);
        }
        unsigned tier1 = far                                            ? 0u
                         : (w43 < 0.5f || (fade43 && paired))           ? 4u
                         : (w32 < 0.5f || (fade32 && paired))           ? 3u
                         : (w21 < 0.5f || (fade21 && paired) || fade32) ? 2u
                                                                        : 1u;
        unsigned class1 =
          shadow ? shadow_tree_slot (
                     base, mode.x, clip, radius, cull, forest.value.tree_window)
                 : base * tiers + tier1;
        unsigned slot1 = gpu_atomic_add (arguments, class1 * 5u + 1u, 1u);
        gpu_store (classified, mark, 1u + class1 + slot1 * classes);
        if (paired) {
          unsigned tier2 = fade43 ? 3u : (fade32 ? 2u : 1u);
          unsigned class2 = base * tiers + tier2;
          unsigned slot2 = gpu_atomic_add (arguments, class2 * 5u + 1u, 1u);
          gpu_store (classified, mark + 1u, 1u + class2 + slot2 * classes);
        }
      }
    }
  }

  // Pass 1 runs in a separate dispatch with one lane per class. Prefix
  // only the primary draws; the AO and card counts live after these.
  if (mode.y > 0.5f && mode.y < 1.5f && lane.x < classes) {
    unsigned start = 0u;
    for (unsigned i = 0u; i < lane.x; ++i)
      start += gpu_load (arguments, i * 5u + 1u);
    gpu_store (candidates, lane.x, start);
    if (mode.x < 0.5f) {
      unsigned count = gpu_load (arguments, lane.x * 5u + 1u);
      gpu_store (arguments, (classes + lane.x) * 5u + 1u, count);
      if (lane.x % tiers >= 3u) {
        unsigned close = lane.x % tiers - 3u;
        unsigned card = 2u * classes + close * shadow_classes + lane.x / tiers;
        gpu_store (arguments, card * 5u + 1u, count);
      }
    }
  }

  // Pass 2: only after the prefix scan can spare indirect slots hold
  // combined near-map counts. Leave the inset's first run intact.
  if (mode.y > 1.5f) {
    if (near_shadow && lane.x < shadow_classes) {
      unsigned first = lane.x * 10u + 1u;
      unsigned full = lane.x + 2u * shadow_classes;
      unsigned count =
        gpu_load (arguments, first) + gpu_load (arguments, first + 5u);
      gpu_store (arguments, full * 5u + 1u, count);
    }
    unsigned mark1 = gpu_load (classified, mark);
    unsigned mark2 = gpu_load (classified, mark + 1u);
    if (mark1 > 0u) {
      unsigned rank1 = mark1 - 1u;
      unsigned class1 = rank1 % classes;
      unsigned out1 = (gpu_load (candidates, class1) + rank1 / classes) * 6u;
      unsigned row = (gpu_load (blocks, block) + item) * 4u;
      float4 root_height = gpu_load (trees, row);
      float4 up_radius = gpu_load (trees, row + 1u);
      float4 ecology = gpu_load (trees, row + 2u);
      float4 id_row = gpu_load (trees, row + 3u);
      float3 root = tree_root (root_height, world, eye);
      unsigned seed = gpu_as_uint (id_row.x);
      unsigned kind = gpu_as_uint (id_row.y);
      float height = root_height.w;

      // A felled tree's axis carries its girth in the extra length.
      float3 given = rgb (up_radius);
      float span = gpu_sqrt (dot (given, given));
      bool felled = span > 1.5f;
      unsigned word = gpu_as_uint (id_row.z);
      float2 lean = (float2 { float ((word >> 8u) & 2047u),
                              float ((word >> 19u) & 2047u) } -
                     1024.0f) *
                    0.00039101f;
      float3 axis = float3 { 0.0f, 1.0f, 0.0f } +
                    0.08f * float3 { given.x, 0.0f, given.z } +
                    float3 { lean.x, 0.0f, lean.y };
      float3 up = felled ? given / span : normalize (axis);
      float3 ref = gpu_abs (up.z) > 0.8f ? float3 { 0.0f, 1.0f, 0.0f }
                                         : float3 { 0.0f, 0.0f, 1.0f };
      float3 right0 = normalize (cross (up, ref));
      float3 fwd0 = cross (right0, up);
      float yaw = 6.2831853f * tree_hash (seed, 7u);
      float3 right = right0 * gpu_cos (yaw) + fwd0 * gpu_sin (yaw);
      float2 tilt = swizzle (up, 0, 2) / up.y -
                    swizzle (given, 0, 2) / gpu_max (0.6f, given.y);
      float3 shear =
        felled ? float3 { 0.0f, 0.0f, 0.0f } : float3 { tilt.x, 0.0f, tilt.y };
      float crown = up_radius.w * (near_shadow ? 0.80f : 1.0f) *
                    (kind == 2u   ? 1.22f
                     : kind == 4u ? 0.78f
                                  : 1.0f);
      float girth = (kind == 1u || kind == 4u) ? 0.0078f
                    : kind == 5u               ? 0.026f
                    : kind == 6u               ? 0.038f
                    : kind == 3u               ? 0.014f
                                               : 0.0085f;
      float tr = felled
                   ? span - 2.0f
                   : height * girth * (0.85f + 0.30f * tree_hash (seed, 6u));

      // The trunk floor uses distance to the root, not to the crown.
      float3 to_eye = root - eye;
      float dist = gpu_max (gpu_sqrt (dot (to_eye, to_eye)), 0.6f);
      float wide = gpu_max (tr, 0.36f * dist * mode.z);
      float stand = gpu_smoothstep (0.085f, 0.33f, ecology.z);
      bool kept =
        dist < 280.0f || tree_hash (seed, 330u) <
                           cull_mix (1.0f, tr / gpu_max (wide, 0.0001f), stand);
      float trunk = shadow ? tr : (kept ? wide : 0.0f);
      float closure = gpu_smoothstep (0.12f, 0.42f, ecology.z);
      float lift =
        (kind == 3u || kind == 5u || kind == 6u) ? 0.0f : 0.14f * closure;

      // Fading uses the unscaled crown and centre even for dead wood.
      float3 centre = root + float3 { 0.0f, 0.52f * height, 0.0f };
      float3 offset = centre - eye;
      float distance = gpu_max (gpu_sqrt (dot (offset, offset)), 0.6f);
      float pixels = up_radius.w * (focal / distance);
      float ready = gpu_load (loaded, forest_tile_slot (root, world));
      float fade =
        shadow ? 0.0f
               : 1.0f - gpu_min (ready, gpu_smoothstep (1.35f, 2.67f, pixels));
      if (mark2 > 0u) {
        unsigned id = gpu_as_uint (id_row.w);
        float2 weights = tree_transitions (distance, focal, height, id);
        unsigned tier = class1 % tiers;
        fade = tier == 4u   ? close_transition (distance, offset, focal, id)
               : tier == 3u ? weights.x
                            : weights.y;
      }
      float packed = pack_lod_fade (lift, fade);
      float4 v0 = rgba (root, height);
      float4 v1 = rgba (right, crown);
      float4 v2 = rgba (up, trunk);
      float4 v3 = rgba (shear, fade > 0.004f ? packed : lift);
      float hue = tree_hash (seed, 50u) - 0.5f;
      float shade = 0.92f - 0.06f * tree_hash (seed, 51u);
      float reach = 0.58f + 0.62f * gpu_pow (tree_hash (seed, 52u), 1.8f);
      float turn =
        1.15f * ecology.w + 0.45f * (tree_hash (seed, 53u) - 0.5f) - 0.08f;
      // Both near projections use the actual eye, not the light's focus.
      float3 wind = root - rgb (forest.value.wind_eye);
      float sway =
        near_shadow && up.y > 0.6f
          ? 1.0f - gpu_smoothstep (60.0f, 82.0f, gpu_sqrt (dot (wind, wind)))
          : 0.0f;
      float4 v4 = shadow ? float4 { sway, 0.0f, 0.0f, float (kind) }
                         : float4 { turn, reach, shade, float (kind) };
      float4 v5 = tree_palette (kind, hue, ecology.y);
      gpu_store (visible, out1, v0);
      gpu_store (visible, out1 + 1u, v1);
      gpu_store (visible, out1 + 2u, v2);
      gpu_store (visible, out1 + 3u, v3);
      gpu_store (visible, out1 + 4u, v4);
      if (!shadow)
        gpu_store (visible, out1 + 5u, v5);
      if (mark2 > 0u) {
        unsigned rank2 = mark2 - 1u;
        unsigned class2 = rank2 % classes;
        unsigned out2 = (gpu_load (candidates, class2) + rank2 / classes) * 6u;
        gpu_store (visible, out2, v0);
        gpu_store (visible, out2 + 1u, v1);
        gpu_store (visible, out2 + 2u, v2);
        gpu_store (visible, out2 + 3u, rgba (shear, -packed));
        gpu_store (visible, out2 + 4u, v4);
        gpu_store (visible, out2 + 5u, v5);
      }
    }
  }
}
