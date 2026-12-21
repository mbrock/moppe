// Frame capture: uncompressed PNG screenshots and RGB frame readbacks
// handed to a video-recording sink.
#ifndef MOPPE_RENDERER_CORE_CAPTURE_PASS_HH
#define MOPPE_RENDERER_CORE_CAPTURE_PASS_HH

#include <moppe/renderer/core/frame_context.hh>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace moppe::nhal::core {
  class CapturePass {
  public:
    explicit CapturePass (FrameContext& frame);

    void request_screenshot (const std::string& path,
                             std::string metadata = {});
    void request_frame (std::function<void (const render::FramePixels&)> sink);

    // Ends the device's frame, first handing any screenshot or frame asked
    // for to its file or sink.
    void end_device_frame ();

    // What every half-float value shows as on an 8-bit display: the gamma
    // curve, worked out once for all 65536 of them.
    static const std::array<std::uint8_t, 65536>& display_bytes ();

    // A captured drawable (or sub-rectangle of one) as rows of 8-bit RGB.
    static std::vector<std::uint8_t> capture_rgb (const Capture& capture,
                                                  CaptureRegion region = {});

  private:
    FrameContext& m_frame;
    std::string m_screenshot;
    std::string m_metadata;
    std::function<void (const render::FramePixels&)> m_frame_sink;
  };
}

#endif
