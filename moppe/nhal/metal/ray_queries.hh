// Metal 4 closest hits. The backend builds one primitive acceleration
// structure per flight slot. No instancing, RT pipeline or shader-visible
// native handles are needed for a batch of two-sided, opaque triangles.
#ifndef MOPPE_NHAL_METAL_RAY_QUERIES_HH
#define MOPPE_NHAL_METAL_RAY_QUERIES_HH

#include <moppe/nhal/ray_queries.hh>

#include <bit>
#include <cstdint>
#include <stdexcept>

#import <Metal/Metal.h>

namespace moppe::nhal::metal {
  inline constexpr char closest_hit_source[] = R"msl(
#include <metal_stdlib>
#include <metal_raytracing>

using namespace metal;
using namespace raytracing;

kernel void nhal_closest (
  primitive_acceleration_structure geometry [[buffer (0)]],
  device const float4* rays [[buffer (1)]],
  device float4* hits [[buffer (2)]],
  uint i [[thread_position_in_grid]]) {
  const float4 a = rays[2 * i];
  const float4 b = rays[2 * i + 1];
  float4 result (-1.f, 0.f, 0.f, -1.f);
  if (b.w > a.w) {
    ray r;
    r.origin = a.xyz;
    r.direction = b.xyz;
    r.min_distance = a.w;
    r.max_distance = b.w;
    intersector<triangle_data> tracer;
    tracer.accept_any_intersection (false);
    auto hit = tracer.intersect (r, geometry);
    if (hit.type != intersection_type::none)
      result = float4 (hit.distance, hit.triangle_barycentric_coord,
                       float (hit.primitive_id));
  }
  hits[i] = result;
}
)msl";

  struct RayScene {
    id<MTLAccelerationStructure> scene = nil;
    id<MTLBuffer> scratch = nil;

    // begin_frame waited for this slot. No other flight references either
    // allocation, so it is safe to remove a replaced one from residency.
    bool reserve (id<MTLDevice> device,
                  id<MTLResidencySet> residency,
                  bool& dirty,
                  const MTLAccelerationStructureSizes& sizes) {
      if (scene.size < sizes.accelerationStructureSize) {
        const auto capacity = std::bit_ceil (sizes.accelerationStructureSize);
        auto next = [device newAccelerationStructureWithSize:capacity];
        if (!next)
          return false;
        next.label = @"NHAL ray scene";
        if (scene)
          [residency removeAllocation:scene];
        [residency addAllocation:next];
        scene = next;
        dirty = true;
      }
      if (scratch.length < sizes.buildScratchBufferSize) {
        auto next = [device
          newBufferWithLength:std::bit_ceil (sizes.buildScratchBufferSize)
                      options:MTLResourceStorageModePrivate];
        if (!next)
          return false;
        next.label = @"NHAL ray scratch";
        if (scratch)
          [residency removeAllocation:scratch];
        [residency addAllocation:next];
        scratch = next;
        dirty = true;
      }
      return true;
    }
  };

  class RayQueries {
  public:
    bool supported (id<MTLDevice> device) const {
      // Earlier families may report compute RT but cannot build from
      // GPU addresses on an MTL4ComputeCommandEncoder.
      return !m_failed && device.supportsRaytracing &&
             [device supportsFamily:MTLGPUFamilyApple9];
    }

    bool initialize (id<MTLDevice> device, auto compile) {
      if (m_pipeline)
        return true;
      NSError* error = nil;
      try {
        auto table = [MTL4ArgumentTableDescriptor new];
        table.maxBufferBindCount = 3;
        table.label = @"NHAL ray bindings";
        m_table = [device newArgumentTableWithDescriptor:table error:&error];
        if (m_table)
          m_pipeline = [device newComputePipelineStateWithFunction:compile ()
                                                             error:&error];
        if (m_pipeline)
          return true;
        NSLog (@"NHAL: ray queries unavailable: %@", error);
      } catch (const std::runtime_error& e) {
        NSLog (@"NHAL: ray queries unavailable: %s", e.what ());
      }
      m_failed = true;
      return false;
    }

    static MTL4PrimitiveAccelerationStructureDescriptor*
    geometry (const RayQueryDesc& batch) {
      auto triangles =
        [MTL4AccelerationStructureTriangleGeometryDescriptor new];
      triangles.vertexBuffer = MTL4BufferRange (
        batch.positions.gpu_address, batch.triangle_count * 9 * sizeof (float));
      triangles.vertexStride = 3 * sizeof (float);
      triangles.vertexFormat = MTLAttributeFormatFloat3;
      triangles.triangleCount = batch.triangle_count;
      triangles.opaque = YES;
      auto desc = [MTL4PrimitiveAccelerationStructureDescriptor new];
      desc.usage = MTLAccelerationStructureUsagePreferFastBuild;
      desc.geometryDescriptors = @[ triangles ];
      return desc;
    }

    void encode (id<MTL4ComputeCommandEncoder> encoder,
                 const RayScene& slot,
                 MTL4PrimitiveAccelerationStructureDescriptor* desc,
                 id<MTLBuffer> rays,
                 id<MTLBuffer> hits,
                 std::uint32_t count) {
      const auto scratch =
        MTL4BufferRange (slot.scratch.gpuAddress, slot.scratch.length);
      [encoder buildAccelerationStructure:slot.scene
                               descriptor:desc
                            scratchBuffer:scratch];
      [encoder barrierAfterEncoderStages:MTLStageAccelerationStructure
                     beforeEncoderStages:MTLStageDispatch
                       visibilityOptions:MTL4VisibilityOptionDevice];
      // A separate argument table leaves regular pipeline bindings intact.
      [m_table setResource:slot.scene.gpuResourceID atBufferIndex:0];
      [m_table setAddress:rays.gpuAddress atIndex:1];
      [m_table setAddress:hits.gpuAddress atIndex:2];
      [encoder setComputePipelineState:m_pipeline];
      [encoder setArgumentTable:m_table];
      [encoder dispatchThreads:MTLSizeMake (count, 1, 1)
         threadsPerThreadgroup:MTLSizeMake (128, 1, 1)];
    }

  private:
    id<MTL4ArgumentTable> m_table = nil;
    id<MTLComputePipelineState> m_pipeline = nil;
    bool m_failed = false;
  };
}

#endif
