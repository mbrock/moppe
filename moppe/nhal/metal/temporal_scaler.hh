// Device-local MetalFX effects. Both use the same scene and timing, but
// the denoiser has a fixed input size and a much more expensive constructor.
#ifndef MOPPE_NHAL_METAL_TEMPORAL_SCALER_HH
#define MOPPE_NHAL_METAL_TEMPORAL_SCALER_HH

#include <moppe/nhal/table.hh>

#include <algorithm>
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

  API_AVAILABLE (macos (26.0), ios (26.0), tvos (27.2))
  inline id<MTL4FXTemporalScaler> make_scaler (id<MTLDevice> device,
                                               id<MTL4Compiler> compiler,
                                               ScalerKey key,
                                               float minimum,
                                               float maximum,
                                               bool synchronous) {
    @autoreleasepool {
      auto* d = [MTLFXTemporalScalerDescriptor new];
      key.configure (d);
      d.inputContentPropertiesEnabled = YES;
      const float cap_scale =
        std::min (float (key.out_w) / key.in_w, float (key.out_h) / key.in_h);
      d.inputContentMinScale = std::clamp (cap_scale, minimum, maximum);
      d.inputContentMaxScale = maximum;
      d.requiresSynchronousInitialization = synchronous;
      return [d newTemporalScalerWithDevice:device compiler:compiler];
    }
  }

  class API_AVAILABLE (macos (26.0), ios (26.0), tvos (27.2)) Denoiser {
    using Scaler = id<MTL4FXTemporalDenoisedScaler>;

    struct Key {
      ScalerKey scene;
      MTLPixelFormat diffuse, specular, normal, roughness;
      bool change;
      bool operator== (const Key&) const = default;
    };

  public:
    struct Guides {
      id<MTLTexture> diffuse, specular, normal, roughness, change;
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

    bool fits (TemporalSize size) const {
      // The scene asks before pinning the input resolution and allocating
      // the split guides. Let it return to adaptive scaling after a failed
      // factory call, while leaving other drawable sizes eligible.
      if (m_active && !m_scaler) {
        const auto& s = m_active->scene;
        if (s.in_w == size.input_width && s.in_h == size.input_height &&
            s.out_w == size.output_width && s.out_h == size.output_height)
          return false;
      }
      return supported_scale (size);
    }

    Scaler prepare (id<MTLDevice> device,
                    id<MTL4Compiler> compiler,
                    const ScalerKey& scene,
                    const TemporalDenoiseDesc& desc,
                    const Guides& g,
                    bool reset,
                    std::uint64_t serial,
                    Retirement<id>& retired) {
      // No inputContentWidth/Height on this effect. A padded viewport
      // would sample stale edges and report the wrong motion scale.
      const auto& d = desc.scale;
      if ((d.input_width && d.input_width != scene.in_w) ||
          (d.input_height && d.input_height != scene.in_h))
        return nil;
      // Here the full key is available. acquire remembers a failed
      // configuration without ruling out other formats at the same size.
      if (!supported_scale (
            { scene.in_w, scene.in_h, scene.out_w, scene.out_h }))
        return nil;
      const auto valid_input = [&] (id<MTLTexture> t) {
        return t.width == scene.in_w && t.height == scene.in_h &&
               t.sampleCount == 1 && permits (t, MTLTextureUsageShaderRead);
      };
      for (id<MTLTexture> t : { g.diffuse, g.specular, g.normal, g.roughness })
        if (!valid_input (t))
          return nil;
      if (g.change && (!valid_input (g.change) ||
                       g.change.pixelFormat != MTLPixelFormatR8Unorm))
        return nil;

      const Key key { scene,
                      g.diffuse.pixelFormat,
                      g.specular.pixelFormat,
                      g.normal.pixelFormat,
                      g.roughness.pixelFormat,
                      g.change != nil };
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

      const bool reused = key == m_active;
      Scaler s = acquire (device, compiler, key, serial, retired);
      if (!s || !permits (g.diffuse, s.diffuseAlbedoTextureUsage) ||
          !permits (g.specular, s.specularAlbedoTextureUsage) ||
          !permits (g.normal, s.normalTextureUsage) ||
          !permits (g.roughness, s.roughnessTextureUsage))
        return nil;
      if (g.change) {
        // The same R8 signal marks both stale surface history (reactive)
        // and a clean, moving light that needs no denoising (strength).
        MTLTextureUsage usage = s.denoiseStrengthMaskTextureUsage;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000 ||                                \
  __IPHONE_OS_VERSION_MAX_ALLOWED >= 270000 ||                                 \
  __TV_OS_VERSION_MAX_ALLOWED >= 270200
        if (@available (macOS 27.0, iOS 27.0, tvOS 27.2, *))
          usage |= s.reactiveMaskTextureUsage;
        else
#endif
          usage |= s.reactiveTextureUsage;
        if (!permits (g.change, usage))
          return nil;
        s.denoiseStrengthMaskTexture = g.change;
        s.reactiveMaskTexture = g.change;
      }
      s.diffuseAlbedoTexture = g.diffuse;
      s.specularAlbedoTexture = g.specular;
      s.normalTexture = g.normal;
      s.roughnessTexture = g.roughness;
      s.worldToViewMatrix = view;
      s.viewToClipMatrix = proj;
      // During a resize the previous frame may have used the old instance
      // right before this one finished building. Its history is private.
      s.shouldResetHistory = reset || !reused;
      return s;
    }

  private:
    bool supported_scale (TemporalSize size) const {
      const auto axis = [&] (std::uint32_t in, std::uint32_t out) {
        if (!in || out < in)
          return false;
        const float scale = float (out) / in;
        return scale >= m_min && scale <= m_max;
      };
      return axis (size.input_width, size.output_width) &&
             axis (size.input_height, size.output_height);
    }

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
      if (key == m_active) {
        // A brief trip to another size should not count towards the
        // stable frames needed for the next resize.
        if (!m_pending.valid ())
          m_building = {};
        return m_scaler;
      }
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
          if (key.change) {
            d.reactiveMaskTextureEnabled = YES;
            d.reactiveMaskTextureFormat = MTLPixelFormatR8Unorm;
            d.denoiseStrengthMaskTextureEnabled = YES;
            d.denoiseStrengthMaskTextureFormat = MTLPixelFormatR8Unorm;
          }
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
