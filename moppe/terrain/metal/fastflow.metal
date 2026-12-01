#include <metal_stdlib>
using namespace metal;

constant uint none = 0xffffffffu;
constant uint group_size = 128;
constant float two_pi = 6.2831853071795864769f;
struct Params {
  uint width, height, level, step;
  float dx, dz, dt, uplift_dt, remaining_uplift_dt, sea;
  float incision, reference_area, exponent, channel_area;
  float concentration, max_deposit, diffusion, critical, multiplier;
};
struct FissureGpu {
  float4 line, shape, warp_a, warp_b, mod;
};
struct LithologyGpu {
  uint enabled;
  float unconformity_base_m, shale_thickness_m, transition_m;
  float bedding_wavelength_m, bedding_contrast, limestone_erodibility,
    shale_erodibility;
  float gneiss_erodibility, granite_erodibility, cover_scale_m, pad0;
  float4 fold_waves[6];
  FissureGpu fissures[3];
};
struct Bucket {
  atomic_uint count;
  uint groups, y, z;
};
struct Node {
  uint left, right, sum;
};
// Metres of cover, cumulative detachment, deposition, and tectonic rise.
struct Material {
  float cover, cut, fill, rise;
};
struct Budget {
  float exported;
  uint drained;
};

uint neighbor (uint i, int dx, int dz, constant Params& p) {
  int x = int (i % p.width) + dx, z = int (i / p.width) + dz;
  if (x < 0)
    x += p.width;
  if (z < 0)
    z += p.height;
  if (x == int (p.width))
    x = 0;
  if (z == int (p.height))
    z = 0;
  return uint (z) * p.width + uint (x);
}
constant int2 around[] = { int2 (1, 0),  int2 (1, 1),  int2 (0, 1),
                           int2 (-1, 1), int2 (-1, 0), int2 (-1, -1),
                           int2 (0, -1), int2 (1, -1) };
uint adjacent (uint i, uint k, constant Params& p) {
  return neighbor (i, around[k].x, around[k].y, p);
}
// Pure IEEE-754 math helpers (compiled with MTLMathModeSafe, no contraction)
// so every Apple Silicon GPU produces bit-identical terrain.
float det_mix (float a, float b, float t) {
  return a + (b - a) * t;
}
float det_smoothstep (float edge0, float edge1, float x) {
  float t = clamp ((x - edge0) / (edge1 - edge0), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
}
float2 det_sincos (float x) {
  float qf = floor (x * 0.63661977236758134308f + 0.5f);
  int q = int (qf);
  // Three-part Cody-Waite pi/2 split; each piece is exact for |q| <= 8192.
  float y = ((x - qf * 1.5703125f) - qf * 4.837512969970703e-4f) -
            qf * 7.549789948768648e-8f;
  float y2 = y * y;
  float s = y + y * y2 *
                  (-1.6666654611e-1f +
                   y2 * (8.3321608736e-3f + y2 * -1.9515295891e-4f));
  float c =
    (1.f - 0.5f * y2) +
    y2 * y2 *
      (4.1666645683e-2f + y2 * (-1.3887316255e-3f + y2 * 2.4433157118e-5f));
  uint r = uint (q) & 3u;
  if (r == 0u)
    return float2 (s, c);
  if (r == 1u)
    return float2 (c, -s);
  if (r == 2u)
    return float2 (-s, -c);
  return float2 (-c, s);
}
float det_sin (float x) {
  return det_sincos (x).x;
}
float det_cos (float x) {
  return det_sincos (x).y;
}
float det_log2 (float x) {
  uint bits = as_type<uint> (x);
  int e = int ((bits >> 23u) & 0xffu) - 127;
  float m = as_type<float> ((bits & 0x007fffffu) | 0x3f800000u);
  if (m >= 1.4142135623730951f) {
    m *= 0.5f;
    e += 1;
  }
  float f = (m - 1.f) / (m + 1.f);
  float f2 = f * f;
  float poly =
    1.f +
    f2 * (0.3333333433f +
          f2 * (0.2000000030f + f2 * (0.1428571492f + f2 * 0.1111111119f)));
  return float (e) + (2.f * f * poly) * 1.4426950408889634f;
}
float det_exp2 (float x) {
  float t = clamp (x, -126.f, 127.f);
  float kf = floor (t + 0.5f);
  float u = (t - kf) * 0.6931471805599453f;
  float e =
    1.f + u * (1.f + u * (0.5f +
                          u * (0.1666666716f +
                               u * (0.0416666679f +
                                    u * (0.0083333338f + u * 0.0013888889f)))));
  float scale = as_type<float> (uint (int (kf) + 127) << 23u);
  return e * scale;
}
float det_pow (float x, float y) {
  if (y == 0.5f)
    return sqrt (x);
  if (y == 1.f)
    return x;
  if (y == 0.f)
    return 1.f;
  return det_exp2 (y * det_log2 (x));
}

float distance_to (uint i, uint j, constant Params& p) {
  if (i / p.width == j / p.width)
    return p.dx;
  if (i % p.width == j % p.width)
    return p.dz;
  return sqrt (p.dx * p.dx + p.dz * p.dz);
}
// One reservation per SIMD group. All lanes reach the collective.
void append (bool keep, uint item, device uint* list, device Bucket& b) {
  uint n = simd_sum (uint (keep)), offset = 0;
  if (simd_is_first () && n)
    offset = atomic_fetch_add_explicit (&b.count, n, memory_order_relaxed);
  offset =
    simd_broadcast_first (offset) + simd_prefix_exclusive_sum (uint (keep));
  if (keep)
    list[offset] = item;
}
kernel void clear_buckets (constant Params& p [[buffer (0)]],
                           device Bucket* b [[buffer (1)]],
                           uint i [[thread_position_in_grid]]) {
  atomic_store_explicit (&b[i].count, 0, memory_order_relaxed);
  b[i].groups = 0;
  b[i].y = b[i].z = 1;
}
kernel void grids (constant Params& p [[buffer (0)]],
                   device Bucket* b [[buffer (1)]],
                   uint i [[thread_position_in_grid]]) {
  uint n = atomic_load_explicit (&b[i].count, memory_order_relaxed);
  b[i].groups = (n + group_size - 1) / group_size;
}
kernel void receivers (constant Params& p [[buffer (0)]],
                       device const float* h [[buffer (1)]],
                       device const uchar* ocean [[buffer (2)]],
                       device uint* parent [[buffer (3)]],
                       device uint* component [[buffer (4)]],
                       device uint* minima [[buffer (5)]],
                       device Bucket* buckets [[buffer (6)]],
                       device Budget* budget [[buffer (7)]],
                       uint i [[thread_position_in_grid]]) {
  budget[i].drained = ocean[i] ? 1 : 0;
  uint r = i;
  float best = 0;
  if (!ocean[i]) {
    // Fairfield-Leymarie Rho8 diagonal distance factor removes D8 grid
    // alignment while preserving exact zero-grade tie-breaking on flats.
    uint hash = i * 747796405u + p.step * 2891336453u + 277803737u;
    hash = ((hash >> ((hash >> 28u) + 4u)) ^ hash) * 277803737u;
    float u = float (((hash >> 22u) ^ hash) & 0x3fffffu) * (1.f / 4194304.f);
    float diag_scale = (2.f - u) * 0.70710678f;
    for (uint k = 0; k < 8; ++k) {
      uint j = adjacent (i, k, p);
      float run = distance_to (i, j, p) * ((k & 1u) ? diag_scale : 1.f);
      float grade = (h[i] - h[j]) / run;
      if (grade > best || (grade == best && r != i && j < r)) {
        r = j;
        best = grade;
      }
    }
  }
  parent[i] = r;
  component[i] = ocean[i] ? none : i;
  append (r == i && !ocean[i], i, minima, buckets[0]);
}
// Eight pointer jumps per pass on the immutable previous snapshot.
kernel void roots (constant Params& p [[buffer (0)]],
                   device const uint* src [[buffer (1)]],
                   device uint* dst [[buffer (2)]],
                   uint i [[thread_position_in_grid]]) {
  uint j = src[i];
  for (uint k = 1; k < 8; ++k) {
    uint next = src[j];
    if (j == next)
      break;
    j = next;
  }
  dst[i] = j;
}
kernel void borders (constant Params& p [[buffer (0)]],
                     device const uint* roots [[buffer (1)]],
                     device const uchar* ocean [[buffer (2)]],
                     device uint* basin [[buffer (3)]],
                     device uint* border [[buffer (4)]],
                     device Bucket* buckets [[buffer (5)]],
                     uint i [[thread_position_in_grid]]) {
  uint a = roots[i], b = roots[neighbor (i, 1, 0, p)],
       c = roots[neighbor (i, 0, 1, p)];
  a = ocean[a] ? none : a;
  b = ocean[b] ? none : b;
  c = ocean[c] ? none : c;
  basin[i] = a;
  append (a != b || a != c, i, border, buckets[1]);
}
uint endpoint (uint edge, constant Params& p) {
  return (edge & 1) ? neighbor (edge / 2, 0, 1, p)
                    : neighbor (edge / 2, 1, 0, p);
}
uint label (uint basin, device const uint* component) {
  return basin == none ? none : component[basin];
}
// A unique undirected edge key breaks equal-saddle ties on flat ground.
// CAS compares the full elevation and edge id without 64-bit GPU atomics.
void offer (uint root,
            uint edge,
            float height,
            device atomic_uint* best,
            device const float* h,
            constant Params& p) {
  if (root == none)
    return;
  uint old = atomic_load_explicit (best + root, memory_order_relaxed);
  for (;;) {
    if (old == edge)
      return;
    if (old != none) {
      float other = max (h[old / 2], h[endpoint (old, p)]);
      if (other < height || (other == height && old < edge))
        return;
    }
    if (atomic_compare_exchange_weak_explicit (
          best + root, &old, edge, memory_order_relaxed, memory_order_relaxed))
      return;
  }
}
kernel void saddles (constant Params& p [[buffer (0)]],
                     device const float* h [[buffer (1)]],
                     device const uint* basin [[buffer (2)]],
                     device const uint* comp [[buffer (3)]],
                     device atomic_uint* best [[buffer (4)]],
                     device const uint* border [[buffer (5)]],
                     device Bucket* buckets [[buffer (6)]],
                     uint t [[thread_position_in_grid]]) {
  if (t >= atomic_load_explicit (&buckets[1].count, memory_order_relaxed))
    return;
  uint i = border[t], a = label (basin[i], comp);
  for (uint k = 0; k < 2; ++k) {
    uint edge = 2 * i + k, j = endpoint (edge, p), b = label (basin[j], comp);
    if (a != b) {
      float height = max (h[i], h[j]);
      offer (a, edge, height, best, h, p);
      offer (b, edge, height, best, h, p);
    }
  }
}
kernel void reset_choices (constant Params& p [[buffer (0)]],
                           device const uint* minima [[buffer (1)]],
                           device uint* best [[buffer (2)]],
                           device Bucket* b [[buffer (3)]],
                           uint t [[thread_position_in_grid]]) {
  if (t < atomic_load_explicit (&b[0].count, memory_order_relaxed))
    best[minima[t]] = none;
}
// Reverse the path within this component from its saddle to its pit.
// Concurrent reversals are disjoint, including at a two-way saddle.
kernel void carve (constant Params& p [[buffer (0)]],
                   device const uint* minima [[buffer (1)]],
                   device const uint* best [[buffer (2)]],
                   device const uint* basin [[buffer (3)]],
                   device const uint* comp [[buffer (4)]],
                   device uint* merge [[buffer (5)]],
                   device uint* parent [[buffer (6)]],
                   device Bucket* b [[buffer (7)]],
                   uint t [[thread_position_in_grid]]) {
  if (t >= atomic_load_explicit (&b[0].count, memory_order_relaxed))
    return;
  uint root = minima[t];
  if (comp[root] != root) {
    merge[root] = comp[root];
    return;
  }
  uint edge = best[root];
  merge[root] = root;
  if (edge == none)
    return;
  uint i = edge / 2, j = endpoint (edge, p);
  if (label (basin[i], comp) != root) {
    uint tmp = i;
    i = j;
    j = tmp;
  }
  uint dest = label (basin[j], comp);
  if (dest != none && best[dest] == edge && root < dest)
    return;
  merge[root] = dest;
  while (i != root) {
    uint next = parent[i];
    parent[i] = j;
    j = i;
    i = next;
  }
  parent[root] = j;
}
kernel void jump_components (constant Params& p [[buffer (0)]],
                             device const uint* minima [[buffer (1)]],
                             device const uint* src [[buffer (2)]],
                             device uint* dst [[buffer (3)]],
                             device Bucket* b [[buffer (4)]],
                             uint t [[thread_position_in_grid]]) {
  if (t >= atomic_load_explicit (&b[0].count, memory_order_relaxed))
    return;
  uint i = minima[t], j = src[i];
  for (uint k = 1; k < 8 && j != none; ++k) {
    uint next = src[j];
    if (next == j)
      break;
    j = next;
  }
  dst[i] = j;
}
kernel void relabel (constant Params& p [[buffer (0)]],
                     device const uint* minima [[buffer (1)]],
                     device const uint* merge [[buffer (2)]],
                     device uint* comp [[buffer (3)]],
                     device Bucket* b [[buffer (4)]],
                     uint t [[thread_position_in_grid]]) {
  if (t >= atomic_load_explicit (&b[0].count, memory_order_relaxed))
    return;
  uint i = minima[t], r = merge[i];
  comp[i] = r;
  if (r != none)
    atomic_fetch_add_explicit (&b[2].count, 1, memory_order_relaxed);
}
kernel void next_merge (constant Params& p [[buffer (0)]],
                        device Bucket* b [[buffer (1)]],
                        uint i [[thread_position_in_grid]]) {
  if (!atomic_exchange_explicit (&b[2].count, 0, memory_order_relaxed)) {
    b[0].groups = 0;
    b[1].groups = 0;
  }
}

// First-child / next-sibling turns the donor forest into a binary tree.
// Its subtree sum includes the siblings. The physical catchment of i is
// one cell plus the binary subtree rooted at its first child.
kernel void donors (constant Params& p [[buffer (0)]],
                    device const uint* parent [[buffer (1)]],
                    device uint* first [[buffer (2)]],
                    device uint* sibling [[buffer (3)]],
                    uint i [[thread_position_in_grid]]) {
  uint head = none;
  for (uint k = 0; k < 8; ++k) {
    uint j = adjacent (i, k, p);
    if (j != i && parent[j] == i) {
      sibling[j] = head;
      head = j;
    }
  }
  first[i] = head;
  if (parent[i] == i)
    sibling[i] = none;
}
kernel void start_rake (constant Params& p [[buffer (0)]],
                        device const uint* first [[buffer (1)]],
                        device const uint* sibling [[buffer (2)]],
                        device Node* nodes [[buffer (3)]],
                        device Node* mirror [[buffer (4)]],
                        device uint* active [[buffer (5)]],
                        device Bucket* b [[buffer (6)]],
                        uint i [[thread_position_in_grid]]) {
  Node node = { first[i], sibling[i], 1 };
  nodes[i] = mirror[i] = node;
  append (node.left != none || node.right != none, i, active, b[0]);
}
void compress (thread uint& link, thread uint& sum, device const Node* nodes) {
  if (link == none)
    return;
  Node n = nodes[link];
  if (n.left != none && n.right != none)
    return;
  sum += n.sum;
  link = n.left == none ? n.right : n.left;
}
kernel void rake (constant Params& p [[buffer (0)]],
                  device const Node* src [[buffer (1)]],
                  device Node* dst [[buffer (2)]],
                  device const uint* active [[buffer (3)]],
                  device uint* next [[buffer (4)]],
                  device Bucket* from [[buffer (5)]],
                  device Bucket* to [[buffer (6)]],
                  uint t [[thread_position_in_grid]]) {
  bool live = t < atomic_load_explicit (&from->count, memory_order_relaxed);
  uint i = 0;
  bool keep = false;
  if (live) {
    i = active[t];
    Node n = src[i];
    keep = n.left != none || n.right != none;
    compress (n.left, n.sum, src);
    compress (n.right, n.sum, src);
    dst[i] = n;
    // One final visit leaves the completed value in both snapshots.
  }
  append (keep, i, next, *to);
}
uint order (uint area) {
  return 31 - clz (area);
}
kernel void catchments (constant Params& p [[buffer (0)]],
                        device const uint* first [[buffer (1)]],
                        device const Node* n [[buffer (2)]],
                        device uint* area [[buffer (3)]],
                        uint i [[thread_position_in_grid]]) {
  uint child = first[i];
  area[i] = child == none ? 1 : 1 + n[child].sum;
}
// At most one donor has the recipient's log-area order. Equal-order
// reaches are disjoint chains. Count the chains, then bin them by order.
kernel void chains (constant Params& p [[buffer (0)]],
                    device const uint* parent [[buffer (1)]],
                    device const uint* area [[buffer (2)]],
                    device const uint* first [[buffer (3)]],
                    device const uint* sibling [[buffer (4)]],
                    device uint* upstream [[buffer (5)]],
                    device Bucket* b [[buffer (6)]],
                    device const uchar* ocean [[buffer (7)]],
                    device atomic_uint* invalid [[buffer (8)]],
                    uint i [[thread_position_in_grid]]) {
  uint level = order (area[i]), child = none, sum = 1;
  for (uint j = first[i]; j != none; j = sibling[j]) {
    sum += area[j];
    if (order (area[j]) == level)
      child = j;
  }
  if (sum != area[i] || (parent[i] == i && !ocean[i]))
    atomic_store_explicit (invalid, 1, memory_order_relaxed);
  upstream[i] = child;
  if (child == none && (parent[i] != i || first[i] != none))
    atomic_fetch_add_explicit (&b[level].count, 1, memory_order_relaxed);
}
kernel void offsets (constant Params& p [[buffer (0)]],
                     device Bucket* b [[buffer (1)]],
                     device uint* start [[buffer (2)]],
                     device uint* cursor [[buffer (3)]],
                     uint i [[thread_position_in_grid]]) {
  uint sum = 0;
  for (uint k = 0; k < i; ++k)
    sum += atomic_load_explicit (&b[k].count, memory_order_relaxed);
  start[i] = cursor[i] = sum;
}
kernel void bin_chains (constant Params& p [[buffer (0)]],
                        device const uint* parent [[buffer (1)]],
                        device const uint* area [[buffer (2)]],
                        device const uint* first [[buffer (3)]],
                        device const uint* upstream [[buffer (4)]],
                        device atomic_uint* cursor [[buffer (5)]],
                        device uint2* ends [[buffer (6)]],
                        uint i [[thread_position_in_grid]]) {
  if (upstream[i] != none || (parent[i] == i && first[i] == none))
    return;
  uint level = order (area[i]), tail = i;
  while (parent[tail] != tail && order (area[parent[tail]]) == level)
    tail = parent[tail];
  uint slot =
    atomic_fetch_add_explicit (cursor + level, 1, memory_order_relaxed);
  ends[slot] = uint2 (i, tail);
}
// Conjugate fissure-corridor boost and tectonic uplift multiplier.
float2 sample_fissure (float u, float v, constant LithologyGpu& g) {
  float boost = 1.f;
  float suppression = 0.f;
  for (uint k = 0; k < 3; ++k) {
    FissureGpu f = g.fissures[k];
    float warp_a =
      det_sin (two_pi * (f.warp_a.x * u + f.warp_a.y * v) + f.warp_a.z);
    float warp_b =
      det_sin (two_pi * (f.warp_b.x * u + f.warp_b.y * v) + f.warp_b.z);
    float phase = two_pi * (f.line.x * u + f.line.y * v) + f.line.z +
                  f.shape.z * warp_a + f.shape.w * warp_b;
    float cycles = phase / two_pi;
    float frac = cycles - floor (cycles);
    float dist_m = min (frac, 1.f - frac) * f.line.w;
    float core_band = det_smoothstep (f.shape.x, 0.f, dist_m);
    float sag_band = det_smoothstep (2.1f * f.shape.x, 0.f, dist_m);
    float mod_a =
      0.5f + 0.5f * det_cos (two_pi * (f.mod.x * u + f.mod.y * v) + f.warp_b.w);
    float mod_b =
      0.5f +
      0.5f * det_cos (two_pi * (2.f * f.mod.x * u + 2.f * f.mod.y * v + 0.37f) +
                      f.warp_a.z);
    float strike = 0.65f * mod_a + 0.35f * mod_b;
    float continuity = 1.f - f.warp_a.w * (1.f - strike * strike);
    float core = core_band * core_band * continuity;
    float sag = sag_band * sag_band * continuity;
    boost = max (boost, 1.f + (f.shape.y - 1.f) * core);
    suppression = max (suppression, f.mod.z * sag);
  }
  return float2 (boost, max (0.35f, 1.f - suppression));
}

float sample_uplift_factor (uint i,
                            constant Params& p,
                            constant LithologyGpu& g) {
  if (!g.enabled)
    return 1.f;
  float u = float (i % p.width) / float (p.width);
  float v = float (i / p.width) / float (p.height);
  return sample_fissure (u, v, g).y;
}

// Analytical 3D Fennoscandian stratigraphy and conjugate fissure corridors.
// Mirrors moppe/terrain/lithology.cc exactly with zero per-cell storage.
float sample_erodibility (uint i,
                          float z_rock,
                          float cover,
                          float fissure_boost,
                          constant Params& p,
                          constant LithologyGpu& g) {
  if (!g.enabled)
    return 1.f;
  float u = float (i % p.width) / float (p.width);
  float v = float (i / p.width) / float (p.height);

  float sum = 0.f, dome = 0.f;
  for (uint k = 0; k < 6; ++k) {
    float4 w = g.fold_waves[k];
    float wave = det_cos (two_pi * (w.x * u + w.y * v) + w.w);
    sum += w.z * wave;
    if (k < 4)
      dome += w.z * wave;
  }
  dome = det_smoothstep (6.f, 38.f, dome);
  float unconf = g.unconformity_base_m + sum;
  float above_unconf = z_rock - unconf;
  float above_shale = above_unconf - g.shale_thickness_m;

  float above_basement =
    det_smoothstep (-g.transition_m, g.transition_m, above_unconf);
  float limestone_share =
    det_smoothstep (-g.transition_m, g.transition_m, above_shale);
  float basement_share = 1.f - above_basement;
  float shale_share = max (0.f, above_basement - limestone_share);

  float bedding =
    1.f + g.bedding_contrast *
            det_sin (two_pi * max (0.f, above_shale) / g.bedding_wavelength_m);
  float basement_k =
    det_mix (g.gneiss_erodibility, g.granite_erodibility, dome);
  float limestone_k = g.limestone_erodibility * bedding;
  float stratum_k = basement_share * basement_k +
                    shale_share * g.shale_erodibility +
                    limestone_share * limestone_k;

  float bedrock_k = stratum_k * fissure_boost;
  float cover_blend = det_smoothstep (0.f, g.cover_scale_m, cover);
  return det_mix (bedrock_k, max (bedrock_k, 1.f), cover_blend);
}

// Solve backward Euler downstream-first. Store capacity and detachment
// in metres of sediment over one cell (all cells have equal area).
kernel void incise (constant Params& p [[buffer (0)]],
                    device const uint* parent [[buffer (1)]],
                    device const uint* area [[buffer (2)]],
                    device const uint* up [[buffer (3)]],
                    device const uint2* ends [[buffer (4)]],
                    device const uint* start [[buffer (5)]],
                    device Bucket* b [[buffer (6)]],
                    device const float* h [[buffer (7)]],
                    device const float* uplift [[buffer (8)]],
                    device float* solved [[buffer (9)]],
                    device float2* load [[buffer (10)]],
                    device float* spill [[buffer (11)]],
                    device const Material* material [[buffer (12)]],
                    constant LithologyGpu& lith [[buffer (13)]],
                    uint t [[thread_position_in_grid]]) {
  if (t >= atomic_load_explicit (&b[p.level].count, memory_order_relaxed))
    return;
  uint i = ends[start[p.level] + t].y;
  while (i != none) {
    uint j = parent[i];
    if (i == j) {
      spill[i] = max (h[i], p.sea);
      solved[i] = h[i];
      load[i] = 0;
    } else {
      // The highest bed on the carved path is this cell's spill level.
      spill[i] = max (h[i], spill[j]);
      float u = float (i % p.width) / float (p.width);
      float v = float (i / p.width) / float (p.height);
      float2 fis = lith.enabled ? sample_fissure (u, v, lith) : float2 (1.f);
      float eff_uplift = uplift[i] * fis.y;
      float raised = h[i] + p.uplift_dt * eff_uplift;
      float run = distance_to (i, j, p), a = area[i] * p.dx * p.dz;
      float share = det_smoothstep (-1.f, 1.f, det_log2 (a / p.channel_area));
      float cover = material[i].cover;
      float z_rock = h[i] - cover + p.remaining_uplift_dt * eff_uplift;
      float rock_k = sample_erodibility (i, z_rock, cover, fis.x, p, lith);
      float w = p.dt * p.incision * rock_k * share *
                det_pow (a / p.reference_area, p.exponent) / run;
      float drop = max (0.f, raised - solved[j]);
      float cut = drop * (w / (1 + w));
      solved[i] = raised - cut;
      load[i] =
        float2 (cut, p.concentration * p.dt * area[i] * share * drop / run);
    }
    i = up[i];
  }
}
kernel void transport (constant Params& p [[buffer (0)]],
                       device const uint* parent [[buffer (1)]],
                       device const uint* first [[buffer (2)]],
                       device const uint* sibling [[buffer (3)]],
                       device const uint2* ends [[buffer (4)]],
                       device const uint* start [[buffer (5)]],
                       device Bucket* b [[buffer (6)]],
                       device const float2* load [[buffer (7)]],
                       device float* outgoing [[buffer (8)]],
                       device float* h [[buffer (9)]],
                       device const float* uplift [[buffer (10)]],
                       device Material* material [[buffer (11)]],
                       device Budget* budget [[buffer (12)]],
                       device const uint* area [[buffer (13)]],
                       device const float* spill [[buffer (14)]],
                       constant LithologyGpu& lith [[buffer (15)]],
                       uint t [[thread_position_in_grid]]) {
  if (t >= atomic_load_explicit (&b[p.level].count, memory_order_relaxed))
    return;
  uint2 chain = ends[start[p.level] + t];
  for (uint i = chain.x;; i = parent[i]) {
    float incoming = 0;
    for (uint j = first[i]; j != none; j = sibling[j])
      incoming += outgoing[j];
    if (i == parent[i]) {
      float fill = min (incoming, min (p.max_deposit, spill[i] - h[i]));
      h[i] += fill;
      material[i].fill += fill;
      material[i].cover += fill;
      budget[i].exported += incoming - fill;
      budget[i].drained = area[i];
    } else {
      // In standing water the bed accommodates sediment up to its spill
      // level. Excess passes across the saddle to the downstream basin.
      float depth = spill[i] - h[i];
      float capacity = depth > 0 ? 0 : load[i].y;
      float cut =
        depth > 0 ? 0 : min (load[i].x, max (0.f, capacity - incoming));
      float room = depth > 0 ? min (depth, p.max_deposit) : p.max_deposit;
      float fill = min (room, max (0.f, incoming - capacity));
      float rise = p.uplift_dt * uplift[i] * sample_uplift_factor (i, p, lith);
      h[i] += rise - cut + fill;
      Material m = material[i];
      m.cover = max (0.f, m.cover - cut) + fill;
      m.cut += cut;
      m.fill += fill;
      m.rise += rise;
      material[i] = m;
      outgoing[i] = incoming + cut - fill;
    }
    if (i == chain.y)
      break;
  }
}
// Each pair evaluates the same signed face flux from the old surface.
// The explicit step is subcycled for the largest allowed diffusivity.
kernel void creep (constant Params& p [[buffer (0)]],
                   device const float* h [[buffer (1)]],
                   device float* dst [[buffer (2)]],
                   device const uchar* ocean [[buffer (3)]],
                   device Material* material [[buffer (4)]],
                   uint i [[thread_position_in_grid]]) {
  float cut = 0, fill = 0;
  if (!ocean[i])
    for (uint k = 0; k < 8; k += 2) {
      uint j = adjacent (i, k, p);
      if (ocean[j])
        continue;
      float d = (k == 0 || k == 4) ? p.dx : p.dz;
      float dh = h[j] - h[i];
      float gain =
        det_mix (1.f,
                 p.multiplier,
                 det_smoothstep (.5f, 1.f, abs (dh) / (d * p.critical)));
      float change = p.diffusion * gain * dh / (d * d);
      cut += max (0.f, -change);
      fill += max (0.f, change);
    }
  dst[i] = h[i] + fill - cut;
  Material m = material[i];
  m.cover = max (0.f, m.cover - cut) + fill;
  m.cut += cut;
  m.fill += fill;
  material[i] = m;
}
