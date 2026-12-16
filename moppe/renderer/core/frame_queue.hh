#ifndef MOPPE_RENDERER_CORE_FRAME_QUEUE_HH
#define MOPPE_RENDERER_CORE_FRAME_QUEUE_HH

#include <moppe/renderer/core/frames.hh>

#include <chrono>
#include <functional>
#include <optional>

namespace moppe::nhal::core {
  // One adapter from the frame rules to NHAL. The game can wait after a
  // simulation tick. An interactive tool can keep polling its own input.
  class FrameQueue final : private timeline::Target {
  public:
    using Retire = std::function<void (timeline::Frame)>;
    explicit FrameQueue (Device& device,
                         Retire retired = {},
                         timeline::Observer observer = {});

    // Nonblocking, for devices with a submission timeline. End every
    // admitted frame once. A blocked offer is live until replaced.
    std::optional<timeline::Frame> try_begin (timeline::Window window);
    std::optional<timeline::Frame> waiting_for () const;

    bool begin ();
    void end ();
    void resize_surface (std::uint32_t width, std::uint32_t height);
    timeline::Counts finish ();

  private:
    FrameProgress progress () const override;
    void resize (std::uint32_t width, std::uint32_t height) override;
    bool acquire () override;
    void present () override;
    void retire (timeline::Frame frame) override;
    void wait_idle () override;

    Device& m_device;
    Retire m_retired;
    std::optional<timeline::Frames> m_frames;
    std::optional<timeline::Frame> m_recording;
    std::uint32_t m_limit = 0;
    bool m_finished = false;
    bool m_report = false;
    std::chrono::steady_clock::duration m_time {}, m_native {}, m_wait {};
  };
}

#endif
