#include "ground_height.hh"
#include "hzb_cull.hh"
#include "shadow_roadbed.hh"
#include "temporal.hh"
#include "wind.hh"

struct Stand {
  float4x4 view;
  float4 eye;
  float4 cull;
  float4 origins;
  float4 origins_hi;
};

unsigned tree_mix (unsigned value) {
  unsigned a = (value ^ (value >> 16u)) * 0x7feb352du;
  unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
  return b ^ (b >> 16u);
}

unsigned cell_key (const float2& cell) {
  return (lattice_index (cell.x) * 0x9e3779b9u) ^
         (lattice_index (cell.y) * 0x85ebca6bu);
}

float stand_cell_hash (unsigned key, unsigned salt) {
  unsigned h = tree_mix (key ^ (salt * 0xc2b2ae35u));
  return (float (h & 0x00ffffffu) + 0.5f) / 16777216.0f;
}

float stand_transition (float distance, float radius, const float2& cell) {
  float stagger = 0.95f + 0.10f * stand_cell_hash (cell_key (cell), 17u);
  float at = radius * stagger;
  return gpu_smoothstep (0.94f * at, 1.06f * at, distance);
}

// Pick a path from each 16 m block down to a 4 m cell. Parent and
// child share an exact centre; jitter only inside the finest cell.
float2 stand_anchor (const float2& corner, float size) {
  unsigned key = tree_mix (cell_key (gpu_floor (corner * 0.0625f)));
  float2 path = { float (key & 3u), float ((key >> 2u) & 3u) };
  float2 origin = corner + gpu_fract ((path * 4.0f) / size) * size;
  unsigned seed = tree_mix ((lattice_index (origin.x) * 0x7feb352du) ^
                            (lattice_index (origin.y) * 0x846ca68bu));
  float2 jitter = { float (seed & 255u) / 255.0f,
                    float ((seed >> 8u) & 255u) / 255.0f };
  return origin + (0.1f + jitter * 3.8f);
}

float height_between (const Texture2D<16>& heights,
                      const float2& grid,
                      const float2& size) {
  float2 cell = gpu_floor (grid);
  float2 f = gpu_fract (grid);
  float h00 = height_at (heights, cell, size);
  float h10 = height_at (heights, cell + float2 { 1.0f, 0.0f }, size);
  float h01 = height_at (heights, cell + float2 { 0.0f, 1.0f }, size);
  float h11 = height_at (heights, cell + 1.0f, size);
  return cull_mix (cull_mix (h00, h10, f.x), cull_mix (h01, h11, f.x), f.y);
}

// Fit a plane to the roots. Lower its floor on curved ridge crests and
// store each column's local departure from the plane in the crown top.
float4 stand_plane (const Texture2D<16>& heights,
                    const float2& grid,
                    float span,
                    const float2& inv_scale,
                    const float2& extent,
                    float height_scale,
                    float centre_height,
                    float peak) {
  float2 dx = { span, 0.0f };
  float2 dz = { 0.0f, span };
  float h00 = height_between (heights, grid * inv_scale, extent) * height_scale;
  float h10 =
    height_between (heights, (grid + dx) * inv_scale, extent) * height_scale;
  float h01 =
    height_between (heights, (grid + dz) * inv_scale, extent) * height_scale;
  float h11 =
    height_between (heights, (grid + span) * inv_scale, extent) * height_scale;
  float avg = 0.25f * (h00 + (h10 + (h01 + h11)));
  float gx = 0.5f * ((h10 - h00) + (h11 - h01));
  float gz = 0.5f * ((h01 - h00) + (h11 - h10));
  float sag = 0.55f * gpu_max (0.0f, avg - centre_height);
  float g0 = avg - 0.5f * (gx + gz) - sag;
  float height =
    gpu_clamp (gpu_min (peak * 0.90f, 24.0f) + sag + 0.8f, 2.8f, 28.0f);
  return { g0, gx, gz, height };
}

void stand_brick_cull_compute (Invocation<8, 8> lane,
                               Uniform<Frame, 0> frame,
                               Uniform<Terrain, 1> terrain,
                               Uniform<Stand, 2> stand,
                               Uniform<HzbInfo, 3> hzb_info,
                               RWStorage<float4, 4> bricks,
                               RWStorage<unsigned, 5> arguments,
                               Storage<float, 6> hzb,
                               Storage<float, 7> loaded,
                               Texture2D<16> heights,
                               Texture2D<17> normals,
                               Texture2D<18> ground,
                               Texture2D<19> landscape,
                               Texture2D<23> canopy_species,
                               Texture2D<25> closure,
                               Texture2D<30> water_levels,
                               Sampler<49> linear_repeat) {
  unsigned ring = lane.z;
  bool l1 = ring == 0u;
  bool l2 = ring == 1u;
  float span = l1 ? 16.0f : (l2 ? 32.0f : 64.0f);
  float4 origins = stand.value.origins;
  float4 hi = stand.value.origins_hi;
  float2 origin = l1 ? swizzle (origins, 0, 1)
                     : (l2 ? swizzle (origins, 2, 3) : swizzle (hi, 0, 1));
  // Ring origins are even integer cell indices, snapped on the CPU.
  float2 cell = origin + float2 { float (lane.x), float (lane.y) };
  float2 grid = cell * span;
  float2 centre = grid + 0.5f * span;
  float3 cam = rgb (stand.value.eye);
  float focal = gpu_max (stand.value.eye.w, 1.0f);
  float r12 = gpu_clamp (1.30f * focal, 694.0f, 1780.0f);
  float r23 = gpu_clamp (2.60f * focal, 1240.0f, 3580.0f);
  float r3m = gpu_clamp (5.3f * focal, 1870.0f, 7600.0f);
  float max_r = (l1 ? r12 * 1.15f : (l2 ? r23 * 1.15f : r3m)) + span * 2.0f;
  float2 delta = centre - swizzle (cam, 0, 2);
  float4 fields = terrain.value.fields;
  float2 inv_period = swizzle (fields, 2, 3);
  float4 cull = stand.value.cull;
  float peak = 0.0f;
  if (lane.x < 256u && lane.y < 256u && ring < 3u && cull.w > 0.5f &&
      delta.x * delta.x + delta.y * delta.y <= max_r * max_r) {
    float4 species = gpu_sample_level (
      canopy_species, linear_repeat, centre * inv_period, float (ring) + 1.0f);
    peak = species.w * 48.0f * fields.y;
  }
  if (peak > 0.8f) {
    float4 scale = terrain.value.scale;
    float2 inv_scale = { 1.0f / scale.x, 1.0f / scale.z };
    float2 extent = swizzle (terrain.value.size, 0, 1);
    float2 parent = gpu_floor (cell * 0.5f);
    float parent_span = span * 2.0f;
    float2 par = parent * parent_span + 0.5f * parent_span;
    float g = height_between (heights, centre * inv_scale, extent) * scale.y;
    float gp = height_between (heights, par * inv_scale, extent) * scale.y;
    // Ground-anchor distances must agree between adjacent octaves.
    float3 self_delta = float3 { centre.x, g, centre.y } - cam;
    float3 par_delta = float3 { par.x, gp, par.y } - cam;
    float d = gpu_max (gpu_sqrt (dot (self_delta, self_delta)), 1.0f);
    float dp = gpu_max (gpu_sqrt (dot (par_delta, par_delta)), 1.0f);
    float enter = l1 ? 1.0f : stand_transition (d, l2 ? r12 : r23, cell);
    float leave =
      l1 || l2 ? stand_transition (dp, l1 ? r12 : r23, parent) : 0.0f;
    float phase =
      enter < 0.996f ? enter - 1.0f : (leave > 0.004f ? 1.0f - leave : 0.0f);
    float2 tile = gpu_floor (centre * swizzle (hi, 2, 3));
    unsigned slot =
      (lattice_index (tile.x) & 31u) + (lattice_index (tile.y) & 31u) * 32u;
    float ready = gpu_load (loaded, slot);
    float start = gpu_clamp ((4.2f / 10.2f) * focal, 338.0f, 660.0f);
    bool in_octave = enter > 0.004f && leave < 0.996f &&
                     (ready < 0.996f || d + 1.1f * span + peak > start) &&
                     d < r3m + 64.0f;
    float3 p = { centre.x, g + 0.5f * peak, centre.y };
    float radius = 0.90f * span + 0.65f * peak + 6.0f;
    float4 clip = stand.value.view * rgba (p, 1.0f);
    if (in_octave && in_frustum (clip, radius, cull) &&
        !hzb_occluded (p,
                       radius,
                       hzb_info.value.hzb_view,
                       hzb_info.value.hzb_eye,
                       hzb_info.value.hzb_cull,
                       hzb)) {
      float4 plane =
        stand_plane (heights, grid, span, inv_scale, extent, scale.y, g, peak);
      float cell_size = span * 0.25f;
      unsigned occ_lo = 0u;
      unsigned occ_hi = 0u;
      unsigned species = 0u;
      unsigned detail = 0u;
      float density = 0.0f;
      float3 sums = { 0.0f, 0.0f, 0.0f };
      for (unsigned i = 0u; i < 16u; ++i) {
        float2 column = { float (i % 4u), float (i / 4u) };
        float2 xz = stand_anchor (grid + column * cell_size, cell_size);
        float2 w = xz * inv_scale;
        float2 uv = (w + 0.5f) / extent;
        float2 stand_uv = xz * inv_period;
        float4 ct =
          gpu_sample_level (closure, linear_repeat, stand_uv, float (ring));
        float4 st = gpu_sample_level (
          canopy_species, linear_repeat, stand_uv, float (ring));
        float4 gt = gpu_sample_level (ground, linear_repeat, uv, 0.0f);
        float2 nxz =
          swizzle (gpu_sample_level (normals, linear_repeat, uv, 0.0f), 0, 1);
        float up = gpu_sqrt (gpu_max (1.0f - dot (nxz, nxz), 0.0f));
        float shore = gpu_smoothstep (0.35f, 2.4f, (gt.x * 2.0f - 1.0f) * 8.0f);
        // Water must be compared to the actual terrain, not the fitted plane.
        float bed = height_between (heights, w, extent) * scale.y;
        float water =
          gpu_sample_level (water_levels, linear_repeat, uv, 0.0f).x * scale.y;
        float road = (1.0f - gpu_smoothstep (0.30f, 0.64f, gt.z)) *
                     (1.0f - gpu_smoothstep (0.24f, 0.56f, gt.w));
        float dens = ct.z * shore * road * gpu_smoothstep (0.72f, 0.82f, up);
        float mean = ct.y * 48.0f * fields.y;
        unsigned key = cell_key (gpu_floor (xz * 0.25f));
        float fill = dens * (l1 ? 0.70f : (l2 ? 0.93f : 1.18f));
        if (water - bed < 0.20f && dens > 0.035f && mean > 1.2f &&
            stand_cell_hash (key, 31u) < fill) {
          float moist = gpu_sample_level (landscape, linear_repeat, uv, 0.0f).x;
          float h = stand_cell_hash (key, 71u);
          bool birch = h < st.x;
          bool pine = !birch && h < st.x + st.y;
          unsigned kind = birch ? (stand_cell_hash (key, 97u) > 0.5f ? 3u : 1u)
                                : (pine ? 2u : 0u);
          float root =
            plane.x + dot (swizzle (plane, 1, 2), (xz - grid) / span);
          float tall = 0.67f + 0.59f * stand_cell_hash (key, 53u);
          float height = mean * tall + (bed - root);
          unsigned code =
            unsigned (gpu_clamp (16.0f * (height / plane.w), 1.0f, 15.0f));
          unsigned top = code / 4u;
          // Spruce fills from the skirt; lift sparse birch and pine crowns.
          unsigned bottom =
            (!birch && !pine) || dens > 0.55f || top == 0u ? 0u : 1u;
          species = species | (kind << (i * 2u));
          detail = detail | ((code % 4u) << (i * 2u));
          density += dens;
          sums = sums + float3 { st.x, st.z, moist } * dens;
          for (unsigned y = bottom; y <= top; ++y) {
            unsigned bit = i + 16u * y;
            if (bit < 32u)
              occ_lo = occ_lo | (1u << bit);
            else
              occ_hi = occ_hi | (1u << (bit - 32u));
          }
        }
      }
      if (occ_lo != 0u || occ_hi != 0u) {
        // Reserve within each ring before counting the actual instances.
        unsigned capacity = l1 || l2 ? 24576u : 16384u;
        unsigned reservation = gpu_atomic_add (arguments, 15u + ring, 1u);
        if (reservation < capacity) {
          unsigned draw = gpu_atomic_add (arguments, ring * 5u + 1u, 1u);
          unsigned base = (ring * 24576u + draw) * 4u;
          float mode = l1 ? ready : (l2 ? -1.0f : -2.0f);
          float inv_d = 1.0f / gpu_max (density, 0.0001f);
          gpu_store (bricks, base, float4 { grid.x, grid.y, span, plane.w });
          gpu_store (bricks, base + 1u, rgba (rgb (plane), mode));
          gpu_store (bricks,
                     base + 2u,
                     float4 { gpu_as_float (occ_lo),
                              gpu_as_float (occ_hi),
                              gpu_as_float (species),
                              gpu_as_float (detail) });
          gpu_store (bricks, base + 3u, rgba (sums * inv_d, phase));
        }
      }
    }
  }
}
