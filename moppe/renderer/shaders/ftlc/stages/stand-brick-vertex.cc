#include "forest_vertex.hh"
#include "wind.hh"

struct StandDraw {
  float4 ring_info;
};

struct VertexOut {
  float4 position;
  float3 local_pos;
  Flat<float3> local_eye;
  float3 world_pos;
  Flat<float4> brick_id;
  Flat<float4> radii;
  float2 profile;
};

// Unlike the noise hashes, the anchor needs all four bytes.
unsigned tree_mix (unsigned value) {
  unsigned a = (value ^ (value >> 16u)) * 0x7feb352du;
  unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
  return b ^ (b >> 16u);
}

// Follow the cull pass's path down to a 4 m cell. Parent and child
// crowns share the same centre, radius seed and profile variant.
float4 stand_anchor (const float2& corner, float size) {
  float2 block = gpu_floor (corner * 0.0625f);
  unsigned key = tree_mix ((lattice_index (block.x) * 0x9e3779b9u) ^
                           (lattice_index (block.y) * 0x85ebca6bu));
  float2 path = { float (key & 3u), float ((key >> 2u) & 3u) };
  float2 origin = corner + gpu_fract ((path * 4.0f) / size) * size;
  unsigned seed = tree_mix ((lattice_index (origin.x) * 0x7feb352du) ^
                            (lattice_index (origin.y) * 0x846ca68bu));
  float2 jitter = { float (seed & 255u) / 255.0f,
                    float ((seed >> 8u) & 255u) / 255.0f };
  float2 centre = origin + (0.1f + jitter * 3.8f);
  return { centre.x,
           centre.y,
           float ((seed >> 16u) & 255u) / 255.0f,
           float (seed >> 24u) / 255.0f };
}

VertexOut shader_entry (unsigned index,
                        unsigned instance,
                        Uniform<Frame, 0> frame,
                        Uniform<StandDraw, 2> draw,
                        Storage<float4, 4> bricks) {
  unsigned idx = unsigned (draw.value.ring_info.x) + instance;
  unsigned base = idx * 4u;
  float4 b0 = gpu_load (bricks, base);
  float4 b1 = gpu_load (bricks, base + 1u);
  float4 b2 = gpu_load (bricks, base + 2u);
  unsigned occ_lo = gpu_as_uint (b2.x);
  unsigned occ_hi = gpu_as_uint (b2.y);
  unsigned column = index / 4u;
  unsigned lo = occ_lo >> column;
  unsigned hi = occ_hi >> column;
  float top = (hi & 65536u) != 0u   ? 3.0f
              : (hi & 1u) != 0u     ? 2.0f
              : (lo & 65536u) != 0u ? 1.0f
              : (lo & 1u) != 0u     ? 0.0f
                                    : -1.0f;
  unsigned species = (gpu_as_uint (b2.z) >> (column * 2u)) & 3u;
  bool spruce = species == 0u;
  bool pine = species == 2u;
  float cell = b0.z * 0.25f;
  float2 origin = swizzle (b0, 0, 1);
  float2 corner =
    origin + float2 { float (column % 4u), float (column / 4u) } * cell;
  float4 anchor = stand_anchor (corner, cell);
  float2 local = (swizzle (anchor, 0, 1) - origin) / b0.z;
  float ground_y = b1.x + dot (swizzle (b1, 1, 2), local);
  unsigned low = (gpu_as_uint (b2.w) >> (column * 2u)) & 3u;
  float rise = top * 4.0f + float (low) + 0.5f;
  float h = gpu_max (1.2f, b0.w * 0.0625f * rise);
  float rx = cell * (0.39f + 0.34f * anchor.z) *
             (spruce ? 1.05f : (pine ? 1.28f : 1.16f));
  float ry =
    gpu_max (h * (spruce ? 0.46f : (pine ? 0.23f : 0.30f)), rx * 0.62f);
  float3 axis = { rx, ry, rx };
  float3 centre = { anchor.x, ground_y + (h - ry), anchor.y };
  float3 eye = rgb (frame.value.camera_position);
  float3 look = normalize ((eye - centre) / axis);
  float3 tangent = cross (float3 { 0.0f, 1.0f, 0.0f }, look);
  float3 right = dot (tangent, tangent) > 0.000001f
                   ? normalize (tangent)
                   : float3 { 1.0f, 0.0f, 0.0f };
  float3 up = cross (look, right);

  // Extend isolated crowns down to the bank. Exclude the last column
  // and row from the respective adjacency tests on the 4x4 footprint.
  unsigned stack = occ_lo | occ_hi;
  unsigned columns = stack | (stack >> 16u);
  unsigned nearby = columns & (columns >> 1u);
  unsigned across = columns & (columns >> 4u);
  bool alone = ((nearby & 0x7777u) | (across & 0x0fffu)) == 0u;
  float tag = top + (alone ? 0.5f : 0.0f);
  float foot =
    b1.w >= 0.0f || alone ? gpu_max (1.0f, up.y * ((h - ry) / ry)) : 1.0f;
  float x = index % 2u == 0u ? -1.0f : 1.0f;
  float y = index % 4u < 2u ? -foot : 1.0f;
  float3 p = x * right + y * up;
  float3 world = centre + axis * p;
  float4 here = frame.value.view_proj * rgba (world - eye, 1.0f);
  float4 position = top < -0.5f ? float4 { 0.0f, 0.0f, 2.0f, 1.0f }
                                : forest_clip (here, frame.value.temporal);
  float4 brick_id = { float (idx), b1.w, float (column), tag };
  float4 radii = { rx, ry, anchor.z, anchor.w };
  return { position, p, { look }, world, { brick_id }, { radii }, { x, y } };
}
