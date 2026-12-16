#ifndef MOPPE_FLIGHT_RADIO_HH
#define MOPPE_FLIGHT_RADIO_HH

#include <atelier/flight/trail.hh>

#include <nxt/unique-fd.hpp>
#include <nxtrt/buffer-group.hpp>
#include <nxtrt/task.hpp>

#include <array>
#include <optional>
#include <vector>

namespace moppe::flight {
  // A deliberately local two-player experiment. The ordinary game's
  // discovery, relay and fleet protocol remain independent.
  class Radio {
    static constexpr int bytes = 256;
    using Ranges = nxtrt::buffer_group<std::uint8_t, 2>;

  public:
    using Packet = Ranges::loan;
    explicit Radio (Peer peer);
    std::uint16_t port () const {
      return m_peer.local;
    }
    void join (std::uint16_t port);
    nxtrt::task<Packet> receive ();
    bool send (std::uint64_t tick, const game::WalkerPose& pose);
    bool accept (const Packet& packet, std::uint64_t tick);
    std::optional<game::WalkerPose> other (std::uint64_t tick) const;
    std::size_t held () const {
      return m_buffers.in_use ();
    }

  private:
    Peer m_peer;
    std::uint64_t m_session;
    nxt::unique_fd m_socket;
    std::array<std::uint8_t, bytes * 2> m_bytes;
    Ranges m_buffers { m_bytes };
    std::vector<std::uint8_t> m_outgoing;
    std::uint64_t m_partner = 0, m_latest = 0, m_heard = 0;
    struct Stamp {
      std::uint64_t tick;
      game::WalkerPose pose;
    };
    std::array<Stamp, 4> m_window {};
    std::size_t m_size = 0;
    std::int64_t m_offset = 0;
  };
}

#endif
