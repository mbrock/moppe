// NHAL on Metal 4: MTL4 command queues and allocators, one argument table
// per stage holding buffer addresses, texture IDs, and the standard
// samplers, a residency set for everything the device creates, and a shared
// upload arena per frame slot. Apple GPUs share memory with the CPU, so
// buffers and sampled textures are shared storage and written in place.
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/QuartzCore.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
#endif

#include <moppe/environment.hh>
#include <moppe/nhal/metal/metal_device.hh>
#if !TARGET_OS_SIMULATOR
#include <moppe/nhal/metal/ray_queries.hh>
#include <moppe/nhal/metal/temporal_scaler.hh>
#endif
#include <moppe/nhal/pass_tracker.hh>
#include <moppe/nhal/presentation.hh>
#include <moppe/nhal/shader_edits.hh>
#include <moppe/nhal/table.hh>
#include <moppe/profile.hh>

#include <array>
#include <chrono>
#include <cstdio>
#include <functional>
#include <future>
#include <iostream>
#include <mach/mach.h>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace moppe::nhal {
  namespace {
    constexpr std::uint32_t frames_in_flight = 3;
    constexpr NSUInteger max_buffers = 16;
    // Sampled textures at 0-15, storage textures at 16-31.
    constexpr NSUInteger max_textures = 32;
    constexpr NSUInteger storage_texture_base = 16;
    constexpr NSUInteger max_samplers = 4;
    constexpr NSUInteger max_timed_passes = 64;
    constexpr NSUInteger max_timestamps = 2 * max_timed_passes;

    constexpr MTLStages render_stages = MTLStageVertex | MTLStageFragment;
    constexpr MTLStages all_stages =
      render_stages | MTLStageDispatch | MTLStageBlit;

    constexpr MTLStages to_metal_stages (QueueStageMask mask) {
      MTLStages stages = 0;
      if (mask & queue_render)
        stages |= render_stages;
      if (mask & queue_compute)
        stages |= MTLStageDispatch;
      if (mask & queue_blit)
        stages |= MTLStageBlit;
      return stages;
    }

    std::string describe (NSError* error) {
      const char* message =
        error ? error.localizedDescription.UTF8String : nullptr;
      return message ? message : "unknown error";
    }

    MTLPixelFormat pixel_format (Format format) {
      switch (format) {
      case Format::undefined:
        return MTLPixelFormatInvalid;
      case Format::rgba8_unorm:
        return MTLPixelFormatRGBA8Unorm;
      case Format::rgba8_unorm_srgb:
        return MTLPixelFormatRGBA8Unorm_sRGB;
      case Format::bgra8_unorm:
        return MTLPixelFormatBGRA8Unorm;
      case Format::bgra8_unorm_srgb:
        return MTLPixelFormatBGRA8Unorm_sRGB;
      case Format::rgb10a2_unorm:
        return MTLPixelFormatRGB10A2Unorm;
      case Format::rgba16_float:
        return MTLPixelFormatRGBA16Float;
      case Format::rg16_float:
        return MTLPixelFormatRG16Float;
      case Format::rg16_snorm:
        return MTLPixelFormatRG16Snorm;
      case Format::r16_float:
        return MTLPixelFormatR16Float;
      case Format::r8_unorm:
        return MTLPixelFormatR8Unorm;
      case Format::r32_float:
        return MTLPixelFormatR32Float;
      case Format::rg32_float:
        return MTLPixelFormatRG32Float;
      case Format::rgba32_float:
        return MTLPixelFormatRGBA32Float;
      case Format::r32_uint:
        return MTLPixelFormatR32Uint;
      case Format::d32_float:
        return MTLPixelFormatDepth32Float;
      }
      return MTLPixelFormatInvalid;
    }

    MTLCompareFunction compare_function (CompareOp op) {
      switch (op) {
      case CompareOp::never:
        return MTLCompareFunctionNever;
      case CompareOp::less:
        return MTLCompareFunctionLess;
      case CompareOp::equal:
        return MTLCompareFunctionEqual;
      case CompareOp::less_equal:
        return MTLCompareFunctionLessEqual;
      case CompareOp::greater:
        return MTLCompareFunctionGreater;
      case CompareOp::not_equal:
        return MTLCompareFunctionNotEqual;
      case CompareOp::greater_equal:
        return MTLCompareFunctionGreaterEqual;
      case CompareOp::always:
        return MTLCompareFunctionAlways;
      }
      return MTLCompareFunctionAlways;
    }

    MTLLoadAction load_action (Load load) {
      switch (load) {
      case Load::load:
        return MTLLoadActionLoad;
      case Load::clear:
        return MTLLoadActionClear;
      case Load::discard:
        return MTLLoadActionDontCare;
      }
      return MTLLoadActionDontCare;
    }

    struct MetalBuffer {
      id<MTLBuffer> buffer = nil;
    };

    struct MetalTexture {
      id<MTLTexture> texture = nil;
      TextureDesc desc {};
    };

    struct MetalPipeline {
      id<MTLRenderPipelineState> state = nil;
      id<MTLComputePipelineState> compute = nil;
      MTLSize threads = MTLSizeMake (1, 1, 1);
      id<MTLDepthStencilState> depth = nil;
      MTLCullMode cull = MTLCullModeNone;
      MTLWinding winding = MTLWindingCounterClockwise;
      MTLPrimitiveType primitive = MTLPrimitiveTypeTriangle;
      float depth_bias = 0, slope_scaled_depth_bias = 0;
      using Recipe = std::variant<RenderPipelineDesc, ComputePipelineDesc>;
      std::shared_ptr<const Recipe> recipe;
      std::uint64_t revision = 0;
    };

    // Optional trace for tools/metal-scene. The GPU feedback callback can
    // outlive the device. Retain just this bounded history and leave all
    // I/O to the host, alongside the presentation report for the same frame.
    struct FrameCosts {
      struct Sample {
        std::uint64_t serial = 0;
        double begin = 0, request = 0, acquired = 0, commit = 0;
        double start = 0, end = 0;
      };

      Sample recording; // host only

      void submitted (std::uint64_t serial) {
        const std::lock_guard lock (m_mutex);
        recording.serial = serial;
        recording.commit = steady_seconds ();
        m_history[serial % m_history.size ()] = recording;
      }

      void completed (std::uint64_t serial, double start, double end) {
        if (!(start > 0 && end > start))
          return;
        const double offset = steady_seconds () - CACurrentMediaTime ();
        const std::lock_guard lock (m_mutex);
        Sample& s = m_history[serial % m_history.size ()];
        if (s.serial == serial) {
          s.start = start + offset;
          s.end = end + offset;
        }
      }

      void report (std::uint64_t serial) {
        Sample s;
        {
          const std::lock_guard lock (m_mutex);
          s = m_history[serial % m_history.size ()];
        }
        if (s.serial != serial || !s.start)
          return;
        std::fprintf (stderr,
                      "moppe: Metal work %llu %.0f %.0f %.0f "
                      "%.0f %.0f %.0f us\n",
                      serial,
                      s.begin * 1e6,
                      s.request * 1e6,
                      s.acquired * 1e6,
                      s.commit * 1e6,
                      s.start * 1e6,
                      s.end * 1e6);
      }

    private:
      std::mutex m_mutex;
      std::array<Sample, 32> m_history {};
    };

    class MetalDevice final : public Device {
    public:
      MetalDevice (CAMetalLayer* layer, Format surface_format)
          : m_layer (layer), m_surface_format (surface_format) {
        // Headless terrain generation doesn't run world or demo shaders.
        if (layer && m_edits_path && *m_edits_path) {
          do {
            m_edits = m_edits.read (m_edits_path, 0);
          } while (!m_edits.revision);
          m_last_edit = m_edits.revision;
          installed_revision = m_last_edit;
          rejected_revision = 0;
        }
        m_device = (layer && layer.device) ? layer.device
                                           : MTLCreateSystemDefaultDevice ();
        if (!m_device)
          throw std::runtime_error ("NHAL: no Metal device");
        m_queue = [m_device newMTL4CommandQueue];
        if (!m_queue)
          throw std::runtime_error ("NHAL: Metal 4 is unavailable");
        m_event = [m_device newSharedEvent];
        if (!m_event)
          throw std::runtime_error ("NHAL: could not create Metal event");
        m_event.signaledValue = 0;

        NSError* error = nil;
        MTLResidencySetDescriptor* residency =
          [[MTLResidencySetDescriptor alloc] init];
        residency.initialCapacity = 256;
        residency.label = @"NHAL resources";
        m_residency = [m_device newResidencySetWithDescriptor:residency
                                                        error:&error];
        if (!m_residency)
          throw std::runtime_error ("NHAL: residency set: " + describe (error));
        [m_queue addResidencySet:m_residency];

        if (layer) {
          const char* costs = environment ("MOPPE_METAL_FRAME_COSTS");
          if (costs && std::string_view (costs) == "1")
            m_costs = std::make_shared<FrameCosts> ();
          layer.device = m_device;
          layer.pixelFormat = pixel_format (surface_format);
          // Captures copy the drawable, so it cannot be framebuffer-only.
          layer.framebufferOnly = NO;
          if (surface_format == Format::rgba16_float) {
            CGColorSpaceRef linear =
              CGColorSpaceCreateWithName (kCGColorSpaceExtendedLinearSRGB);
            layer.colorspace = linear;
            CGColorSpaceRelease (linear);
#if !TARGET_OS_IPHONE
            layer.wantsExtendedDynamicRangeContent = YES;
#endif
          }
          [m_queue addResidencySet:layer.residencySet];
        }

        // Even the first trailhead frame on low can exceed 16 MiB.
        // Film shots can bring several full-detail walkers into one frame.
        const auto arena_capacity = (environment ("MOPPE_VIDEO") ? 96u : 32u)
                                    << 20;
        for (std::uint32_t i = 0; i < frames_in_flight; ++i) {
          m_allocators[i] = [m_device newCommandAllocator];
          m_arena_buffers[i] =
            [m_device newBufferWithLength:arena_capacity
                                  options:MTLResourceStorageModeShared];
          if (!m_allocators[i] || !m_arena_buffers[i])
            throw std::runtime_error (
              "NHAL: could not allocate Metal frame resources");
          m_arena_buffers[i].label =
            [NSString stringWithFormat:@"NHAL frame arena %u", i];
          [m_residency addAllocation:m_arena_buffers[i]];
        }
        m_residency_dirty = true;

        MTL4ArgumentTableDescriptor* table =
          [[MTL4ArgumentTableDescriptor alloc] init];
        table.maxBufferBindCount = max_buffers;
        table.maxTextureBindCount = max_textures;
        table.maxSamplerStateBindCount = max_samplers;
        table.initializeBindings = YES;
        table.label = @"NHAL vertex bindings";
        m_vertex_table = [m_device newArgumentTableWithDescriptor:table
                                                            error:&error];
        table.label = @"NHAL fragment bindings";
        m_fragment_table = [m_device newArgumentTableWithDescriptor:table
                                                              error:&error];
        table.label = @"NHAL compute bindings";
        m_compute_table = [m_device newArgumentTableWithDescriptor:table
                                                             error:&error];
        if (!m_vertex_table || !m_fragment_table || !m_compute_table)
          throw std::runtime_error ("NHAL: argument table: " +
                                    describe (error));
        make_samplers ();

        m_ticks_per_ms = [m_device queryTimestampFrequency] / 1000.0;
        MTL4CounterHeapDescriptor* counters =
          [[MTL4CounterHeapDescriptor alloc] init];
        counters.type = MTL4CounterHeapTypeTimestamp;
        counters.count = max_timestamps;
        for (std::uint32_t i = 0; i < frames_in_flight; ++i)
          m_timing[i].heap = [m_device newCounterHeapWithDescriptor:counters
                                                              error:&error];

        m_backbuffer = m_textures.insert<Texture> (MetalTexture {});
        if (m_layer)
          init_temporal_scaler ();
      }

      ~MetalDevice () override {
        try {
          wait_idle ();
        } catch (const std::exception& e) {
          std::cerr << "NHAL: Metal shutdown: " << e.what () << "\n";
        } catch (...) {}
#if !TARGET_OS_SIMULATOR
        if (@available (macOS 26.0, iOS 26.0, tvOS 27.2, *)) {
          m_temporal_scaler.colorTexture = nil;
          m_temporal_scaler.depthTexture = nil;
          m_temporal_scaler.motionTexture = nil;
          m_temporal_scaler.exposureTexture = nil;
          m_temporal_scaler.outputTexture = nil;
          m_temporal_scaler.fence = nil;
          m_temporal_scaler = nil;
        }
#endif
      }

      DeviceInfo info () const override {
        return { "Metal 4",
                 m_device.name.UTF8String,
                 frames_in_flight,
                 true,
                 m_device.maxBufferLength };
      }

#if !TARGET_OS_SIMULATOR
      bool supports_ray_query () const override {
        return m_ray_queries.supported (m_device);
      }

      bool trace_rays (const RayQueryDesc& batch) override {
        if (!supports_ray_query () || !m_commands || m_compute || m_encoder ||
            m_ray_serial == m_serial || !batch.rays || !batch.hits ||
            batch.rays == batch.hits)
          return false;
        auto rays = m_buffers[batch.rays].buffer;
        auto hits = m_buffers[batch.hits].buffer;
        if (!valid_ray_query (batch, m_arena, rays.length, hits.length) ||
            !m_ray_queries.initialize (m_device, [&] {
              return function (metal::closest_hit_source, "nhal_closest");
            }))
          return false;

        auto desc = metal::RayQueries::geometry (batch);
        auto sizes = [m_device accelerationStructureSizesWithDescriptor:desc];
        auto& slot = m_ray_scenes[m_slot];
        if (!slot.reserve (m_device, m_residency, m_residency_dirty, sizes))
          return false;

        // The build only reads the CPU upload. The regular compute pass
        // barriers order GPU-produced rays and downstream reads of hits.
        begin_compute_pass ("ray queries");
        m_ray_queries.encode (
          m_compute, slot, desc, rays, hits, batch.ray_count);
        end_compute_pass ();
        m_ray_serial = m_serial;
        return true;
      }
#endif

      Buffer create_buffer (const BufferDesc& desc,
                            std::span<const std::byte> initial) override {
        id<MTLBuffer> buffer =
          [m_device newBufferWithLength:std::max<std::uint64_t> (desc.size, 16)
                                options:MTLResourceStorageModeShared];
        if (!buffer)
          throw std::runtime_error ("NHAL: could not allocate a buffer");
        if (desc.label)
          buffer.label = @(desc.label);
        if (!initial.empty ())
          std::memcpy (buffer.contents,
                       initial.data (),
                       std::min<std::size_t> (initial.size (), desc.size));
        make_resident (buffer);
        return m_buffers.insert<Buffer> (MetalBuffer { buffer });
      }

      void* contents (Buffer buffer) override {
        return m_buffers[buffer].buffer.contents;
      }

      void read_buffer (Buffer source,
                        std::uint64_t offset,
                        std::span<std::byte> destination) override {
        wait_idle ();
        if (destination.empty ())
          return;
        id<MTLBuffer> buf = m_buffers[source].buffer;
        if (offset > buf.length || destination.size () > buf.length - offset)
          throw std::out_of_range ("NHAL: read_buffer out of bounds");
        const auto* bytes = static_cast<const std::byte*> (buf.contents);
        std::memcpy (destination.data (), bytes + offset, destination.size ());
      }

      Texture create_texture (const TextureDesc& desc) override {
        MTLTextureDescriptor* td = [[MTLTextureDescriptor alloc] init];
        td.textureType =
          desc.samples > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
        td.pixelFormat = pixel_format (desc.format);
        td.width = desc.width;
        td.height = desc.height;
        td.sampleCount = desc.samples;
        td.mipmapLevelCount = desc.mip_levels;
        td.usage = MTLTextureUsageUnknown;
        if (desc.usage & usage_sampled)
          td.usage |= MTLTextureUsageShaderRead;
        if (desc.usage & (usage_render_target | usage_depth))
          td.usage |= MTLTextureUsageRenderTarget;
        if (desc.usage & usage_storage)
          td.usage |= MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        // Sampled-only textures are written in place by the CPU.
        td.storageMode = desc.usage == usage_sampled ? MTLStorageModeShared
                                                     : MTLStorageModePrivate;
        id<MTLTexture> texture = [m_device newTextureWithDescriptor:td];
        if (!texture)
          throw std::runtime_error ("NHAL: could not create a texture");
        if (desc.label)
          texture.label = @(desc.label);
        make_resident (texture);
        return m_textures.insert<Texture> (MetalTexture { texture, desc });
      }

      // Sampled-only textures are shared memory: the write lands at once,
      // so a texture must not be rewritten while a frame still reads it.
      void write_texture (Texture handle,
                          std::span<const std::byte> pixels,
                          std::uint32_t row_bytes,
                          std::uint32_t level) override {
        MetalTexture& t = m_textures[handle];
        if (level >= t.desc.mip_levels)
          throw std::out_of_range ("NHAL: texture mip level out of range");
        const auto width = std::max (1u, t.desc.width >> level);
        const auto height = std::max (1u, t.desc.height >> level);
        if (t.texture.storageMode != MTLStorageModeShared)
          throw std::invalid_argument (
            "NHAL: only sampled-only textures can be written");
        const std::uint32_t min_row = width * bytes_per_pixel (t.desc.format);
        if (!row_bytes)
          row_bytes = min_row;
        const std::size_t needed =
          std::size_t (row_bytes) * (height - 1) + min_row;
        if (row_bytes < min_row || pixels.size () < needed)
          throw std::invalid_argument (
            "NHAL: texture upload span smaller than region");
        [t.texture replaceRegion:MTLRegionMake2D (0, 0, width, height)
                     mipmapLevel:level
                       withBytes:pixels.data ()
                     bytesPerRow:row_bytes];
      }

      Pipeline
      create_render_pipeline (const RenderPipelineDesc& desc) override {
        return m_pipelines.insert<Pipeline> (compile (desc, m_edits));
      }

      MetalPipeline compile (RenderPipelineDesc desc,
                             const ShaderEdits<std::string>& edits) {
        const Program& program = *desc.program;
        MetalPipeline pipeline;
        if (edits.revision && edits.programs.contains (program.name)) {
          const auto& edit = *edits.programs.at (program.name);
          edit.vertex.check (desc.vertex);
          edit.fragment.check (desc.fragment);
          // The host retains the sources and Program, but not the label.
          desc.label = nullptr;
          pipeline.recipe = std::make_shared<MetalPipeline::Recipe> (desc);
          pipeline.revision = edits.revision;
          desc.vertex = edit.vertex.code ();
          desc.fragment = edit.fragment.code ();
        }
        MTLRenderPipelineDescriptor* d =
          [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = function (desc.vertex.msl, program.vertex_entry);
        if (program.fragment_entry)
          d.fragmentFunction =
            function (desc.fragment.msl, program.fragment_entry);
        d.rasterSampleCount = desc.samples;
        d.label = @(desc.label ? desc.label : program.name);
        for (std::uint32_t i = 0; i < desc.color_count; ++i) {
          auto* color = d.colorAttachments[i];
          color.pixelFormat = pixel_format (desc.color_formats[i]);
          if (desc.preserve_color[i])
            color.writeMask = MTLColorWriteMaskNone;
          if (desc.blend[i] == Blend::none)
            continue;
          color.blendingEnabled = YES;
          const bool additive = desc.blend[i] == Blend::additive;
          color.sourceRGBBlendFactor = desc.blend[i] == Blend::premultiplied
                                         ? MTLBlendFactorOne
                                         : MTLBlendFactorSourceAlpha;
          color.destinationRGBBlendFactor =
            additive ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
          color.sourceAlphaBlendFactor = MTLBlendFactorOne;
          color.destinationAlphaBlendFactor =
            additive ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
        }
        d.depthAttachmentPixelFormat = pixel_format (desc.depth_format);
        if (desc.topology == Topology::line_list)
          d.inputPrimitiveTopology = MTLPrimitiveTopologyClassLine;

        NSError* error = nil;
        pipeline.state = [m_device newRenderPipelineStateWithDescriptor:d
                                                                  error:&error];
        if (!pipeline.state)
          throw std::runtime_error (std::string ("NHAL: pipeline ") +
                                    program.name + ": " + describe (error));

        MTLDepthStencilDescriptor* depth =
          [[MTLDepthStencilDescriptor alloc] init];
        const bool has_depth = desc.depth_format != Format::undefined;
        depth.depthCompareFunction = has_depth
                                       ? compare_function (desc.depth_compare)
                                       : MTLCompareFunctionAlways;
        depth.depthWriteEnabled = has_depth && desc.depth_write;
        pipeline.depth = [m_device newDepthStencilStateWithDescriptor:depth];

        pipeline.cull = desc.cull == Cull::back    ? MTLCullModeBack
                        : desc.cull == Cull::front ? MTLCullModeFront
                                                   : MTLCullModeNone;
        pipeline.depth_bias = desc.depth_bias;
        pipeline.slope_scaled_depth_bias = desc.slope_scaled_depth_bias;
        pipeline.winding = desc.front_counter_clockwise
                             ? MTLWindingCounterClockwise
                             : MTLWindingClockwise;
        pipeline.primitive = desc.topology == Topology::triangle_strip
                               ? MTLPrimitiveTypeTriangleStrip
                             : desc.topology == Topology::line_list
                               ? MTLPrimitiveTypeLine
                               : MTLPrimitiveTypeTriangle;
        return pipeline;
      }

      Pipeline
      create_compute_pipeline (const ComputePipelineDesc& desc) override {
        return m_pipelines.insert<Pipeline> (compile (desc, m_edits));
      }

      MetalPipeline compile (ComputePipelineDesc desc,
                             const ShaderEdits<std::string>& edits) {
        @autoreleasepool {
          const Program& program = *desc.program;
          NSError* error = nil;
          MetalPipeline pipeline;
          if (edits.revision && edits.programs.contains (program.name)) {
            const auto& edit = *edits.programs.at (program.name);
            edit.compute.check (desc.compute);
            desc.label = nullptr;
            pipeline.recipe = std::make_shared<MetalPipeline::Recipe> (desc);
            pipeline.revision = edits.revision;
            desc.compute = edit.compute.code ();
          }
          pipeline.compute = [m_device
            newComputePipelineStateWithFunction:function (desc.compute.msl,
                                                          program.compute_entry,
                                                          program.precise_math)
                                          error:&error];
          if (!pipeline.compute)
            throw std::runtime_error (std::string ("NHAL: compute pipeline ") +
                                      program.name + ": " + describe (error));
          pipeline.threads =
            MTLSizeMake (std::max (1u, program.workgroup_size[0]),
                         std::max (1u, program.workgroup_size[1]),
                         std::max (1u, program.workgroup_size[2]));
          return pipeline;
        }
      }

      std::uint64_t pipeline_revision (Pipeline handle) override {
        return m_pipelines[handle].revision;
      }

      void reload_shaders () {
        std::vector<std::pair<MetalPipeline*, MetalPipeline>> pending;
        decltype (m_edits) next;
        try {
          next = m_edits.read (m_edits_path, m_last_edit);
          if (!next.revision)
            return;
          m_last_edit = next.revision;
          m_edits.validate (next);
          m_pipelines.each ([&] (MetalPipeline& row) {
            if (!row.recipe)
              return;
            std::visit (
              [&] (const auto& desc) {
                const auto name = desc.program->name;
                if (next.programs.at (name) != m_edits.programs.at (name))
                  pending.emplace_back (&row, compile (desc, next));
              },
              *row.recipe);
          });
        } catch (const std::exception& e) {
          std::cerr << "NHAL: shader edit rejected: " << e.what () << '\n';
          rejected_revision = m_last_edit;
          return;
        }
        // Keep every old variant alive until its last submission completes.
        for (auto& [row, replacement] : pending)
          retire (std::exchange (*row, std::move (replacement)));
        m_edits = std::move (next);
        installed_revision = m_edits.revision;
        std::cerr << "NHAL: shader revision " << m_edits.revision << ", "
                  << pending.size () << " pipelines replaced\n";
      }

      void destroy (Buffer buffer) override {
        if (id<MTLBuffer> b = m_buffers.take (buffer).buffer)
          m_retired_allocations.retire (m_serial, b);
      }

      void destroy (Texture texture) override {
        if (id<MTLTexture> t = m_textures.take (texture).texture)
          m_retired_allocations.retire (m_serial, t);
      }

      void destroy (Pipeline pipeline) override {
        retire (m_pipelines.take (pipeline));
      }

      void retire (const MetalPipeline& p) {
        if (p.state)
          m_retired_objects.retire (m_serial, p.state);
        if (p.depth)
          m_retired_objects.retire (m_serial, p.depth);
        if (p.compute)
          m_retired_objects.retire (m_serial, p.compute);
      }

      void flush_resources () override {
        commit_residency ();
      }

      Format surface_format () const override {
        return m_surface_format;
      }
#if TARGET_OS_OSX
      float surface_headroom () const override {
        // SDL presents on the main thread. Follow the backing view across
        // screens and sample the current limit as brightness changes.
        if (m_surface_format != Format::rgba16_float ||
            ![NSThread isMainThread])
          return 1.f;
        id view = m_layer.delegate;
        if (![view isKindOfClass:[NSView class]])
          return 1.f;
        NSScreen* screen = ((NSView*)view).window.screen;
        return std::max (
          1.f,
          static_cast<float> (
            screen.maximumExtendedDynamicRangeColorComponentValue));
      }
#endif
      std::uint32_t surface_width () const override {
        return m_layer ? static_cast<std::uint32_t> (m_layer.drawableSize.width)
                       : 0;
      }
      std::uint32_t surface_height () const override {
        return m_layer
                 ? static_cast<std::uint32_t> (m_layer.drawableSize.height)
                 : 0;
      }
      void resize_surface (std::uint32_t width, std::uint32_t height) override {
        if (m_layer && width > 0 && height > 0)
          m_layer.drawableSize = CGSizeMake (width, height);
      }

      std::optional<FrameProgress> frame_progress () const override {
        const auto next = m_submitted + 1;
        return FrameProgress {
          m_submitted,
          m_event.signaledValue,
          static_cast<std::uint32_t> (m_submitted % frames_in_flight),
          next > frames_in_flight ? next - frames_in_flight : 0
        };
      }

      bool wait_for_frame (std::uint64_t serial,
                           std::chrono::milliseconds timeout) const override {
        return serial <= m_event.signaledValue ||
               (timeout.count () > 0 &&
                [m_event waitUntilSignaledValue:serial
                                      timeoutMS:timeout.count ()]);
      }

      bool begin_frame () override {
        if (m_edits.revision)
          reload_shaders ();
        if (m_costs)
          m_costs->recording.begin = steady_seconds ();
        const std::uint64_t next = m_serial + 1;
        const uint64_t timeout_ms = m_layer ? 2000 : 60000;
        if (next > frames_in_flight) {
          MOPPE_PROFILE_ZONE ("metal.wait_for_frame");
          if (![m_event waitUntilSignaledValue:next - frames_in_flight
                                     timeoutMS:timeout_ms])
            throw std::runtime_error ("NHAL: timed out waiting for a frame");
        }
        collect ();

        if (m_layer) {
          MOPPE_PROFILE_ZONE ("metal.acquire_drawable");
          if (m_costs)
            m_costs->recording.request = steady_seconds ();
          m_drawable = m_offered ? m_offered : [m_layer nextDrawable];
          if (m_costs)
            m_costs->recording.acquired = steady_seconds ();
          m_offered = nil;
          if (!m_drawable)
            return false;
          m_textures[m_backbuffer].texture = m_drawable.texture;
          m_textures[m_backbuffer].desc = {
            static_cast<std::uint32_t> (m_drawable.texture.width),
            static_cast<std::uint32_t> (m_drawable.texture.height),
            m_surface_format,
            usage_render_target,
            1,
            "backbuffer"
          };
        }

        m_serial = next;
        // The drawable changes behind the backbuffer handle each frame.
        m_bound_textures.fill (Texture {});
        m_bound_addresses.fill (0);
        m_fx_fence_signaled = false;
        m_fx_encoded_this_frame = false;
        m_fx_wait_render = false;
        m_fx_wait_compute = false;
        m_fx_wait_copy = false;
        m_hazards.reset ();
        m_entry_render = queue_all;
        m_entry_compute = queue_all;
        m_entry_blit = queue_all;
        m_copy_written = {};
        const std::uint32_t slot = (m_serial - 1) % frames_in_flight;
        m_slot = slot;
        m_arena = { static_cast<std::byte*> (m_arena_buffers[slot].contents),
                    m_arena_buffers[slot].gpuAddress,
                    m_arena_buffers[slot].length,
                    0 };
        [m_allocators[slot] reset];
        m_commands = [m_device newCommandBuffer];
        [m_commands beginCommandBufferWithAllocator:m_allocators[slot]];
        FrameTiming& timing = m_timing[slot];
        timing.serial = m_serial;
        timing.count = 0;
        timing.scaler = max_timestamps;
        if (timing.heap)
          [timing.heap invalidateCounterRange:NSMakeRange (0, max_timestamps)];
        return true;
      }

      Texture backbuffer () override {
        return m_backbuffer;
      }

      void offer_drawable (void* drawable) override {
        m_offered = (__bridge id<CAMetalDrawable>)drawable;
      }

      Transient allocate (std::uint64_t size,
                          std::uint64_t alignment) override {
        if (!m_arena.fits (size, alignment))
          throw std::runtime_error ("NHAL: frame arena exhausted");
        return m_arena.allocate (size, alignment);
      }

      void begin_render_pass (const RenderPassDesc& desc) override {
        flush_copies ();
        MTL4RenderPassDescriptor* pass =
          [[MTL4RenderPassDescriptor alloc] init];
        std::uint32_t width = 0, height = 0;
        for (std::uint32_t i = 0; i < desc.color_count; ++i) {
          const ColorAttachment& color = desc.colors[i];
          MetalTexture& t = m_textures[color.texture];
          auto* attachment = pass.colorAttachments[i];
          attachment.texture = t.texture;
          attachment.loadAction = load_action (color.load);
          attachment.clearColor = MTLClearColorMake (
            color.clear[0], color.clear[1], color.clear[2], color.clear[3]);
          if (color.resolve) {
            attachment.resolveTexture = m_textures[color.resolve].texture;
            attachment.storeAction =
              color.store == Store::store
                ? MTLStoreActionStoreAndMultisampleResolve
                : MTLStoreActionMultisampleResolve;
          } else {
            attachment.storeAction = color.store == Store::store
                                       ? MTLStoreActionStore
                                       : MTLStoreActionDontCare;
          }
          width = t.desc.width;
          height = t.desc.height;
        }
        if (desc.depth.texture) {
          MetalTexture& t = m_textures[desc.depth.texture];
          pass.depthAttachment.texture = t.texture;
          pass.depthAttachment.loadAction = load_action (desc.depth.load);
          pass.depthAttachment.storeAction = desc.depth.store == Store::store
                                               ? MTLStoreActionStore
                                               : MTLStoreActionDontCare;
          pass.depthAttachment.clearDepth = desc.depth.clear;
          width = t.desc.width;
          height = t.desc.height;
        }
        begin_pass_timing (desc.label ? desc.label : "render");
        m_encoder = [m_commands renderCommandEncoderWithDescriptor:pass];
        m_bound_pipeline = {};
        if (desc.label)
          m_encoder.label = @(desc.label);
        if (m_fx_wait_render) {
          [m_encoder waitForFence:m_fx_fence beforeEncoderStages:render_stages];
          m_fx_wait_render = false;
        }
        const QueueStageMask wait =
          m_entry_render | m_hazards.plan_render_pass (desc);
        m_entry_render = queue_none;
        if (const MTLStages src = to_metal_stages (wait))
          [m_encoder barrierAfterQueueStages:src
                                beforeStages:render_stages
                           visibilityOptions:MTL4VisibilityOptionDevice];
        m_pass_width = width;
        m_pass_height = height;
        set_viewport (0, 0, float (width), float (height));
      }

      using Device::begin_compute_pass;
      void begin_compute_pass (const ComputePassDesc& desc) override {
        flush_copies ();
        begin_pass_timing (desc.label ? desc.label : "compute");
        m_compute = [m_commands computeCommandEncoder];
        m_bound_pipeline = {};
        if (desc.label)
          m_compute.label = @(desc.label);
        if (m_fx_wait_compute) {
          [m_compute waitForFence:m_fx_fence
              beforeEncoderStages:MTLStageDispatch | MTLStageBlit];
          m_fx_wait_compute = false;
        }
        const QueueStageMask wait =
          m_entry_compute | m_hazards.plan_compute_pass (desc);
        m_entry_compute = queue_none;
        if (const MTLStages src = to_metal_stages (wait))
          [m_compute barrierAfterQueueStages:src
                                beforeStages:MTLStageDispatch | MTLStageBlit
                           visibilityOptions:MTL4VisibilityOptionDevice];
        m_dispatched = false;
        m_compute_independent = desc.independent_dispatches;
      }

      void end_compute_pass () override {
        // Denoising guides may be produced by compute as well as MRTs.
        if (m_fx_fence && !m_fx_encoded_this_frame) {
          [m_compute updateFence:m_fx_fence
              afterEncoderStages:MTLStageDispatch];
          m_fx_fence_signaled = true;
        }
        [m_compute endEncoding];
        m_compute = nil;
        end_pass_timing ();
      }

      void copy_to_buffer (Buffer target,
                           std::uint64_t offset,
                           const Transient& source) override {
        if (source.size == 0)
          return;
        id<MTLBuffer> dst = m_buffers[target].buffer;
        check_copy (dst.length, offset, source);
        if (!m_copy) {
          m_copy = [m_commands computeCommandEncoder];
          m_copy.label = @"buffer copies";
          if (m_fx_wait_copy) {
            [m_copy waitForFence:m_fx_fence beforeEncoderStages:MTLStageBlit];
            m_fx_wait_copy = false;
          }
          const QueueStageMask wait =
            m_entry_blit | m_hazards.plan_copy_to_buffer (target);
          m_entry_blit = queue_none;
          if (const MTLStages src = to_metal_stages (wait))
            [m_copy barrierAfterQueueStages:src
                               beforeStages:MTLStageBlit
                          visibilityOptions:MTL4VisibilityOptionDevice];
          m_copy_written = target;
        } else {
          const QueueStageMask wait = m_hazards.plan_copy_to_buffer (target);
          // Only sync intra-encoder blits when overwriting the same buffer
          // or when a prior stage hazarded against it.
          if (m_copy_written == target || (wait & queue_blit))
            [m_copy barrierAfterEncoderStages:MTLStageBlit
                          beforeEncoderStages:MTLStageBlit
                            visibilityOptions:MTL4VisibilityOptionDevice];
          m_copy_written = target;
        }
        id<MTLBuffer> arena = m_arena_buffers[m_slot];
        [m_copy copyFromBuffer:arena
                  sourceOffset:source.gpu_address - arena.gpuAddress
                      toBuffer:dst
             destinationOffset:offset
                          size:source.size];
      }

      void
      dispatch (std::uint32_t x, std::uint32_t y, std::uint32_t z) override {
        if (x == 0 || y == 0 || z == 0)
          return;
        before_dispatch ();
        [m_compute dispatchThreadgroups:MTLSizeMake (x, y, z)
                  threadsPerThreadgroup:m_pipeline.threads];
      }

      void dispatch_indirect (Buffer arguments, std::uint64_t offset) override {
        before_dispatch ();
        [m_compute dispatchThreadgroupsWithIndirectBuffer:m_buffers[arguments]
                                                            .buffer.gpuAddress +
                                                          offset
                                    threadsPerThreadgroup:m_pipeline.threads];
      }

      void draw_indirect (Buffer arguments, std::uint64_t offset) override {
        use_arguments ();
        [m_encoder
          drawPrimitives:m_pipeline.primitive
          indirectBuffer:m_buffers[arguments].buffer.gpuAddress + offset];
      }

      void draw_indexed_indirect (Buffer indices,
                                  IndexType type,
                                  Buffer arguments,
                                  std::uint64_t offset) override {
        use_arguments ();
        id<MTLBuffer> index_buffer = m_buffers[indices].buffer;
        [m_encoder
          drawIndexedPrimitives:m_pipeline.primitive
                      indexType:type == IndexType::uint16 ? MTLIndexTypeUInt16
                                                          : MTLIndexTypeUInt32
                    indexBuffer:index_buffer.gpuAddress
              indexBufferLength:index_buffer.length
                 indirectBuffer:m_buffers[arguments].buffer.gpuAddress +
                                offset];
      }

      void end_render_pass () override {
        if (m_fx_fence && !m_fx_encoded_this_frame) {
          [m_encoder updateFence:m_fx_fence
              afterEncoderStages:MTLStageFragment];
          m_fx_fence_signaled = true;
        }
        [m_encoder endEncoding];
        m_encoder = nil;
        m_pass_width = 0;
        m_pass_height = 0;
        end_pass_timing ();
      }

      bool supports_temporal_scale () const override {
        return m_supports_temporal_scale;
      }

      float temporal_scale_max () const override {
        return m_supports_temporal_scale ? m_fx_max_scale : 0.0f;
      }

      void prepare_temporal_scale (TemporalSize size,
                                   Format color,
                                   Format depth,
                                   Format motion,
                                   Format output) override {
#if !TARGET_OS_SIMULATOR
        if (@available (macOS 26.0, iOS 26.0, tvOS 27.2, *)) {
          if (!m_supports_temporal_scale || m_temporal_scaler ||
              !size.input_width || !size.input_height ||
              size.output_width < size.input_width ||
              size.output_height < size.input_height)
            return;
          const metal::ScalerKey key {
            size.input_width,      size.input_height,    size.output_width,
            size.output_height,    pixel_format (color), pixel_format (depth),
            pixel_format (motion), pixel_format (output)
          };
          if (m_initial_scaler.valid ()) {
            // Fullscreen can settle after the first survey frame. Warm
            // the new size while loading, without blocking on the old
            // compile or starting a second one during a resize.
            if (key == m_initial_key ||
                m_initial_scaler.wait_for (std::chrono::seconds::zero ()) !=
                  std::future_status::ready)
              return;
            m_initial_scaler = {};
          }
          // The survey has a drawable but no scene textures. Compile only
          // from a value snapshot and strong Metal references. No use of
          // the command buffer, device tables or renderer from the job.
          m_initial_key = key;
          try {
            m_initial_scaler =
              std::async (std::launch::async,
                          [device = m_device,
                           compiler = m_compiler,
                           key,
                           minimum = m_fx_min_scale,
                           maximum = m_fx_max_scale] {
                            return metal::make_scaler (
                              device, compiler, key, minimum, maximum, true);
                          });
          } catch (const std::system_error&) {
            // Leave construction to the normal path on the first frame.
          }
        }
#else
        (void)size;
        (void)color;
        (void)depth;
        (void)motion;
        (void)output;
#endif
      }

      bool temporal_scale (const TemporalScaleDesc& desc) override {
        return resolve_temporal (desc, nullptr);
      }

      bool supports_temporal_denoise (
        std::optional<TemporalSize> size = {}) const override {
#if !TARGET_OS_SIMULATOR
        return m_supports_temporal_denoise &&
               (!size || m_denoiser.fits (*size));
#else
        (void)size;
        return false;
#endif
      }

      bool temporal_denoise (const TemporalDenoiseDesc& desc) override {
        return m_supports_temporal_denoise &&
               resolve_temporal (desc.scale, &desc);
      }

      void set_pipeline (Pipeline handle) override {
        const MetalPipeline& pipeline = m_pipelines[handle];
        if (handle == m_bound_pipeline)
          return;
        m_bound_pipeline = handle;
        m_pipeline = pipeline;
        if (m_pipeline.compute) {
          [m_compute setComputePipelineState:m_pipeline.compute];
          return;
        }
        [m_encoder setRenderPipelineState:m_pipeline.state];
        [m_encoder setDepthStencilState:m_pipeline.depth];
        [m_encoder setCullMode:m_pipeline.cull];
        [m_encoder setFrontFacingWinding:m_pipeline.winding];
        [m_encoder setDepthBias:m_pipeline.depth_bias
                     slopeScale:m_pipeline.slope_scaled_depth_bias
                          clamp:0];
      }

      void set_buffer (std::uint32_t binding,
                       Buffer buffer,
                       std::uint64_t offset) override {
        bind_address (binding, m_buffers[buffer].buffer.gpuAddress + offset);
      }

      void set_buffer (std::uint32_t binding, const Transient& slice) override {
        bind_address (binding, slice.gpu_address);
      }

      void set_texture (std::uint32_t binding, Texture texture) override {
        bind_texture (binding, texture);
      }

      void set_storage_texture (std::uint32_t binding,
                                Texture texture) override {
        bind_texture (storage_texture_base + binding, texture);
      }

      void set_viewport (float x, float y, float width, float height) override {
        if (!std::isfinite (x) || !std::isfinite (y) ||
            !std::isfinite (width) || !std::isfinite (height))
          return;
        const float sx = std::max (0.0f, x);
        const float sy = std::max (0.0f, y);
        const float sw = std::max (0.0f, width);
        const float sh = std::max (0.0f, height);
        [m_encoder setViewport:MTLViewport { x, y, sw, sh, 0, 1 }];
        NSUInteger sc_x = NSUInteger (sx);
        NSUInteger sc_y = NSUInteger (sy);
        NSUInteger sc_w = NSUInteger (sw);
        NSUInteger sc_h = NSUInteger (sh);
        if (m_pass_width > 0 && m_pass_height > 0) {
          sc_x = std::min<NSUInteger> (sc_x, m_pass_width);
          sc_y = std::min<NSUInteger> (sc_y, m_pass_height);
          sc_w = std::min<NSUInteger> (sc_w, m_pass_width - sc_x);
          sc_h = std::min<NSUInteger> (sc_h, m_pass_height - sc_y);
        }
        [m_encoder setScissorRect:MTLScissorRect { sc_x, sc_y, sc_w, sc_h }];
      }

      void draw (std::uint32_t vertex_count,
                 std::uint32_t instance_count,
                 std::uint32_t first_vertex,
                 std::uint32_t first_instance) override {
        if (vertex_count == 0 || instance_count == 0)
          return;
        use_arguments ();
        [m_encoder drawPrimitives:m_pipeline.primitive
                      vertexStart:first_vertex
                      vertexCount:vertex_count
                    instanceCount:instance_count
                     baseInstance:first_instance];
      }

      void draw_indexed (Buffer indices,
                         IndexType type,
                         std::uint32_t index_count,
                         std::uint32_t instance_count,
                         std::uint32_t first_index,
                         std::int32_t base_vertex,
                         std::uint32_t first_instance) override {
        if (index_count == 0 || instance_count == 0)
          return;
        use_arguments ();
        const std::uint32_t size = type == IndexType::uint16 ? 2 : 4;
        [m_encoder
          drawIndexedPrimitives:m_pipeline.primitive
                     indexCount:index_count
                      indexType:type == IndexType::uint16 ? MTLIndexTypeUInt16
                                                          : MTLIndexTypeUInt32
                    indexBuffer:m_buffers[indices].buffer.gpuAddress +
                                std::uint64_t (first_index) * size
              indexBufferLength:std::uint64_t (index_count) * size
                  instanceCount:instance_count
                     baseVertex:base_vertex
                   baseInstance:first_instance];
      }

      void capture_frame (std::function<void (const Capture&)> done) override {
        capture_region ({}, std::move (done));
      }

      void capture_region (CaptureRegion region,
                           std::function<void (const Capture&)> done) override {
        if (environment ("MOPPE_MEMORY_REPORT")) {
          uint64_t buffers = 0, textures = 0;
          for (id<MTLAllocation> resource in m_residency.allAllocations) {
            if (std::string_view (environment ("MOPPE_MEMORY_REPORT")) ==
                  "detail" &&
                resource.allocatedSize >= (8u << 20)) {
              id<MTLResource> labeled = (id<MTLResource>)resource;
              std::cerr << "moppe: allocation "
                        << (labeled.label.UTF8String ?: "(unnamed)") << " "
                        << resource.allocatedSize << "\n";
            }
            if ([resource conformsToProtocol:@protocol (MTLTexture)])
              textures += resource.allocatedSize;
            else if ([resource conformsToProtocol:@protocol (MTLBuffer)])
              buffers += resource.allocatedSize;
          }
          task_vm_info_data_t vm {};
          mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
          if (task_info (mach_task_self (),
                         TASK_VM_INFO,
                         reinterpret_cast<task_info_t> (&vm),
                         &count) == KERN_SUCCESS)
            std::cerr << "moppe: memory at capture: rss=" << vm.resident_size
                      << " footprint=" << vm.phys_footprint
                      << " buffers=" << buffers << " textures=" << textures
                      << " metal=" << m_device.currentAllocatedSize
                      << " bytes\n";
        }
        m_capture_region = region;
        m_capture_request = std::move (done);
      }

      void end_frame () override {
        flush_copies ();
        if (m_encoder)
          end_render_pass ();
        if (m_compute)
          end_compute_pass ();
        if (m_capture_request)
          encode_capture ();
        [m_commands endCommandBuffer];
        // When the drawable appears, on Core Animation's media clock, which
        // the steady clock is read against as the report arrives.
        if (m_drawable) {
          const std::uint64_t serial = m_serial;
          std::shared_ptr<PresentationClock> clock = m_presentation;
          [m_drawable addPresentedHandler:^(id<MTLDrawable> drawable) {
            const CFTimeInterval at = drawable.presentedTime;
            if (at > 0)
              clock->presented (
                serial, at + (steady_seconds () - CACurrentMediaTime ()));
          }];
        }
        commit_residency ();
        if (m_drawable)
          [m_queue waitForDrawable:m_drawable];
        const std::uint64_t commit_serial = m_serial;
        MTL4CommitOptions* options = [[MTL4CommitOptions alloc] init];
        const auto costs = m_costs;
        [options addFeedbackHandler:^(id<MTL4CommitFeedback> feedback) {
          if (costs && !feedback.error)
            costs->completed (
              commit_serial, feedback.GPUStartTime, feedback.GPUEndTime);
          if (feedback.error)
            NSLog (@"NHAL: Metal 4 submission %llu failed after %.1f ms: %@",
                   commit_serial,
                   (feedback.GPUEndTime - feedback.GPUStartTime) * 1000,
                   feedback.error);
        }];
        const id<MTL4CommandBuffer> commands[] = { m_commands };
        if (costs)
          costs->submitted (commit_serial);
        [m_queue commit:commands count:1 options:options];
        if (m_edits.revision != m_submitted_edit) {
          m_submitted_edit = m_edits.revision;
          std::cerr << "NHAL: submitted frame " << m_serial
                    << " with shader revision " << m_submitted_edit << '\n';
        }
        [m_queue signalEvent:m_event value:m_serial];
        m_submitted = m_serial;
        if (m_drawable) {
          [m_queue signalDrawable:m_drawable];
          [m_drawable present];
        }
        // Drain presentation reports on the host. A callback printing
        // into the middle of a pass summary would corrupt the trace.
        // Query halfway back through the 32-entry observation ring.
        static const bool trace_frames = [] {
          const auto* v = environment ("MOPPE_NHAL_TIMINGS");
          return v && std::string_view (v) == "frames";
        }();
        if (trace_frames && m_drawable && m_serial > 16) {
          if (costs)
            costs->report (m_serial - 16);
          const auto at = m_presentation->observed (m_serial - 16);
          std::fprintf (stderr,
                        "moppe: Metal frame %llu presented %llu %lld us\n",
                        m_serial,
                        m_serial - 16,
                        at ? static_cast<long long> (*at * 1.0e6) : 0LL);
        }
        m_drawable = nil;
        m_commands = nil;
        m_textures[m_backbuffer].texture = nil;
      }

      std::span<const PassTiming> pass_timings () const override {
        return std::span (m_pass_timings).first (m_pass_count);
      }

      nhal::FrameTiming next_frame_timing () const override {
        return m_presentation->predict (m_serial + 1, steady_seconds ());
      }

      void set_display_refresh (double seconds) override {
        m_presentation->set_refresh (seconds);
      }

      void wait_idle () override {
        @autoreleasepool {
          if (m_submitted) {
            const uint64_t timeout_ms = m_layer ? 5000 : 60000;
            if (![m_event waitUntilSignaledValue:m_submitted
                                       timeoutMS:timeout_ms])
              throw std::runtime_error (
                "NHAL: timed out waiting for Metal GPU");
          }
          collect ();
        }
      }

    private:
      // One frame slot's timestamps: a pair around each pass.
      struct FrameTiming {
        id<MTL4CounterHeap> heap = nil;
        std::uint64_t serial = 0;
        std::array<std::string, max_timed_passes> labels;
        NSUInteger count = 0;
        NSUInteger scaler = max_timestamps;
        bool resolved = true;
      };

      void begin_pass_timing (const char* label) {
        FrameTiming& timing = m_timing[m_slot];
        if (!timing.heap || timing.count + 2 > max_timestamps)
          return;
        // The caller's label may expire before the GPU completes.
        // Keep one owned string per counter pair and reuse its capacity.
        timing.labels[timing.count / 2].assign (label);
        [m_commands writeTimestampIntoHeap:timing.heap atIndex:timing.count];
        ++timing.count;
      }

      void end_pass_timing () {
        FrameTiming& timing = m_timing[m_slot];
        // An odd count means we reserved both counters at pass start.
        if (timing.count % 2 == 0)
          return;
        [m_commands writeTimestampIntoHeap:timing.heap atIndex:timing.count];
        ++timing.count;
        timing.resolved = false;
      }

      void resolve_timings (std::uint64_t completed) {
        for (FrameTiming& timing : m_timing) {
          if (timing.resolved || timing.serial > completed || timing.count < 2)
            continue;
          timing.resolved = true;
          // Completion can cover several slots across a ring wrap.
          // Never replace a newer frame's measurements with older ones.
          if (!m_costs && timing.serial <= m_timing_serial)
            continue;
          NSData* data =
            [timing.heap resolveCounterRange:NSMakeRange (0, timing.count)];
          if (!data ||
              data.length < timing.count * sizeof (MTL4TimestampHeapEntry) ||
              !(m_ticks_per_ms > 0.0))
            continue;
          const auto* ticks =
            static_cast<const MTL4TimestampHeapEntry*> (data.bytes);
          const auto duration_ms = [this, ticks] (std::size_t i) {
            const auto begin = ticks[i].timestamp;
            const auto end = ticks[i + 1].timestamp;
            return end >= begin ? double (end - begin) / m_ticks_per_ms : 0.;
          };
          if (m_costs) {
            // Report every slot, even when a later frame crossed the
            // ring boundary in the same call to collect ().
            flockfile (stderr);
            std::fprintf (stderr, "moppe: Metal passes %llu", timing.serial);
            for (std::size_t i = 0; i + 1 < timing.count; i += 2)
              std::fprintf (stderr,
                            " %s=%.4f",
                            timing.labels[i / 2].c_str (),
                            duration_ms (i));
            std::fputc ('\n', stderr);
            funlockfile (stderr);
            if (timing.serial <= m_timing_serial)
              continue;
          }
          m_timing_serial = timing.serial;
          m_pass_count = timing.count / 2;
          for (std::size_t i = 0; i + 1 < timing.count; i += 2) {
            auto& pass = m_pass_timings[i / 2];
            pass.label.swap (timing.labels[i / 2]);
            pass.milliseconds = duration_ms (i);
            pass.temporal_scale = i == timing.scaler;
          }
        }
      }

      struct PendingCapture {
        std::uint64_t serial = 0;
        id<MTLBuffer> buffer = nil;
        Capture capture;
        std::function<void (const Capture&)> done;
      };

      void encode_capture () {
        id<MTLTexture> texture = m_drawable.texture;
        if (!texture) {
          m_capture_region = {};
          m_capture_request = nullptr;
          return;
        }
        const std::uint32_t tex_w = static_cast<std::uint32_t> (texture.width);
        const std::uint32_t tex_h = static_cast<std::uint32_t> (texture.height);
        std::uint32_t x = std::min (m_capture_region.x, tex_w);
        std::uint32_t y = std::min (m_capture_region.y, tex_h);
        std::uint32_t w = m_capture_region.width > 0
                            ? std::min (m_capture_region.width, tex_w - x)
                            : tex_w - x;
        std::uint32_t h = m_capture_region.height > 0
                            ? std::min (m_capture_region.height, tex_h - y)
                            : tex_h - y;
        if (w == 0 || h == 0) {
          x = y = 0;
          w = tex_w;
          h = tex_h;
        }
        m_capture_region = {};
        PendingCapture pending;
        pending.serial = m_serial;
        pending.capture.width = w;
        pending.capture.height = h;
        pending.capture.format = m_surface_format;
        pending.capture.row_bytes =
          pending.capture.width * bytes_per_pixel (m_surface_format);
        const std::uint64_t size =
          std::uint64_t (pending.capture.row_bytes) * pending.capture.height;
        if (size == 0) {
          m_capture_request = nullptr;
          return;
        }
        pending.buffer =
          [m_device newBufferWithLength:size
                                options:MTLResourceStorageModeShared];
        if (!pending.buffer) {
          m_capture_request = nullptr;
          throw std::runtime_error ("NHAL: could not allocate capture buffer");
        }
        make_resident (pending.buffer);
        id<MTL4ComputeCommandEncoder> copy = [m_commands computeCommandEncoder];
        if (m_fx_wait_copy) {
          [copy waitForFence:m_fx_fence beforeEncoderStages:MTLStageBlit];
          m_fx_wait_copy = false;
        }
        [copy barrierAfterQueueStages:all_stages
                         beforeStages:MTLStageBlit
                    visibilityOptions:MTL4VisibilityOptionDevice];
        [copy copyFromTexture:texture
                       sourceSlice:0
                       sourceLevel:0
                      sourceOrigin:MTLOriginMake (x, y, 0)
                        sourceSize:MTLSizeMake (w, h, 1)
                          toBuffer:pending.buffer
                 destinationOffset:0
            destinationBytesPerRow:pending.capture.row_bytes
          destinationBytesPerImage:size];
        [copy endEncoding];
        pending.capture.pixels = {
          static_cast<const std::byte*> (pending.buffer.contents), size
        };
        pending.done = std::move (m_capture_request);
        m_capture_request = nullptr;
        m_captures.push_back (std::move (pending));
      }

      id<MTLFunction> function (std::string_view source,
                                const char* entry,
                                bool precise_math = false) {
        std::string key;
        key.reserve (source.size () + 2);
        key.append (precise_math ? "P:" : "D:");
        key.append (source);
        // A session may compile thousands of distinct source strings.
        __strong id<MTLLibrary> transient = nil;
        __strong id<MTLLibrary>& library =
          m_edits.revision ? transient : m_libraries[key];
        if (!library) {
          MTLCompileOptions* options = [[MTLCompileOptions alloc] init];
          options.languageVersion = MTLLanguageVersion4_0;
          if (precise_math) {
            options.mathMode = MTLMathModeSafe;
            options.mathFloatingPointFunctions =
              MTLMathFloatingPointFunctionsPrecise;
          }
          NSError* error = nil;
          library =
            [m_device newLibraryWithSource:[[NSString alloc]
                                             initWithBytes:source.data ()
                                                    length:source.size ()
                                                  encoding:NSUTF8StringEncoding]
                                   options:options
                                     error:&error];
          if (!library)
            throw std::runtime_error ("NHAL: MSL: " + describe (error));
        }
        id<MTLFunction> f = [library newFunctionWithName:@(entry)];
        if (!f)
          throw std::runtime_error (std::string ("NHAL: no MSL function ") +
                                    entry);
        return f;
      }

      void make_samplers () {
        for (NSUInteger i = 0; i < max_samplers; ++i) {
          MTLSamplerDescriptor* d = [[MTLSamplerDescriptor alloc] init];
          d.supportArgumentBuffers = YES;
          const bool nearest = i == 2;
          d.minFilter = nearest ? MTLSamplerMinMagFilterNearest
                                : MTLSamplerMinMagFilterLinear;
          d.magFilter = d.minFilter;
          d.mipFilter =
            nearest ? MTLSamplerMipFilterNearest : MTLSamplerMipFilterLinear;
          const MTLSamplerAddressMode mode =
            i == 1 ? MTLSamplerAddressModeRepeat
                   : MTLSamplerAddressModeClampToEdge;
          d.sAddressMode = d.tAddressMode = d.rAddressMode = mode;
          if (i == 3)
            d.compareFunction = MTLCompareFunctionLessEqual;
          m_samplers[i] = [m_device newSamplerStateWithDescriptor:d];
          if (!m_samplers[i])
            throw std::runtime_error ("NHAL: could not create Metal sampler");
          [m_vertex_table setSamplerState:m_samplers[i].gpuResourceID
                                  atIndex:i];
          [m_fragment_table setSamplerState:m_samplers[i].gpuResourceID
                                    atIndex:i];
          [m_compute_table setSamplerState:m_samplers[i].gpuResourceID
                                   atIndex:i];
        }
      }

      void make_resident (id<MTLAllocation> allocation) {
        [m_residency addAllocation:allocation];
        m_residency_dirty = true;
      }

      void collect () {
        const std::uint64_t completed = m_event.signaledValue;
        m_retired_allocations.collect (
          completed, [&] (id<MTLAllocation> allocation) {
            [m_residency removeAllocation:allocation];
            m_residency_dirty = true;
          });
        m_retired_objects.collect (completed, [] (id) {});
        resolve_timings (completed);
        std::vector<PendingCapture> ready;
        for (auto it = m_captures.begin (); it != m_captures.end ();) {
          if (it->serial > completed) {
            ++it;
            continue;
          }
          ready.push_back (std::move (*it));
          it = m_captures.erase (it);
        }
        for (PendingCapture& item : ready) {
          struct ReleaseResidency {
            id<MTLResidencySet> residency;
            id<MTLBuffer> buffer;
            bool& dirty;
            ~ReleaseResidency () {
              if (buffer) {
                [residency removeAllocation:buffer];
                dirty = true;
              }
            }
          } guard { m_residency, item.buffer, m_residency_dirty };
          item.done (item.capture);
        }
        commit_residency ();
      }

      // Resources created since the last commit, during this frame too,
      // must be resident before the frame that uses them is submitted.
      void commit_residency () {
        if (m_residency_dirty) {
          [m_residency commit];
          m_residency_dirty = false;
        }
      }

      // All three argument tables retain their contents across passes.
      // Reusing a shadow map or frame block should not rewrite each table
      // at every mesh draw. Pipeline state belongs to the encoder instead.
      void bind_address (std::uint32_t binding, std::uint64_t address) {
        if (binding >= max_buffers)
          throw std::out_of_range ("NHAL: buffer binding out of range");
        if (m_bound_addresses[binding] == address && address != 0)
          return;
        m_bound_addresses[binding] = address;
        [m_vertex_table setAddress:address atIndex:binding];
        [m_fragment_table setAddress:address atIndex:binding];
        [m_compute_table setAddress:address atIndex:binding];
      }

      void bind_texture (NSUInteger index, Texture texture) {
        if (index >= max_textures)
          throw std::out_of_range ("NHAL: texture binding out of range");
        const MetalTexture& row = m_textures[texture];
        if (m_bound_textures[index] == texture)
          return;
        m_bound_textures[index] = texture;
        const MTLResourceID id = row.texture.gpuResourceID;
        [m_vertex_table setTexture:id atIndex:index];
        [m_fragment_table setTexture:id atIndex:index];
        [m_compute_table setTexture:id atIndex:index];
      }

      void flush_copies () {
        if (!m_copy)
          return;
        [m_copy endEncoding];
        m_copy = nil;
        m_copy_written = {};
      }

      void before_dispatch () {
        if (m_dispatched && !m_compute_independent)
          [m_compute barrierAfterEncoderStages:MTLStageDispatch
                           beforeEncoderStages:MTLStageDispatch
                             visibilityOptions:MTL4VisibilityOptionDevice];
        m_dispatched = true;
        [m_compute setArgumentTable:m_compute_table];
      }

      bool resolve_temporal (const TemporalScaleDesc& desc,
                             const TemporalDenoiseDesc* guides) {
#if !TARGET_OS_SIMULATOR
        flush_copies ();
        if (!m_supports_temporal_scale || !m_commands || m_encoder ||
            m_compute || !m_fx_fence_signaled || m_fx_encoded_this_frame ||
            !desc.color || !desc.depth || !desc.motion || !desc.output ||
            !std::isfinite (desc.jitter_x) || !std::isfinite (desc.jitter_y) ||
            !std::isfinite (desc.motion_scale_x) ||
            !std::isfinite (desc.motion_scale_y))
          return false;
        const MetalTexture& color = m_textures[desc.color];
        const MetalTexture& depth = m_textures[desc.depth];
        const MetalTexture& motion = m_textures[desc.motion];
        const MetalTexture& output = m_textures[desc.output];
        const auto tex_w = color.desc.width, tex_h = color.desc.height;
        const auto out_w = output.desc.width, out_h = output.desc.height;
        if (!tex_w || !tex_h || out_w < tex_w || out_h < tex_h ||
            depth.desc.width != tex_w || depth.desc.height != tex_h ||
            motion.desc.width != tex_w || motion.desc.height != tex_h ||
            color.desc.samples != 1 || depth.desc.samples != 1 ||
            motion.desc.samples != 1 || output.desc.samples != 1 ||
            output.texture.storageMode != MTLStorageModePrivate ||
            desc.output == desc.color || desc.output == desc.depth ||
            desc.output == desc.motion)
          return false;
        if (@available (macOS 26.0, iOS 26.0, tvOS 27.2, *)) {
          const metal::ScalerKey key { tex_w,
                                       tex_h,
                                       out_w,
                                       out_h,
                                       color.texture.pixelFormat,
                                       depth.texture.pixelFormat,
                                       motion.texture.pixelFormat,
                                       output.texture.pixelFormat };
          // Both protocols use the same exposure, jitter, motion convention,
          // and fence. A gap (including a fallback) invalidates that
          // scaler's private history even if another scaler ran in between.
          const auto encode =
            [&] (auto s, const char* label, std::uint64_t& last) {
              if (!metal::permits (color.texture, s.colorTextureUsage) ||
                  !metal::permits (depth.texture, s.depthTextureUsage) ||
                  !metal::permits (motion.texture, s.motionTextureUsage) ||
                  !metal::permits (output.texture, s.outputTextureUsage))
                return false;
              s.colorTexture = color.texture;
              s.depthTexture = depth.texture;
              s.motionTexture = motion.texture;
              s.exposureTexture = m_neutral_exposure;
              s.outputTexture = output.texture;
              s.fence = m_fx_fence;
              s.preExposure = 1.0f;
              s.jitterOffsetX = desc.jitter_x;
              s.jitterOffsetY = desc.jitter_y;
              s.motionVectorScaleX = desc.motion_scale_x;
              s.motionVectorScaleY = desc.motion_scale_y;
              s.depthReversed = desc.depth_reversed;
              // The completed slot may belong to a different resolve
              // method from the frame we are recording now.
              if (!guides)
                m_timing[m_slot].scaler = m_timing[m_slot].count;
              begin_pass_timing (label);
              [s encodeToCommandBuffer:m_commands];
              end_pass_timing ();
              last = m_serial;
              m_fx_encoded_this_frame = true;
              m_fx_wait_render = true;
              m_hazards.note_unknown_write (queue_compute | queue_render);
              m_fx_wait_compute = true;
              m_fx_wait_copy = true;
              return true;
            };
          const auto reset = [&] (std::uint64_t last) {
            return desc.reset || !last || last + 1 != m_serial;
          };
          if (guides) {
            if (!metal::permits (output.texture, MTLTextureUsageShaderWrite))
              return false;
            for (auto t : { guides->diffuse_albedo,
                            guides->specular_albedo,
                            guides->normal,
                            guides->roughness })
              if (!t || t == desc.output)
                return false;
            const metal::Denoiser::Guides inputs {
              m_textures[guides->diffuse_albedo].texture,
              m_textures[guides->specular_albedo].texture,
              m_textures[guides->normal].texture,
              m_textures[guides->roughness].texture,
              guides->temporal_change
                ? m_textures[guides->temporal_change].texture
                : nil
            };
            auto denoiser = m_denoiser.prepare (m_device,
                                                m_compiler,
                                                key,
                                                *guides,
                                                inputs,
                                                reset (m_denoised_frame),
                                                m_serial,
                                                m_retired_objects);
            if (!denoiser)
              return false;
            return encode (denoiser, "denoise MetalFX", m_denoised_frame);
          }

          // Key on fixed texture capacity, not the dynamic content rect.
          const auto in_w =
            desc.input_width ? std::min (desc.input_width, tex_w) : tex_w;
          const auto in_h =
            desc.input_height ? std::min (desc.input_height, tex_h) : tex_h;
          const float sx = float (out_w) / in_w, sy = float (out_h) / in_h;
          if (sx < m_fx_min_scale || sy < m_fx_min_scale ||
              sx > m_fx_max_scale || sy > m_fx_max_scale)
            return false;
          if (!m_temporal_scaler || m_temporal_key != key) {
            if (m_temporal_scaler)
              m_retired_objects.retire (m_serial, m_temporal_scaler);
            // The window may have changed size during the survey. Always
            // match the real attachments, including formats, before reuse.
            m_temporal_scaler = nil;
            if (m_initial_scaler.valid ()) {
              auto initial = m_initial_scaler.get ();
              if (key == m_initial_key)
                m_temporal_scaler = initial;
            }
            if (!m_temporal_scaler)
              m_temporal_scaler = metal::make_scaler (m_device,
                                                      m_compiler,
                                                      key,
                                                      m_fx_min_scale,
                                                      m_fx_max_scale,
                                                      !m_temporal_frame);
            if (!m_temporal_scaler)
              return false;
            m_temporal_key = key;
            m_temporal_frame = 0;
          }
          m_temporal_scaler.inputContentWidth = in_w;
          m_temporal_scaler.inputContentHeight = in_h;
          m_temporal_scaler.reset = reset (m_temporal_frame);
          return encode (
            m_temporal_scaler, "temporal MetalFX", m_temporal_frame);
        }
#endif
        (void)desc;
        (void)guides;
        return false;
      }

      void init_temporal_scaler () {
#if !TARGET_OS_SIMULATOR
        if (@available (macOS 26.0, iOS 26.0, tvOS 27.2, *)) {
          if ([MTLFXTemporalScalerDescriptor class] &&
              [MTLFXTemporalScalerDescriptor supportsMetal4FX:m_device]) {
            NSError* error = nil;
            MTL4CompilerDescriptor* cd = [[MTL4CompilerDescriptor alloc] init];
            m_compiler = [m_device newCompilerWithDescriptor:cd error:&error];
            m_fx_fence = [m_device newFence];
            if (m_fx_fence)
              m_fx_fence.label = @"NHAL MetalFX fence";
            MTLTextureDescriptor* ed = [MTLTextureDescriptor
              texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float
                                           width:1
                                          height:1
                                       mipmapped:NO];
            ed.storageMode = MTLStorageModeShared;
            ed.usage = MTLTextureUsageShaderRead;
            m_neutral_exposure = [m_device newTextureWithDescriptor:ed];
            if (m_neutral_exposure) {
              m_neutral_exposure.label = @"NHAL MetalFX neutral exposure";
              const std::uint16_t one = 0x3c00u;
              [m_neutral_exposure replaceRegion:MTLRegionMake2D (0, 0, 1, 1)
                                    mipmapLevel:0
                                      withBytes:&one
                                    bytesPerRow:sizeof (one)];
              make_resident (m_neutral_exposure);
            }
            m_fx_min_scale = [MTLFXTemporalScalerDescriptor
              supportedInputContentMinScaleForDevice:m_device];
            m_fx_max_scale = [MTLFXTemporalScalerDescriptor
              supportedInputContentMaxScaleForDevice:m_device];
            m_supports_temporal_scale = m_compiler != nil &&
                                        m_fx_fence != nil &&
                                        m_neutral_exposure != nil;
            m_supports_temporal_denoise =
              m_supports_temporal_scale && m_denoiser.init (m_device);
          }
        }
#endif
      }

      void use_arguments () {
        [m_encoder setArgumentTable:m_vertex_table
                           atStages:MTLRenderStageVertex];
        [m_encoder setArgumentTable:m_fragment_table
                           atStages:MTLRenderStageFragment];
      }

      CAMetalLayer* m_layer = nil;
      Format m_surface_format;
      id<MTLDevice> m_device = nil;
      id<MTL4CommandQueue> m_queue = nil;
      id<MTLSharedEvent> m_event = nil;
      id<MTLResidencySet> m_residency = nil;
      bool m_residency_dirty = false;
      std::array<id<MTL4CommandAllocator>, frames_in_flight> m_allocators;
      std::array<id<MTLBuffer>, frames_in_flight> m_arena_buffers;
#if !TARGET_OS_SIMULATOR
      metal::RayQueries m_ray_queries;
      std::array<metal::RayScene, frames_in_flight> m_ray_scenes;
      std::uint64_t m_ray_serial = 0;
#endif
      id<MTL4ArgumentTable> m_vertex_table = nil;
      id<MTL4ArgumentTable> m_fragment_table = nil;
      id<MTL4ArgumentTable> m_compute_table = nil;
      std::array<id<MTLSamplerState>, max_samplers> m_samplers;
      std::unordered_map<std::string, id<MTLLibrary>> m_libraries;

      Table<MetalBuffer> m_buffers;
      Table<MetalTexture> m_textures;
      Table<MetalPipeline> m_pipelines;
      const char* m_edits_path = moppe::environment ("MOPPE_METAL_SHADERS");
      ShaderEdits<std::string> m_edits;
      std::uint64_t m_last_edit = 0, m_submitted_edit = 0;
      Retirement<id<MTLAllocation>> m_retired_allocations;
      Retirement<id> m_retired_objects;

      std::uint64_t m_serial = 0;
      std::uint64_t m_submitted = 0;
      // Shared with presented handlers, which may outlive the device.
      std::shared_ptr<FrameCosts> m_costs;
      std::shared_ptr<PresentationClock> m_presentation =
        std::make_shared<PresentationClock> ();
      Arena m_arena;
      Texture m_backbuffer;
      id<CAMetalDrawable> m_drawable = nil;
      // A host driving frames from a display link offers each drawable.
      id<CAMetalDrawable> m_offered = nil;
      id<MTL4CommandBuffer> m_commands = nil;
      id<MTL4RenderCommandEncoder> m_encoder = nil;
      std::uint32_t m_pass_width = 0;
      std::uint32_t m_pass_height = 0;
      id<MTL4ComputeCommandEncoder> m_compute = nil;
      id<MTL4ComputeCommandEncoder> m_copy = nil;
      bool m_dispatched = false;
      bool m_compute_independent = false;
      Buffer m_copy_written {};
      PassHazardTracker m_hazards;
      QueueStageMask m_entry_render = queue_all;
      QueueStageMask m_entry_compute = queue_all;
      QueueStageMask m_entry_blit = queue_all;
      std::uint32_t m_slot = 0;
      MetalPipeline m_pipeline;
      Pipeline m_bound_pipeline;
      std::array<Texture, max_textures> m_bound_textures {};
      std::array<std::uint64_t, max_buffers> m_bound_addresses {};
      std::function<void (const Capture&)> m_capture_request;
      CaptureRegion m_capture_region {};
      std::array<FrameTiming, frames_in_flight> m_timing;
      std::array<PassTiming, max_timed_passes> m_pass_timings;
      std::size_t m_pass_count = 0;
      std::uint64_t m_timing_serial = 0;
      double m_ticks_per_ms = 1e6;
      std::vector<PendingCapture> m_captures;
      id<MTL4Compiler> m_compiler = nil;
      id<MTLFence> m_fx_fence = nil;
      id<MTLTexture> m_neutral_exposure = nil;
#if !TARGET_OS_SIMULATOR
      API_AVAILABLE (macos (26.0), ios (26.0), tvos (27.2))
      id<MTL4FXTemporalScaler> m_temporal_scaler = nil;
      API_AVAILABLE (macos (26.0), ios (26.0), tvos (27.2))
      metal::Denoiser m_denoiser;
      metal::ScalerKey m_temporal_key {}, m_initial_key {};
      API_AVAILABLE (macos (26.0), ios (26.0), tvos (27.2))
      std::future<id<MTL4FXTemporalScaler>> m_initial_scaler;
#endif
      float m_fx_min_scale = 1.0f;
      float m_fx_max_scale = 1.0f;
      bool m_supports_temporal_scale = false;
      bool m_supports_temporal_denoise = false;
      std::uint64_t m_temporal_frame = 0;
      std::uint64_t m_denoised_frame = 0;
      bool m_fx_fence_signaled = false;
      bool m_fx_encoded_this_frame = false;
      bool m_fx_wait_render = false;
      bool m_fx_wait_compute = false;
      bool m_fx_wait_copy = false;
    };
  }

  std::unique_ptr<Device> create_metal_device (CAMetalLayer* layer,
                                               Format surface_format) {
    return std::make_unique<MetalDevice> (layer, surface_format);
  }

  void offer_metal_drawable (Device& device, void* drawable) {
    device.offer_drawable (drawable);
  }
}
