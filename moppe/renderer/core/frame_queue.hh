#ifndef MOPPE_RENDERER_CORE_FRAME_QUEUE_HH
#define MOPPE_RENDERER_CORE_FRAME_QUEUE_HH

#include <moppe/renderer/core/frames.hh>

#include <chrono>
#include <optional>

namespace moppe::nhal::core {
  // The synchronous renderer records between begin and end. Only a
  // backend with a real completion timeline admits frames through the
  // shared flight rules. Other devices keep their own pacing.
  class FrameQueue final : private flight::Target {
  public:
    explicit FrameQueue (Device& device);

    bool begin ();
    void end ();
    void resize_surface (std::uint32_t width, std::uint32_t height);
    void finish ();

  private:
    FrameProgress progress () const override;
    void resize (std::uint32_t width, std::uint32_t height) override;
    bool acquire () override;
    void present () override;
    void retire (flight::Frame) override {}
    void wait_idle () override;

    Device& m_device;
    std::optional<flight::Frames> m_frames;
    std::optional<flight::Frame> m_recording;
    std::uint32_t m_limit = 0;
    bool m_finished = false;
    bool m_report = false;
    std::chrono::steady_clock::duration m_time {}, m_native {}, m_wait {};
  };
}

#endif
