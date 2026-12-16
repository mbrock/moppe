#ifndef MOPPE_FLIGHT_TRAIL_HH
#define MOPPE_FLIGHT_TRAIL_HH

#include <atelier/flight/scene.hh>

#include <moppe/game/frame_view.hh>
#include <moppe/mov/ground_contact.hh>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace moppe::flight {
  // The finest ring is also the collision and foot placement surface.
  mov::WalkingGround walking_ground (terrain::ElevationField field);
  plan_position_t landfall (const mov::WalkingGround& ground, const View& view);

  struct Controls {
    control_signal_t forward {}, right {}, lift {};
    radians_t turn {}, tilt {};
    bool run = false, jump = false;
  };

  struct Peer {
    std::uint16_t local = 0, remote = 0;
    std::uint64_t world = 0;
    bool second = false, shared_clock = false;
  };

  struct Steps {
    std::uint64_t ticks = 0, jumps = 0, landings = 0, strokes = 0;
    std::uint64_t sent = 0, received = 0, rejected = 0;
    std::size_t held = 0;
  };

  // A fixed simulation clock. The host can deliver input without a
  // drawable, or draw the same state through several passes.
  class Trail {
  public:
    static constexpr int frequency = 120;

    Trail (mov::WalkingGround ground,
           plan_position_t at,
           const View& view,
           std::optional<Peer> peer = {});
    ~Trail ();
    Trail (const Trail&) = delete;
    Trail& operator= (const Trail&) = delete;

    void advance (seconds_t elapsed, Controls controls);
    void tour (seconds_t elapsed);
    View camera () const;
    const mov::WalkingGround& ground () const;
    std::span<const game::WalkerPose> walkers () const;
    Steps steps () const;
    bool second () const;
    std::uint16_t port () const;
    void join (std::uint16_t port);

  private:
    struct Run;
    std::unique_ptr<Run> m_run;
  };
}

#endif
