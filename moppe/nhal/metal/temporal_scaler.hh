// Device-local MetalFX effects. Both use the same scene and timing, but
// the denoiser has a fixed input size and a much more expensive constructor.
#ifndef MOPPE_NHAL_METAL_TEMPORAL_SCALER_HH
#define MOPPE_NHAL_METAL_TEMPORAL_SCALER_HH

#include <moppe/nhal/table.hh>

#include <bit>
#include <chrono>
#include <cmath>
#include <future>
#include <iostream>
#include <system_error>

#import <MetalFX/MetalFX.h>

namespace moppe::nhal::metal {
  struct ScalerKey {
    std::uint32_t in_w, in_h, out_w, out_h;
    MTLPixelFormat color, depth, motion, output;
    bool operator== (const ScalerKey&) const = default;

    void configure (auto d) const {
      d.inputWidth = in_w;
      d.inputHeight = in_h;
      d.outputWidth = out_w;
      d.outputHeight = out_h;
      d.colorTextureFormat = color;
      d.depthTextureFormat = depth;
      d.motionTextureFormat = motion;
      d.outputTextureFormat = output;
      d.autoExposureEnabled = NO;
    }
  };

  inline bool permits (id<MTLTexture> tex, MTLTextureUsage usage) {
    return (tex.usage & usage) == usage;
  }

  class API_AVAILABLE (macos (26.0), ios (26.0), tvos (27.2)) Denoiser {
    using Scaler = id<MTL4FXTemporalDenoisedScaler>;

    struct Key {
      ScalerKey scene;
      MTLPixelFormat diffuse, specular, normal, roughness;
      bool operator== (const Key&) const = default;
    };

  public:
    struct Guides {
      id<MTLTexture> diffuse, specular, normal, roughness;
    };

    // The denoiser has its own supported ratios, regardless of those
    // advertised for ordinary temporal scaling.
    bool init (id<MTLDevice> device) {
      if (![MTLFXTemporalDenoisedScalerDescriptor class] ||
          ![MTLFXTemporalDenoisedScalerDescriptor supportsMetal4FX:device])
        return false;
      m_min = [MTLFXTemporalDenoisedScalerDescriptor
        supportedInputContentMinScaleForDevice:device];
      m_max = [MTLFXTemporalDenoisedScalerDescriptor
        supportedInputContentMaxScaleForDevice:device];
      return m_min > 0 && m_max >= m_min;
    }

    Scaler prepare (id<MTLDevice> device,
                    id<MTL4Compiler> compiler,
                    const ScalerKey& scene,
                    const TemporalDenoiseDesc& desc,
                    const Guides& g,
                    std::uint64_t serial,
                    Retirement<id>& retired) {
      // No inputContentWidth/Height on this effect. A padded viewport
      // would sample stale edges and report the wrong motion scale.
      const auto& d = desc.scale;
      if ((d.input_width && d.input_width != scene.in_w) ||
          (d.input_height && d.input_height != scene.in_h))
        return nil;
      const float sx = float (scene.out_w) / scene.in_w;
      const float sy = float (scene.out_h) / scene.in_h;
      if (sx < m_min || sy < m_min || sx > m_max || sy > m_max)
        return nil;
      for (id<MTLTexture> t : { g.diffuse, g.specular, g.normal, g.roughness })
        if (t.width != scene.in_w || t.height != scene.in_h ||
            t.sampleCount != 1 || !permits (t, MTLTextureUsageShaderRead))
          return nil;

      const Key key { scene,
                      g.diffuse.pixelFormat,
                      g.specular.pixelFormat,
                      g.normal.pixelFormat,
                      g.roughness.pixelFormat };
      // Never pass remapped unsigned normals or packed materials as guides.
      const auto albedo = [] (MTLPixelFormat f) {
        return f == MTLPixelFormatRGBA8Unorm || f == MTLPixelFormatRGBA16Float;
      };
      if (scene.color != MTLPixelFormatRGBA16Float ||
          scene.output != MTLPixelFormatRGBA16Float ||
          (scene.depth != MTLPixelFormatDepth32Float &&
           scene.depth != MTLPixelFormatR32Float) ||
          (scene.motion != MTLPixelFormatRG16Float &&
           scene.motion != MTLPixelFormatRGBA16Float) ||
          !albedo (key.diffuse) || !albedo (key.specular) ||
          key.normal != MTLPixelFormatRGBA16Float ||
          (key.roughness != MTLPixelFormatR8Unorm &&
           key.roughness != MTLPixelFormatR16Float))
        return nil;
      const auto view = std::bit_cast<simd_float4x4> (desc.world_to_view);
      const auto proj = std::bit_cast<simd_float4x4> (desc.view_to_clip);
      const auto valid = [] (simd_float4x4 matrix) {
        const float det = simd_determinant (matrix);
        return std::isfinite (det) && det != 0;
      };
      if (!valid (view) || !valid (proj))
        return nil;

      Scaler s = acquire (device, compiler, key, serial, retired);
      if (!s || !permits (g.diffuse, s.diffuseAlbedoTextureUsage) ||
          !permits (g.specular, s.specularAlbedoTextureUsage) ||
          !permits (g.normal, s.normalTextureUsage) ||
          !permits (g.roughness, s.roughnessTextureUsage))
        return nil;
      s.diffuseAlbedoTexture = g.diffuse;
      s.specularAlbedoTexture = g.specular;
      s.normalTexture = g.normal;
      s.roughnessTexture = g.roughness;
      s.worldToViewMatrix = view;
      s.viewToClipMatrix = proj;
      return s;
    }

  private:
    // Build the first instance synchronously so even a one-frame capture
    // is denoised. During a resize, coalesce requests and let the regular
    // scaler take over until the new effect is ready. MetalFX may spend
    // a second in the factory even with background compilation enabled.
    Scaler acquire (id<MTLDevice> device,
                    id<MTL4Compiler> compiler,
                    const Key& key,
                    std::uint64_t serial,
                    Retirement<id>& retired) {
      if (m_pending.valid () && m_pending.wait_for (std::chrono::seconds (0)) ==
                                  std::future_status::ready) {
        Scaler ready = m_pending.get ();
        if (key == m_building)
          install (key, ready, serial, retired);
      }
      if (key == m_active)
        return m_scaler;
      if (m_pending.valid ())
        return nil;
      if (m_active && m_building != key) {
        m_building = key;
        m_stable_since = serial;
        return nil;
      }
      if (m_active && serial < m_stable_since + 2)
        return nil;

      // The factory captures only immutable settings and strong Metal
      // references, never the device wrapper or per-frame textures.
      auto build = [device, compiler, key] () -> Scaler {
        @autoreleasepool {
          auto* d = [MTLFXTemporalDenoisedScalerDescriptor new];
          key.scene.configure (d);
          d.diffuseAlbedoTextureFormat = key.diffuse;
          d.specularAlbedoTextureFormat = key.specular;
          d.normalTextureFormat = key.normal;
          d.roughnessTextureFormat = key.roughness;
          d.requiresSynchronousInitialization = YES;
          return
            [d newTemporalDenoisedScalerWithDevice:device compiler:compiler];
        }
      };
      if (!m_active) {
        install (key, build (), serial, retired);
        return m_scaler;
      }
      try {
        m_pending = std::async (std::launch::async, std::move (build));
      } catch (const std::system_error&) {
        install (key, nil, serial, retired);
      }
      return nil;
    }

    void install (const Key& key,
                  Scaler scaler,
                  std::uint64_t serial,
                  Retirement<id>& retired) {
      if (m_scaler)
        retired.retire (serial, m_scaler);
      // Remember failures too. Retrying allocation on every frame can
      // stall play indefinitely under memory pressure.
      m_active = key;
      m_scaler = scaler;
      if (!scaler)
        std::cerr << "NHAL: MetalFX denoiser unavailable for " << key.scene.in_w
                  << "x" << key.scene.in_h << " -> " << key.scene.out_w << "x"
                  << key.scene.out_h << "\n";
    }

    float m_min = 0, m_max = 0;
    Scaler m_scaler = nil;
    std::optional<Key> m_active;
    Key m_building {};
    std::uint64_t m_stable_since = 0;
    std::future<Scaler> m_pending;
  };
}

#endif
