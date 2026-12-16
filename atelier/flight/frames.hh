#ifndef MOPPE_FLIGHT_FRAMES_HH
#define MOPPE_FLIGHT_FRAMES_HH

#include <moppe/nhal/nhal.hh>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace moppe::flight {
  struct Frame {
    std::uint64_t serial = 0;
    std::uint32_t slot = 0;

    bool operator== (const Frame&) const = default;
  };

  struct Window {
    std::uint32_t width = 0, height = 0;
    std::uint32_t limit = 1;

    bool operator== (const Window&) const = default;
  };

  enum class Kind {
    tick,
    quit,
    acquire,
    acquired,
    missed,
    present,
    submitted,
    retired
  };

  struct Event {
    Kind kind;
    Frame frame {};
    Window window {};

    bool operator== (const Event&) const = default;
  };

  using Observer = std::function<void (const Event&)>;

  // The host and the deterministic queue in the tests share this boundary.
  // From a successful acquire through present, the target owns one image.
  struct Target {
    virtual ~Target () = default;

    virtual nhal::FrameProgress progress () const = 0;
    virtual void resize (std::uint32_t width, std::uint32_t height) = 0;
    virtual bool acquire () = 0;
    virtual void record (Frame frame) = 0;
    virtual void present () = 0;
    // In submission order, even during quit. Only this queue can end
    // the lifetime of a direct GPU read made while recording the frame.
    virtual void retire (Frame frame) = 0;
    virtual void wait_idle () = 0;
  };

  struct Counts {
    std::uint64_t submitted = 0, retired = 0;
    std::uint64_t misses = 0, deferred = 0;
    std::uint32_t peak = 0;
  };

  // One pump offers at most one frame. A denied request persists while the
  // host keeps polling input. finish drains the physical queue and joins
  // the behavioral threads, including when a request is still blocked.
  class Frames {
  public:
    Frames (Target& target, std::uint32_t slots, Observer observer = {});
    ~Frames ();

    bool pump (Window window);
    // A held offer can sleep until this watch fires or new input arrives.
    std::optional<Frame> waiting_for () const;
    void finish ();
    Counts counts () const;

  private:
    struct Run;
    std::unique_ptr<Run> m_run;
  };
}

#endif
