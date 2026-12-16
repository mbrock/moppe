#include <atelier/flight/radio.hh>

#include <moppe/game/companion_codec.hh>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

namespace moppe::flight {
  namespace {
    sockaddr_in local (std::uint16_t port) {
      sockaddr_in addr {};
      addr.sin_family = AF_INET;
      addr.sin_addr.s_addr = htonl (INADDR_LOOPBACK);
      addr.sin_port = htons (port);
      return addr;
    }

    void checked (int result, const char* what) {
      if (result < 0)
        throw std::system_error (errno, std::generic_category (), what);
    }

    // Only the walking fields. Use Moppe's paired little-endian visitor
    // and a distinct envelope so the fleet can evolve independently.
    constexpr std::uint32_t protocol = 0x31544c46; // FLT1
    struct Sample {
      std::uint32_t version = protocol;
      std::uint64_t world, session, tick;
      game::WalkerPose pose;
    };

    void visit (auto& wire, auto& sample) {
      auto& p = sample.pose;
      wire.fields (sample.version,
                   sample.world,
                   sample.session,
                   sample.tick,
                   p.position,
                   p.velocity);
      wire.dir_i16 (p.heading, unit_direction (Vec3 (0, 0, 1)));
      wire.dir_i16 (p.ground_normal, unit_direction (Vec3 (0, 1, 0)));
      wire.fields (p.grounded,
                   p.swimming,
                   p.look_aside,
                   p.turn_speed,
                   p.stride_phase,
                   p.stride_speed,
                   p.airborne,
                   p.vertical_speed,
                   p.landing_dip,
                   p.cloth_pitch,
                   p.cloth_sway,
                   p.adjusting_pack,
                   p.look_pitch);
    }

    bool valid (const game::WalkerPose& p) {
      // Finite is checked by WireReader. Keep the streamed lattice,
      // stride calculation and joint angles inside their useful ranges.
      return length (position_value (p.position)) < 1e6f &&
             length (velocity_value (p.velocity)) < 512.f &&
             abs (p.look_aside) <= 4.f * u::rad &&
             abs (p.turn_speed) < 64.f * u::rad / u::s &&
             p.stride_phase >= proportion_t {} &&
             p.stride_phase <= 1.f * proportion[one] &&
             p.stride_speed >= speed_t {} &&
             p.stride_speed < 64.f * u::m / u::s &&
             p.airborne >= seconds_t {} && p.airborne < 120.f * u::s &&
             abs (p.vertical_speed) < 512.f * u::m / u::s &&
             abs (p.landing_dip) < 1.f * u::m &&
             abs (p.cloth_pitch) < 4.f * u::rad &&
             abs (p.cloth_sway) < 4.f * u::rad &&
             p.adjusting_pack >= proportion_t {} &&
             p.adjusting_pack <= 1.f * proportion[one] &&
             abs (p.look_pitch) < 2.f * inclination[u::rad];
    }

    auto between (const game::WalkerPose& a,
                  const game::WalkerPose& b,
                  blend_weight_t weight) {
      auto p = b;
      const auto t = weight.numerical_value_in (one);
      const auto mix = [t] (auto x, auto y) { return x + (y - x) * t; };
      p.position = mix (a.position, b.position);
      p.velocity = mix (a.velocity, b.velocity);
      p.heading = unit_direction (
        game::yawed (direction_value (a.heading),
                     game::yaw_between (a.heading, b.heading) * t));
      p.turn_speed = mix (a.turn_speed, b.turn_speed);
      p.look_aside = mix (a.look_aside, b.look_aside);
      p.stride_speed = mix (a.stride_speed, b.stride_speed);
      const auto phase = a.stride_phase.numerical_value_in (one);
      const auto delta = b.stride_phase.numerical_value_in (one) - phase;
      const auto step = phase + (delta - std::round (delta)) * t;
      p.stride_phase = (step - std::floor (step)) * proportion[one];
      p.airborne = mix (a.airborne, b.airborne);
      p.vertical_speed = mix (a.vertical_speed, b.vertical_speed);
      p.landing_dip = mix (a.landing_dip, b.landing_dip);
      p.cloth_pitch = mix (a.cloth_pitch, b.cloth_pitch);
      p.cloth_sway = mix (a.cloth_sway, b.cloth_sway);
      p.adjusting_pack = mix (a.adjusting_pack, b.adjusting_pack);
      p.look_pitch = mix (a.look_pitch, b.look_pitch);
      return p;
    }
  }

  Radio::Radio (Peer peer)
      : m_peer (peer),
        m_session (
          std::chrono::steady_clock::now ().time_since_epoch ().count ()),
        m_socket (::socket (AF_INET, SOCK_DGRAM, 0)) {
    const auto fd = m_socket.get ();
    checked (fd, "Flight companion socket");
    checked (::fcntl (fd, F_SETFD, FD_CLOEXEC), "Flight socket flags");
    auto addr = local (peer.local);
    checked (::bind (fd, reinterpret_cast<sockaddr*> (&addr), sizeof (addr)),
             "Flight companion port");
    socklen_t size = sizeof (addr);
    checked (::getsockname (fd, reinterpret_cast<sockaddr*> (&addr), &size),
             "Flight local address");
    m_peer.local = ntohs (addr.sin_port);
    m_outgoing.reserve (bytes);
    if (peer.remote)
      join (peer.remote);
  }

  void Radio::join (std::uint16_t port) {
    if (!port || port == m_peer.local)
      throw std::invalid_argument ("Use two distinct companion ports");
    m_peer.remote = port;
    m_size = 0;
    m_partner = m_latest = m_heard = 0;
  }

  nxtrt::task<Radio::Packet> Radio::receive () {
    for (;;) {
      const auto fd = m_socket.get ();
      co_await nxtrt::op::poll { fd, POLLIN };
      auto writer = m_buffers.try_borrow ();
      if (!writer)
        throw std::logic_error ("Flight receive range still held");
      const auto range = writer->writable ();
      sockaddr_in from {};
      socklen_t size = sizeof (from);
      const auto n = ::recvfrom (fd,
                                 range.data (),
                                 range.size (),
                                 MSG_DONTWAIT,
                                 reinterpret_cast<sockaddr*> (&from),
                                 &size);
      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        continue;
      checked (static_cast<int> (n), "Flight receive");
      if (ntohl (from.sin_addr.s_addr) != INADDR_LOOPBACK || !m_peer.remote ||
          ntohs (from.sin_port) != m_peer.remote)
        continue;
      // The exact-length decoder rejects oversized and truncated messages.
      co_return std::move (*writer).seal (n);
    }
  }

  bool Radio::send (std::uint64_t tick, const game::WalkerPose& pose) {
    if (!m_peer.remote)
      return false;
    const auto to = local (m_peer.remote);
    const Sample sample { protocol, m_peer.world, m_session, tick, pose };
    m_outgoing.clear ();
    game::wire::WireWriter writer (m_outgoing);
    visit (writer, sample);
    if (m_outgoing.size () >= bytes)
      throw std::logic_error ("Flight snapshot exceeds a range");
    const auto n = ::sendto (m_socket.get (),
                             m_outgoing.data (),
                             m_outgoing.size (),
                             MSG_DONTWAIT,
                             reinterpret_cast<const sockaddr*> (&to),
                             sizeof (to));
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ||
                  errno == ENOBUFS))
      return false;
    checked (static_cast<int> (n), "Flight send");
    return true;
  }

  bool Radio::accept (const Packet& packet, std::uint64_t tick) {
    Sample sample {};
    game::wire::WireReader reader (packet.view ());
    visit (reader, sample);
    if (!reader.finished () || sample.version != protocol ||
        sample.world != m_peer.world || !sample.session ||
        !valid (sample.pose) || sample.session < m_partner ||
        (m_partner == sample.session && sample.tick <= m_latest))
      return false;

    if (sample.tick > (1ULL << 62))
      return false;
    // The local host and an independent one may have begun walking at
    // different times. Establish the offset once per encounter. Arrival
    // jitter must never change where a stride sits on the playback clock.
    const auto offset = static_cast<std::int64_t> (sample.tick) -
                        static_cast<std::int64_t> (tick);
    if (!m_size || sample.session != m_partner ||
        tick - m_heard >= Trail::frequency ||
        (!m_peer.shared_clock &&
         std::abs (offset - m_offset) > Trail::frequency / 4) ||
        length (plan (m_window[m_size - 1].pose.position) -
                plan (sample.pose.position)) > 3.f * u::m) {
      m_size = 0;
      m_offset = m_peer.shared_clock ? 0 : offset;
    }
    if (m_size == m_window.size ()) {
      std::move (m_window.begin () + 1, m_window.end (), m_window.begin ());
      --m_size;
    }
    m_window[m_size++] = { sample.tick, sample.pose };
    m_heard = tick;
    m_partner = sample.session;
    m_latest = sample.tick;
    return true;
  }

  std::optional<game::WalkerPose> Radio::other (std::uint64_t tick) const {
    if (!m_size || tick - m_heard >= Trail::frequency)
      return std::nullopt;
    // Play 50 ms behind the sender, between two 30 Hz reports. A late
    // packet cannot pull the hiker back or speed up the swing of a boot.
    constexpr auto delay = Trail::frequency / 20;
    const auto at = std::max<std::int64_t> (
      0, static_cast<std::int64_t> (tick) + m_offset - delay);
    const auto now = static_cast<std::uint64_t> (at);
    for (std::size_t i = 0; i < m_size; ++i) {
      const auto& b = m_window[i];
      if (now > b.tick)
        continue;
      if (!i || now == b.tick)
        return b.pose;
      const auto& a = m_window[i - 1];
      const blend_weight_t weight =
        (static_cast<float> (now - a.tick) / (b.tick - a.tick)) *
        blend_weight[one];
      return between (a.pose, b.pose, weight);
    }
    return m_window[m_size - 1].pose;
  }
}
