#pragma once

#include "stream.hh"
#include "temporal.hh"
#include "wind.hh"

struct Draw {
  float4x4 model, previous_model;
  float4 normal_x, normal_y, normal_z, vertex_tint;
};

struct MeshVertex {
  float4 position;
  float3 relative;
  float3 surface_normal;
  float2 uv;
  float4 tint;
  float4 shading;
  float4 here, then;
  float4 made;
  float3 finish_extra;
};

inline float4 unpack_bytes (unsigned word) {
  return float4 { float (word & 255u),
                  float ((word >> 8u) & 255u),
                  float ((word >> 16u) & 255u),
                  float (word >> 24u) } /
         255.0f;
}

// Apply the world-space displacement back in camera-relative coordinates.
inline float3 in_wind (const float3& relative,
                       const float3& eye,
                       float bend,
                       float flutter,
                       float time) {
  float3 placed = relative + eye;
  float3 moved = placed + wind_offset (placed, placed, bend, flutter, time);
  return relative + (moved - placed);
}

inline MeshVertex mesh_vertex (unsigned index,
                               const Uniform<Frame, 0>& frame,
                               Storage<unsigned, 1> vertices,
                               const Uniform<Draw, 2>& draw,
                               Storage<unsigned, 3> vertices_before) {
  unsigned first = index * streamed::stride;
  float4 local = position (vertices, first);
  float4 local_before = local;
  // Streamed history contains XYZ triples, not full vertices.
  if (draw.value.normal_x.w > 0.5f) {
    unsigned prior = index * streamed::history;
    local_before =
      float4 { gpu_as_float (gpu_load (vertices_before, prior)),
               gpu_as_float (gpu_load (vertices_before, prior + 1u)),
               gpu_as_float (gpu_load (vertices_before, prior + 2u)),
               1.0f };
  }
  float3 normal = rgb (position (vertices, first + streamed::nx));
  float2 uv = { gpu_as_float (gpu_load (vertices, first + streamed::u)),
                gpu_as_float (gpu_load (vertices, first + streamed::v)) };
  float4 color = unpack_bytes (gpu_load (vertices, first + streamed::color));
  unsigned flags = gpu_load (vertices, first + streamed::lit);
  float4 channels = unpack_bytes (flags);
  float4 made = unpack_bytes (gpu_load (vertices, first + streamed::surface));

  // Materials repurpose the wind byte for baked AO darkness.
  float material = made.w >= 0.5f ? 1.0f : 0.0f;
  float bend = channels.z * (1.0f - material);
  float ao = material > 0.5f ? 1.0f - channels.z : 1.0f;
  float flutter = channels.w * (1.0f - material);
  float3 relative = rgb (draw.value.model * local);
  float3 before = rgb (draw.value.previous_model * local_before);
  if (draw.value.normal_y.w > 0.5f) {
    relative = in_wind (relative,
                        rgb (frame.value.camera_position),
                        bend,
                        flutter,
                        frame.value.camera_position.w);
    before = in_wind (before,
                      rgb (frame.value.previous_camera_position),
                      bend,
                      flutter,
                      frame.value.relief.z);
  }

  // Only rasterization sees jitter and the Vulkan Y flip, never motion.
  float4 here = frame.value.view_proj * rgba (relative, 1.0f);
  float4 then = frame.value.previous_view_proj * rgba (before, 1.0f);
  float4 temporal = frame.value.temporal;
  float4 jittered = {
    here.x + temporal.z * here.w, here.y + temporal.w * here.w, here.z, here.w
  };
  float3 surface_normal = rgb (draw.value.normal_x) * normal.x +
                          rgb (draw.value.normal_y) * normal.y +
                          rgb (draw.value.normal_z) * normal.z;
  float3 tint = gpu_pow (rgb (draw.value.vertex_tint) * rgb (color), 2.2f);

  // Lit values above one encode a film (water or wear). Bit 8 enables fog.
  float lit = 255.0f * channels.x;
  float film = lit >= 1.5f ? 1.0f + (lit - 2.0f) / 253.0f : 0.0f;
  float4 shading = { gpu_min (lit, 1.0f),
                     float ((flags >> 8u) & 1u),
                     flutter - material * channels.w,
                     film };
  float coat_roughness = float ((flags >> 9u) & 127u) / 127.0f;
  return { clip (jittered),
           relative,
           surface_normal,
           uv,
           rgba (tint, color.w),
           shading,
           here,
           then,
           made,
           { coat_roughness, ao, draw.value.normal_z.w } };
}
