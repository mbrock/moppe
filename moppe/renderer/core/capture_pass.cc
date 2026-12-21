// What is taken of a finished frame: screenshots, written as small
// uncompressed PNGs, and frames handed to a sink (the video recorder).

#include <moppe/parallel.hh>
#include <moppe/renderer/core/capture_pass.hh>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>

namespace moppe::nhal::core {
  namespace {
    inline std::uint32_t crc (const std::uint8_t* data,
                              std::size_t size,
                              std::uint32_t c = 0xffffffffu) {
      static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t {};
        for (std::uint32_t n = 0; n < 256; ++n) {
          std::uint32_t v = n;
          for (int k = 0; k < 8; ++k)
            v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1;
          t[n] = v;
        }
        return t;
      }();
      for (std::size_t i = 0; i < size; ++i)
        c = table[(c ^ data[i]) & 255] ^ (c >> 8);
      return c;
    }

    inline bool write_png (const std::string& path,
                           std::uint32_t width,
                           std::uint32_t height,
                           const std::vector<std::uint8_t>& rgb,
                           const std::string& metadata) {
      if (width == 0 || height == 0 ||
          rgb.size () < std::size_t (width) * std::size_t (height) * 3u) {
        errno = EINVAL;
        return false;
      }
      std::vector<std::uint8_t> raw;
      raw.reserve ((std::size_t (width) * 3u + 1u) * std::size_t (height));
      for (std::uint32_t y = 0; y < height; ++y) {
        raw.push_back (0);
        raw.insert (raw.end (),
                    rgb.begin () + std::size_t (y) * width * 3,
                    rgb.begin () + std::size_t (y + 1) * width * 3);
      }
      // zlib with stored deflate blocks.
      std::vector<std::uint8_t> z { 0x78, 0x01 };
      std::uint32_t a = 1, b = 0;
      for (std::size_t at = 0; at < raw.size ();) {
        const std::size_t n = std::min<std::size_t> (65535, raw.size () - at);
        z.push_back (at + n == raw.size () ? 1 : 0);
        z.push_back (n & 255);
        z.push_back (n >> 8);
        z.push_back (~n & 255);
        z.push_back ((~n >> 8) & 255);
        z.insert (z.end (), raw.begin () + at, raw.begin () + at + n);
        for (std::size_t i = at; i < at + n; ++i) {
          a = (a + raw[i]) % 65521;
          b = (b + a) % 65521;
        }
        at += n;
      }
      const std::uint32_t adler = (b << 16) | a;
      for (int s = 24; s >= 0; s -= 8)
        z.push_back ((adler >> s) & 255);

      FILE* file = std::fopen (path.c_str (), "wb");
      if (!file)
        return false;
      bool ok = true;
      int write_errno = 0;
      auto u32 = [] (std::vector<std::uint8_t>& v, std::uint32_t x) {
        for (int s = 24; s >= 0; s -= 8)
          v.push_back ((x >> s) & 255);
      };
      auto chunk = [&] (const char* type, const std::vector<std::uint8_t>& d) {
        if (!ok)
          return;
        std::vector<std::uint8_t> out;
        out.reserve (d.size () + 12);
        u32 (out, std::uint32_t (d.size ()));
        out.insert (out.end (), type, type + 4);
        out.insert (out.end (), d.begin (), d.end ());
        u32 (out, ~crc (out.data () + 4, out.size () - 4));
        if (std::fwrite (out.data (), 1, out.size (), file) != out.size ()) {
          write_errno = errno;
          ok = false;
        }
      };
      const std::uint8_t signature[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
      if (std::fwrite (signature, 1, 8, file) != 8) {
        write_errno = errno;
        ok = false;
      }
      std::vector<std::uint8_t> header;
      u32 (header, width);
      u32 (header, height);
      header.insert (header.end (), { 8, 2, 0, 0, 0 });
      chunk ("IHDR", header);
      if (!metadata.empty ()) {
        // Uncompressed iTXt. NUL after the keyword, then zero compression
        // flag and method, empty language and translated keyword.
        std::vector<std::uint8_t> text {
          'M', 'o', 'p', 'p', 'e', 0, 0, 0, 0, 0
        };
        text.insert (text.end (), metadata.begin (), metadata.end ());
        chunk ("iTXt", text);
      }
      chunk ("IDAT", z);
      chunk ("IEND", {});
      if (std::fclose (file) != 0) {
        if (ok)
          write_errno = errno;
        ok = false;
      }
      if (!ok)
        errno = write_errno ? write_errno : EIO;
      return ok;
    }

    inline float half_to_float (std::uint16_t h) {
      const std::uint32_t e = (h >> 10) & 31, m = h & 1023;
      const float v = e == 0    ? std::ldexp (float (m), -24)
                      : e == 31 ? (m != 0 ? 0.0f : 65504.0f)
                                : std::ldexp (float (m | 1024), int (e) - 25);
      return (h >> 15) ? -v : v;
    }
  }

  CapturePass::CapturePass (FrameContext& frame) : m_frame (frame) {}

  void CapturePass::request_screenshot (const std::string& path,
                                        std::string metadata) {
    m_screenshot = path;
    m_metadata = std::move (metadata);
  }

  void CapturePass::request_frame (
    std::function<void (const render::FramePixels&)> sink) {
    m_frame_sink = std::move (sink);
  }

  const std::array<std::uint8_t, 65536>& CapturePass::display_bytes () {
    static const std::unique_ptr<std::array<std::uint8_t, 65536>> table = [] {
      auto bytes = std::make_unique<std::array<std::uint8_t, 65536>> ();
      for (std::uint32_t h = 0; h < 65536; ++h) {
        const float v = std::clamp (
          half_to_float (static_cast<std::uint16_t> (h)), 0.0f, 1.0f);
        (*bytes)[h] = std::uint8_t (std::pow (v, 1 / 2.2f) * 255 + 0.5f);
      }
      return bytes;
    }();
    return *table;
  }

  std::vector<std::uint8_t> CapturePass::capture_rgb (const Capture& capture,
                                                      CaptureRegion region) {
    const Format format = capture.format;
    const std::size_t pixel_bytes = bytes_per_pixel (format);
    std::uint32_t ox = 0, oy = 0;
    std::uint32_t w = capture.width, h = capture.height;
    if (region.width > 0 && region.height > 0 &&
        std::uint64_t (region.x) + region.width <= capture.width &&
        std::uint64_t (region.y) + region.height <= capture.height) {
      ox = region.x;
      oy = region.y;
      w = region.width;
      h = region.height;
    }
    const std::size_t min_pixel_bytes =
      format == Format::rgba16_float ? 6u : 3u;
    std::vector<std::uint8_t> rgb (std::size_t (w) * h * 3);
    if (w == 0 || h == 0 || pixel_bytes < min_pixel_bytes ||
        capture.pixels.empty () ||
        capture.row_bytes < std::size_t (ox + w) * pixel_bytes ||
        capture.pixels.size () < std::size_t (oy + h - 1) * capture.row_bytes +
                                   std::size_t (ox + w) * pixel_bytes)
      return rgb;
    const std::array<std::uint8_t, 65536>& shown = display_bytes ();
    const bool bgra = format == Format::bgra8_unorm;
    parallel_for (h, 64, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t y = begin; y < end; ++y) {
        const std::byte* p = capture.pixels.data () +
                             (oy + y) * capture.row_bytes + ox * pixel_bytes;
        std::uint8_t* out = &rgb[y * w * 3];
        for (std::uint32_t x = 0; x < w; ++x, p += pixel_bytes, out += 3) {
          if (format == Format::rgba16_float) {
            std::uint16_t h16[3];
            std::memcpy (h16, p, sizeof (h16));
            out[0] = shown[h16[0]];
            out[1] = shown[h16[1]];
            out[2] = shown[h16[2]];
          } else {
            out[0] = std::uint8_t (p[bgra ? 2 : 0]);
            out[1] = std::uint8_t (p[1]);
            out[2] = std::uint8_t (p[bgra ? 0 : 2]);
          }
        }
      }
    });
    return rgb;
  }

  void CapturePass::end_device_frame () {
    Device& device = m_frame.device ();
    const bool capturing = !m_screenshot.empty () || m_frame_sink;
    if (capturing) {
      const render::Viewport view = m_frame.viewport_pixels ();
      const CaptureRegion region { view.x, view.y, view.width, view.height };
      device.capture_region (
        region,
        [path = std::move (m_screenshot),
         metadata = std::move (m_metadata),
         sink = std::move (m_frame_sink),
         region] (const Capture& capture) {
          // Devices that slice the GPU copy already return `region`'s pixels
          // at (0, 0); others return the whole drawable and are cropped here.
          const bool cropped =
            capture.width == region.width && capture.height == region.height;
          const bool can_crop =
            !cropped && region.width > 0 && region.height > 0 &&
            std::uint64_t (region.x) + region.width <= capture.width &&
            std::uint64_t (region.y) + region.height <= capture.height;
          const CaptureRegion slice = can_crop ? region : CaptureRegion {};
          const std::uint32_t out_w = can_crop ? region.width : capture.width;
          const std::uint32_t out_h = can_crop ? region.height : capture.height;
          const std::vector<std::uint8_t> rgb = capture_rgb (capture, slice);
          if (sink)
            sink ({ int (out_w), int (out_h), rgb });
          if (!path.empty ()) {
            if (write_png (path, out_w, out_h, rgb, metadata))
              std::cerr << "moppe: wrote " << path << std::endl;
            else
              std::cerr << "moppe: failed to write " << path << ": "
                        << std::strerror (errno) << std::endl;
          }
        });
      m_screenshot.clear ();
      m_frame_sink = nullptr;
    }
    m_frame.queue ().end ();
    // A capture host may exit immediately after the requested frame.
    if (capturing)
      device.wait_idle ();
  }
}
