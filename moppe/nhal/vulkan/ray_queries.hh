// KHR ray queries for a batch of opaque triangles. A Vulkan ray query
// takes a top-level structure, so one identity instance points at the
// bottom-level triangles. There is no ray tracing pipeline or binding table.
#ifndef MOPPE_NHAL_VULKAN_RAY_QUERIES_HH
#define MOPPE_NHAL_VULKAN_RAY_QUERIES_HH

#include <moppe/nhal/ray_queries.hh>
#include <moppe/nhal/vulkan/vulkan_device.hh>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <type_traits>
#include <vector>

namespace moppe::nhal::vulkan {
  // Buffer addresses and the SPIR-V 1.4 dependencies are core in Vulkan
  // 1.2. Only request the additional KHR features when all are available.
  struct RayFeatures {
    VkPhysicalDeviceAccelerationStructureFeaturesKHR structures {
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR
    };
    VkPhysicalDeviceRayQueryFeaturesKHR queries {
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR
    };
    std::uint32_t scratch_alignment = 0;

    bool request (VkPhysicalDevice physical,
                  VkPhysicalDeviceFeatures2& want,
                  std::vector<const char*>& extensions) {
      constexpr const char* needed[] {
        VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
        VK_KHR_RAY_QUERY_EXTENSION_NAME,
        VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME
      };
      std::uint32_t count = 0;
      if (vkEnumerateDeviceExtensionProperties (
            physical, nullptr, &count, nullptr) != VK_SUCCESS)
        return false;
      std::vector<VkExtensionProperties> available (count);
      if (vkEnumerateDeviceExtensionProperties (
            physical, nullptr, &count, available.data ()) != VK_SUCCESS)
        return false;
      for (const char* name : needed)
        if (std::ranges::none_of (available, [&] (const auto& e) {
              return std::strcmp (e.extensionName, name) == 0;
            }))
          return false;

      VkPhysicalDeviceFeatures2 supported {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2
      };
      supported.pNext = &queries;
      queries.pNext = &structures;
      vkGetPhysicalDeviceFeatures2 (physical, &supported);
      if (!queries.rayQuery || !structures.accelerationStructure)
        return false;

      VkPhysicalDeviceAccelerationStructurePropertiesKHR limits {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR
      };
      VkPhysicalDeviceProperties2 properties {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2
      };
      properties.pNext = &limits;
      vkGetPhysicalDeviceProperties2 (physical, &properties);
      // Software drivers can expose the extension too. Keep them on the
      // ordinary portable renderer instead of doing extra CPU traversal.
      if (properties.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ||
          !limits.maxGeometryCount || !limits.maxInstanceCount ||
          limits.maxPrimitiveCount < max_ray_triangles)
        return false;
      scratch_alignment = limits.minAccelerationStructureScratchOffsetAlignment;
      if (!std::has_single_bit (scratch_alignment))
        return false;

      // The driver may also support host commands, capture/replay and
      // indirect builds. None of those optional bits are needed.
      structures = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR
      };
      structures.accelerationStructure = VK_TRUE;
      structures.pNext = want.pNext;
      want.pNext = &queries;
      extensions.insert (
        extensions.end (), std::begin (needed), std::end (needed));
      return true;
    }
  };

  // Owned by one frame slot. A single addressable allocation backs the two
  // structures and a shared, aligned scratch range. The ranges never overlap.
  struct RayScene {
    VkAccelerationStructureKHR bottom = VK_NULL_HANDLE;
    VkAccelerationStructureKHR top = VK_NULL_HANDLE;
    VkDeviceSize bottom_size = 0;
    VkDeviceSize top_size = 0;
    VkDeviceSize scratch_size = 0;
    VkDeviceAddress scratch = 0;
    VkDeviceAddress instance = 0;
  };

  class RayQueries {
  public:
    bool enabled () const {
      return m_enabled;
    }

    void disable () {
      m_enabled = false;
    }

    void initialize (VkDevice device,
                     PFN_vkCmdPushDescriptorSetKHR push,
                     std::uint32_t alignment) {
      m_device = device;
      m_push = push;
      m_alignment = alignment;
      auto load = [&] (auto& fn, const char* name) {
        fn = reinterpret_cast<std::remove_reference_t<decltype (fn)>> (
          vkGetDeviceProcAddr (device, name));
        return fn != nullptr;
      };
      m_enabled =
        load (m_measure, "vkGetAccelerationStructureBuildSizesKHR") &&
        load (m_create, "vkCreateAccelerationStructureKHR") &&
        load (m_destroy, "vkDestroyAccelerationStructureKHR") &&
        load (m_address, "vkGetAccelerationStructureDeviceAddressKHR") &&
        load (m_build, "vkCmdBuildAccelerationStructuresKHR");
    }

    // Called after the device timeline has retired the frame slot.
    void release (RayScene& scene) {
      if (scene.top)
        m_destroy (m_device, scene.top, nullptr);
      if (scene.bottom)
        m_destroy (m_device, scene.bottom, nullptr);
      scene = {};
    }

    void shutdown () {
      if (m_pipeline)
        vkDestroyPipeline (m_device, m_pipeline, nullptr);
      if (m_layout)
        vkDestroyPipelineLayout (m_device, m_layout, nullptr);
      if (m_set)
        vkDestroyDescriptorSetLayout (m_device, m_set, nullptr);
    }

    // The device supplies its own buffer allocator and synchronization2
    // barriers. No secondary queue, immediate submit or host wait.
    bool record (VkCommandBuffer cb,
                 RayScene& scene,
                 Arena& arena,
                 VkBuffer upload,
                 VkBuffer rays,
                 VkBuffer hits,
                 const RayQueryDesc& batch,
                 auto allocate,
                 auto barrier) {
      if (!m_pipeline && !create_pipeline ())
        return false;
      auto instance =
        arena.allocate (sizeof (VkAccelerationStructureInstanceKHR), 16);
      const auto base = buffer_address (upload);
      Build bottom, top;
      bottom.geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
      bottom.geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
      auto& vertices = bottom.geometry.geometry.triangles;
      vertices.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
      vertices.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
      vertices.vertexData.deviceAddress =
        base + (batch.positions.gpu_address - arena.gpu_address);
      vertices.vertexStride = 3 * sizeof (float);
      vertices.maxVertex = 3 * batch.triangle_count - 1;
      vertices.indexType = VK_INDEX_TYPE_NONE_KHR;
      measure (bottom,
               VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
               batch.triangle_count);

      top.geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
      auto& instances = top.geometry.geometry.instances;
      instances.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
      instances.data.deviceAddress =
        base + (instance.gpu_address - arena.gpu_address);
      measure (top, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, 1);

      const auto scratch =
        std::max (bottom.size.buildScratchSize, top.size.buildScratchSize);
      if (!reserve (scene,
                    bottom.size.accelerationStructureSize,
                    top.size.accelerationStructureSize,
                    scratch,
                    allocate))
        return false;
      VkAccelerationStructureInstanceKHR identity {};
      for (int i = 0; i < 3; ++i)
        identity.transform.matrix[i][i] = 1;
      identity.mask = 0xff;
      identity.flags =
        VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
      identity.accelerationStructureReference = scene.instance;
      std::memcpy (instance.data, &identity, sizeof identity);

      // Bottom -> top orders both the instance read and scratch reuse.
      // Top -> compute makes the result visible to the inline queries.
      barrier ();
      build (cb, bottom, scene.bottom, scene.scratch);
      barrier ();
      build (cb, top, scene.top, scene.scratch);
      barrier ();
      dispatch (cb, scene.top, rays, hits, batch.ray_count);
      return true;
    }

  private:
    struct Build {
      VkAccelerationStructureGeometryKHR geometry {
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR
      };
      VkAccelerationStructureBuildGeometryInfoKHR info {
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR
      };
      VkAccelerationStructureBuildSizesInfoKHR size {
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR
      };
      VkAccelerationStructureBuildRangeInfoKHR range {};
    };

    void measure (Build& plan,
                  VkAccelerationStructureTypeKHR type,
                  std::uint32_t count) {
      plan.info.type = type;
      plan.info.flags =
        VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
      plan.info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
      plan.info.geometryCount = 1;
      plan.info.pGeometries = &plan.geometry;
      plan.range.primitiveCount = count;
      m_measure (m_device,
                 VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                 &plan.info,
                 &count,
                 &plan.size);
    }

    void build (VkCommandBuffer cb,
                Build& plan,
                VkAccelerationStructureKHR destination,
                VkDeviceAddress scratch) {
      plan.info.dstAccelerationStructure = destination;
      plan.info.scratchData.deviceAddress = scratch;
      const auto* range = &plan.range;
      m_build (cb, 1, &plan.info, &range);
    }

    VkDeviceAddress buffer_address (VkBuffer buffer) const {
      VkBufferDeviceAddressInfo info {
        VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO
      };
      info.buffer = buffer;
      return vkGetBufferDeviceAddress (m_device, &info);
    }

    bool reserve (RayScene& scene,
                  VkDeviceSize bottom,
                  VkDeviceSize top,
                  VkDeviceSize scratch,
                  auto allocate) {
      if (scene.bottom_size >= bottom && scene.top_size >= top &&
          scene.scratch_size >= scratch)
        return true;
      // vkCreateAccelerationStructureKHR offsets are multiples of 256.
      // Scratch must be aligned by absolute address, not just by offset.
      bottom = std::bit_ceil (
        std::max<VkDeviceSize> ({ 256, bottom, scene.bottom_size }));
      top =
        std::bit_ceil (std::max<VkDeviceSize> ({ 256, top, scene.top_size }));
      scratch = std::bit_ceil (std::max (scratch, scene.scratch_size));
      release (scene);
      const auto buffer = allocate (bottom + top + scratch + m_alignment - 1);
      VkAccelerationStructureCreateInfoKHR info {
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR
      };
      info.buffer = buffer;
      info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
      info.size = bottom;
      VkAccelerationStructureKHR created;
      if (m_create (m_device, &info, nullptr, &created) != VK_SUCCESS)
        return false;
      scene.bottom = created;
      info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
      info.offset = bottom;
      info.size = top;
      if (m_create (m_device, &info, nullptr, &created) != VK_SUCCESS)
        return false;
      scene.top = created;
      VkAccelerationStructureDeviceAddressInfoKHR address {
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR
      };
      address.accelerationStructure = scene.bottom;
      scene.instance = m_address (m_device, &address);
      const VkDeviceAddress mask = m_alignment - 1;
      scene.scratch = (buffer_address (buffer) + bottom + top + mask) & ~mask;
      scene.bottom_size = bottom;
      scene.top_size = top;
      scene.scratch_size = scratch;
      return true;
    }

    bool create_pipeline () {
      VkDescriptorSetLayoutBinding bindings[3] {};
      for (std::uint32_t i = 0; i < 3; ++i) {
        bindings[i].binding = i;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        bindings[i].descriptorType =
          i == 0 ? VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR
                 : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      }
      VkDescriptorSetLayoutCreateInfo set {
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO
      };
      set.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
      set.bindingCount = 3;
      set.pBindings = bindings;
      VkDescriptorSetLayout created_set;
      if (vkCreateDescriptorSetLayout (m_device, &set, nullptr, &created_set) !=
          VK_SUCCESS)
        return false;
      m_set = created_set;
      VkPipelineLayoutCreateInfo layout {
        VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO
      };
      layout.setLayoutCount = 1;
      layout.pSetLayouts = &m_set;
      VkPipelineLayout created_layout;
      if (vkCreatePipelineLayout (
            m_device, &layout, nullptr, &created_layout) != VK_SUCCESS)
        return false;
      m_layout = created_layout;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
      alignas (4) static const unsigned char code[] = {
#embed "nhal_closest_hit.spv"
      };
#pragma clang diagnostic pop
      static_assert (sizeof code % 4 == 0);
      VkShaderModuleCreateInfo shader {
        VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO
      };
      shader.codeSize = sizeof code;
      shader.pCode = reinterpret_cast<const std::uint32_t*> (code);
      VkComputePipelineCreateInfo pipeline {
        VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO
      };
      pipeline.layout = m_layout;
      pipeline.stage.sType =
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
      pipeline.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
      pipeline.stage.pName = "main";
      if (vkCreateShaderModule (
            m_device, &shader, nullptr, &pipeline.stage.module) != VK_SUCCESS)
        return false;
      const auto result = vkCreateComputePipelines (
        m_device, VK_NULL_HANDLE, 1, &pipeline, nullptr, &m_pipeline);
      vkDestroyShaderModule (m_device, pipeline.stage.module, nullptr);
      return result == VK_SUCCESS;
    }

    void dispatch (VkCommandBuffer cb,
                   VkAccelerationStructureKHR top,
                   VkBuffer rays,
                   VkBuffer hits,
                   std::uint32_t count) {
      VkWriteDescriptorSetAccelerationStructureKHR geometry {
        VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR
      };
      geometry.accelerationStructureCount = 1;
      geometry.pAccelerationStructures = &top;
      const VkDescriptorBufferInfo buffers[] {
        { rays, 0, count * 8 * sizeof (float) },
        { hits, 0, count * 4 * sizeof (float) }
      };
      VkWriteDescriptorSet writes[3] {};
      for (std::uint32_t i = 0; i < 3; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType =
          i == 0 ? VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR
                 : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        if (i == 0)
          writes[i].pNext = &geometry;
        else
          writes[i].pBufferInfo = &buffers[i - 1];
      }
      vkCmdBindPipeline (cb, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipeline);
      m_push (cb, VK_PIPELINE_BIND_POINT_COMPUTE, m_layout, 0, 3, writes);
      vkCmdDispatch (cb, (count + 63) / 64, 1, 1);
    }

    VkDevice m_device = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_set = VK_NULL_HANDLE;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
    PFN_vkCmdPushDescriptorSetKHR m_push = nullptr;
    PFN_vkGetAccelerationStructureBuildSizesKHR m_measure = nullptr;
    PFN_vkCreateAccelerationStructureKHR m_create = nullptr;
    PFN_vkDestroyAccelerationStructureKHR m_destroy = nullptr;
    PFN_vkGetAccelerationStructureDeviceAddressKHR m_address = nullptr;
    PFN_vkCmdBuildAccelerationStructuresKHR m_build = nullptr;
    std::uint32_t m_alignment = 0;
    bool m_enabled = false;
  };
}

#endif
