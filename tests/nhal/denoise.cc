// Device smoke test. A noisy two-tone panel slides under a jittered
// camera. Its clean edge should move, its grain should disappear.
#include <moppe/nhal/nhal.hh>

#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace moppe::nhal {
  namespace {
    constexpr char source[] = R"(
#include <metal_stdlib>
using namespace metal;
kernel void sheet (
  constant float4& info [[buffer(0)]],
  texture2d<float, access::write> scene [[texture(16)]],
  texture2d<float, access::write> motion [[texture(17)]],
  texture2d<float, access::write> diffuse [[texture(18)]],
  texture2d<float, access::write> specular [[texture(19)]],
  texture2d<float, access::write> normal [[texture(20)]],
  texture2d<float, access::write> roughness [[texture(21)]],
  texture2d<float, access::write> change [[texture(22)]],
  uint2 p [[thread_position_in_grid]]) {
  if (p.x >= scene.get_width() || p.y >= scene.get_height()) return;
  uint hash = p.x + p.y * scene.get_width() + uint(info.x) * 0x9e3779b9u;
  hash = (hash ^ (hash >> 16)) * 0x7feb352du;
  hash = (hash ^ (hash >> 15)) * 0x846ca68bu;
  float noise = float(hash >> 8) * (1.6f / 16777216) + 0.2f;
  float base = p.x < info.y ? 0.25f : 0.75f;
  scene.write(float4(float3(base * noise * info.z), 1), p);
  motion.write(float4(info.w / scene.get_width(), 0, 0, 0), p);
  diffuse.write(float4(float3(base), 1), p);
  specular.write(float4(0.04, 0.04, 0.04, 1), p);
  normal.write(float4(0, 0, 1, 1), p);
  roughness.write(float4(0.75), p);
  change.write(float4(abs(float(p.x) - info.y) < 1.f ? 1.f : 0.f), p);
}
kernel void readback (texture2d<float, access::read> color [[texture(0)]],
                      texture2d<float, access::read> scene [[texture(1)]],
                      device float2* result [[buffer(0)]],
                      uint2 p [[thread_position_in_grid]]) {
  if (p.x < color.get_width() && p.y < color.get_height())
    result[p.y * color.get_width() + p.x] =
      float2(scene.read(p / 2).r, color.read(p).r);
}
)";

    // One noisy and one reconstructed sample at the same image location.
    using Sample = std::array<float, 2>;

    constexpr Program sheet { .name = "noisy sheet",
                              .compute_entry = "sheet",
                              .workgroup_size = { 8, 8, 1 } };
    constexpr Program readback { .name = "read denoised pixels",
                                 .compute_entry = "readback",
                                 .workgroup_size = { 8, 8, 1 } };

    void expect (bool pass, const char* message) {
      if (!pass)
        throw std::runtime_error (message);
    }

    struct Panel {
      Device& device;
      Pipeline generate, read;
      std::uint32_t w, h;
      TemporalDenoiseDesc desc;
      Texture change;
      Buffer result;

      Panel (Device& gpu,
             Pipeline gen,
             Pipeline sample,
             std::uint32_t width,
             std::uint32_t height)
          : device (gpu), generate (gen), read (sample), w (width), h (height) {
        const auto image = [&] (Format format) {
          return gpu.create_texture (
            { w, h, format, usage_sampled | usage_storage });
        };
        desc.scale = {
          .color = image (Format::rgba16_float),
          .depth = gpu.create_texture (
            { w, h, Format::d32_float, usage_sampled | usage_depth }),
          .motion = image (Format::rg16_float),
          .output = gpu.create_texture (
            { 2 * w,
              2 * h,
              Format::rgba16_float,
              usage_sampled | usage_storage | usage_render_target }),
          .input_width = w,
          .input_height = h,
          .motion_scale_x = float (w),
          .motion_scale_y = float (h)
        };
        desc.diffuse_albedo = image (Format::rgba8_unorm);
        desc.specular_albedo = image (Format::rgba8_unorm);
        desc.normal = image (Format::rgba16_float);
        desc.roughness = image (Format::r8_unorm);
        change = image (Format::r8_unorm);
        desc.world_to_view = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
        desc.view_to_clip = { 1, 0,      0,  0, 0, float (w) / h, 0, 0, 0,
                              0, .0001f, -1, 0, 0, .10001f,       0 };
        result = gpu.create_buffer ({ 4 * w * h * sizeof (Sample),
                                      Memory::device,
                                      buffer_storage_write });
      }

      ~Panel () {
        for (auto texture : { desc.scale.color,
                              desc.scale.depth,
                              desc.scale.motion,
                              desc.scale.output,
                              desc.normal,
                              desc.diffuse_albedo,
                              desc.specular_albedo,
                              desc.roughness,
                              change })
          device.destroy (texture);
        device.destroy (result);
      }

      bool frame (int n, bool fallback = false, bool inspect = true) {
        expect (device.begin_frame (), "no temporal test drawable");
        const auto edge = w / 2 + n % 6 * 5;
        // Change exposure for a hard cut and after recovery from frame 6.
        const auto light = n == 4 ? .25f : n >= 7 ? .5f : 1.f;
        const auto dx = n % 6 ? -5.f : 25.f;
        desc.scale.reset = n == 4 || n == 5;
        desc.scale.jitter_x = (n % 3 - 1) * .25f;
        desc.scale.jitter_y = (n % 5 - 2) * .20f;
        device.begin_render_pass (
          { .depth = { desc.scale.depth, Load::clear, Store::store, .01f } });
        device.end_render_pass ();
        device.begin_compute_pass ("moving panel");
        device.set_pipeline (generate);
        device.set_uniforms (0,
                             std::array { float (n), float (edge), light, dx });
        unsigned i = 0;
        for (auto t : { desc.scale.color,
                        desc.scale.motion,
                        desc.diffuse_albedo,
                        desc.specular_albedo,
                        desc.normal,
                        desc.roughness,
                        change })
          device.set_storage_texture (i++, t);
        device.dispatch ((w + 7) / 8, (h + 7) / 8);
        device.end_compute_pass ();
        if (fallback) {
          auto bad = desc;
          --bad.scale.input_width;
          expect (!device.temporal_denoise (bad), "accepted padded viewport");
          bad = desc;
          bad.scale.output = desc.scale.color;
          expect (!device.temporal_denoise (bad),
                  "accepted input/output alias");
          bad = desc;
          bad.normal = desc.diffuse_albedo;
          expect (!device.temporal_denoise (bad), "accepted unsigned normals");
          bad = desc;
          bad.temporal_change = desc.scale.motion;
          expect (!device.temporal_denoise (bad), "accepted non-R8 change");
          bad = desc;
          bad.view_to_clip = {};
          expect (!device.temporal_denoise (bad), "accepted singular matrix");
          bad = desc;
          bad.specular_albedo = {};
          expect (!device.temporal_denoise (bad), "accepted missing albedo");
        }
        const bool ok = !fallback && device.temporal_denoise (desc);
        if (!ok)
          expect (device.temporal_scale (desc.scale),
                  "temporal fallback failed");
        device.begin_compute_pass ("sample result");
        device.set_pipeline (read);
        device.set_texture (0, desc.scale.output);
        device.set_texture (1, desc.scale.color);
        device.set_buffer (0, result);
        device.dispatch ((2 * w + 7) / 8, (2 * h + 7) / 8);
        device.end_compute_pass ();
        device.end_frame ();
        if (!inspect)
          return ok;
        std::vector<Sample> pixels (4 * w * h);
        device.read_buffer (
          result, 0, std::as_writable_bytes (std::span (pixels)));
        auto source_error = 0.0, error = 0.0;
        for (unsigned y = 8; y < 2 * h - 8; ++y)
          for (unsigned x = 8; x < 2 * w - 8; ++x) {
            if (x + 3 >= 2 * edge && x < 2 * edge + 3)
              continue;
            const auto [raw, v] = pixels[y * 2 * w + x];
            const auto expected = light * (x < 2 * edge ? .25f : .75f);
            source_error += (raw - expected) * (raw - expected);
            error += (v - expected) * (v - expected);
          }
        // Exclude the three pixels either side of the moving seam, where
        // different devices may reconstruct a slightly different edge.
        const auto count = (2 * h - 16) * (2 * w - 22);
        const auto grain = std::sqrt (source_error / count);
        const auto rms = std::sqrt (error / count);
        if (n == 3 || n == 4 || fallback || (ok && n > 10))
          std::cout << (ok ? "denoised" : "fallback") << " frame " << n
                    << " RMS " << grain << " to " << rms << "\n";
        expect (grain > .18 * light && grain < .31 * light, "bad noise input");
        expect (rms < (ok ? .2 * grain : .35 * light),
                "unexpected temporal output");
        return ok;
      }
    };
  }

  void test_denoise (Device& device) {
    if (!device.supports_temporal_denoise ()) {
      expect (!device.temporal_denoise ({}), "unsupported effect encoded");
      std::cout << "No temporal denoiser on this device\n";
      return;
    }
    expect (
      device.supports_temporal_denoise (TemporalSize { 320, 180, 640, 360 }),
      "denoiser rejected exact test dimensions");
    expect (
      !device.supports_temporal_denoise (TemporalSize { 320, 180, 640, 16384 }),
      "denoiser accepted excessive vertical scale");
    expect (
      !device.supports_temporal_denoise (TemporalSize { 0, 180, 640, 360 }),
      "denoiser accepted zero input width");
    const auto generate =
      device.create_compute_pipeline ({ &sheet, { .msl = source } });
    const auto read =
      device.create_compute_pipeline ({ &readback, { .msl = source } });
    {
      Panel p (device, generate, read, 320, 180);
      p.desc.temporal_change = p.change;
      for (int n = 0; n < 9; ++n)
        expect (p.frame (n, n == 6) == (n != 6), "wrong temporal path");
      // Drop the input handles with two frames still on the GPU.
      for (int n = 9; n < 11; ++n)
        expect (p.frame (n, false, false), "denoiser lost");
    }
    {
      Panel p (device, generate, read, 347, 193);
      // Drag out and back before a replacement has started. The previous
      // size should resume immediately. The next resize gets a fresh delay.
      expect (!p.frame (11), "started denoising a transient size");
      {
        Panel original (device, generate, read, 320, 180);
        original.desc.temporal_change = original.change;
        expect (original.frame (12), "discarded the original denoiser");
      }
      expect (!p.frame (13) && !p.frame (14), "stale resize delay");
      const auto end =
        std::chrono::steady_clock::now () + std::chrono::seconds (15);
      // A replacement may be constructed asynchronously. All intervening
      // frames must still resolve via ordinary temporal scaling.
      for (int n = 15; !p.frame (n); ++n) {
        expect (std::chrono::steady_clock::now () < end,
                "denoiser resize timeout");
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
      }
    }
    device.destroy (generate);
    device.destroy (read);
    device.wait_idle ();
  }
}
