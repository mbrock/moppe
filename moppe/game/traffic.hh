#ifndef MOPPE_GAME_TRAFFIC_HH
#define MOPPE_GAME_TRAFFIC_HH

#include <moppe/game/rescue.hh>
#include <moppe/map/surface.hh>

#include <array>
#include <cstddef>
#include <span>

#include <nxtrt/farm.hpp>

#if defined(_WIN32)
#include <moppe/platform/windows.hh>
#endif

namespace moppe::game {
  class GameSession;
  struct WorldLayout;

  // Point steering can dismount while still reading its traffic.
  // The landing check needs a fresh sample without changing that one.
  class TrafficBuffers {
    friend class TrafficSample;
    using Rack = nxtrt::rack<MachineBody>;
    using Farm = nxtrt::farm<Rack, 2>;

    std::array<Rack, 2> m_storage;
    Farm m_free { &m_storage };

    Farm::loan borrow (std::size_t buses);
  };

  // Visitors come first. The solver already has our local machines,
  // while steering and dismounting need to see the parked ones too.
  class TrafficSample {
  public:
    TrafficSample (TrafficBuffers& buffers,
                   const GameSession& session,
                   const WorldLayout& places,
                   plan_extent_t period,
                   std::span<const MachineBody> peers,
                   bool include_parked,
                   const map::SurfaceGeometry* surface = nullptr);

    std::span<const MachineBody> all () const& {
      // Append only. The sink never drains or wraps during this loan.
      return m_bodies.buffered ().single_span ().value ();
    }

    std::span<const MachineBody> visitors () const& {
      return all ().first (m_visitors);
    }

    std::span<const MachineBody> all () const&& = delete;
    std::span<const MachineBody> visitors () const&& = delete;

  private:
    // Destroy the constructed prefix before returning its storage.
    TrafficBuffers::Farm::loan m_slot;
    nxtrt::fixed_sink<MachineBody> m_bodies;
    std::size_t m_visitors;
  };
}

#endif
